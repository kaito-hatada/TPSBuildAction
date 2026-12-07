#include "common.hlsl"

// ---------------------------------------------------------------------------
// Pixel shader for the building / stage boxes drawn by TexturedBoxDrawer.
//
// Same picture as vertexLightingPS.hlsl, plus two things that shader cannot
// express. Both are carried in MATERIAL fields that are unused by these draws:
//
//   Material.Emission.rgb : tint colour mixed into the albedo
//   Material.Emission.a   : how much of it (0 = no tint)
//                           -> placement preview = cyan, aimed piece = red
//
//   Material.Specular.x   : 1 = the face pointing away from the sun is lit as
//                           if it were the front face, then darkened.
//                           Built walls are thin, so their back used to fall
//                           back to sky ambient alone and looked pale/blue,
//                           as if it were a different material. Now it is the
//                           same wood, only in shadow.
//   Material.Specular.y   : how dark that back face gets (0-1)
//
// Emission is NOT added on top here: the field is repurposed as the tint.
// ---------------------------------------------------------------------------

Texture2D    g_Texture      : register(t0);
SamplerState g_SamplerState : register(s0);

cbuffer ShadowBuffer : register(b7)
{
    matrix LightViewProj;
    float4 ShadowParams0;   // x = enabled, y = depth bias, z = normal offset, w = strength
    float4 ShadowParams1;   // x = texel size in UV, y = edge fade start
};
Texture2D<float>       g_ShadowMap     : register(t1);
SamplerComparisonState g_ShadowSampler : register(s1);

float SampleShadow(float3 worldPos, float3 N, float ndotl)
{
    if (ShadowParams0.x < 0.5)
    {
        return 1.0;
    }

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

    float2 edge = abs(uv - 0.5) * 2.0;
    float  fade = saturate((max(edge.x, edge.y) - ShadowParams1.y) / max(1e-3, 1.0 - ShadowParams1.y));
    lit = lerp(lit, 1.0, fade);

    return lerp(1.0, lit, ShadowParams0.w);
}

// Keep these identical to vertexLightingPS.hlsl so textured boxes and the rest
// of the scene stay in the same look.
static const float  kGamma            = 2.2;
static const float3 kSkyColor         = float3(0.45, 0.54, 0.66);
static const float3 kGroundColor      = float3(0.26, 0.23, 0.19);
static const float  kAmbientIntensity = 0.80;
static const float  kSpecularPower    = 32.0;
static const float  kSpecularStrength = 0.40;
static const float  kFresnelF0        = 0.04;
static const float  kRimPower         = 4.0;
static const float  kRimStrength      = 0.25;

float3 SrgbToLinear(float3 c) { return pow(saturate(c), kGamma); }
float3 LinearToSrgb(float3 c) { return pow(saturate(c), 1.0 / kGamma); }

float4 main(in PSLIT_IN In) : SV_Target
{
    float4 baseColor = In.Diffuse;
    if (Material.TextureEnable)
    {
        baseColor *= g_Texture.Sample(g_SamplerState, In.TexCoord);
    }

    // ---- Glow panel (behind the title's edited holes): Material.Specular.z = 2 ----
    // Unlit. The panel is seen as 3x3 cells; Specular.x/y hold which cells of the
    // 5x5 neighbourhood (this panel + one ring around it) are open, bit = row*5+col
    // (row 0 = top, col 0 = left). Near a closed cell (the letter's edge) the colour
    // is Emission.rgb, away from it Ambient.rgb. Specular.w = edge width in cells.
    if (Material.Specular.z > 1.5)
    {
        float2 p  = In.TexCoord * 3.0 + 1.0;   // position in the 5x5 grid
        uint   lo = (uint)(Material.Specular.x + 0.5);
        uint   hi = (uint)(Material.Specular.y + 0.5);
        float  d  = 10.0;
        [unroll] for (int i = 0; i < 25; ++i)
        {
            uint bit = (i < 16) ? ((lo >> i) & 1u) : ((hi >> (i - 16)) & 1u);
            if (bit == 0u)
            {
                float2 c = float2(i % 5, i / 5);
                float2 q = max(max(c - p, p - (c + 1.0)), 0.0);
                d = min(d, length(q));
            }
        }
        float t = smoothstep(0.0, max(1e-3, Material.Specular.w), d);
        return float4(lerp(Material.Emission.rgb, Material.Ambient.rgb, t), 1.0);
    }

    // ---- Hologram (build preview, like Fortnite): Material.Specular.z = 1 ----
    // Unlit. The wood texture's brightness decides the look: bright planks become
    // near-white and fairly opaque, dark gaps become the tint colour and see-through.
    //   Material.Emission.rgb : tint colour (cyan = placeable / red = blocked)
    //   Material.Specular.w   : contrast pivot (texture brightness that maps to the middle)
    //   In.Diffuse.a          : overall opacity
    if (Material.Specular.z > 0.5)
    {
        float3 texColor = Material.TextureEnable ? g_Texture.Sample(g_SamplerState, In.TexCoord).rgb : float3(0.5, 0.5, 0.5);
        float  lum      = dot(texColor, float3(0.299, 0.587, 0.114));
        float  pivot    = max(0.05, Material.Specular.w);
        float  t        = smoothstep(pivot - 0.18, pivot + 0.18, lum);
        float3 tint     = Material.Emission.rgb;
        float3 holo     = lerp(tint * 0.85, lerp(tint, float3(1.0, 1.0, 1.0), 0.8), t);
        // Faces seen at a grazing angle glow a little more, so the plate's shape reads.
        float3 Nh   = normalize(In.WorldNormal);
        float3 Vh   = normalize(GetCameraWorldPosition() - In.WorldPos);
        float  rimH = pow(1.0 - saturate(abs(dot(Nh, Vh))), 3.0);
        holo = lerp(holo, float3(1.0, 1.0, 1.0), rimH * 0.35);
        float alpha = In.Diffuse.a * lerp(0.35, 1.0, t);
        return float4(holo, saturate(alpha + rimH * 0.2));
    }

    float3 albedo = SrgbToLinear(baseColor.rgb);

    // ---- Tint (preview = cyan / aimed piece = red) ----
    float tintAmount = saturate(Material.Emission.a);
    albedo = lerp(albedo, SrgbToLinear(Material.Emission.rgb), tintAmount);

    float3 N = normalize(In.WorldNormal);
    float3 V = normalize(GetCameraWorldPosition() - In.WorldPos);
    float3 L = normalize(-Light.Direction.xyz);

    // ---- Back face: light it like the front, then darken it ----
    float backShade = 1.0;
    if (Material.Specular.x > 0.5 && dot(N, L) < 0.0)
    {
        N = -N;
        backShade = saturate(Material.Specular.y);
    }

    float3 H = normalize(L + V);
    float3 lightColor = Light.Diffuse.rgb;

    float  ndotl   = saturate(dot(N, L));
    float3 diffuse = albedo * ndotl * lightColor;

    float  hemi    = N.y * 0.5 + 0.5;
    float3 ambient = albedo
                   * lerp(SrgbToLinear(kGroundColor), SrgbToLinear(kSkyColor), hemi)
                   * kAmbientIntensity;

    float  ndoth    = saturate(dot(N, H));
    float  fresnel  = kFresnelF0 + (1.0 - kFresnelF0) * pow(1.0 - saturate(dot(V, H)), 5.0);
    float3 specular = pow(ndoth, kSpecularPower) * fresnel * kSpecularStrength
                    * lightColor * ndotl;

    float  rim     = pow(1.0 - saturate(dot(N, V)), kRimPower) * kRimStrength;
    float3 rimTerm = SrgbToLinear(kSkyColor) * rim;

    // The flipped face sits behind the piece's own front face, so the shadow
    // map would always report it as occluded. Skip it there; backShade is what
    // makes that side read as "in shadow".
    float  shadow = (backShade < 1.0) ? 1.0 : SampleShadow(In.WorldPos, N, ndotl);

    float3 lit = ((diffuse + specular) * shadow + ambient + rimTerm) * backShade;

    return float4(LinearToSrgb(lit), baseColor.a);
}
