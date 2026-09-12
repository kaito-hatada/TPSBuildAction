#include "common.hlsl"

Texture2D    g_Texture      : register(t0);
SamplerState g_SamplerState : register(s0);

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

    float3 lit = diffuse + ambient + specular + rimTerm + SrgbToLinear(Material.Emission.rgb);

    return float4(LinearToSrgb(lit), baseColor.a);
}
