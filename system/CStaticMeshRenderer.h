#pragma once

#include	"CStaticMesh.h"
#include	"CMeshRenderer.h"
#include	"CTexture.h"
#include    "CMaterial.h"

class CStaticMeshRenderer : public CMeshRenderer 
{
	std::vector<SUBSET> m_Subsets;
	std::vector<std::unique_ptr<CTexture>> m_DiffuseTextures;
	std::vector<std::unique_ptr<CMaterial>> m_Materiales;

public:	
	void Init(CStaticMesh& mesh);
	size_t GetMaterialCount() const { return m_Materiales.size(); }
	Color GetMaterialDiffuse(size_t index) const { return index < m_Materiales.size() ? m_Materiales[index]->GetMaterial().Diffuse : Color(1, 1, 1, 1); }
	void SetMaterialDiffuse(size_t index, const Color& diffuse) { if (index < m_Materiales.size()) { m_Materiales[index]->SetDiffuse(diffuse); } }
	void Draw();
};
