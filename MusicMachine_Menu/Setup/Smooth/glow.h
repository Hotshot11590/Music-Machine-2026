// Draws the glow, and the fade in and out, over each finished frame just before it is shown. Any problem switches it off for the session.
#include <d3d11_4.h>
#include <dxgi1_4.h>
#include "shaders.h"
// for testing: MM_LOG=<file> writes what the helper does
static void Log(const char* fmt, ...)
{
    char path[MAX_PATH]; if (!GetEnvironmentVariableA("MM_LOG", path, MAX_PATH)) return;
    FILE* f = nullptr; if (fopen_s(&f, path, "a") || !f) return;
    va_list a; va_start(a, fmt); vfprintf(f, fmt, a); va_end(a); fputc(10, f); fclose(f);
}
template <class T> static void Drop(T*& p) { if (p) { p->Release(); p = nullptr; } }

struct Glow
{
    struct Target { ID3D11Texture2D* tex = nullptr; ID3D11RenderTargetView* rtv = nullptr; ID3D11ShaderResourceView* srv = nullptr; UINT w = 0, h = 0;
        void Free() { Drop(srv); Drop(rtv); Drop(tex); } };
    ID3D11Device* dev = nullptr; ID3D11DeviceContext1* ctx = nullptr; ID3DDeviceContextState* own = nullptr;
    ID3D11VertexShader* vs = nullptr; ID3D11PixelShader *bright = nullptr, *bx = nullptr, *by = nullptr, *fin = nullptr, *night = nullptr; ID3D11SamplerState* samp = nullptr; ID3D11BlendState* mix = nullptr;
    Target copy, q[2], e[2]; UINT w = 0, h = 0; DXGI_FORMAT fmt = DXGI_FORMAT_UNKNOWN; bool dead = false, on = false;

    bool Init(ID3D11Device* d)
    {
        dev = d; ID3D11Device1* d1 = nullptr; ID3D11DeviceContext* c = nullptr; d->GetImmediateContext(&c);
        bool ok = SUCCEEDED(c->QueryInterface(__uuidof(ID3D11DeviceContext1), (void**)&ctx)) && SUCCEEDED(d->QueryInterface(__uuidof(ID3D11Device1), (void**)&d1));
        c->Release(); if (!ok) return false;
        D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
        ok = SUCCEEDED(d1->CreateDeviceContextState(0, &fl, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, &own));
        d1->Release(); if (!ok) return false;
        D3D11_SAMPLER_DESC sd = {}; sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; sd.MaxLOD = D3D11_FLOAT32_MAX;
        D3D11_BLEND_DESC bd = {}; D3D11_RENDER_TARGET_BLEND_DESC& m = bd.RenderTarget[0]; m.BlendEnable = TRUE; m.RenderTargetWriteMask = 7; m.BlendOp = m.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        m.SrcBlend = m.SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR; m.DestBlend = m.DestBlendAlpha = D3D11_BLEND_INV_BLEND_FACTOR;
        return SUCCEEDED(d->CreateVertexShader(g_VS, sizeof g_VS, nullptr, &vs)) && SUCCEEDED(d->CreatePixelShader(g_Bright, sizeof g_Bright, nullptr, &bright)) &&
            SUCCEEDED(d->CreatePixelShader(g_BlurX, sizeof g_BlurX, nullptr, &bx)) && SUCCEEDED(d->CreatePixelShader(g_BlurY, sizeof g_BlurY, nullptr, &by)) &&
            SUCCEEDED(d->CreatePixelShader(g_Final, sizeof g_Final, nullptr, &fin)) &&
            SUCCEEDED(d->CreatePixelShader(g_Night, sizeof g_Night, nullptr, &night)) && SUCCEEDED(d->CreateBlendState(&bd, &mix)) && SUCCEEDED(d->CreateSamplerState(&sd, &samp));
    }
    bool Make(Target& t, UINT tw, UINT th, DXGI_FORMAT f, bool rt)
    {
        t.Free(); t.w = tw < 1 ? 1 : tw; t.h = th < 1 ? 1 : th;
        D3D11_TEXTURE2D_DESC td = {}; td.Width = t.w; td.Height = t.h; td.MipLevels = td.ArraySize = 1; td.Format = f; td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | (rt ? D3D11_BIND_RENDER_TARGET : 0);
        return SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &t.tex)) && SUCCEEDED(dev->CreateShaderResourceView(t.tex, nullptr, &t.srv)) &&
            (!rt || SUCCEEDED(dev->CreateRenderTargetView(t.tex, nullptr, &t.rtv)));
    }
    void Pass(ID3D11PixelShader* ps, ID3D11RenderTargetView* to, UINT tw, UINT th, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b = nullptr, ID3D11ShaderResourceView* c = nullptr)
    {
        ID3D11ShaderResourceView* none[3] = {}; ctx->PSSetShaderResources(0, 3, none);
        ctx->OMSetRenderTargets(1, &to, nullptr);
        D3D11_VIEWPORT vp = { 0, 0, (float)tw, (float)th, 0, 1 }; ctx->RSSetViewports(1, &vp);
        ID3D11ShaderResourceView* in[3] = { a, b, c }; ctx->PSSetShaderResources(0, 3, in);
        ctx->PSSetShader(ps, nullptr, 0); ctx->Draw(3, 0);
    }
    // cover: how much of the picture is hidden behind night blue, 0..1
    void Frame(IDXGISwapChain* sc, float cover)
    {
        if (dead || (!on && cover <= 0)) return;
        ID3D11Device* d = nullptr; if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), (void**)&d))) return; d->Release();
        if (!dev) { const bool ok = Init(d); Log("glow init %d", ok); if (!ok) { dead = true; return; } }
        if (d != dev) { static int n; if (!n++) Log("other device"); return; }
        ID3D11Texture2D* back = nullptr; if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&back))) return;
        D3D11_TEXTURE2D_DESC bd; back->GetDesc(&bd);
        ID3D11RenderTargetView* rtv = nullptr;
        if (bd.SampleDesc.Count == 1 && bd.Width >= 64 && bd.Height >= 64 && SUCCEEDED(dev->CreateRenderTargetView(back, nullptr, &rtv)))
        {
            if (on && (bd.Width != w || bd.Height != h || bd.Format != fmt))
            {
                Log("glow size %ux%u format %d", bd.Width, bd.Height, bd.Format); w = bd.Width; h = bd.Height; fmt = bd.Format; const DXGI_FORMAT g = DXGI_FORMAT_R11G11B10_FLOAT;
                if (!Make(copy, w, h, fmt, false) || !Make(q[0], w / 4, h / 4, g, true) || !Make(q[1], w / 4, h / 4, g, true) ||
                    !Make(e[0], w / 12, h / 12, g, true) || !Make(e[1], w / 12, h / 12, g, true)) { dead = true; }
            }
            if (!dead)
            {
                ID3DDeviceContextState* game = nullptr;
                ctx->SwapDeviceContextState(own, &game);        // the game's own drawing state is put back untouched afterwards
                ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->IASetInputLayout(nullptr);
                ctx->VSSetShader(vs, nullptr, 0); ctx->PSSetSamplers(0, 1, &samp);
                if (on)
                {
                ctx->CopyResource(copy.tex, back);
                Pass(bright, q[0].rtv, q[0].w, q[0].h, copy.srv);
                Pass(bx, q[1].rtv, q[1].w, q[1].h, q[0].srv); Pass(by, q[0].rtv, q[0].w, q[0].h, q[1].srv);
                Pass(bx, e[0].rtv, e[0].w, e[0].h, q[0].srv);                               // wider glow at a smaller size
                Pass(by, e[1].rtv, e[1].w, e[1].h, e[0].srv); Pass(bx, e[0].rtv, e[0].w, e[0].h, e[1].srv); Pass(by, e[1].rtv, e[1].w, e[1].h, e[0].srv);
                Pass(fin, rtv, w, h, copy.srv, q[0].srv, e[1].srv);
                }
                if (cover > 0)
                {
                    const float f[4] = { cover, cover, cover, cover };
                    ctx->OMSetBlendState(mix, f, 0xffffffff); Pass(night, rtv, bd.Width, bd.Height, nullptr);
                }
                ctx->ClearState();                              // let go of the screen buffer so the window can resize
                ctx->SwapDeviceContextState(game, nullptr); Drop(game);
            }
        }
        Drop(rtv); back->Release();
    }
};
