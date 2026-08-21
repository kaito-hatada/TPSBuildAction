#include	"CAnimationObject.h"

void CAnimationObject::Init()
{
	// ボーンコンビネーション行列初期化
	m_BoneCombMatrix.Create();							// 20240723 
}

void CAnimationObject::Update(float dt, bool loop) 
{
	if (!m_AnimMesh) {
		return;
	}

	int frame = static_cast<int>(m_CurrentFrame);
	// Update animation mesh
	m_AnimMesh->Update(m_BoneCombMatrix, frame, loop);
	m_CurrentFrame += dt;
}

void CAnimationObject::BlendUpdate(float dt)
{
	if (!m_AnimMesh) {
		return;
	}

	int frame = static_cast<int>(m_CurrentFrame);

	// Update animation mesh
	m_AnimMesh->UpdateBlended(m_BoneCombMatrix, frame);

	m_CurrentFrame += dt;
}

void CAnimationObject::BlendUpdate(float dt, float fromFrame, float toFrame)
{
	if (!m_AnimMesh) {
		return;
	}

	int fromFrameIndex = static_cast<int>(fromFrame);
	int toFrameIndex = static_cast<int>(toFrame);

	// Update animation mesh
	m_AnimMesh->UpdateBlended(m_BoneCombMatrix, fromFrameIndex, toFrameIndex);

	m_CurrentFrame += dt;
}


void CAnimationObject::Draw()
{
	if (!m_AnimMesh) {
		return;
	}

	// ボーンコンビネーションを定数バッファへ反映させる
	m_BoneCombMatrix.Update();

	// 定数バッファGPUへセット
	m_BoneCombMatrix.SetGPU();

	// メッシュ描画
	m_AnimMesh->Draw();
}

