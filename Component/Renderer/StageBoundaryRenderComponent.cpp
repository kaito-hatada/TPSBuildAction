// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Renderer/StageBoundaryRenderComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"

#pragma endregion

namespace {

// 光らせてから消えるまでの秒数。
constexpr float kFlashSeconds = 1.2f;
// プレイヤーからこの距離(マス数)までの外周を出す。
constexpr float kShowDistanceCells = 1.5f;
// 板の高さ(足元の半マス下から、この段数ぶん上まで)。
constexpr float kPanelHeightCells = 2.0f;
// 外周の線から外側へずらす量。キャラの体が外周からはみ出す分より外に描き、
// 体に板が刺さって見えないようにする。
constexpr float kPanelOutset = 22.0f;
// 板・格子の色。
const Color kPanelColor(1.0f, 0.15f, 0.12f, 0.20f);
const Color kGridColor(1.0f, 0.28f, 0.22f, 0.85f);
// 格子の目(1マスを何分割するか)と、格子の線の太さ。
constexpr int kGridDivisions = 3;
constexpr float kGridBarWidth = 1.6f;

} // namespace

void StageBoundaryRenderComponent::Flash()
{
    m_flash = 1.0f;
}

void StageBoundaryRenderComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(1.0f, 1.0f, 1.0f);
}

void StageBoundaryRenderComponent::OnUpdate(uint64_t deltatime)
{
    const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
    m_flash = std::max(0.0f, m_flash - deltaSeconds / kFlashSeconds);
}

void StageBoundaryRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;
    if (m_flash <= 0.0f || !m_bounds || m_bounds->IsEmpty() || !m_target || !m_box) {
        return;
    }
    const Vector3 p = m_target->GetTransform().GetPosition();
    const float cell = m_bounds->GetCellSize();
    const float showDistance = cell * kShowDistanceCells;
    m_bounds->CollectEdgesNear(p.x, p.z, showDistance, m_edges);
    if (m_edges.empty()) {
        return;
    }

    const float bottom = p.y - cell * 0.5f;
    const float height = cell * kPanelHeightCells;

    // 向き(X 沿い / Z 沿い)に合わせた箱を置く。
    const auto drawBox = [this](const Vector3& center, float sizeAlong, float sizeY, float sizeAcross, bool alongX, const Color& color) {
        m_box->SetSize(alongX ? sizeAlong : sizeAcross, sizeY, alongX ? sizeAcross : sizeAlong);
        m_box->Draw(Matrix4x4::CreateTranslation(center), color);
    };

    for (const StageBounds::Edge& e : m_edges) {
        // 辺の中点からの距離で薄くする(ぶつかった所が一番濃い)。
        const Vector3 mid = (e.start + e.end) * 0.5f;
        const float dx = mid.x - p.x;
        const float dz = mid.z - p.z;
        const float distance = std::sqrt(dx * dx + dz * dz);
        const float fade = std::clamp(1.0f - distance / showDistance, 0.0f, 1.0f);
        const float alpha = m_flash * fade;
        if (alpha <= 0.01f) {
            continue;
        }

        const Vector3 outset = e.outward * kPanelOutset;
        const Vector3 a = e.start + outset;
        const Vector3 b = e.end + outset;
        const Vector3 along = b - a;
        const float length = along.Length();
        if (length <= 0.001f) {
            continue;
        }
        const bool alongX = std::abs(along.x) > std::abs(along.z);
        const Vector3 dir = along / length;

        // 半透明の赤い板。
        drawBox(Vector3((a.x + b.x) * 0.5f, bottom + height * 0.5f, (a.z + b.z) * 0.5f),
            length, height, 1.0f, alongX,
            Color(kPanelColor.x, kPanelColor.y, kPanelColor.z, kPanelColor.w * alpha));

        // 格子(縦の線・横の線)を細い箱で描く。板に埋もれないよう少しだけ内側に出す。
        const Color barColor(kGridColor.x, kGridColor.y, kGridColor.z, kGridColor.w * alpha);
        const Vector3 front = e.outward * -1.0f;
        const float step = cell / static_cast<float>(kGridDivisions);
        const int columns = std::max(1, static_cast<int>(std::round(length / step)));
        for (int i = 0; i <= columns; ++i) {
            const Vector3 base = a + dir * (length * static_cast<float>(i) / static_cast<float>(columns)) + front;
            drawBox(Vector3(base.x, bottom + height * 0.5f, base.z), kGridBarWidth, height, kGridBarWidth, alongX, barColor);
        }
        const int rows = std::max(1, static_cast<int>(std::round(height / step)));
        const Vector3 center = (a + b) * 0.5f + front;
        for (int j = 0; j <= rows; ++j) {
            const float y = bottom + height * static_cast<float>(j) / static_cast<float>(rows);
            drawBox(Vector3(center.x, y, center.z), length, kGridBarWidth, kGridBarWidth, alongX, barColor);
        }
    }
}

void StageBoundaryRenderComponent::OnShutdown()
{
    m_box.reset();
}
