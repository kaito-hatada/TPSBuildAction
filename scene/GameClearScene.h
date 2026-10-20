#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>
#include <vector>

#include "scene/StageSelection.h"
#include "system/BuildConfig.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#pragma endregion

// -----------------------------
//  Goal到達によるステージクリア画面。GameSceneからSceneManager経由で
//  遷移してくる、本編の正式なScene。「StageClear！！」の見出しとクリアタイムを
//  表示し、StageSelectScene/TitleSceneのどちらへ戻るかをカーソルで選ばせる
//  (GameOverSceneと違い、選択肢を持つためTitleSceneのメニューと同じ
//  カーソル選択パターンを使う)。
// -----------------------------
class GameClearScene final : public SceneBase
{
public:
    GameClearScene() = default;
    ~GameClearScene() override = default;

    // -----------------------------
    //  GameScene側でGoal到達時に計測したクリアタイム(秒)を、Scene遷移をまたいで
    //  渡すためのstatic設定関数(LoadingScene::s_nextSceneNameと同じ、
    //  Scene間で値を引き継ぐための既存パターン)。EnterGameState内、
    //  RequestSceneChangeWithLoadingの直前に呼び出す想定。
    // -----------------------------
    static void SetClearTimeSeconds(float clearTimeSeconds);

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

    enum class MenuItem
    {
        NextStage,   // 次のステージへ(チュートリアル1 → 2 → 3 → ステージ1。次がある時だけ出す)
        StageSelect,
        Title,
        Count
    };

    void BuildMenu();
    void ConfirmMenuItem(MenuItem item);
    void UpdateMenuInput();
    void DrawBackground() const;
    void DrawClearText(float centerX, float centerY) const;
    void DrawMenu(float centerX, float menuCenterY) const;
    // -----------------------------
    //  画面右下に操作キー(カーソル移動・決定)の案内を表示する。
    // -----------------------------
    void DrawKeyHints() const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // GameScene側から引き継いだクリアタイム(秒)。Scene再生成をまたいで
    // 失われないようstaticで保持する(LoadingScene::s_nextSceneNameと同じ理由)。
    static inline float s_clearTimeSeconds = 0.0f;

    int m_selectedIndex = 0;

    // 今出しているメニュー(上から順)。次のステージがある時は「次のステージへ」が一番上に来る。
    std::vector<MenuItem> m_menuItems;
    std::vector<std::string> m_menuLabels;
    StageId m_nextStageId = StageId::Tutorial;

#if GAME_ENABLE_DEBUG_UI
    // 自走検証(TPS_AUTO_NEXT_STAGE=1)で「次のステージへ」を自動で決定するまでのフレーム数。
    int m_autoNextFrameCount = 0;
#endif

    // 背景画像(ロード画面と同じ内装)。読み込みに失敗した時は従来の単色背景になる。
    SceneBackground m_background;

#pragma endregion
};

REGISTER_CLASS(GameClearScene)
