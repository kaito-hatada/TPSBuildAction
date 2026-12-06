#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "scene/Title/TitleBuildShow.h"
#include "scene/Title/TitleParticles.h"
#include "scene/Title/TitleWordWall.h"
#include "system/BuildConfig.h"
#include "system/renderer.h"
#include "system/SceneBackground.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#pragma endregion

// -----------------------------
//  タイトル画面(Release・審査会モードは起動してすぐこの画面)。
//  ゲーム名「Reach The Builzon」(2026-12-07 依頼者決定)。
//  ① 壁を左から右へ並べる → ② 編集で開けた穴だけでタイトル名を書く → ③ 完成の光(TitleWordWall)
//  → ④ 道を作り、扉を開けて、キャラがゴールへ走る → 道が崩れる(TitleBuildShow) → 文字の壁も崩れて ① へ戻る。
//  光の粒(TitleParticles)。止まらずにくり返す。docs/タイトル画面_仕様書.md §7
//  メニューは「ゲームをはじめる」「ゲームをおわる」(選んでいる方に点滅する印)。はじめるでStageSelectSceneへ、
//  おわるでアプリケーションを終了する(閉じるボタンと同じ経路)。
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

    // 演出の段階(① 〜 ③ → ④ → 文字の壁が崩れる → ① へ)。
    enum class ShowPhase
    {
        Word,       // ① 〜 ③ タイトル名を建築と編集で出す
        Road,       // ④ 道を作って走る
        Collapse,   // 文字の壁が崩れる
    };

    TitleWordWall m_wordWall;     // ① 〜 ③ タイトル名の板
    TitleBuildShow m_show;        // ④ 道の演出
    TitleParticles m_particles;   // 光の粒
    uint32_t m_random = 0x2545F491u;
    ShowPhase m_phase = ShowPhase::Word;
    float m_menuClock = 0.0f;     // 選んでいる方の印を点滅させる時計

    // タイトルの間だけ光(太陽の向き・まわりの明るさ)を変える。抜ける時に戻す。
    LIGHT m_savedLight{};
    bool m_lightSaved = false;

#pragma endregion
};

REGISTER_CLASS(TitleScene)
