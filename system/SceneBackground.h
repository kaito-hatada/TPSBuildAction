#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <string>

#include "system/CTexture.h"
#include "system/imgui/imgui.h"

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

// -----------------------------
//  Title / Loading / StageSelect / StageClear の文字描画。
//  既定フォント(18px)を拡大して描くと字がにじむため、ImGuiSystem が
//  「表示サイズそのまま」で焼いてあるHUDフォントのうち、要求サイズ以上の
//  一番小さいものを選んで縮小描画する(拡大しない)。
//  日本語を含む文字列は日本語を焼いてあるフォント(Small/Body/Large)から選ぶ。
// -----------------------------
namespace SceneText
{
// 文字列の描画に使うフォントを選ぶ。焼いたフォントが無ければ既定フォントを返す。
ImFont* PickFont(float desiredSize, const char* text);

// PickFont で選んだフォントを使って desiredSize で測る。
ImVec2 Measure(float desiredSize, const char* text);

// PickFont で選んだフォントを使って描く。shadowAlpha>0 なら先に影を敷く。
void Draw(ImDrawList* drawList, float desiredSize, const ImVec2& position, ImU32 color,
          const char* text, int shadowAlpha = 0);
}
