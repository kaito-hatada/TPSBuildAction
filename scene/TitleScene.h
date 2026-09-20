#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "system/BuildConfig.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#pragma endregion

// -----------------------------
//  ゲーム起動後、LoadingSceneの次に表示するタイトル画面。
//  「TPSBuildAction」タイトルと「ゲーム開始」「ゲーム終了」の
//  カーソル選択メニューのみを持つ。ゲーム開始でStageSelectSceneへ、
//  ゲーム終了でアプリケーションを終了する(閉じるボタンと同じ経路)。
// -----------------------------
class TitleScene final : public SceneBase
{
public:
    TitleScene() = default;
    ~TitleScene() override = default;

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
        StartGame,
        QuitGame,
        Count
    };

    void UpdateMenuInput();
    void DrawBackground() const;
    void DrawTitleText(float centerX, float titleCenterY) const;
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

    int m_selectedIndex = 0;

    // タイトル画面の背景画像。読み込みに失敗した時は従来の単色背景になる。
    SceneBackground m_background;

#pragma endregion
};

REGISTER_CLASS(TitleScene)
