#include "GuideGroundArrowRenderComponent.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"
#include "system/renderer.h"
#include "system/ShadowMap.h"

namespace
{
constexpr float kPi = 3.14159265f;
// 矢印の並び(1マスに対する割合)。足元から少し前に、3つの「く」の字を等間隔に並べて流す。
constexpr int kChevronCount = 3;
constexpr float kStartCells = 0.6f;       // 一番手前の矢印の位置(キャラに隠れないよう少し前)
constexpr float kSpacingCells = 0.36f;    // 矢印どうしの間
constexpr float kArmLengthCells = 0.3f;   // 「く」の字の腕の長さ
constexpr float kArmWidthCells = 0.08f;   // 腕の太さ
constexpr float kArmAngle = 0.70f;        // 腕の開き(進む向きの逆からの角度。ラジアン)
constexpr float kFlowCellsPerSecond = 0.55f;
constexpr float kLift = 1.5f;             // 地面から少し浮かせる(床とちらつかないように)
constexpr float kFadeSeconds = 0.25f;

struct DeferredArm
{
    Vector3 center;
    float yaw = 0.0f;
    float length = 0.0f;
    float width = 0.0f;
    Color color;
};
std::vector<DeferredArm> g_deferredArms;
}

void GuideGroundArrowRenderComponent::SetDirection(const Vector3& direction)
{
    Vector3 d(direction.x, 0.0f, direction.z);
    const float len = std::sqrt(d.x * d.x + d.z * d.z);
    if (len > 0.0001f) {
        m_direction = Vector3(d.x / len, 0.0f, d.z / len);
    }
}

void GuideGroundArrowRenderComponent::OnUpdate(uint64_t deltatime)
{
    const float dt = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    m_time += dt;
    m_fade = m_shown ? std::min(1.0f, m_fade + dt / kFadeSeconds) : std::max(0.0f, m_fade - dt / kFadeSeconds);
}

void GuideGroundArrowRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;
    if (m_fade <= 0.001f || ShadowMap::IsInPass()) {
        return;
    }
    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }
    const Vector3 feet = owner->GetTransform().GetPosition();
    const float cell = m_cellSize;
    const Vector3 f = m_direction;
    // 進む向きの逆を ±kArmAngle 回した向きが、「く」の字の2本の腕。
    const float backYaw = std::atan2(-f.x, -f.z);
    const float span = kSpacingCells * kChevronCount;
    const float flow = std::fmod(m_time * kFlowCellsPerSecond, kSpacingCells);
    for (int i = 0; i < kChevronCount; ++i) {
        const float along = flow + kSpacingCells * static_cast<float>(i);   // 0〜span
        // 出てくる所と消える所は薄く(流れが途切れて見えないように)。
        const float u = along / span;
        const float edgeFade = std::clamp(std::min(u, 1.0f - u) * 4.0f, 0.0f, 1.0f);
        const float alpha = 0.78f * m_fade * edgeFade;
        if (alpha <= 0.01f) {
            continue;
        }
        const float d = (kStartCells + along) * cell;
        const Vector3 tip(feet.x + f.x * d, feet.y + kLift, feet.z + f.z * d);
        for (int side = -1; side <= 1; side += 2) {
            const float armYaw = backYaw + static_cast<float>(side) * kArmAngle;
            const Vector3 armDir(std::sin(armYaw), 0.0f, std::cos(armYaw));
            const float length = kArmLengthCells * cell;
            const Vector3 center = tip + armDir * (length * 0.5f);
            g_deferredArms.push_back({ center, armYaw, length, kArmWidthCells * cell,
                Color(m_color.x, m_color.y, m_color.z, alpha) });
        }
    }
}

void GuideGroundArrowRenderComponent::DrawDeferredArrows()
{
    if (g_deferredArms.empty()) {
        return;
    }
    Renderer::SetDepthReadOnly();
    Box arm(1.0f, 1.0f, 1.0f);
    for (const DeferredArm& a : g_deferredArms) {
        arm.SetSize(a.width, 1.0f, a.length);
        arm.Draw(Matrix4x4::CreateRotationY(a.yaw) * Matrix4x4::CreateTranslation(a.center.x, a.center.y, a.center.z), a.color);
    }
    Renderer::SetDepthEnable(true);
    g_deferredArms.clear();
}
