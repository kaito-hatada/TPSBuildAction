#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "system/BuildConfig.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#pragma endregion

// -----------------------------
//  制限時間切れ(0秒)、またはステージ落下によるGame Over画面。
//  GameSceneからSceneManager経由で遷移してくる、本編の正式なScene。
//  Enter/SpaceでStageSelectSceneへ戻る(同じステージへ再挑戦する場合も、
//  一旦ここでステージ選択へ戻す方が「タイトル/ステージセレクト/ゲームシーン」
//  という既存のScene構成に沿う)。
// -----------------------------
class GameOverScene final : public SceneBase
{
public:
    GameOverScene() = default;
    ~GameOverScene() override = default;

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

    void UpdateInput();
    void DrawBackground() const;
    void DrawGameOverText(float centerX, float centerY) const;
    void DrawKeyHints() const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // Update中にSceneManager::RequestSceneChangeを複数回呼ばないための印。
    bool m_transitionRequested = false;

#pragma endregion
};

REGISTER_CLASS(GameOverScene)
