// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GoalFlagRenderComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"

#pragma endregion

namespace {

// 布を揺らす速さ(ラジアン/秒)と振れ幅(ラジアン)。竿を軸に左右へ小さく振る。
constexpr float kClothSwaySpeed = 2.2f;
constexpr float kClothSwayAmplitude = 0.18f;

} // namespace

GoalFlagRenderComponent::GoalFlagRenderComponent()
{
    // 箱プリミティブはInitialize時に生成する。
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void GoalFlagRenderComponent::SetBaseSize(float size, float height)
{
    m_baseSize = std::max(size, 1.0f);
    m_baseHeight = std::max(height, 0.5f);
}

void GoalFlagRenderComponent::SetPoleHeight(float height)
{
    m_poleHeight = std::max(height, 1.0f);
}

void GoalFlagRenderComponent::SetClothSize(float width, float height)
{
    m_clothWidth = std::max(width, 1.0f);
    m_clothHeight = std::max(height, 1.0f);
}

void GoalFlagRenderComponent::SetFacingYaw(float yawRadians)
{
    m_facingYaw = yawRadians;
}

void GoalFlagRenderComponent::SetBaseColor(const Color& color)
{
    m_baseColor = color;
}

void GoalFlagRenderComponent::SetPoleColor(const Color& color)
{
    m_poleColor = color;
}

void GoalFlagRenderComponent::SetClothColor(const Color& color)
{
    m_clothColor = color;
}

#pragma endregion

void GoalFlagRenderComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(1.0f, 1.0f, 1.0f);
}

void GoalFlagRenderComponent::OnUpdate(uint64_t deltatime)
{
    // 布の揺れだけを進める(マイクロ秒→秒、長いフレームでも跳ばないよう上限を付ける)。
    const float seconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    m_time = std::fmod(m_time + seconds, 1000.0f);
}

void GoalFlagRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_box) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    // 台座の中心を原点に、向きを付けた座標系で各部品を描く(Box は中心基準の単位立方体)。
    const Vector3 basePosition = owner->GetTransform().GetPosition();
    const Matrix4x4 origin = Matrix4x4::CreateRotationY(m_facingYaw)
        * Matrix4x4::CreateTranslation(basePosition.x, basePosition.y, basePosition.z);

    // 台座(ゴールの範囲を示す板)。
    m_box->SetSize(m_baseSize, m_baseHeight, m_baseSize);
    m_box->Draw(origin, m_baseColor);

    // 竿は台座の端寄りに立て、布が台座の上に来るようにする。
    const float baseTopY = m_baseHeight * 0.5f;
    const float poleX = -m_baseSize * 0.25f;
    m_box->SetSize(m_poleThickness, m_poleHeight, m_poleThickness);
    m_box->Draw(Matrix4x4::CreateTranslation(poleX, baseTopY + m_poleHeight * 0.5f, 0.0f) * origin, m_poleColor);

    // 竿の先の飾り。
    const float capSize = m_poleThickness * 2.0f;
    m_box->SetSize(capSize, capSize, capSize);
    m_box->Draw(Matrix4x4::CreateTranslation(poleX, baseTopY + m_poleHeight + capSize * 0.5f, 0.0f) * origin, m_baseColor);

    // 布: 竿の先端付近から +X 方向へ伸ばし、竿を軸に小さく揺らす。
    const float sway = std::sin(m_time * kClothSwaySpeed) * kClothSwayAmplitude;
    const Matrix4x4 cloth =
        Matrix4x4::CreateTranslation(m_clothWidth * 0.5f, 0.0f, 0.0f)
        * Matrix4x4::CreateRotationY(sway)
        * Matrix4x4::CreateTranslation(
            poleX + m_poleThickness * 0.5f,
            baseTopY + m_poleHeight - m_clothHeight * 0.5f - 2.0f,
            0.0f)
        * origin;
    m_box->SetSize(m_clothWidth, m_clothHeight, m_clothThickness);
    m_box->Draw(cloth, m_clothColor);
}

void GoalFlagRenderComponent::OnShutdown()
{
    m_box.reset();
}
