// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GroundRenderComponent.h"
#include "GameObject/Core/GameObject.h"
#include "Component/Transform/TransformComponent.h"
#include "system/C3DShape.h"

#pragma endregion

// -----------------------------
//  GroundRenderComponentを作成する。
// -----------------------------
GroundRenderComponent::GroundRenderComponent()
{
    // 地面は外部リソースを持たず、Initialize時に既存Boxプリミティブを生成する。
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  地面として描画する直方体のサイズを設定する。
// -----------------------------
void GroundRenderComponent::SetSize(const Vector3& size)
{
    // 0以下のサイズで見えなくならないよう、最低限の厚みを保つ。
    m_size.x = (size.x > 0.0f) ? size.x : 1.0f;
    m_size.y = (size.y > 0.0f) ? size.y : 1.0f;
    m_size.z = (size.z > 0.0f) ? size.z : 1.0f;
}

// -----------------------------
//  地面の表示色を設定する。
// -----------------------------
void GroundRenderComponent::SetColor(const Color& color)
{
    // Scene側から地面色を調整できるよう、指定された色をそのまま保持する。
    m_color = color;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void GroundRenderComponent::OnInitialize()
{
    // 既存のBox描画クラスを使い、地面用の薄い直方体を準備する。
    m_groundBox = std::make_unique<Box>(m_size.x, m_size.y, m_size.z);
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void GroundRenderComponent::OnUpdate(uint64_t deltatime)
{
    // 地面は今の最小構成では動かさないため、更新処理は持たない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void GroundRenderComponent::OnDraw(uint64_t deltatime)
{
    // Component規約に合わせて受け取るが、地面描画ではdelta timeを使わない。
    (void)deltatime;

    if (!m_groundBox || !m_visible) {
        // 初期化前や終了後に呼ばれても安全に抜ける。
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        // 所有GameObjectがない状態ではTransformが取れないため描画しない。
        return;
    }

    // GameObjectのTransformを地面の配置として使う。
    const Matrix4x4 worldMatrix = owner->GetTransform().GetWorldMatrix();
    m_groundBox->SetSize(m_size.x, m_size.y, m_size.z);
    m_groundBox->Draw(worldMatrix, m_color);
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void GroundRenderComponent::OnShutdown()
{
    // GroundRenderComponentが所有しているBoxだけを破棄する。
    m_groundBox.reset();
}
