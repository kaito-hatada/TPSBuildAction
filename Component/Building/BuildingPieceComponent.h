#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>
#include <cstdint>
#include <memory>

#include "Component/Core/Component.h"
#include "GameObject/Building/BuildingTypes.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class Box;

#pragma endregion

class BuildingPieceComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    BuildingPieceComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~BuildingPieceComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetPlacement(const BuildingPiecePlacement& placement);
    void SetType(BuildingType type);
    void SetSize(const Vector3& size);
    void SetColor(const Color& color);
    void SetPreview(bool preview);
    void SetWallCells(const std::array<bool, 9>& wallCells);
    void ResetWallCells();
    void SetFloorCells(const std::array<bool, 4>& floorCells);
    void ResetFloorCells();
    void SetEditOverlayVisible(bool visible);
    void SetSelectedEditCells(const std::array<bool, 9>& selectedCells);
    // リスポーンゾーンの目印(紫の枠・緑の復活地点)を描くか。StageEditer の SceneView を描く間だけ true
    // (GameView・通常のゲーム画面では描かない)。Release では目印自体を描かない。
    static void SetRespawnZoneOverlayVisible(bool visible);

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    BuildingType GetType() const { return m_placement.type; }
    const Vector3& GetSize() const { return m_placement.size; }
    const Color& GetColor() const { return m_color; }
    const BuildingPiecePlacement& GetPlacement() const { return m_placement; }
    const std::array<bool, 9>& GetWallCells() const { return m_placement.wallCells; }
    const std::array<bool, 4>& GetFloorCells() const { return m_placement.floorCells; }
    bool IsPreview() const { return m_isPreview; }

    // プレビュー(半透明の仮表示)は影を落とさない。壁・床・階段・編集壁は落とす。
    bool CastsShadow() const override { return !m_isPreview; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

#pragma endregion

private:

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 現段階では壁・床とも既存Boxプリミティブで仮表示する。
    std::unique_ptr<Box> m_box;

    // 配置後の判定にも使う建築ピース情報。
    BuildingPiecePlacement m_placement;

    // 配置済み/プレビューで色を変えられるようComponent側で保持する。
    Color m_color = Color(0.45f, 0.65f, 0.95f, 1.0f);
    // 編集モード中、各セルは水色(未選択)/選択色(なぞった箇所はうすい灰色)を白枠で囲って表示する。
    Color m_editCellColor = Color(0.35f, 0.80f, 0.95f, 0.90f);
    Color m_selectedCellColor = Color(0.80f, 0.80f, 0.80f, 0.90f);
    Color m_editBorderColor = Color(1.0f, 1.0f, 1.0f, 1.0f);
    bool m_isPreview = false;
    bool m_showEditOverlay = false;
    std::array<bool, 9> m_selectedEditCells = {
        false, false, false,
        false, false, false,
        false, false, false
    };

#pragma endregion
};
