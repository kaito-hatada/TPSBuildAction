#include    "CommonTypes.h"
#include	<iostream>

#include	"transform.h"
#include	"CMeshRenderer.h"
#include	"CMaterial.h"
#include	"CBoxMesh.h"
#include    "CShader.h"
#include    "BoxDrawRecorder.h"

static CBoxMesh g_mesh;
static CMeshRenderer g_renderer;
static CMaterial g_material;
static CShader g_shader;

// Ambient(環境光)の強さのスケール。Light.Ambient(0.2)と合わせて、光源から見て
// 裏側になる面でも設定した色を暗いバージョンとして視認できるようにする。
static constexpr float kBoxAmbientScale = 2.0f;

void BoxDrawerInit()
{
	g_mesh.Init(
		1,					// 幅
		1,					// 高さ
		1,					// 奥行
		Color(1,1,1,1));

	g_renderer.Init(g_mesh);

	// シェーダーの初期化
//	g_shader.Create(
//		"shader/unlitTextureVS.hlsl",				// 頂点シェーダー
//		"shader/unlitTexturePS.hlsl");			// ピクセルシェーダー

	g_shader.Create(
		"shader/vertexLightingVS.hlsl",				// 頂点シェーダー
		"shader/vertexLightingPS.hlsl");			// ピクセルシェーダー

	MATERIAL mtrl;
	// マテリアル生成
	// Ambientを0のままにすると、平行光源の向きと正反対を向く面(dot=0でsaturateにより0クランプ)は
	// 環境光の補いが一切無いため完全な黒として描画されてしまう(壁の向きによって
	// 茶色/水色が真っ黒に見える不具合の原因)。ここでのAmbientは初期値のダミーで、
	// 実際の値は毎回の描画時にBoxDrawerDraw側でDiffuseと同じ色味に連動させて設定する
	// (連動させないとAmbient由来の暗部が常に無彩色のグレーになり色が抜けて見える)。
	mtrl.Ambient = Color(1, 1, 1, 1);
	mtrl.Diffuse = Color(1, 1, 0, 1);
	mtrl.Emission = Color(0, 0, 0, 0);
	mtrl.Specular = Color(0, 0, 0, 0);
	mtrl.Shiness = 0;
	mtrl.TextureEnable = FALSE;
	g_material.Create(mtrl);
}

void BoxDrawerDraw(float width, float height, float depth, 
	Color col, float posx, float posy, float posz)
{
	Matrix4x4 mtx = Matrix4x4::CreateScale(width,height,depth);

	mtx._41 = posx;
	mtx._42 = posy;
	mtx._43 = posz;

	g_shader.SetGPU();

	BoxDrawRecorder::Record(mtx, col);
	Renderer::SetWorldMatrix(&mtx);
	g_material.SetDiffuse(col);
	// 光源から見て裏側になる面(dot=0でクランプ)でも設定した色味のまま暗く見える
	// ようにするため、Ambientも同じ色をスケールして連動させる(無彩色グレーで暗くならないように)。
	g_material.SetAmbient(col * kBoxAmbientScale);
	g_material.Update();

	g_material.SetGPU();
	g_renderer.Draw();
}

void BoxDrawerDraw(SRT rts,Color col)
{
	Matrix4x4 mtx = rts.GetMatrix();

	BoxDrawRecorder::Record(mtx, col);
	Renderer::SetWorldMatrix(&mtx);
	g_material.SetDiffuse(col);
	g_material.SetAmbient(col * kBoxAmbientScale);
	g_material.Update();
	g_material.SetGPU();

	g_shader.SetGPU();

	g_renderer.Draw();
}

void BoxDrawerDraw(Matrix4x4 mtx, Color col)
{
	BoxDrawRecorder::Record(mtx, col);
	Renderer::SetWorldMatrix(&mtx);
	g_material.SetDiffuse(col);
	g_material.SetAmbient(col * kBoxAmbientScale);
	g_material.Update();
	g_material.SetGPU();

	g_shader.SetGPU();

	g_renderer.Draw();
}

// Same as BoxDrawerDraw, but the box glows by itself (stays bright in the shade).
void BoxDrawerDrawEmissive(Matrix4x4 mtx, Color col, Color emission)
{
	g_material.SetEmission(emission);
	BoxDrawerDraw(mtx, col);
	g_material.SetEmission(Color(0, 0, 0, 0));
}
