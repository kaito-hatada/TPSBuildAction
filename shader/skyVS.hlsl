// Full-screen sky. One triangle generated from SV_VertexID: no vertex buffer, no input layout.

struct SKY_VS_OUT
{
    float4 Position : SV_POSITION;
    float2 Ndc      : TEXCOORD0;
};

static const float2 kCorners[3] =
{
    float2(-1.0, -1.0),
    float2(-1.0,  3.0),
    float2( 3.0, -1.0),
};

SKY_VS_OUT main(uint id : SV_VertexID)
{
    SKY_VS_OUT output;
    float2 ndc = kCorners[id];
    output.Position = float4(ndc, 0.5, 1.0);
    output.Ndc = ndc;
    return output;
}
