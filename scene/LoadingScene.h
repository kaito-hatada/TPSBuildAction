#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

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
//  (前の画面のフェードアウト) -> Fade In -> Loading(最低表示時間待ち) -> Fade Out
//  -> 実際のScene切り替え、という順で進む。実ロードそのものはSceneManagerが
//  次Sceneを生成する瞬間(SceneManager::RequestSceneChange経由のChangeSceneNow)に
//  同一フレーム内で同期的にまとめて行われ、その間は新しいフレームが描画されない。
//  真っ黒なフレームのまま重い初期化がブロックすると固まって見えるので、Fade Outで
//  暗くするのは背景だけにして、LOADINGの文字と進捗は残す。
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
    //  次Scene(GameScene等)への実際の切り替え(SceneManager::RequestSceneChange)
    //  は、Loading状態の最低表示時間が経過した瞬間に同一フレーム内で同期的に
    //  行われる(ChangeSceneNowが即座に重いinit()を呼ぶため)。真っ黒なフレームの
    //  まま重い初期化がブロックすると「読み込み中に画面が暗転して固まる」ように
    //  見えるので、Fade Outでは背景だけを暗くし、切り替え直前のフレームにも
    //  Loading表示(文字・アイコン・進捗バー)を残す。
    // -----------------------------
    enum class LoadingState
    {
        FadeIn,
        Loading,
        FadeOut,
    };

    void UpdateAnimationTimers(float deltaSeconds);
    void DrawBackground() const;
    void DrawTitle() const;
    void DrawFadeOutOverlay() const;
    void DrawLoadingIcon(float centerX, float centerY) const;
    void DrawLoadingText(float centerX, float centerY) const;
    void DrawProgressBar(float centerX, float centerY) const;
    void DrawFadeInOverlay() const;
    float CalculateProgress() const;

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
    float m_minimumDisplayTime = 1.5f;
    float m_fadeInDuration = 0.3f;
    float m_fadeOutDuration = 0.3f;
    float m_iconRotationSpeedDegrees = 220.0f;

#if GAME_ENABLE_DEBUG_UI
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif

#pragma endregion
};

REGISTER_CLASS(LoadingScene)
