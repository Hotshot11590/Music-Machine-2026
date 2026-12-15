// Music Machine "smooth" helper, VERSION 2  (builds d3d11.dll, which sits next to MusicMachine.exe)
//
// Why: the game draws its whole screen as about 280 separate little 2D pieces, and Unreal asks Direct3D 11 for a brand-new
// memory buffer for every piece, every frame. On some graphics drivers (Qualcomm Adreno) each request is slow, which held
// the game at about 20 frames per second.
// What: Windows loads this file instead of its own d3d11.dll. Everything is passed straight to the real one in System32.
// Only one call is changed: small throw-away vertex/index buffers are taken from a pool of used ones instead of made new.
// It also draws the start menu's soft glow and night-blue backdrop over each finished frame (glow.h, glow.hlsl).
// Each part only happens when the start menu asks for it (environment variables). Delete d3d11.dll to remove it all.
//   MM_SMOOTH=1  the buffer pool          MM_GLOW=1  the glow
//   MM_READY, MM_SHOW  names of two events: "the game is drawing" (set here) and "fade it in / out" (set by the menu)
//   (always)     songs whose file path is too long for Windows' music player are played from a copy in the temp folder
//   MM_LOCAL=1   PRACTICE: the game listens to this computer only, so Windows has nothing to ask about the network
// Build with Setup\Smooth\build.ps1.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#define D3D11CreateDevice D3D11CreateDevice_sdk
#define D3D11CreateDeviceAndSwapChain D3D11CreateDeviceAndSwapChain_sdk
#include <d3d11_4.h>
#undef D3D11CreateDevice
#undef D3D11CreateDeviceAndSwapChain
#include <deque>
#include <mutex>
#include <string>
#include <stdio.h>
#include <stdarg.h>
#include "glow.h"

extern "C" void* g_real[];                  // filled below, used by the pass-through stubs in exports.asm
extern "C" const char* const g_names[];     // export names, same order
extern "C" const int g_count;
static HMODULE g_module;

static bool Wanted(const char* var) { char v[8] = ""; return GetEnvironmentVariableA(var, v, sizeof v) && v[0] == '1'; }

typedef HRESULT(STDMETHODCALLTYPE* CreateBufferFn)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
static CreateBufferFn realCreateBuffer;
static ID3D11Device* poolDevice;            // the game's device (not reference counted: only compared)
static ID3D11DeviceContext* poolContext;
static std::mutex poolLock;

static const int kBuckets = 9;              // 256 bytes .. 64 KB
static const size_t kMaxPerBucket = 3000;
struct Pool { std::deque<ID3D11Buffer*> all; };   // oldest first
static Pool pools[2][kBuckets];             // [0] vertex, [1] index

static HRESULT STDMETHODCALLTYPE PooledCreateBuffer(ID3D11Device* dev, const D3D11_BUFFER_DESC* d, const D3D11_SUBRESOURCE_DATA* init, ID3D11Buffer** out)
{
    const bool reuse = dev == poolDevice && out && d && init && init->pSysMem && d->Usage == D3D11_USAGE_DYNAMIC &&
        (d->BindFlags == D3D11_BIND_VERTEX_BUFFER || d->BindFlags == D3D11_BIND_INDEX_BUFFER) &&
        d->CPUAccessFlags == D3D11_CPU_ACCESS_WRITE && d->MiscFlags == 0 && d->ByteWidth > 0 && d->ByteWidth <= 65536;
    if (!reuse) return realCreateBuffer(dev, d, init, out);

    int bucket = 0; UINT size = 256;
    while (size < d->ByteWidth) { size *= 2; bucket++; }
    std::lock_guard<std::mutex> guard(poolLock);
    std::deque<ID3D11Buffer*>& all = pools[d->BindFlags == D3D11_BIND_INDEX_BUFFER][bucket].all;

    // The pool keeps one reference. When that is the only one left, the game has finished with the buffer.
    if (!all.empty())
    {
        ID3D11Buffer* b = all.front();
        b->AddRef();
        if (b->Release() == 1)
        {
            D3D11_MAPPED_SUBRESOURCE m;
            if (SUCCEEDED(poolContext->Map(b, 0, D3D11_MAP_WRITE_DISCARD, 0, &m)))   // discard: the GPU keeps any older contents it still needs
            {
                memcpy(m.pData, init->pSysMem, d->ByteWidth);
                poolContext->Unmap(b, 0);
                all.pop_front(); all.push_back(b);
                b->AddRef(); *out = b;
                return S_OK;
            }
        }
    }
    if (all.size() >= kMaxPerBucket) return realCreateBuffer(dev, d, init, out);

    D3D11_BUFFER_DESC bigger = *d; bigger.ByteWidth = size;
    HRESULT hr = realCreateBuffer(dev, &bigger, nullptr, out);
    if (FAILED(hr)) return realCreateBuffer(dev, d, init, out);
    D3D11_MAPPED_SUBRESOURCE m;
    if (FAILED(poolContext->Map(*out, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) { (*out)->Release(); return realCreateBuffer(dev, d, init, out); }
    memcpy(m.pData, init->pSysMem, d->ByteWidth);
    poolContext->Unmap(*out, 0);
    (*out)->AddRef(); all.push_back(*out);
    return hr;
}

static void StartPool(ID3D11Device* dev, UINT flags)
{
    if (!dev || realCreateBuffer || (flags & D3D11_CREATE_DEVICE_SINGLETHREADED)) return;
    if (!Wanted("MM_SMOOTH")) return;
    ID3D11DeviceContext* ctx = nullptr; dev->GetImmediateContext(&ctx);
    ID3D11Multithread* mt = nullptr;
    if (!ctx || FAILED(ctx->QueryInterface(__uuidof(ID3D11Multithread), (void**)&mt)) || !mt) { if (ctx) ctx->Release(); return; }
    mt->SetMultithreadProtected(TRUE);      // the pool fills buffers from the game's drawing threads
    mt->Release();
    poolContext = ctx; ctx->Release();      // lives as long as the device
    void** slot = *(void***)dev + 3;        // ID3D11Device::CreateBuffer
    DWORD old;
    if (!VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return;
    realCreateBuffer = (CreateBufferFn)*slot;  Log("buffer pool on");
    poolDevice = dev;
    *slot = (void*)PooledCreateBuffer;
    VirtualProtect(slot, sizeof(void*), old, &old);
}

// ---- glow: called just before each frame is shown
static Glow glow;
typedef HRESULT(STDMETHODCALLTYPE* PresentFn)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT(STDMETHODCALLTYPE* Present1Fn)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
typedef HRESULT(STDMETHODCALLTYPE* MakeChainFn)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
typedef HRESULT(STDMETHODCALLTYPE* MakeChainHwndFn)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
static PresentFn realPresent; static Present1Fn realPresent1; static MakeChainFn realMakeChain; static MakeChainHwndFn realMakeChainHwnd;

static void Patch(void* object, int index, void* to)
{
    void** slot = *(void***)object + index; DWORD old;
    if (*slot == to || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) return;
    *slot = to; VirtualProtect(slot, sizeof(void*), old, &old);
}
// for testing: with MM_LOG set, writes the frame times now and then
static void Timing()
{
    static int on = -1; if (on < 0) on = GetEnvironmentVariableA("MM_LOG", nullptr, 0) > 0;
    if (!on) return;
    static LARGE_INTEGER last, freq; static double worst, sum; static int n, slow; LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!last.QuadPart) { QueryPerformanceFrequency(&freq); last = now; return; }
    const double ms = (now.QuadPart - last.QuadPart) * 1000.0 / freq.QuadPart; last = now;
    sum += ms; n++; if (ms > worst) worst = ms; if (ms > 25) slow++;
    if (sum >= 10000) { Log("%.1f fps, longest frame %.0f ms, %d frames over 25 ms", n * 1000 / sum, worst, slow); sum = worst = 0; n = slow = 0; }
}
// Tells the menu when the game has started drawing, and fades the picture in and out from the menu's night blue.
static HANDLE readyEvent, showEvent; static float cover;    // cover: 1 = only night blue, 0 = only the game
static HANDLE NamedEvent(const char* var) { char n[128]; return GetEnvironmentVariableA(var, n, sizeof n) ? OpenEventA(EVENT_MODIFY_STATE | SYNCHRONIZE, FALSE, n) : nullptr; }
static void BeforeShow(IDXGISwapChain* s)
{
    static int frames; static LARGE_INTEGER last, freq; LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!frames++) { QueryPerformanceFrequency(&freq); last = now; }
    const double dt = (now.QuadPart - last.QuadPart) / (double)freq.QuadPart; last = now;
    if (frames == 20 && readyEvent) { SetEvent(readyEvent); Log("ready"); }      // past the first, half-empty frames
    if (showEvent)
    {
        const bool in = WaitForSingleObject(showEvent, 0) == WAIT_OBJECT_0; const float step = (float)(dt > 0.05 ? 0.05 : dt);
        cover += in ? -step / 0.55f : step / 0.20f;
        cover = cover < 0 ? 0 : cover > 1 ? 1 : cover;
    }
    glow.Frame(s, cover * cover * (3 - 2 * cover));
}
static HRESULT STDMETHODCALLTYPE GlowPresent(IDXGISwapChain* s, UINT a, UINT f) { Timing(); if (!(f & DXGI_PRESENT_TEST)) BeforeShow(s); return realPresent(s, a, f); }
static HRESULT STDMETHODCALLTYPE GlowPresent1(IDXGISwapChain1* s, UINT a, UINT f, const DXGI_PRESENT_PARAMETERS* p) { Timing(); if (!(f & DXGI_PRESENT_TEST)) BeforeShow(s); return realPresent1(s, a, f, p); }
static void WatchChain(IDXGISwapChain* s)
{
    Log("swap chain made");
    if (realPresent) return;
    realPresent = (PresentFn)(*(void***)s)[8]; Patch(s, 8, (void*)GlowPresent);
    IDXGISwapChain1* s1 = nullptr;
    if (SUCCEEDED(s->QueryInterface(__uuidof(IDXGISwapChain1), (void**)&s1))) { realPresent1 = (Present1Fn)(*(void***)s1)[22]; Patch(s1, 22, (void*)GlowPresent1); s1->Release(); }
}
static HRESULT STDMETHODCALLTYPE GlowMakeChain(IDXGIFactory* f, IUnknown* d, DXGI_SWAP_CHAIN_DESC* sd, IDXGISwapChain** out)
{ HRESULT hr = realMakeChain(f, d, sd, out); if (SUCCEEDED(hr) && out && *out) WatchChain(*out); return hr; }
static HRESULT STDMETHODCALLTYPE GlowMakeChainHwnd(IDXGIFactory2* f, IUnknown* d, HWND w, const DXGI_SWAP_CHAIN_DESC1* sd, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fs, IDXGIOutput* o, IDXGISwapChain1** out)
{ HRESULT hr = realMakeChainHwnd(f, d, w, sd, fs, o, out); if (SUCCEEDED(hr) && out && *out) WatchChain(*out); return hr; }

static void StartGlow(ID3D11Device* dev)
{
    if (!dev || realMakeChain) return;
    glow.on = Wanted("MM_GLOW"); readyEvent = NamedEvent("MM_READY"); showEvent = NamedEvent("MM_SHOW"); cover = showEvent ? 1.0f : 0.0f;
    if (!glow.on && !readyEvent && !showEvent) return;
    IDXGIDevice* dx = nullptr; IDXGIAdapter* ad = nullptr; IDXGIFactory2* fa = nullptr;
    if (SUCCEEDED(dev->QueryInterface(__uuidof(IDXGIDevice), (void**)&dx)) && SUCCEEDED(dx->GetAdapter(&ad)) && SUCCEEDED(ad->GetParent(__uuidof(IDXGIFactory2), (void**)&fa)))
    {
        Log("glow: watching for the game's display");
        realMakeChain = (MakeChainFn)(*(void***)fa)[10]; realMakeChainHwnd = (MakeChainHwndFn)(*(void***)fa)[15];
        Patch(fa, 10, (void*)GlowMakeChain); Patch(fa, 15, (void*)GlowMakeChainHwnd);
    }
    if (fa) fa->Release();
    if (ad) ad->Release();
    if (dx) dx->Release();
}


// PRACTICE: the game's network port is opened on 127.0.0.1 instead of on every network, by swapping "bind" in its import table.
static int(WSAAPI* realBind)(SOCKET, const sockaddr*, int);
static int WSAAPI LocalBind(SOCKET s, const sockaddr* a, int n)
{
    if (a && a->sa_family == AF_INET && n >= (int)sizeof(sockaddr_in) && ((const sockaddr_in*)a)->sin_addr.s_addr == 0)
    {
        sockaddr_in b = *(const sockaddr_in*)a; b.sin_addr.s_addr = 0x0100007f;   // 127.0.0.1
        const int r = realBind(s, (sockaddr*)&b, sizeof b); Log("port %d, this computer only: %d", _byteswap_ushort(b.sin_port), r);
        return r;
    }
    if (a && a->sa_family == AF_INET6 && n >= (int)sizeof(sockaddr_in6) && IN6_IS_ADDR_UNSPECIFIED(&((const sockaddr_in6*)a)->sin6_addr))
    {
        sockaddr_in6 b = *(const sockaddr_in6*)a; IN6_ADDR v4 = IN6ADDR_V4MAPPEDPREFIX_INIT; v4.u.Byte[12] = 127; v4.u.Byte[15] = 1; b.sin6_addr = v4;
        const int r = realBind(s, (sockaddr*)&b, sizeof b); Log("port %d (v6), this computer only: %d", _byteswap_ushort(b.sin6_port), r);
        if (!r) return r;
    }
    return realBind(s, a, n);
}
// Swaps one Windows function the game uses for ours, in the game's import table. Returns the original, or null.
static void* SwapImport(const char* dll, const char* name, void* ours)
{
    HMODULE lib = GetModuleHandleA(dll); void* fn = lib ? (void*)GetProcAddress(lib, name) : nullptr; void* was = nullptr;
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    const IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!fn || !dir.VirtualAddress) return nullptr;
    for (const IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; d++)
    {
        if (_stricmp((const char*)(base + d->Name), dll)) continue;
        for (void** slot = (void**)(base + d->FirstThunk); *slot; slot++)
        {
            DWORD old;
            if (*slot != fn || !VirtualProtect(slot, sizeof(void*), PAGE_READWRITE, &old)) continue;
            was = fn; *slot = ours; VirtualProtect(slot, sizeof(void*), old, &old);
        }
    }
    return was;
}
static void StayLocal()
{
    if (realBind || !Wanted("MM_LOCAL")) return;
    realBind = (int(WSAAPI*)(SOCKET, const sockaddr*, int))GetProcAddress(GetModuleHandleA("ws2_32.dll"), "bind");
    if (realBind && SwapImport("ws2_32.dll", "bind", (void*)LocalBind)) Log("listening to this computer only");
}

// The game plays its song with Windows' old music commands (MCI), which can't open a file whose path is longer than about
// 127 letters: the game would be silent in a deep folder. Such a song is copied to the temp folder and opened from there.
typedef DWORD(WINAPI* MciFn)(LPCWSTR, LPWSTR, UINT, HWND);
static MciFn realMci;
static DWORD WINAPI ShortPathMci(LPCWSTR cmd, LPWSTR ret, UINT n, HWND w)
{
    const wchar_t* from = cmd && !_wcsnicmp(cmd, L"open \"", 6) ? cmd + 6 : nullptr; const wchar_t* end = from ? wcschr(from, L'"') : nullptr;
    if (end && end - from > 110)
    {
        const std::wstring path(from, end); WIN32_FILE_ATTRIBUTE_DATA f; wchar_t temp[MAX_PATH + 1], to[MAX_PATH + 40];
        if (GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &f) && GetTempPathW(MAX_PATH, temp))
        {
            UINT id = 2166136261u; for (wchar_t c : path) id = (id ^ c) * 16777619u;        // a name of its own for each song and version
            id = (id ^ f.ftLastWriteTime.dwLowDateTime ^ f.nFileSizeLow) * 16777619u;
            swprintf_s(to, L"%sMusicMachine_%08x.mid", temp, id);
            if (CopyFileW(path.c_str(), to, FALSE) || GetFileAttributesW(to) != INVALID_FILE_ATTRIBUTES)
            {
                const std::wstring shorter = L"open \"" + std::wstring(to) + end; Log("song path has %d letters: using a copy in the temp folder", (int)path.size());
                return realMci(shorter.c_str(), ret, n, w);
            }
        }
    }
    return realMci(cmd, ret, n, w);
}
static void ShortSongPaths()
{
    if (realMci) return;
    realMci = (MciFn)GetProcAddress(GetModuleHandleA("winmm.dll"), "mciSendStringW");
    if (realMci) SwapImport("winmm.dll", "mciSendStringW", (void*)ShortPathMci);
}

// Run by the menu (MM_SHOW is set): the game's window stays hidden until the menu has taken it in, so it never flashes up on
// its own, however slow the computer is. The menu shows it once it is inside.
static BOOL(WINAPI* realShowWindow)(HWND, int);
static BOOL WINAPI HostedShowWindow(HWND w, int how)
{
    wchar_t cls[32] = L"";
    if (how != SW_HIDE && GetAncestor(w, GA_PARENT) == GetDesktopWindow() && GetClassNameW(w, cls, 32) && !wcscmp(cls, L"UnrealWindow")) { Log("window kept hidden until it is in the menu"); return FALSE; }
    return realShowWindow(w, how);
}
static void StayHidden()
{
    if (realShowWindow || !GetEnvironmentVariableA("MM_SHOW", nullptr, 0)) return;
    realShowWindow = (BOOL(WINAPI*)(HWND, int))GetProcAddress(GetModuleHandleA("user32.dll"), "ShowWindow");
    if (realShowWindow) SwapImport("user32.dll", "ShowWindow", (void*)HostedShowWindow);
}

static void* Real(const char* name) { for (int i = 0; i < g_count; i++) if (!strcmp(g_names[i], name)) return g_real[i]; return nullptr; }

extern "C" HRESULT WINAPI MM_CreateDevice(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT f, const D3D_FEATURE_LEVEL* l, UINT n, UINT v,
    ID3D11Device** dev, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** ctx)
{
    static PFN_D3D11_CREATE_DEVICE real = (PFN_D3D11_CREATE_DEVICE)Real("D3D11CreateDevice");
    if (!real) return E_FAIL;
    HRESULT hr = real(a, t, s, f, l, n, v, dev, got, ctx);
    if (SUCCEEDED(hr) && dev && ctx) { StayLocal(); ShortSongPaths(); StayHidden(); StartPool(*dev, f); StartGlow(*dev); }   // a device with a context = the game's, not an adapter test
    return hr;
}

BOOL WINAPI DllMain(HINSTANCE self, DWORD why, void*)
{
    if (why == DLL_PROCESS_ATTACH)
    {
        g_module = self; DisableThreadLibraryCalls(self);
        wchar_t path[MAX_PATH]; GetSystemDirectoryW(path, MAX_PATH - 12); wcscat_s(path, L"\\d3d11.dll");
        HMODULE real = LoadLibraryW(path);
        if (!real) return FALSE;
        for (int i = 0; i < g_count; i++) g_real[i] = (void*)GetProcAddress(real, g_names[i]);
    }
    return TRUE;
}
