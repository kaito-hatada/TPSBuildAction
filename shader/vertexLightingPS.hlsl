#include "common.hlsl"

Texture2D    g_Texture      : register(t0);
SamplerState g_SamplerState : register(s0);

// ---- Shadow map (directional light). Slots t1 / s1 / b7 are otherwise unused. ----
cbuffer ShadowBuffer : register(b7)
{
    matrix LightViewProj;
    float4 ShadowParams0;   // x = enabled, y = depth bias, z = normal offset, w = strength
    float4 ShadowParams1;   // x = texel size in UV, y = edge fade start
};
Texture2D<float>       g_ShadowMap     : register(t1);
SamplerComparisonState g_ShadowSampler : register(s1);

// 1 = fully lit, 0 = fully shadowed. Returns 1 when shadows are off (t1 may be unbound).
float SampleShadow(float3 worldPos, float3 N, float ndotl)
{
    if (ShadowParams0.x < 0.5)
    {
        return 1.0;
    }

    // Push the lookup point off the surface; more at grazing angles where acne appears.
    float3 p  = worldPos + N * ShadowParams0.z * (1.0 - ndotl * 0.5);
    float4 lp = mul(float4(p, 1.0), LightViewProj);
    lp.xyz /= lp.w;
    float2 uv = float2(lp.x * 0.5 + 0.5, -lp.y * 0.5 + 0.5);
    if (any(uv < 0.0) || any(uv > 1.0) || lp.z > 1.0)
    {
        return 1.0;
    }

    float depth = lp.z - ShadowParams0.y;
    float texel = ShadowParams1.x;
    float lit = 0.0;
    [unroll] for (int y = -1; y <= 1; ++y)
    {
        [unroll] for (int x = -1; x <= 1; ++x)
        {
            lit += g_ShadowMap.SampleCmpLevelZero(g_ShadowSampler, uv + float2(x, y) * texel, depth);
        }
    }
    lit /= 9.0;

    // Fade out near the edge of the shadow area so its border is not visible.
    float2 edge = abs(uv - 0.5) * 2.0;
    float  fade = saturate((max(edge.x, edge.y) - ShadowParams1.y) / max(1e-3, 1.0 - ShadowParams1.y));
    lit = lerp(lit, 1.0, fade);

    return lerp(1.0, lit, ShadowParams0.w);
}

// ---------------------------------------------------------------------------
// Look tuning. These are the only numbers to touch when adjusting the picture.
// ---------------------------------------------------------------------------
static const float  kGamma            = 2.2;

// Hemisphere ambient. This is what separates the faces of a box from each other.
static const float3 kSkyColor         = float3(0.45, 0.54, 0.66);
static const float3 kGroundColor      = float3(0.26, 0.23, 0.19);
static const float  kAmbientIntensity = 0.80;

// Blinn-Phong specular. Not read from MATERIAL: every drawer initialises
// Specular to 0, so a material-driven value would be black everywhere.
static const float  kSpecularPower    = 32.0;
static const float  kSpecularStrength = 0.40;
static const float  kFresnelF0        = 0.04;

// Cheap stand-in for the edge reflections that IBL would give.
static const float  kRimPower         = 4.0;
static const float  kRimStrength      = 0.25;

float3 SrgbToLinear(float3 c) { return pow(saturate(c), kGamma); }
float3 LinearToSrgb(float3 c) { return pow(saturate(c), 1.0 / kGamma); }

float4 main(in PSLIT_IN In) : SV_Target
{
    // ---- Base colour. Material.Diffuse is already folded in by the VS. ----
    float4 baseColor = In.Diffuse;
    if (Material.TextureEnable)
    {
        baseColor *= g_Texture.Sample(g_SamplerState, In.TexCoord);
    }
    float3 albedo = SrgbToLinear(baseColor.rgb);

    // ---- Vectors ----
    float3 N = normalize(In.WorldNormal);
    float3 V = normalize(GetCameraWorldPosition() - In.WorldPos);
    float3 L = normalize(-Light.Direction.xyz);
    float3 H = normalize(L + V);

    // Light.Diffuse is treated as a linear intensity, not an sRGB colour.
    float3 lightColor = Light.Diffuse.rgb;

    // ---- Diffuse (per-pixel Lambert) ----
    float  ndotl   = saturate(dot(N, L));
    float3 diffuse = albedo * ndotl * lightColor;

    // ---- Hemisphere ambient: sky from above, ground from below ----
    // Material.Ambient is deliberately NOT used here: it is (0,0,0,0) in
    // Sphere/Cylinder/ConeDrawer and (1,1,1,1) in Box/TexturedBoxDrawer, so
    // multiplying by it would make cones and spheres go pure black in shadow.
    float  hemi    = N.y * 0.5 + 0.5;
    float3 ambient = albedo
                   * lerp(SrgbToLinear(kGroundColor), SrgbToLinear(kSkyColor), hemi)
                   * kAmbientIntensity;

    // ---- Blinn-Phong specular with a Schlick Fresnel term ----
    // Fresnel is what breaks up flat faces: grazing angles get brighter, so a
    // flat wall stops being one constant colour.
    float  ndoth    = saturate(dot(N, H));
    float  fresnel  = kFresnelF0 + (1.0 - kFresnelF0) * pow(1.0 - saturate(dot(V, H)), 5.0);
    float3 specular = pow(ndoth, kSpecularPower) * fresnel * kSpecularStrength
                    * lightColor * ndotl;

    // ---- Rim: the sky colour wrapping around silhouettes ----
    float  rim     = pow(1.0 - saturate(dot(N, V)), kRimPower) * kRimStrength;
    float3 rimTerm = SrgbToLinear(kSkyColor) * rim;

    float  shadow = SampleShadow(In.WorldPos, N, ndotl);
    float3 lit = (diffuse + specular) * shadow + ambient + rimTerm + SrgbToLinear(Material.Emission.rgb);

    return float4(LinearToSrgb(lit), baseColor.a);
}
