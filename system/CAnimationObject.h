#pragma once
#include	"commontypes.h"
#include	"BoneCombMatrix.h"
#include	"CAnimationMeshBlender.h"

class CAnimationObject
{
	// ボーンコンビネーション行列用定数バッファ内容
	BoneCombMatrix m_BoneCombMatrix{};							// 20240723

	// アニメーションメッシュ
	CAnimationMeshBlender*	m_AnimMesh = nullptr;

	// 現在フレーム
	float m_CurrentFrame = 0;
public:
	void Init();
	void Update(float dt, bool loop = true);
	void BlendUpdate(float dt);
	void BlendUpdate(float dt, float fromFrame, float toFrame);
	void Draw();
	void SetAnimationMesh(CAnimationMeshBlender* animmesh) { m_AnimMesh = animmesh; }
	void ResetFrame(float frame = 0.0f) { m_CurrentFrame = frame; }
	float GetCurrentFrame() const { return m_CurrentFrame; }
};

