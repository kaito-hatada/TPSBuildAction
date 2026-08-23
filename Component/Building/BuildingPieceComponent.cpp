// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Building/BuildingPieceComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void BuildingPieceComponent::SetPlacement(const BuildingPiecePlacement& placement)
{
    m_placement = placement;
    SetSize(placement.size);

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    // Stairsは設置面に対してローカルZ+方向へ45度立ち上がるランプとして扱う。
    // ピッチを先に適用してからyawで向きを揃えることで、傾斜のまま4方向へ向けられる。
    const float pitch = (placement.type == BuildingType::Stairs) ? -PI * 0.25f : 0.0f;

    owner->GetTransform().SetPosition(placement.position);
    owner->GetTransform().SetRotation(Vector3(pitch, static_cast<float>(placement.yawQuarterTurns) * PI * 0.5f, 0.0f));
}

void BuildingPieceComponent::SetType(BuildingType type)
{
    m_placement.type = type;
}

void BuildingPieceComponent::SetSize(const Vector3& size)
{
    m_placement.size.x = std::max(1.0f, size.x);
    m_placement.size.y = std::max(1.0f, size.y);
    m_placement.size.z = std::max(1.0f, size.z);
    m_placement.gridSize = std::max(m_placement.size.x, m_placement.size.y);
    m_placement.wallThickness = m_placement.size.z;
}

void BuildingPieceComponent::SetColor(const Color& color)
{
    m_color = color;
}

void BuildingPieceComponent::SetPreview(bool preview)
{
    m_isPreview = preview;
}

void BuildingPieceComponent::SetWallCells(const std::array<bool, 9>& wallCells)
{
    m_placement.wallCells = wallCells;
}

void BuildingPieceComponent::ResetWallCells()
{
    m_placement.wallCells = {
        true, true, true,
        true, true, true,
        true, true, true
    };
}

void BuildingPieceComponent::SetEditOverlayVisible(bool visible)
{
    m_showEditOverlay = visible;
}

void BuildingPieceComponent::SetSelectedEditCells(const std::array<bool, 9>& selectedCells)
{
    m_selectedEditCells = selectedCells;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void BuildingPieceComponent::OnInitialize()
{
    m_box = std::make_unique<Box>(m_placement.size.x, m_placement.size.y, m_placement.size.z);
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void BuildingPieceComponent::OnUpdate(uint64_t deltatime)
{
    // 壁・床の仮ピースは今の段階では自動更新しない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void BuildingPieceComponent::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_box) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    if (!m_placement.isEditable) {
        // ステージ用のただの壁/Floor/Stairsは、3x3分割せず継ぎ目のない1つの箱として描画する。
        const Matrix4x4 ownerWorld = owner->GetTransform().GetWorldMatrix();

        // Stairsは45度傾けて描画するため、footprint(size.z)そのままだと斜面が短く見える。
        // 実際に描く箱の奥行きをcos45度分だけ伸ばし、footprint(判定用サイズ)は変えない。
        const float drawDepth = (m_placement.type == BuildingType::Stairs)
            ? m_placement.size.z / std::cos(PI * 0.25f)
            : m_placement.size.z;

        m_box->SetSize(
            std::max(1.0f, m_placement.size.x),
            std::max(1.0f, m_placement.size.y),
            std::max(1.0f, drawDepth));
        m_box->Draw(ownerWorld, m_color);
        return;
    }

    const float cellWidth = std::max(1.0f, m_placement.size.x / 3.0f);
    const float cellHeight = std::max(1.0f, m_placement.size.y / 3.0f);
    const float drawWidth = std::max(1.0f, cellWidth - 2.0f);
    const float drawHeight = std::max(1.0f, cellHeight - 2.0f);
    const float drawDepth = std::max(1.0f, m_placement.size.z);
    const Matrix4x4 ownerWorld = owner->GetTransform().GetWorldMatrix();

    for (int row = 0; row < 3; ++row) {
        for (int column = 0; column < 3; ++column) {
            const int cellIndex = row * 3 + column;
            if (!m_placement.wallCells[cellIndex]) {
                continue;
            }

            Color drawColor = m_color;
            if (m_showEditOverlay) {
                drawColor = m_selectedEditCells[cellIndex] ? m_selectedCellColor : m_editCellColor;
            }

            const float localX = (static_cast<float>(column) - 1.0f) * cellWidth;
            const float localY = (1.0f - static_cast<float>(row)) * cellHeight;
            const Matrix4x4 cellWorld =
                Matrix4x4::CreateTranslation(localX, localY, 0.0f) * ownerWorld;

            m_box->SetSize(drawWidth, drawHeight, drawDepth);
            m_box->Draw(cellWorld, drawColor);
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void BuildingPieceComponent::OnShutdown()
{
    m_box.reset();
}

