#include "common.hlsl"

// Lighting moved to the pixel shader. This stage only transforms and passes through.
PSLIT_IN main(in VS_IN In)
{
    PSLIT_IN Out;

    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    Out.Position    = mul(In.Position, wvp);
    Out.TexCoord    = In.TexCoord;
    Out.Diffuse     = In.Diffuse * Material.Diffuse;
    Out.WorldNormal = mul(In.Normal.xyz, GetWorldNormalMatrix());
    Out.WorldPos    = mul(In.Position, World).xyz;

    return Out;
}
