// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "TurretRenderComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"

#pragma endregion

namespace {

// 仮の見た目の色(世界観と素材の方針は提出後に決める)。
const Color kTurretBaseColor(0.22f, 0.24f, 0.30f, 1.0f);    // 台: 暗い紺の金属
const Color kTurretBarrelColor(0.12f, 0.12f, 0.14f, 1.0f);  // 筒: 黒に近い灰色
const Color kTurretMuzzleIdleColor(0.35f, 0.10f, 0.06f, 1.0f);
const Color kTurretMuzzleGlowColor(1.0f, 0.55f, 0.12f, 1.0f); // 予告の光(橙)
const Color kBulletColor(1.0f, 0.42f, 0.10f, 1.0f);          // 弾: 明るい橙

Color LerpColor(const Color& a, const Color& b, float t)
{
    return Color(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// 撃つ向きの軸だけ length、ほかの軸は width の大きさ。
Vector3 AlongAxis(const Vector3& dir, float length, float width)
{
    return Vector3(std::abs(dir.x) > 0.5f ? length : width,
                   std::abs(dir.y) > 0.5f ? length : width,
                   std::abs(dir.z) > 0.5f ? length : width);
}

} // namespace

void TurretRenderComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(1.0f, 1.0f, 1.0f);
    m_sphere = std::make_unique<Sphere>(m_bulletRadius);
}

void TurretRenderComponent::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
}

void TurretRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;
    GameObject* owner = GetGameObject();
    if (!owner || !m_box || !m_sphere) {
        return;
    }
    const Vector3 center = owner->GetTransform().GetPosition();

    // 台。
    m_box->SetSize(kBaseSize, kBaseSize, kBaseSize);
    m_box->Draw(Matrix4x4::CreateTranslation(center.x, center.y, center.z), kTurretBaseColor);

    // 筒(台の面から撃つ向きへ伸ばす)。
    const Vector3 barrelSize = AlongAxis(m_direction, kBarrelLength, kBarrelWidth);
    const Vector3 barrelCenter = center + m_direction * (kBaseSize * 0.5f + kBarrelLength * 0.5f);
    m_box->SetSize(barrelSize.x, barrelSize.y, barrelSize.z);
    m_box->Draw(Matrix4x4::CreateTranslation(barrelCenter.x, barrelCenter.y, barrelCenter.z), kTurretBarrelColor);

    // 口(筒の先の薄い板)。撃つ少し前は橙に光り、少し大きくなる。
    const float glow = std::clamp(m_glow, 0.0f, 1.0f);
    const float muzzleWidth = kBarrelWidth + 6.0f + 8.0f * glow;
    const Vector3 muzzleSize = AlongAxis(m_direction, 6.0f, muzzleWidth);
    const Vector3 muzzleCenter = center + m_direction * (kBaseSize * 0.5f + kBarrelLength + 1.0f);
    m_box->SetSize(muzzleSize.x, muzzleSize.y, muzzleSize.z);
    m_box->Draw(Matrix4x4::CreateTranslation(muzzleCenter.x, muzzleCenter.y, muzzleCenter.z),
        LerpColor(kTurretMuzzleIdleColor, kTurretMuzzleGlowColor, glow));

    // 弾。
    m_sphere->SetRadius(m_bulletRadius);
    for (const Vector3& p : m_bullets) {
        m_sphere->Draw(Matrix4x4::CreateTranslation(p.x, p.y, p.z), kBulletColor);
    }
}

void TurretRenderComponent::OnShutdown()
{
    m_box.reset();
    m_sphere.reset();
    m_bullets.clear();
}
