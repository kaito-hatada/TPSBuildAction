#include "StageMarkerRenderComponent.h"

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
// 矢印の大きさ(倍率1の時)。
constexpr float kHeadRadius = 34.0f;
constexpr float kHeadHeight = 56.0f;
constexpr float kShaftWidth = 26.0f;
constexpr float kShaftHeight = 70.0f;
// 光の柱。
constexpr float kBeamWidth = 10.0f;
constexpr float kBeamHeight = 1600.0f;
// ポンと出る・縮んで消える時間(秒)。
constexpr float kPopSeconds = 0.25f;
constexpr float kHideSeconds = 0.4f;

struct DeferredBeam
{
    Vector3 base;
    float width = 0.0f;
    Color color;
};
std::vector<DeferredBeam> g_deferredBeams;

// 出る時: 0 → 1.25 → 1.0。
float PopCurve(float t)
{
    t = std::clamp(t / kPopSeconds, 0.0f, 1.0f);
    if (t < 0.6f) {
        const float u = t / 0.6f;
        return 1.25f * u * u * (3.0f - 2.0f * u);
    }
    const float u = (t - 0.6f) / 0.4f;
    return 1.25f - 0.25f * u;
}
}

void StageMarkerRenderComponent::SetShown(bool shown)
{
    if (shown && !m_shown) {
        m_popTime = 0.0f;
    }
    m_shown = shown;
}

float StageMarkerRenderComponent::GetTopHeight() const
{
    return m_height + (kHeadHeight + kShaftHeight) * m_size;
}

void StageMarkerRenderComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(1.0f, 1.0f, 1.0f);
    m_cone = std::make_unique<Cone>(kHeadRadius, kHeadHeight);
}

void StageMarkerRenderComponent::OnUpdate(uint64_t deltatime)
{
    const float dt = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    m_time += dt;
    if (m_shown) {
        m_popTime += dt;
        m_scale = PopCurve(m_popTime);
    }
    else {
        m_scale = std::max(0.0f, m_scale - dt / kHideSeconds);
    }
    // 強調中は速く弾む。
    m_bobPhase += dt * (m_emphasis ? 7.0f : 3.0f);
}

void StageMarkerRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;
    if (!m_box || !m_cone || m_scale <= 0.001f || ShadowMap::IsInPass()) {
        return;
    }
    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }
    const Vector3 base = owner->GetTransform().GetPosition();
    const float s = m_size * m_scale;
    const float bob = m_bob ? std::sin(m_bobPhase) * (m_emphasis ? 26.0f : 12.0f) * m_size : 0.0f;
    const float tipY = base.y + m_height + bob;
    const float spin = m_spin ? m_time * 1.2f : 0.0f;

    // 頭(下向きの円すい): 底面を上にして、先を tipY に置く。
    m_cone->SetSize(kHeadRadius * s, kHeadHeight * s, kHeadRadius * s);
    const Matrix4x4 headWorld = Matrix4x4::CreateRotationX(kPi) * Matrix4x4::CreateRotationY(spin)
        * Matrix4x4::CreateTranslation(base.x, tipY + kHeadHeight * s, base.z);
    m_cone->Draw(headWorld, m_color);

    // 棒: 頭の上。
    m_box->SetSize(kShaftWidth * s, kShaftHeight * s, kShaftWidth * s);
    const Matrix4x4 shaftWorld = Matrix4x4::CreateRotationY(spin)
        * Matrix4x4::CreateTranslation(base.x, tipY + (kHeadHeight + kShaftHeight * 0.5f) * s, base.z);
    m_box->Draw(shaftWorld, m_color);

    if (m_beam) {
        const float alpha = (m_emphasis ? 0.45f : 0.22f) * std::min(1.0f, m_scale);
        g_deferredBeams.push_back({ base, kBeamWidth * m_size, Color(m_color.x, m_color.y, m_color.z, alpha) });
    }
}

void StageMarkerRenderComponent::OnShutdown()
{
    m_box.reset();
    m_cone.reset();
}

void StageMarkerRenderComponent::DrawDeferredBeams()
{
    if (g_deferredBeams.empty()) {
        return;
    }
    Renderer::SetDepthReadOnly();
    Box beam(1.0f, 1.0f, 1.0f);
    for (const DeferredBeam& b : g_deferredBeams) {
        beam.SetSize(b.width, kBeamHeight, b.width);
        beam.Draw(Matrix4x4::CreateTranslation(b.base.x, b.base.y + kBeamHeight * 0.5f, b.base.z), b.color);
    }
    Renderer::SetDepthEnable(true);
    g_deferredBeams.clear();
}
