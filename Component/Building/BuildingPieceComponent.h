#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <algorithm>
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

// -----------------------------
//  ピースに貼るテクスチャの種類。素材は2枚(ステージ素材1枚 / 建築素材1枚)だけを
//  使い回し、壁・床・階段のどれもこの2枚から選ぶ。
//   Auto  … isEditable で決める(編集できる壁/床=建築素材、それ以外=ステージ素材)
//   Stage … ステージ素材(Stage_Common.png)
//   Build … 建築素材(Build_Wood.png)。通常プレイで Player が置いた階段/床もこれ
// -----------------------------
enum class BuildingMaterialKind
{
    Auto,
    Stage,
    Build,
};

// -----------------------------
//  配置プレビューの見た目。
//   Placeable … 置いた時のテクスチャ + 半透明の水色
//   Blocked   … テクスチャ無しの赤い板(カーソルの先に同じ種類のピースが無い時)
//   Hint      … 練習場の「ここに置こう」の目印(テクスチャ + 半透明の黄色。ゆっくり明るさが変わる)
// -----------------------------
enum class BuildingPreviewStyle
{
    Placeable,
    Blocked,
    Hint,
};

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
    // 貼るテクスチャの種類。通常プレイで Player が置いた Plain Floor/Stairs は
    // isEditable=false だが建築素材にしたいため、生成側から Build を指定する。
    void SetMaterialKind(BuildingMaterialKind kind);
    // 通常プレイでプレイヤーが置いたピースか。やり直しで消し、Apply To Stage では保存しない。
    void SetPlayerPlaced(bool playerPlaced) { m_isPlayerPlaced = playerPlaced; }
    bool IsPlayerPlaced() const { return m_isPlayerPlaced; }
    // プレビューの見た目(置ける=テクスチャ+水色 / 置けない=赤い板)。
    void SetPreviewStyle(BuildingPreviewStyle style);
    // 建築を構えている時、カーソルが当たっている同じ種類のピースを赤く見せる。
    void SetAimed(bool aimed);
    bool IsAimed() const { return m_isAimed; }
    // プレビュー・狙っている時以外に、テクスチャの上へ混ぜる色(a=混ぜる割合。0で無着色)。
    // 迫る壁の板(危険色)と、その縁の注意色の帯で使う。
    void SetTint(const Color& tint) { m_customTint = tint; }
    // 自分で光る板として描く(タイトルの字の穴の後ろ。TexturedBoxDrawParams の glow)。編集できないピースだけ。2026-12-07
    void SetGlowPanel(uint32_t openMask5x5, const Color& coreColor, const Color& edgeColor, float edgeWidth)
    {
        m_glowPanel = true;
        m_glowOpenMask = openMask5x5;
        m_glowCoreColor = coreColor;
        m_glowEdgeColor = edgeColor;
        m_glowEdgeWidth = edgeWidth;
    }
    void SetGlowColors(const Color& coreColor, const Color& edgeColor) { m_glowCoreColor = coreColor; m_glowEdgeColor = edgeColor; }
    void SetPreview(bool preview);
    void SetWallCells(const std::array<bool, 9>& wallCells);
    void ResetWallCells();
    void SetFloorCells(const std::array<bool, 4>& floorCells);
    void ResetFloorCells();
    void SetEditOverlayVisible(bool visible);
    void SetSelectedEditCells(const std::array<bool, 9>& selectedCells);
    // 使えない形を選んだ時に、そのマスを赤く点滅させる(docs/編集の見直し_仕様書.md §3.3)。
    void FlashDeniedEditCells(const std::array<bool, 9>& cells);
    // 迫る壁の板を止めた時に、ピース全体を黄色く2回点滅させる(docs/迫る壁の見本と1枚化_仕様書.md §2.3)。
    void FlashStopHighlight();
    // 秒数を決めて黄色く光らせる(練習で壊す相手を見せる。2026-12-07)。
    void FlashStopHighlight(float seconds) { m_stopFlashSeconds = std::max(m_stopFlashSeconds, seconds); }
    // 光らせ続ける(点滅の向きをそろえたまま残りの秒数を足す。練習で壊す相手を壊すまで見せる)。
    void KeepStopHighlight() { if (m_stopFlashSeconds < 0.5f) { m_stopFlashSeconds += 0.8f; } }
    // 砲台の弾が当たった(docs/砲台_仕様書.md §3)。当たるたびに赤く光り、2発目からひびの色を濃くする。
    // 当たった数を返す(壊すかどうかは呼ぶ側が決める)。
    int AddShotHit();
    int GetShotHits() const { return m_shotHits; }
    // 練習場の「ここを開けよう」のマスを黄色く見せる(編集していない時も。docs/練習場と編集の直し_仕様書.md §3)。
    void SetHintCells(const std::array<bool, 9>& cells, bool active);
    bool IsHintActive() const { return m_hintActive; }
    // 黄色く光っている残り時間(秒)。自走検証の確認用。
    float GetStopFlashSeconds() const { return m_stopFlashSeconds; }
    // リスポーンゾーンの目印(紫の枠・緑の復活地点)を描くか。StageEditer の SceneView を描く間だけ true
    // (GameView・通常のゲーム画面では描かない)。Release では目印自体を描かない。
    static void SetRespawnZoneOverlayVisible(bool visible);
    // 半透明(ガラス)の壁は、ほかの物を全部描いた後にまとめて描く(OnDraw では予約だけする)。
    // 先に描くと、後から描く向こう側の物にガラスの色が掛からないため。
    static void DrawDeferredGlass();
    // 建築のプレビューも最後にまとめて薄く描く(奥行きを書かないので、後ろの目印やピースが透けて見える)。
    static void DrawDeferredPreviews();
    // ガラスの濃さ(0〜1)。見た目の比較用。
    static void SetGlassAlpha(float alpha);
    static float GetGlassAlpha();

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
    bool CastsShadow() const override { return !m_isPreview && !m_placement.isGlass; }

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
    BuildingMaterialKind m_materialKind = BuildingMaterialKind::Auto;
    BuildingPreviewStyle m_previewStyle = BuildingPreviewStyle::Blocked;
    Color m_customTint = Color(0.0f, 0.0f, 0.0f, 0.0f);
    bool m_glowPanel = false;
    uint32_t m_glowOpenMask = 0;
    Color m_glowCoreColor = Color(1.0f, 1.0f, 1.0f, 1.0f);
    Color m_glowEdgeColor = Color(0.4f, 0.85f, 1.0f, 1.0f);
    float m_glowEdgeWidth = 0.2f;
    bool m_isAimed = false;
    bool m_isPlayerPlaced = false;
    bool m_isPreview = false;
    bool m_showEditOverlay = false;
    std::array<bool, 9> m_selectedEditCells = {
        false, false, false,
        false, false, false,
        false, false, false
    };
    // 使えない形の点滅(残り秒数と、点滅させるマス)。
    std::array<bool, 9> m_deniedEditCells{};
    float m_deniedFlashSeconds = 0.0f;
    float m_stopFlashSeconds = 0.0f;
    // 砲台の弾が当たった数と、当たった時の赤い光の残り秒数。
    int m_shotHits = 0;
    float m_shotFlashSeconds = 0.0f;
    // 練習場の目印(開けるマス)と、明るさの揺れの時間。
    std::array<bool, 9> m_hintCells{};
    bool m_hintActive = false;
    float m_hintPulse = 0.0f;

#pragma endregion
};
