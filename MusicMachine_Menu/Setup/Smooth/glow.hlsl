// The start menu's look for the game: soft glow around bright coloured things, and a deep night-blue backdrop.
Texture2D A : register(t0);
Texture2D B : register(t1);
Texture2D C : register(t2);
SamplerState S : register(s0);
struct V { float4 p : SV_Position; float2 uv : TEXCOORD0; };

V VS(uint id : SV_VertexID) { V o; o.uv = float2((id << 1) & 2, id & 2); o.p = float4(o.uv * float2(2, -2) + float2(-1, 1), 0, 1); return o; }

float2 Texel(Texture2D t) { uint w, h; t.GetDimensions(w, h); return 1.0 / float2(w, h); }

// keep what should glow: bright and colourful (gems, lane edges, titles), not plain white text
float4 Bright(V i) : SV_Target
{
    float2 t = Texel(A);
    float3 c = (A.Sample(S, i.uv + t * float2(-1, -1)).rgb + A.Sample(S, i.uv + t * float2(1, -1)).rgb +
                A.Sample(S, i.uv + t * float2(-1, 1)).rgb + A.Sample(S, i.uv + t * float2(1, 1)).rgb) * 0.25;
    float hi = max(c.r, max(c.g, c.b)), lo = min(c.r, min(c.g, c.b));
    float sat = hi > 0.001 ? (hi - lo) / hi : 0;
    return float4(c * smoothstep(0.45, 0.95, hi) * lerp(0.12, 1, smoothstep(0.15, 0.6, sat)), 1);
}

float4 Blur(float2 uv, float2 d)
{
    float3 c = A.Sample(S, uv).rgb * 0.1964;
    c += (A.Sample(S, uv + d * 1.4118).rgb + A.Sample(S, uv - d * 1.4118).rgb) * 0.2969;
    c += (A.Sample(S, uv + d * 3.2941).rgb + A.Sample(S, uv - d * 3.2941).rgb) * 0.0945;
    c += (A.Sample(S, uv + d * 5.1765).rgb + A.Sample(S, uv - d * 5.1765).rgb) * 0.0104;
    return float4(c, 1);
}
float4 BlurX(V i) : SV_Target { return Blur(i.uv, float2(Texel(A).x, 0)); }
float4 BlurY(V i) : SV_Target { return Blur(i.uv, float2(0, Texel(A).y)); }

float4 Final(V i) : SV_Target
{
    float4 src = A.Sample(S, i.uv);
    float3 c = src.rgb;
    // the menu's background colours, showing through where the game is black
    float3 night = lerp(float3(7, 10, 28), float3(26, 10, 48), i.uv.y) / 255.0;
    c = 1 - (1 - c) * (1 - night * 0.5);
    c = saturate(lerp(c, c * c * (3 - 2 * c), 0.45));             // deeper shadows, so the colours stand out
    c = saturate(lerp(dot(c, float3(0.299, 0.587, 0.114)), c, 1.10));
    float3 glow = B.Sample(S, i.uv).rgb * 0.60 + C.Sample(S, i.uv).rgb * 0.45;
    c = 1 - (1 - saturate(c)) * (1 - saturate(glow));
    float2 q = i.uv - 0.5;
    c *= 1 - 0.14 * smoothstep(0.30, 0.95, dot(q, q) * 2.0);
    // a pinch of noise hides colour steps in the dark gradients
    c += (frac(sin(dot(i.p.xy, float2(12.9898, 78.233))) * 43758.5453) - 0.5) / 255.0;
    return float4(c, src.a);
}

// the colour the picture fades from and to: the same as the menu's (Curtain in MusicMachineMenu.cs)
float4 Night(V i) : SV_Target { return float4(7 / 255.0, 6 / 255.0, 26 / 255.0, 1); }
