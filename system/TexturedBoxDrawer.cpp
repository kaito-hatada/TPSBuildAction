#include	"CommonTypes.h"

#include	"transform.h"
#include	"CMeshRenderer.h"
#include	"CMaterial.h"
#include	"CTexturedBoxMesh.h"
#include	"CShader.h"
#include	"CTexture.h"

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

	g_texturedShader.Create(
		"shader/vertexLightingVS.hlsl",
		"shader/vertexLightingPS.hlsl");

	MATERIAL mtrl;
	mtrl.Ambient = Color(1, 1, 1, 1);
	mtrl.Diffuse = Color(1, 1, 1, 1);
	mtrl.Emission = Color(0, 0, 0, 0);
	mtrl.Specular = Color(0, 0, 0, 0);
	mtrl.Shiness = 0;
	mtrl.TextureEnable = TRUE;
	g_texturedMaterial.Create(mtrl);
}

void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture)
{
	Renderer::SetWorldMatrix(&mtx);

	g_texturedMaterial.SetDiffuse(col);
	g_texturedMaterial.SetAmbient(col * kTexturedBoxAmbientScale);
	g_texturedMaterial.Update();
	g_texturedMaterial.SetGPU();

	g_texturedShader.SetGPU();
	texture.SetGPU();

	g_texturedRenderer.Draw();
}
