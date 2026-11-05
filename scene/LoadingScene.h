#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <chrono>
#include <cstdint>
#include <string>

#include "system/BuildConfig.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
#endif

#pragma endregion

// -----------------------------
//  任意のSceneから任意のSceneへ遷移する際に共通利用するロード画面。
//  LoadingScene自身は次に遷移するScene名をハードコードせず、
//  SetNextScene()またはRequestSceneChangeWithLoading()で外部から指定する。
//  (前の画面のフェードアウト) -> Fade In -> Loading(次Sceneの読み込み -> 最低表示時間に届くまで待つ)
//  -> Fade Out -> 読み込み済みのSceneへ切り替え、という順で進む。読み込み(次Sceneのinit)は
//  SceneManager::PrepareSceneで同一フレーム内に同期的に行われ、その間は描画が止まるので、
//  ロード画面(明るいまま)が残って見える。Fade Outは全部読み込み終えてから行う。
//  LoadingScene内の進捗表示は経過時間ベースの簡易表示とする
//  (無理に非同期ロード・詳細なAssetManager改修は行わない)。
// -----------------------------
class LoadingScene final : public SceneBase
{
public:
    LoadingScene() = default;
    ~LoadingScene() override = default;

    // -----------------------------
    //  次に遷移するScene名を指定する。
    // -----------------------------
    static void SetNextScene(const std::string& sceneName);

    // -----------------------------
    //  現在のSceneからLoadingSceneを経由して指定Sceneへ遷移する
    //  (ChangeSceneWithLoading相当)。Update中でも安全に呼べるよう、
    //  実際の切り替えはSceneManager::RequestSceneChangeの予約機構に委ねる。
    // -----------------------------
    static void RequestSceneChangeWithLoading(const std::string& nextSceneName);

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
    //  次Scene(GameScene等)の読み込みは、Loading状態の最低表示時間が経過した後に
    //  同一フレーム内で同期的に行う(SceneManager::PrepareScene)。読み込みの間は
    //  描画が止まるのでロード画面が残って見える。読み込み終えたらFade Outへ進む。
    // -----------------------------
    enum class LoadingState
    {
        FadeIn,
        Loading,
        FadeOut,
    };

    void UpdateAnimationTimers(float deltaSeconds);
    void DrawBackground() const;
    void DrawFadeOutOverlay() const;
    void DrawLoadingIcon(float centerX, float centerY) const;
    void DrawLoadingText(float centerX, float centerY) const;
    void DrawProgressBar(float centerX, float centerY) const;
    void DrawFadeInOverlay() const;
    float CalculateProgress() const;
    float GetRealElapsedSeconds() const;

#if GAME_ENABLE_DEBUG_UI
    void DrawDebugWindow();
#endif

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 次に遷移するScene名。LoadingScene自身は破棄・再生成されうるため、
    // 呼び出し側からの指定を失わないようstaticで保持する。
    static inline std::string s_nextSceneName = "GameScene";

    LoadingState m_state = LoadingState::FadeIn;

    // ロード画面の背景画像(Titleと同じ雰囲気の内装)。
    // 読み込みに失敗した時は従来の単色背景になる。
    SceneBackground m_background;

    // LoadingScene開始からの経過時間(秒)。状態遷移の判定は全てこの値の
    // 絶対しきい値で行い、フェーズごとにリセットしない。
    float m_elapsedTime = 0.0f;

    float m_iconRotationDegrees = 0.0f;
    float m_textDotTimer = 0.0f;
    int m_textDotCount = 0;

    // SceneManager::RequestSceneChangeが毎フレーム呼ばれないようにする印。
    bool m_transitionRequested = false;

    // ロード画面用パラメータ。コード内に散らさずここへまとめ、Debugビルドでは
    // ImGuiから調整できるようにする。
    // ロード画面を出してから、最低これだけは見せる(秒。2026-11-06 依頼者指定で 1 秒。読み込みの時間と重ねる)。
    float m_minimumDisplayTime = 1.0f;
    // ロード画面を出した時刻と、次のSceneを読み終えたか。
    std::chrono::steady_clock::time_point m_shownAt{};
    bool m_sceneLoaded = false;
    float m_fadeInDuration = 0.3f;
    float m_fadeOutDuration = 0.3f;
    float m_fadeOutElapsed = 0.0f;
    // 進捗100%の画面を描いた印(描いてから読み込む)。
    bool m_readyToPrepare = false;
    float m_iconRotationSpeedDegrees = 220.0f;

#if GAME_ENABLE_DEBUG_UI
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif

#pragma endregion
};

REGISTER_CLASS(LoadingScene)
