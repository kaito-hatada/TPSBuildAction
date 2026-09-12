cbuffer WorldBuffer : register(b0)
{
	matrix World;
}
cbuffer ViewBuffer : register(b1)
{
	matrix View;
}
cbuffer ProjectionBuffer : register(b2)
{
	matrix Projection;
}

struct MATERIAL
{
	float4 Ambient;
	float4 Diffuse;
	float4 Specular;
	float4 Emission;
	float Shininess;
	bool TextureEnable;
	float2 Dummy;
};

cbuffer MaterialBuffer : register(b3)
{
	MATERIAL Material;
}

struct LIGHT
{
	bool Enable;					// 使用するか否か
	bool3 Dummy;					// PADDING
	float4 Direction;				// 方向
	float4 Diffuse;					// 拡散反射用の光の強さ
	float4 Ambient;					// 環境光用の光の強さ
};

cbuffer LightBuffer : register(b4)
{
    LIGHT Light;
};

#define MAX_BONE 400
cbuffer BoneMatrixBuffer : register(b5)
{
    matrix BoneMatrix[MAX_BONE];
}

cbuffer LINEWIDTH : register(b6)
{
    float LineWidth;
    float3 PADDING;
};


struct VS_IN
{
	float4 Position		: POSITION0;
	float4 Normal		: NORMAL0;
	float4 Diffuse		: COLOR0;
	float2 TexCoord		: TEXCOORD0;
};

struct VSONESKIN_IN
{
    float4 Position		: POSITION0;
    float4 Normal		: NORMAL0;
    float4 Diffuse		: COLOR0;
    float2 TexCoord		: TEXCOORD0;
    int4   BoneIndex	: BONEINDEX;
    float4 BoneWeight	: BONEWEIGHT;
};

struct PS_IN
{
	float4 Position		: SV_POSITION;
	float4 Diffuse		: COLOR0;
	float2 TexCoord		: TEXCOORD0;
};

// 3x3 逆行列を計算する関数
float3x3 Inverse3x3(float3x3 m)
{
    float a = m[0].x, b = m[0].y, c = m[0].z;
    float d = m[1].x, e = m[1].y, f = m[1].z;
    float g = m[2].x, h = m[2].y, i = m[2].z;

    float A = e * i - f * h;
    float B = f * g - d * i;
    float C = d * h - e * g;

    float det = a * A + b * B + c * C;
    if (abs(det) < 1e-6)
    {
        float3x3 zeroMatrix = float3x3(0.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, 0.0f);
        return zeroMatrix; // 非正則ならゼロ行列       
    }

    float invDet = 1.0 / det;

    return float3x3(
         A, c * h - b * i, b * f - c * e,
         B, a * i - c * g, c * d - a * f,
         C, b * g - a * h, a * e - b * d
    ) * invDet;
}

// ---- Added for per-pixel lighting. Append only. Do not edit the lines above. ----

// Interpolants for the lit shaders. PS_IN is deliberately left untouched because
// GeometryShader.hlsl builds a PS_IN and only fills Position/Diffuse/TexCoord.
struct PSLIT_IN
{
    float4 Position    : SV_POSITION;
    float4 Diffuse     : COLOR0;
    float2 TexCoord    : TEXCOORD0;
    float3 WorldNormal : TEXCOORD1;
    float3 WorldPos    : TEXCOORD2;
};

// World-space camera position, derived from the View matrix.
// Renderer::SetViewMatrix uploads the matrix transposed, so the HLSL logical
// matrix matches the C++ row-vector matrix and mul(v, M) is the correct order.
// View is a rigid transform, so the inverse translation is -t * transpose(R).
float3 GetCameraWorldPosition()
{
    float3x3 viewRot   = (float3x3)View;
    float3   viewTrans = float3(View._41, View._42, View._43);
    return -mul(viewTrans, transpose(viewRot));
}

// Inverse-transpose of the world 3x3. Required because Box/Cone/Cylinder are
// drawn with non-uniform scale; using World directly skews the normals.
float3x3 GetWorldNormalMatrix()
{
    float3x3 m = Inverse3x3(float3x3(World._11, World._12, World._13,
                                     World._21, World._22, World._23,
                                     World._31, World._32, World._33));
    return transpose(m);
}
