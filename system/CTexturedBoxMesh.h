#pragma once
#include	"CommonTypes.h"
#include	"CMesh.h"

// PlainWall/PlainFloor等、実テクスチャを貼るボックス専用のメッシュ。
// CBoxMeshは8頂点共有のため面ごとに正しいUVを持てず(角が3面で共有される)、
// テクスチャが歪む。そのため6面×4頂点=24頂点で面ごとに独立させ、
// 各面に0〜1のUVとフラットな法線を持たせる。
class CTexturedBoxMesh : public CMesh {
public:
	void Init(float width, float height, float depth)
	{
		m_lengthx = width;
		m_lengthy = height;
		m_lengthz = depth;

		CreateVertex();
		CreateIndex();
	}

	void CreateVertex()
	{
		m_vertices.clear();

		const float hx = m_lengthx / 2.0f;
		const float hy = m_lengthy / 2.0f;
		const float hz = m_lengthz / 2.0f;

		struct FaceDef {
			Vector3 v0, v1, v2, v3;
			Vector3 normal;
		};

		// 各面はcross(v1-v0, v2-v0)がnormal方向になる順番で定義する
		// (CBoxMeshの前面(0,1,2)(2,3,0)と同じ巻き順規則に揃えてある)。
		const FaceDef faces[6] = {
			// front (-Z)
			{ Vector3(-hx,hy,-hz), Vector3(hx,hy,-hz), Vector3(hx,-hy,-hz), Vector3(-hx,-hy,-hz), Vector3(0,0,-1) },
			// back (+Z)
			{ Vector3(hx,hy,hz), Vector3(-hx,hy,hz), Vector3(-hx,-hy,hz), Vector3(hx,-hy,hz), Vector3(0,0,1) },
			// right (+X)
			{ Vector3(hx,hy,-hz), Vector3(hx,hy,hz), Vector3(hx,-hy,hz), Vector3(hx,-hy,-hz), Vector3(1,0,0) },
			// left (-X)
			{ Vector3(-hx,hy,hz), Vector3(-hx,hy,-hz), Vector3(-hx,-hy,-hz), Vector3(-hx,-hy,hz), Vector3(-1,0,0) },
			// top (+Y)
			{ Vector3(-hx,hy,hz), Vector3(hx,hy,hz), Vector3(hx,hy,-hz), Vector3(-hx,hy,-hz), Vector3(0,1,0) },
			// bottom (-Y)
			{ Vector3(-hx,-hy,-hz), Vector3(hx,-hy,-hz), Vector3(hx,-hy,hz), Vector3(-hx,-hy,hz), Vector3(0,-1,0) },
		};

		const Vector2 uv[4] = {
			Vector2(0.0f, 0.0f),
			Vector2(1.0f, 0.0f),
			Vector2(1.0f, 1.0f),
			Vector2(0.0f, 1.0f),
		};

		for (const FaceDef& face : faces) {
			const Vector3 corners[4] = { face.v0, face.v1, face.v2, face.v3 };
			for (int i = 0; i < 4; ++i) {
				VERTEX_3D vertex{};
				vertex.Position = corners[i];
				vertex.Normal = face.normal;
				vertex.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
				vertex.TexCoord = uv[i];
				m_vertices.emplace_back(vertex);
			}
		}
	}

	void CreateIndex()
	{
		m_indices.clear();

		for (unsigned int face = 0; face < 6; ++face) {
			const unsigned int base = face * 4;
			m_indices.emplace_back(base + 0);
			m_indices.emplace_back(base + 1);
			m_indices.emplace_back(base + 2);
			m_indices.emplace_back(base + 2);
			m_indices.emplace_back(base + 3);
			m_indices.emplace_back(base + 0);
		}
	}

private:
	float m_lengthx = 0.0f;
	float m_lengthy = 0.0f;
	float m_lengthz = 0.0f;
};
