#include "common.hlsl"

// Skinned variant. Lighting moved to the pixel shader.
PSLIT_IN main(in VSONESKIN_IN In)
{
    PSLIT_IN Out;

    // Blend up to 4 bone matrices.
    float4x4 comb = (float4x4)0;
    float weightTotal = 0.0f;
    for (int i = 0; i < 4; i++)
    {
        weightTotal += In.BoneWeight[i];
        comb += BoneMatrix[In.BoneIndex[i]] * In.BoneWeight[i];
    }

    if (weightTotal <= 0.0001f)
    {
        comb = (float4x4)0;
        comb._11 = 1.0f;
        comb._22 = 1.0f;
        comb._33 = 1.0f;
        comb._44 = 1.0f;
    }

    float4 skinnedPos = mul(In.Position, comb);

    // The normal must be skinned as well. The previous shader skipped this, so
    // shading did not follow the animation.
    float3 skinnedNormal = mul(In.Normal.xyz, (float3x3)comb);

    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    Out.Position    = mul(skinnedPos, wvp);
    Out.TexCoord    = In.TexCoord;
    Out.Diffuse     = In.Diffuse * Material.Diffuse;
    Out.WorldNormal = mul(skinnedNormal, GetWorldNormalMatrix());
    Out.WorldPos    = mul(skinnedPos, World).xyz;

    return Out;
}
