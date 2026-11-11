#include	<iostream>

#include	"CommonTypes.h"
#include	"CMeshRenderer.h"
#include	"CMaterial.h"
#include	"CLineMesh.h"
#include    "CShader.h"

static CLineMesh g_mesh;
static CMeshRenderer g_renderer;
static CMaterial g_material;

static CShader g_shader;
static ComPtr<ID3D11Buffer> g_linewidthbuffer;

// 線の太さ設定用定数バッファ
struct LINEWIDTHCBUFFER {
	float width[4];				
};

void LineDrawerInit()
{
	g_mesh.Init(Vector3(0, 0, 0), Vector3(0, 0, 1), 1);
	g_renderer.Init(g_mesh);

	MATERIAL mtrl;
	// マテリアル生成
	mtrl.Ambient = Color(0, 0, 0, 0);
	mtrl.Diffuse = Color(1, 1, 1, 1);
	mtrl.Emission = Color(0, 0, 0, 0);
	mtrl.Specular = Color(0, 0, 0, 0);
	mtrl.Shiness = 0;
	mtrl.TextureEnable = FALSE;

	g_material.Create(mtrl);

	// シェーダーの初期化
	g_shader.Create(
		"shader/unlitTextureVS.hlsl",			// 頂点シェーダー
		"shader/unlitTexturePS.hlsl"			// ピクセルシェーダー
		// "shader/GeometryShader.hlsl"			// ジオメトリシェーダ
	);

	// 定数バッファを作成する（線の太さを渡すため）add 20250724 by tomoki suzuki
	bool sts = CreateConstantBuffer(
		Renderer::GetDevice(),					// デバイスオブジェクト
		sizeof(LINEWIDTHCBUFFER),				// コンスタントバッファサイズ
		g_linewidthbuffer.GetAddressOf()		// コンスタントバッファ
	);

	assert(sts);

}

void SetLineWidth(float linewidth) 
{

	float writedata[4] = { linewidth ,linewidth ,linewidth ,linewidth };

	// 定数バッファへ書き込み
	Renderer::GetDeviceContext()->UpdateSubresource(g_linewidthbuffer.Get(), 0, nullptr, writedata, 0, 0);

	// ジオメトリシェーダーにセット
	Renderer::GetDeviceContext()->GSSetConstantBuffers(6, 1, g_linewidthbuffer.GetAddressOf());

}

void LineDrawerDraw(
	float length,
	Vector3 start,
	Vector3 direction, 
	Color col)
{
	g_mesh.Clear();
	g_mesh.Init(start, direction, length);
	Matrix4x4 mtx = Matrix4x4::Identity;

	// 頂点バッファを更新
	g_renderer.Modify(g_mesh.GetVertices());

	Renderer::SetWorldMatrix(&mtx);
	g_material.SetDiffuse(col);
	g_material.Update();

	g_shader.SetGPU();
	g_material.SetGPU();
	g_renderer.Draw(D3D11_PRIMITIVE_TOPOLOGY_LINESTRIP);
}

// Draws many lines in one call (LINELIST). Reuses a growing dynamic vertex buffer.
static ComPtr<ID3D11Buffer> g_batchBuffer;
static unsigned int g_batchCapacity = 0;
static unsigned long long g_batchVersion = 0;
static unsigned int g_batchCount = 0;

void LineDrawerDrawBatch(const VERTEX_3D* vertices, unsigned int count, unsigned long long version)
{
	count -= count % 2;
	if (!vertices || count < 2) {
		return;
	}
	ID3D11DeviceContext* context = Renderer::GetDeviceContext();
	if (!g_batchBuffer || count > g_batchCapacity) {
		unsigned int capacity = (g_batchCapacity < 1024) ? 1024 : g_batchCapacity;
		while (capacity < count) {
			capacity *= 2;
		}
		std::vector<VERTEX_3D> init(capacity);
		g_batchBuffer.Reset();
		if (!CreateVertexBufferWrite(Renderer::GetDevice(), sizeof(VERTEX_3D), capacity, init.data(), g_batchBuffer.GetAddressOf())) {
			g_batchCapacity = 0;
			return;
		}
		g_batchCapacity = capacity;
		g_batchVersion = 0;
	}

	if (version == 0 || version != g_batchVersion || count != g_batchCount) {
		D3D11_MAPPED_SUBRESOURCE msr;
		if (FAILED(context->Map(g_batchBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &msr))) {
			return;
		}
		memcpy(msr.pData, vertices, sizeof(VERTEX_3D) * count);
		context->Unmap(g_batchBuffer.Get(), 0);
		g_batchVersion = version;
		g_batchCount = count;
	}

	Matrix4x4 mtx = Matrix4x4::Identity;
	Renderer::SetWorldMatrix(&mtx);
	g_material.SetDiffuse(Color(1, 1, 1, 1));
	g_material.Update();
	g_shader.SetGPU();
	g_material.SetGPU();

	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
	unsigned int stride = sizeof(VERTEX_3D);
	unsigned int offset = 0;
	context->IASetVertexBuffers(0, 1, g_batchBuffer.GetAddressOf(), &stride, &offset);
	context->Draw(count, 0);
}