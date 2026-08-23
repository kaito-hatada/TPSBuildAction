// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Building/BuildingGridRenderComponent.h"

#include <algorithm>

#include "system/C3DShape.h"
#include "system/LineDrawer.h"

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void BuildingGridRenderComponent::SetVisible(bool visible)
{
    m_visible = visible;
}

void BuildingGridRenderComponent::SetSpacing(float spacing)
{
    m_spacing = std::max(1.0f, spacing);
}

void BuildingGridRenderComponent::SetHalfLineCount(int halfLineCount)
{
    m_halfLineCount = std::max(1, halfLineCount);
}

void BuildingGridRenderComponent::SetVerticalCellCount(int verticalCellCount)
{
    m_verticalCellCount = std::max(1, verticalCellCount);
}

void BuildingGridRenderComponent::SetGroundY(float groundY)
{
    m_groundY = groundY;
}

void BuildingGridRenderComponent::SetColor(const Color& color)
{
    m_color = color;
}

void BuildingGridRenderComponent::SetLineWidth(float lineWidth)
{
    m_lineWidth = std::max(0.1f, lineWidth);
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void BuildingGridRenderComponent::OnInitialize()
{
    m_lineSegment = std::make_unique<Segment>(
        Vector3(0.0f, 0.0f, 0.0f),
        Vector3(1.0f, 0.0f, 0.0f));
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void BuildingGridRenderComponent::OnUpdate(uint64_t deltatime)
{
    // グリッドは表示補助なので、自動更新は持たない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void BuildingGridRenderComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_visible) {
        return;
    }

    const float extent = static_cast<float>(m_halfLineCount) * m_spacing;
    const float verticalLength = static_cast<float>(m_verticalCellCount) * m_spacing;
    const float lineWidth = std::max(0.0005f, m_lineWidth);

    if (!m_lineSegment) {
        return;
    }

    SetLineWidth(lineWidth);
    auto drawGridLine = [this](const Vector3& start, const Vector3& end) {
        Vector3 direction = end - start;
        const float length = direction.Length();
        if (length <= 0.0001f) {
            return;
        }

        LineDrawerDraw(length, start, direction, m_color);
        };

    for (int yIndex = 0; yIndex <= m_verticalCellCount; ++yIndex) {
        const float y = m_groundY + static_cast<float>(yIndex) * m_spacing;

        for (int index = -m_halfLineCount; index <= m_halfLineCount; ++index) {
            const float offset = static_cast<float>(index) * m_spacing;

            drawGridLine(
                Vector3(-extent, y, offset),
                Vector3(extent, y, offset));
            drawGridLine(
                Vector3(offset, y, -extent),
                Vector3(offset, y, extent));
        }
    }

    for (int xIndex = -m_halfLineCount; xIndex <= m_halfLineCount; ++xIndex) {
        const float x = static_cast<float>(xIndex) * m_spacing;
        for (int zIndex = -m_halfLineCount; zIndex <= m_halfLineCount; ++zIndex) {
            const bool isPerimeter =
                xIndex == -m_halfLineCount
                || xIndex == m_halfLineCount
                || zIndex == -m_halfLineCount
                || zIndex == m_halfLineCount;
            if (!isPerimeter) {
                continue;
            }

            const float z = static_cast<float>(zIndex) * m_spacing;
            drawGridLine(
                Vector3(x, m_groundY, z),
                Vector3(x, m_groundY + verticalLength, z));
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void BuildingGridRenderComponent::OnShutdown()
{
    m_lineSegment.reset();
}

