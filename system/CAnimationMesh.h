#pragma once
#include <functional>

#include "transform.h"
#include "CStaticMesh.h"
#include "AssimpPerse.h"
#include "CAnimationData.h"
#include "CTreeNode.h"	
#include "renderer.h"
#include "BoneCombMatrix.h"
#include "CStaticMeshRenderer.h"

class CAnimationMesh : public CStaticMesh
{
protected:
	// ボーン辞書
	std::unordered_map<std::string, BONE> m_BoneDictionary{};	// 20240714 DX化

	// カレントのアニメーションデータ
	aiAnimation* m_CurrentAnimation{};

	// assimp ノード名ツリー（親子関係がわかる）
	CTreeNode<std::string>	m_AssimpNodeNameTree{};

	// レンダラ
	CStaticMeshRenderer m_StaticMeshRenderer{};

	// ローカルポーズ生成
	void BuildLocalPoseMap(
		const aiAnimation* animationdata,
		float CurrentFrame,
		std::unordered_map<std::string, SRTQ>& localposemap,
		bool loop = true);

public:
	void SetCurentAnimation(aiAnimation* currentanimation);

	void Load(std::string filename, std::string texturedirectory = "");

	// 階層構造を考慮したボーンコンビネーション行列を更新
	void UpdateBoneMatrix(CTreeNode<std::string>* ptree, Matrix4x4 matrix);		// 20240714 DX化	

	// アニメーションの更新
	void Update(BoneCombMatrix& bonecombarray, float CurrentFrame);
	void Update(BoneCombMatrix& bonecombarray, float CurrentFrame, bool loop);

	// Blend between the keys before and after a fractional frame (2026-11-21). false = nearest key (old behavior).
	static bool s_InterpolateKeys;

	bool CalculateSkinnedBounds(Vector3& outMin, Vector3& outMax) const;

	// Model-space matrix of a bone (bone space -> model space) after the last Update.
	// Returns false if the bone does not exist. Used to attach props to hands.
	bool GetBoneModelMatrix(const std::string& boneName, Matrix4x4& outMatrix) const
	{
		const auto it = m_BoneDictionary.find(boneName);
		if (it == m_BoneDictionary.end()) {
			return false;
		}
		// Matrix = Offset * Global  ->  Global = Offset^-1 * Matrix
		outMatrix = it->second.OffsetMatrix.Invert() * it->second.Matrix;
		return true;
	}

	// 描画
	void Draw();

	// Material colors of the loaded model (for recoloring).
	size_t GetMaterialCount() const { return m_StaticMeshRenderer.GetMaterialCount(); }
	Color GetMaterialDiffuse(size_t index) const { return m_StaticMeshRenderer.GetMaterialDiffuse(index); }
	void SetMaterialDiffuse(size_t index, const Color& diffuse) { m_StaticMeshRenderer.SetMaterialDiffuse(index, diffuse); }

	// Hook to edit the local pose (bone name -> SRTQ) right before bone matrices are built.
	// Used to layer custom keyframe clips on top of the FBX animation.
	using LocalPoseModifier = std::function<void(std::unordered_map<std::string, SRTQ>&)>;
	void SetLocalPoseModifier(LocalPoseModifier modifier) { m_LocalPoseModifier = std::move(modifier); }

protected:
	LocalPoseModifier m_LocalPoseModifier;
};
