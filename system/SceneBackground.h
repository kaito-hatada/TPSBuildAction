#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <algorithm>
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

// ---- 操作の案内(キーボードの文字 / コントローラーのボタンの絵) ----
// 11/10 依頼者指摘: タイトル・ステージセレクト・クリア画面の案内がキーボードのままだったため、共通の部品にした。
// コントローラーを最後に使っている時(usePad)は、ボタンの絵 + 文。そうでなければ「キー: 文」の文字。
struct HintItem
{
    const char* pad;        // ボタンの名前("A" "B" "X" "Y" "LB" "RB" "LT" "RT" "Menu" "View" "DPad")。nullptr なら絵なし
    const char* key;        // キーボードの表記("W/S" "Enter/Space" など)
    const char* label;      // 動詞("選択" "決定" など)
    const char* padLabel;   // コントローラーの時だけ違う文にしたい時(nullptr なら label)
};
float MeasureHintRow(float fontSize, const HintItem* items, int count, bool usePad);
// position = 左上。alpha = 0〜255(クリア画面のフェード用)。
void DrawHintRow(ImDrawList* drawList, float fontSize, const ImVec2& position, ImU32 color,
                 const HintItem* items, int count, bool usePad, int shadowAlpha = 0, int alpha = 255);
}

// 文字の後ろに敷く帯(クリア画面の帯と同じ紺色)。斜めに切った形にして、左右に黄色の差し色を入れる。
// center = 文字の中心、textSize = 文字の大きさ、fontPx = 文字の高さ(余白と差し色の太さの基準)。
inline void DrawHudTextPlate(ImDrawList* drawList, const ImVec2& center, const ImVec2& textSize, float fontPx, float alpha,
    ImU32 accentRgb = IM_COL32(245, 200, 40, 0))
{
    const float halfW = textSize.x * 0.5f + fontPx * 0.6f;
    const float halfH = textSize.y * 0.5f + fontPx * 0.14f;
    const float slant = halfH * 0.45f;
    const float bar = std::max(2.0f, fontPx * 0.12f);
    const float a = std::clamp(alpha, 0.0f, 1.0f);
    const auto quad = [&](float x0, float x1, ImU32 color) {
        // x0〜x1 の範囲を、上を右へ・下を左へずらして斜めにする。
        drawList->AddQuadFilled(ImVec2(x0 + slant, center.y - halfH), ImVec2(x1 + slant, center.y - halfH),
            ImVec2(x1 - slant, center.y + halfH), ImVec2(x0 - slant, center.y + halfH), color);
    };
    const ImU32 accent = (accentRgb & ~IM_COL32_A_MASK) | (static_cast<ImU32>(255.0f * a) << IM_COL32_A_SHIFT);
    quad(center.x - halfW, center.x + halfW, IM_COL32(16, 22, 38, static_cast<int>(225.0f * a)));
    quad(center.x - halfW - bar * 1.6f, center.x - halfW - bar * 0.6f, accent);
    quad(center.x + halfW + bar * 0.6f, center.x + halfW + bar * 1.0f, accent);
}
