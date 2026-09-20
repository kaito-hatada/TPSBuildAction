#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <string>

#include "system/CTexture.h"

#pragma endregion

// -----------------------------
//  Title / Loading など2D主体のSceneで使う背景画像の共通処理。
//  読み込んだテクスチャをImGuiのDrawListへ「画面全体を覆う(cover)」形で
//  描き、その上に文字を読みやすくするための暗幕を重ねる。
//  読み込みに失敗した場合は描画関数がfalseを返すので、呼び出し側は
//  従来の単色背景へそのまま戻せる(画像が無くても起動できる)。
// -----------------------------
class SceneBackground
{
public:
    // -----------------------------
    //  背景画像を読み込む。失敗しても例外は投げず、以後IsReady()がfalseになる。
    // -----------------------------
    bool Load(const std::string& filePath);

    bool IsReady() const { return m_ready; }

    // -----------------------------
    //  画面全体へ背景画像を描く。縦横比は保ったまま、足りない側を
    //  はみ出させて切り抜く(画像が引き伸ばされない)。
    //  未読み込みの場合は何も描かずfalseを返す。
    // -----------------------------
    bool DrawCover(float screenWidth, float screenHeight) const;

    // -----------------------------
    //  背景の上に重ねる暗幕。上端と下端で濃さを変えられる。
    //  文字やメニューの視認性を確保するために使う。
    // -----------------------------
    static void DrawScrim(float screenWidth, float screenHeight, int topAlpha, int bottomAlpha);

private:
    CTexture m_texture;
    bool m_ready = false;

    // const な描画関数から参照するため、読み込み時に控えておく。
    float m_textureWidth = 0.0f;
    float m_textureHeight = 0.0f;
};
