#include	"CommonTypes.h"

#include	"transform.h"
#include	"CMeshRenderer.h"
#include	"CMaterial.h"
#include	"CTexturedBoxMesh.h"
#include	"CShader.h"
#include	"CTexture.h"
#include	"TexturedBoxDrawer.h"
#include	"BoxDrawRecorder.h"

static CTexturedBoxMesh g_texturedMesh;
static CMeshRenderer g_texturedRenderer;
static CMaterial g_texturedMaterial;
static CShader g_texturedShader;

// BoxDrawerと同じ理由(裏側の面が真っ黒になるのを防ぐ)でAmbientをDiffuseと連動させる。
static constexpr float kTexturedBoxAmbientScale = 2.0f;

void TexturedBoxDrawerInit()
{
	g_texturedMesh.Init(1, 1, 1);
	g_texturedRenderer.Init(g_texturedMesh);

	// ピクセルシェーダーだけ建築/ステージの箱専用に差し替える(着色・裏面の暗さを扱う)。
	g_texturedShader.Create(
		"shader/vertexLightingVS.hlsl",
		"shader/buildingBoxPS.hlsl");

	MATERIAL mtrl;
	mtrl.Ambient = Color(1, 1, 1, 1);
	mtrl.Diffuse = Color(1, 1, 1, 1);
	mtrl.Emission = Color(0, 0, 0, 0);
	mtrl.Specular = Color(0, 0, 0, 0);
	mtrl.Shiness = 0;
	mtrl.TextureEnable = TRUE;
	g_texturedMaterial.Create(mtrl);
}

// 現在頂点バッファに入っているUV矩形。同じ矩形が続く間は頂点を作り直さない
// (壁1枚=最大9マスなので、マスが切り替わった時だけ24頂点を書き換える)。
static float g_uvOffsetX = 0.0f;
static float g_uvOffsetY = 0.0f;
static float g_uvScaleX = 1.0f;
static float g_uvScaleY = 1.0f;

static void ApplyUVRect(float offsetX, float offsetY, float scaleX, float scaleY)
{
	if (g_uvOffsetX == offsetX && g_uvOffsetY == offsetY &&
		g_uvScaleX == scaleX && g_uvScaleY == scaleY) {
		return;
	}

	g_uvOffsetX = offsetX;
	g_uvOffsetY = offsetY;
	g_uvScaleX = scaleX;
	g_uvScaleY = scaleY;

	g_texturedMesh.SetUVRect(Vector2(offsetX, offsetY), Vector2(scaleX, scaleY));
	g_texturedRenderer.Modify(g_texturedMesh.GetVertices());
}

void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture, const TexturedBoxDrawParams& params)
{
	ApplyUVRect(params.uvOffset.x, params.uvOffset.y, params.uvScale.x, params.uvScale.y);

	BoxDrawRecorder::Record(mtx, col);   // 自走検証: 同じ平面で重なる面を探す時だけ記録する
	Renderer::SetWorldMatrix(&mtx);

	g_texturedMaterial.SetDiffuse(col);
	if (params.glow) {
		// 自分で光る板: Specular.z = 2、Specular.x/y = 開いているマスのビット(下16・上9)、Specular.w = にじむ幅、
		// Emission = ふちの色、Ambient = 真ん中の色(buildingBoxPS の glow の所)。
		g_texturedMaterial.SetAmbient(params.glowCoreColor);
		g_texturedMaterial.SetEmission(params.glowEdgeColor);
		g_texturedMaterial.SetSpecular(Color(
			static_cast<float>(params.glowOpenMask & 0xFFFFu),
			static_cast<float>((params.glowOpenMask >> 16) & 0x1FFu),
			2.0f,
			params.glowEdgeWidth));
	}
	else {
		g_texturedMaterial.SetAmbient(col * kTexturedBoxAmbientScale);
		// buildingBoxPS では Emission = 混ぜる色/割合、Specular.x/y = 裏面を暗くするか/その暗さ。
		g_texturedMaterial.SetEmission(params.tint);
		g_texturedMaterial.SetSpecular(Color(
			params.shadeBackFace ? 1.0f : 0.0f,
			params.backFaceShade,
			params.hologram ? 1.0f : 0.0f,
			params.hologramPivot));
	}
	g_texturedMaterial.Update();
	g_texturedMaterial.SetGPU();

	g_texturedShader.SetGPU();
	texture.SetGPU();

	g_texturedRenderer.Draw();
}

void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture)
{
	TexturedBoxDrawerDraw(mtx, col, texture, TexturedBoxDrawParams{});
}

void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture, Vector2 uvOffset, Vector2 uvScale)
{
	TexturedBoxDrawParams params;
	params.uvOffset = uvOffset;
	params.uvScale = uvScale;
	TexturedBoxDrawerDraw(mtx, col, texture, params);
}
