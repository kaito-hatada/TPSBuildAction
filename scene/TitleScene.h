#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "scene/Title/TitleBuildShow.h"
#include "scene/Title/TitleLogo.h"
#include "scene/Title/TitleParticles.h"
#include "system/BuildConfig.h"
#include "system/renderer.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#pragma endregion

// -----------------------------
//  タイトル画面(Release・審査会モードは起動してすぐこの画面)。
//  ゲーム名「LOVE & PIECE ― Reach the Builzon ―」(2026-12-04 依頼者決定)。
//  後ろは 3D の「組み上がって崩れる道」(TitleBuildShow)、手前はピースで組み上がるロゴ(TitleLogo)、
//  光の粒(TitleParticles)。止まらずにくり返す。docs/タイトル画面_仕様書.md
//  メニューは「ゲーム開始」「ゲーム終了」。ゲーム開始でStageSelectSceneへ、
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
    void OnDrawAfterGameObjects(uint64_t deltatime) override;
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
    void UpdateShow(float dt);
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

    TitleBuildShow m_show;        // 後ろの 3D の演出
    TitleLogo m_logo;             // ロゴ
    TitleParticles m_particles;   // 光の粒
    uint32_t m_random = 0x2545F491u;
    bool m_logoScattered = false; // この周でロゴをばらけさせたか

    // タイトルの間だけ光(太陽の向き・まわりの明るさ)を変える。抜ける時に戻す。
    LIGHT m_savedLight{};
    bool m_lightSaved = false;

#pragma endregion
};

REGISTER_CLASS(TitleScene)
