#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>
#include <cstdint>
#include <string>

#include "system/BuildConfig.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"
#include "scene/StageSelection.h"
#include "system/imgui/imgui.h"

#pragma endregion

// -----------------------------
//  タイトル画面の「ゲーム開始」から遷移するステージ選択画面。
//  左側にステージ一覧(フレーム枠)、右側にカーソルが指しているステージの
//  情報(ハイスコア/クリアタイム/説明、フレーム枠)を表示する。
//  並びは「チュートリアル1〜3」「ステージ1」「プロトタイプステージ」「フリービルドステージ」。
//  チュートリアル2・3 は、1〜3 を一度通しでクリアするまで鍵が掛かって選べない。
// -----------------------------
class StageSelectScene final : public SceneBase
{
public:
    StageSelectScene() = default;
    ~StageSelectScene() override = default;

protected:

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInit() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnDispose() override;

#pragma endregion

private:

// -----------------------------
//  内部状態と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

    // -----------------------------
    //  1ステージ分の一覧表示・情報パネル表示用データ。
    //  ハイスコア/クリアタイムはまだスコア計算を実装していないため文字列のみ持ち、
    //  実体ステージは空文字(値を置くための空間だけ確保)、未実装枠は"None"にする。
    // -----------------------------
    struct StageEntry
    {
        std::string listLabel;
        bool hasStage = false;
        StageId stageId = StageId::Tutorial;
        std::string description;
        std::string highScoreValueText;
        std::string clearTimeValueText;
    };

    static constexpr int kStageCount = 6;

    void UpdateSelectionInput();
    void DrawTitleText(float centerX) const;
    void DrawStageListPanel(float panelX, float panelY, float panelWidth, float panelHeight) const;
    void DrawStageInfoPanel(float panelX, float panelY, float panelWidth, float panelHeight) const;
    // まだ選べないステージ(1〜3 を通しでクリアする前のチュートリアル2・3)の横に出す鍵の印。
    static void DrawLockIcon(ImDrawList* drawList, const ImVec2& center, ImU32 color);
    // -----------------------------
    //  画面右下に操作キー(カーソル移動・決定・戻る)の案内を表示する。
    // -----------------------------
    void DrawKeyHints() const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    std::array<StageEntry, kStageCount> m_stages;
    int m_selectedIndex = 0;

    // 背景画像(ロード画面と同じ内装)。読み込みに失敗した時は従来の単色背景になる。
    SceneBackground m_background;

#pragma endregion
};

REGISTER_CLASS(StageSelectScene)
