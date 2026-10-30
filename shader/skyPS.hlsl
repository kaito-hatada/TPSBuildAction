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

// ---- Sea of clouds (only when SunDirection.w >= 0) ----
static const float  kCloudPlaneY      = -500.0;  // world height of the cloud layer (the stage is at y >= 0)
static const float  kCloudScale       = 1.0 / 620.0;  // bigger = smaller clouds
static const float2 kCloudWind        = float2(-0.011, 0.004);  // slow drift (noise units per second)
static const float  kCloudCoverLow    = 0.34;    // smaller = more clouds
static const float  kCloudCoverHigh   = 0.58;    // closer to Low = harder cloud edges
static const float3 kCloudLitColor    = float3(1.00, 1.00, 1.00);
static const float3 kCloudShadeColor  = float3(0.70, 0.78, 0.88);
static const float3 kUnderCloudColor  = float3(0.50, 0.68, 0.90);  // the blue seen through gaps in the clouds
static const float  kCloudFadeToHaze  = 5.0;     // how quickly the far clouds melt into the horizon

float CloudHash(float2 p)
{
    return frac(sin(dot(p, float2(127.1, 311.7))) * 43758.5453);
}

float CloudNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);
    return lerp(lerp(CloudHash(i), CloudHash(i + float2(1, 0)), f.x),
                lerp(CloudHash(i + float2(0, 1)), CloudHash(i + float2(1, 1)), f.x), f.y);
}

float CloudFbm(float2 p, int octaves)
{
    float value = 0.0;
    float amplitude = 0.5;
    for (int i = 0; i < octaves; ++i)
    {
        value += amplitude * CloudNoise(p);
        p = p * 2.03 + float2(17.0, 9.0);
        amplitude *= 0.5;
    }
    return value;
}

float3 CloudSea(float3 cameraPos, float3 dir, float time, float3 sunDir)
{
    float distanceToLayer = (kCloudPlaneY - cameraPos.y) / dir.y;
    float2 uv = (cameraPos.xz + dir.xz * distanceToLayer) * kCloudScale + kCloudWind * time;
    float density = CloudFbm(uv, 5);
    float cover = smoothstep(kCloudCoverLow, kCloudCoverHigh, density);
    // Lighter on the side facing the sun: compare with the density a little towards the sun.
    float towardSun = CloudFbm(uv + normalize(sunDir.xz + 0.001) * 0.05, 3);
    float lit = saturate(0.6 + (density - towardSun) * 4.0);
    float3 cloud = lerp(kCloudShadeColor, kCloudLitColor, lit);
    return lerp(kUnderCloudColor, cloud, cover);
}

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
        if (SunDirection.w >= 0.0 && dir.y < -0.001)
        {
            float3 cameraPos = nearPoint.xyz / nearPoint.w;
            float3 sea = CloudSea(cameraPos, dir, SunDirection.w, SunDirection.xyz);
            color = lerp(kHorizonColor, sea, saturate(-dir.y * kCloudFadeToHaze));
        }
    }

    float s = saturate(dot(dir, SunDirection.xyz));
    color += kSunColor * (pow(s, kSunGlowPower) * kSunGlowStrength + pow(s, kSunDiscPower) * kSunDiscStrength);

    return float4(saturate(color), 1.0);
}
