// Music Machine "smooth" helper, VERSION 1  (builds d3d11.dll, which sits next to MusicMachine.exe)
//
// Why: the game draws its whole screen as about 280 separate little 2D pieces, and Unreal asks Direct3D 11 for a brand-new
// memory buffer for every piece, every frame. On some graphics drivers (Qualcomm Adreno) each request is slow, which held
// the game at about 20 frames per second.
// What: Windows loads this file instead of its own d3d11.dll. Everything is passed straight to the real one in System32.
// Only one call is changed: small throw-away vertex/index buffers are taken from a pool of used ones instead of made new.
// It also draws the start menu's soft glow and night-blue backdrop over each finished frame (glow.h, glow.hlsl).
// Both only happen when the start menu asks for them (environment variables MM_SMOOTH=1, MM_GLOW=1). Delete d3d11.dll to remove it.
// Build with Setup\Smooth\build.ps1.
#include <windows.h>
#define D3D11CreateDevice D3D11CreateDevice_sdk
#define D3D11CreateDeviceAndSwapChain D3D11CreateDeviceAndSwapChain_sdk
#include <d3d11_4.h>
#undef D3D11CreateDevice
#undef D3D11CreateDeviceAndSwapChain
#include <deque>
#include <mutex>
#include <stdio.h>
#include <stdarg.h>
#include "glow.h"

extern "C" void* g_real[];                  // filled below, used by the pass-through stubs in exports.asm
extern "C" const char* const g_names[];     // export names, same order
extern "C" const int g_count;
static HMODULE g_module;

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
    char v[8] = "";
    if (!dev || realCreateBuffer || (flags & D3D11_CREATE_DEVICE_SINGLETHREADED)) return;
    if (!GetEnvironmentVariableA("MM_SMOOTH", v, sizeof v) || v[0] != '1') return;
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
static HRESULT STDMETHODCALLTYPE GlowPresent(IDXGISwapChain* s, UINT a, UINT f) { Timing(); if (!(f & DXGI_PRESENT_TEST)) glow.Frame(s); return realPresent(s, a, f); }
static HRESULT STDMETHODCALLTYPE GlowPresent1(IDXGISwapChain1* s, UINT a, UINT f, const DXGI_PRESENT_PARAMETERS* p) { Timing(); if (!(f & DXGI_PRESENT_TEST)) glow.Frame(s); return realPresent1(s, a, f, p); }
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
    char v[8] = "";
    if (!dev || realMakeChain || !GetEnvironmentVariableA("MM_GLOW", v, sizeof v) || v[0] != '1') return;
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


static void* Real(const char* name) { for (int i = 0; i < g_count; i++) if (!strcmp(g_names[i], name)) return g_real[i]; return nullptr; }

extern "C" HRESULT WINAPI MM_CreateDevice(IDXGIAdapter* a, D3D_DRIVER_TYPE t, HMODULE s, UINT f, const D3D_FEATURE_LEVEL* l, UINT n, UINT v,
    ID3D11Device** dev, D3D_FEATURE_LEVEL* got, ID3D11DeviceContext** ctx)
{
    static PFN_D3D11_CREATE_DEVICE real = (PFN_D3D11_CREATE_DEVICE)Real("D3D11CreateDevice");
    if (!real) return E_FAIL;
    HRESULT hr = real(a, t, s, f, l, n, v, dev, got, ctx);
    if (SUCCEEDED(hr) && dev && ctx) { StartPool(*dev, f); StartGlow(*dev); }   // a device with a context = the game's, not an adapter test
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
