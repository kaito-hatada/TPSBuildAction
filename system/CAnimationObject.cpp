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

	// Update animation mesh (fractional frame: blended between keys)
	m_AnimMesh->Update(m_BoneCombMatrix, m_CurrentFrame, loop);
	m_CurrentFrame += dt;
}

void CAnimationObject::BlendUpdate(float dt)
{
	if (!m_AnimMesh) {
		return;
	}

	// Update animation mesh
	m_AnimMesh->UpdateBlended(m_BoneCombMatrix, m_CurrentFrame);

	m_CurrentFrame += dt;
}

void CAnimationObject::BlendUpdate(float dt, float fromFrame, float toFrame)
{
	if (!m_AnimMesh) {
		return;
	}

	// Update animation mesh
	m_AnimMesh->UpdateBlended(m_BoneCombMatrix, fromFrame, toFrame);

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

