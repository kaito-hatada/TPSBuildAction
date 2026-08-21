#include "common.hlsl"

PS_IN main(in VSONESKIN_IN In)
{
    PS_IN Out;

	// ワンスキン頂点ブレンドの処理
    float4x4 comb = (float4x4) 0;
    float weightTotal = 0.0f;
    for (int i = 0; i < 4; i++)
    {
        weightTotal += In.BoneWeight[i];
        comb += BoneMatrix[In.BoneIndex[i]] * In.BoneWeight[i];
    }

    if (weightTotal <= 0.0001f)
    {
        comb = (float4x4) 0;
        comb._11 = 1.0f;
        comb._22 = 1.0f;
        comb._33 = 1.0f;
        comb._44 = 1.0f;
    }

    float4 Pos;

    Pos = mul(In.Position,comb);
    In.Position = Pos;

	//
    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);
	
    float4 worldNormal, normal;
    normal = float4(In.Normal.xyz, 0.0);
    worldNormal = mul(normal, World);
    worldNormal = normalize(worldNormal);

    float light = -(dot(Light.Direction.xyz, worldNormal.xyz))* 0.5 + 0.5;
    light = saturate(light);  // ランバート反射の計算

    Out.Diffuse = In.Diffuse * Material.Diffuse * light * Light.Diffuse;
    Out.Diffuse += In.Diffuse * Material.Ambient * Light.Ambient;
    Out.Diffuse += Material.Emission;
    Out.Diffuse.a = In.Diffuse.a * Material.Diffuse.a;

    Out.Position = mul(In.Position, wvp);
    Out.TexCoord = In.TexCoord;

    return Out;    
}
