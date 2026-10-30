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

// ---- Clouds (only when SunDirection.w >= 0) ----
// The noise is baked once into a tiling texture (SkyRenderer.cpp), so a pixel costs two texture
// reads instead of computing the noise. One texture tile = 8 noise cells.
Texture2D    g_CloudTexture : register(t4);
SamplerState g_CloudSampler : register(s4);

static const float3 kCloudLitColor    = float3(1.00, 1.00, 1.00);
static const float3 kCloudShadeColor  = float3(0.70, 0.78, 0.88);

// Sea of clouds below the stage.
static const float  kCloudPlaneY      = -500.0;  // world height of the layer (the stage is at y >= 0)
static const float  kCloudScale       = 1.0 / (620.0 * 8.0);  // bigger = smaller clouds
static const float2 kCloudWind        = float2(-0.011, 0.004) / 8.0;  // slow drift (texture tiles per second)
static const float  kCloudCoverLow    = 0.34;    // smaller = more clouds
static const float  kCloudCoverHigh   = 0.58;    // closer to Low = harder cloud edges
static const float3 kUnderCloudColor  = float3(0.50, 0.68, 0.90);  // the blue seen through gaps in the clouds
static const float  kCloudFadeToHaze  = 5.0;     // how quickly the far clouds melt into the horizon

// Thinner clouds in the sky above the stage.
static const float  kSkyCloudPlaneY   = 2600.0;
static const float  kSkyCloudScale    = 1.0 / (900.0 * 8.0);
static const float2 kSkyCloudWind     = float2(-0.006, 0.003) / 8.0;
static const float  kSkyCoverLow      = 0.46;
static const float  kSkyCoverHigh     = 0.70;
static const float  kSkyCloudStrength = 0.92;    // how opaque the sky clouds get
static const float  kSkyCloudFade     = 6.0;     // how quickly they melt into the horizon

// xy = how much cloud covers this pixel, how lit it is.
float2 CloudLayer(float3 cameraPos, float3 dir, float planeY, float scale, float2 wind, float time, float coverLow, float coverHigh, float3 sunDir)
{
    float distanceToLayer = (planeY - cameraPos.y) / dir.y;
    float2 uv = (cameraPos.xz + dir.xz * distanceToLayer) * scale + wind * time;
    float density = g_CloudTexture.Sample(g_CloudSampler, uv).r;
    // Lighter on the side facing the sun: compare with the density a little towards the sun.
    float towardSun = g_CloudTexture.Sample(g_CloudSampler, uv + normalize(sunDir.xz + 0.001) * (0.05 / 8.0)).r;
    return float2(smoothstep(coverLow, coverHigh, density), saturate(0.6 + (density - towardSun) * 4.0));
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
        if (SunDirection.w >= 0.0 && dir.y > 0.001)
        {
            float3 cameraPos = nearPoint.xyz / nearPoint.w;
            float2 layer = CloudLayer(cameraPos, dir, kSkyCloudPlaneY, kSkyCloudScale, kSkyCloudWind, SunDirection.w, kSkyCoverLow, kSkyCoverHigh, SunDirection.xyz);
            float3 cloud = lerp(kCloudShadeColor, kCloudLitColor, layer.y);
            color = lerp(color, cloud, layer.x * kSkyCloudStrength * saturate(dir.y * kSkyCloudFade));
        }
    }
    else
    {
        color = lerp(kHorizonColor, kBelowHorizon, saturate(-dir.y * kBelowFade));
        if (SunDirection.w >= 0.0 && dir.y < -0.001)
        {
            float3 cameraPos = nearPoint.xyz / nearPoint.w;
            float2 layer = CloudLayer(cameraPos, dir, kCloudPlaneY, kCloudScale, kCloudWind, SunDirection.w, kCloudCoverLow, kCloudCoverHigh, SunDirection.xyz);
            float3 sea = lerp(kUnderCloudColor, lerp(kCloudShadeColor, kCloudLitColor, layer.y), layer.x);
            color = lerp(kHorizonColor, sea, saturate(-dir.y * kCloudFadeToHaze));
        }
    }

    float s = saturate(dot(dir, SunDirection.xyz));
    color += kSunColor * (pow(s, kSunGlowPower) * kSunGlowStrength + pow(s, kSunDiscPower) * kSunDiscStrength);

    return float4(saturate(color), 1.0);
}
