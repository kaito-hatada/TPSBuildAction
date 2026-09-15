// Bright daytime sky: pale horizon -> blue zenith, light haze below the horizon, soft sun.
// Colours are sRGB and written directly (the render targets are UNORM and the lit shader
// also outputs sRGB). This file is compiled at run time, so the numbers below can be
// tuned without rebuilding the exe.

cbuffer SkyBuffer : register(b8)
{
    matrix InvViewProj;   // inverse(View * Projection), transposed like the other matrices
    float4 SunDirection;  // xyz = direction towards the sun (normalized)
};

struct SKY_PS_IN
{
    float4 Position : SV_POSITION;
    float2 Ndc      : TEXCOORD0;
};

// ---- Look tuning ----
static const float3 kZenithColor      = float3(0.28, 0.52, 0.88);
static const float3 kHorizonColor     = float3(0.80, 0.89, 0.97);
static const float3 kBelowHorizon     = float3(0.66, 0.74, 0.82);
static const float  kHorizonSharpness = 0.45;   // smaller = wider pale band above the horizon
static const float  kBelowFade        = 4.0;    // how fast the haze colour takes over below the horizon
static const float3 kSunColor         = float3(1.00, 0.97, 0.88);
static const float  kSunGlowPower     = 64.0;
static const float  kSunGlowStrength  = 0.35;
static const float  kSunDiscPower     = 2000.0;
static const float  kSunDiscStrength  = 1.5;

float4 main(in SKY_PS_IN In) : SV_Target
{
    float4 nearPoint = mul(float4(In.Ndc, 0.0, 1.0), InvViewProj);
    float4 farPoint  = mul(float4(In.Ndc, 1.0, 1.0), InvViewProj);
    float3 dir = normalize(farPoint.xyz / farPoint.w - nearPoint.xyz / nearPoint.w);

    float3 color;
    if (dir.y >= 0.0)
    {
        color = lerp(kHorizonColor, kZenithColor, pow(saturate(dir.y), kHorizonSharpness));
    }
    else
    {
        color = lerp(kHorizonColor, kBelowHorizon, saturate(-dir.y * kBelowFade));
    }

    float s = saturate(dot(dir, SunDirection.xyz));
    color += kSunColor * (pow(s, kSunGlowPower) * kSunGlowStrength + pow(s, kSunDiscPower) * kSunDiscStrength);

    return float4(saturate(color), 1.0);
}
