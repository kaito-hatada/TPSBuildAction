// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "system/SceneBackground.h"

#include <algorithm>

#include "system/ImGuiSystem.h"
#include "system/imgui/imgui.h"

#pragma endregion

// -----------------------------
//  読み込み。
// -----------------------------
bool SceneBackground::Load(const std::string& filePath)
{
    m_ready = m_texture.Load(filePath);
    if (!m_ready) {
        m_textureWidth = 0.0f;
        m_textureHeight = 0.0f;
        return false;
    }

    m_textureWidth = static_cast<float>(m_texture.GetWidth());
    m_textureHeight = static_cast<float>(m_texture.GetHeight());

    // サイズが取れない画像は描画時に0除算になるため未読み込み扱いにする。
    if (m_textureWidth <= 0.0f || m_textureHeight <= 0.0f) {
        m_ready = false;
    }
    return m_ready;
}

// -----------------------------
//  画面全体を覆う描画(cover)。
// -----------------------------
bool SceneBackground::DrawCover(float screenWidth, float screenHeight) const
{
    if (!m_ready || screenWidth <= 0.0f || screenHeight <= 0.0f) {
        return false;
    }

    ID3D11ShaderResourceView* srv = m_texture.GetSRV();
    if (srv == nullptr) {
        return false;
    }

    // 画面と画像の縦横比の差を、UV側を切り詰めることで吸収する
    // (画像を引き伸ばさず、はみ出した部分だけを捨てる)。
    const float screenAspect = screenWidth / screenHeight;
    const float textureAspect = m_textureWidth / m_textureHeight;

    ImVec2 uvMin(0.0f, 0.0f);
    ImVec2 uvMax(1.0f, 1.0f);
    if (textureAspect > screenAspect) {
        // 画像の方が横長 -> 左右を切る。
        const float visible = std::clamp(screenAspect / textureAspect, 0.0f, 1.0f);
        const float margin = (1.0f - visible) * 0.5f;
        uvMin.x = margin;
        uvMax.x = 1.0f - margin;
    }
    else if (textureAspect < screenAspect) {
        // 画像の方が縦長 -> 上下を切る。
        const float visible = std::clamp(textureAspect / screenAspect, 0.0f, 1.0f);
        const float margin = (1.0f - visible) * 0.5f;
        uvMin.y = margin;
        uvMax.y = 1.0f - margin;
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddImage(
        static_cast<ImTextureID>(srv),
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        uvMin,
        uvMax,
        IM_COL32(255, 255, 255, 255));
    return true;
}

// -----------------------------
//  文字を読みやすくするための暗幕。
// -----------------------------
void SceneBackground::DrawScrim(float screenWidth, float screenHeight, int topAlpha, int bottomAlpha)
{
    const int top = std::clamp(topAlpha, 0, 255);
    const int bottom = std::clamp(bottomAlpha, 0, 255);
    if (top <= 0 && bottom <= 0) {
        return;
    }

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilledMultiColor(
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        IM_COL32(0, 0, 0, top),
        IM_COL32(0, 0, 0, top),
        IM_COL32(0, 0, 0, bottom),
        IM_COL32(0, 0, 0, bottom));
}

// -----------------------------
//  文字描画(にじみ防止)。
// -----------------------------
namespace SceneText
{
namespace {
// 文字列に日本語(ASCII外)が含まれるか。
bool ContainsNonAscii(const char* text)
{
    for (const char* p = text; p != nullptr && *p != '\0'; ++p) {
        if (static_cast<unsigned char>(*p) >= 0x80) {
            return true;
        }
    }
    return false;
}
}

ImFont* PickFont(float desiredSize, const char* text)
{
#if GAME_ENABLE_IMGUI
    // 小さい順。日本語を焼いてあるのは Large まで(Title/Display は英数字と
    // RequestHudGlyphs で頼まれた字のみ)。
    static const ImGuiSystem::HudFont kOrder[] = {
        ImGuiSystem::HudFont::Small,
        ImGuiSystem::HudFont::Body,
        ImGuiSystem::HudFont::Large,
        ImGuiSystem::HudFont::Title,
        ImGuiSystem::HudFont::Display,
    };
    constexpr int kJapaneseCount = 3;   // Small / Body / Large
    constexpr int kAllCount = 5;

    const int count = ContainsNonAscii(text) ? kJapaneseCount : kAllCount;
    ImFont* largest = nullptr;
    for (int i = 0; i < count; ++i) {
        ImFont* font = ImGuiSystem::GetHudFont(kOrder[i]);
        if (font == nullptr) {
            continue;
        }
        largest = font;
        // 要求サイズ以上で一番小さいもの(= 縮小して描けるもの)を選ぶ。
        if (font->FontSize >= desiredSize) {
            return font;
        }
    }
    if (largest != nullptr) {
        return largest;
    }
#else
    (void)desiredSize;
    (void)text;
#endif
    return ImGui::GetFont();
}

ImVec2 Measure(float desiredSize, const char* text)
{
    ImFont* font = PickFont(desiredSize, text);
    return font->CalcTextSizeA(desiredSize, 10000.0f, 0.0f, text);
}

void Draw(ImDrawList* drawList, float desiredSize, const ImVec2& position, ImU32 color,
          const char* text, int shadowAlpha)
{
    if (drawList == nullptr || text == nullptr) {
        return;
    }

    ImFont* font = PickFont(desiredSize, text);
    if (shadowAlpha > 0) {
        // 影の量は文字の大きさに合わせる(小さい字に太い影が付かないように)。
        const float offset = std::max(1.0f, desiredSize * 0.055f);
        drawList->AddText(
            font, desiredSize,
            ImVec2(position.x + offset, position.y + offset),
            IM_COL32(0, 0, 0, std::clamp(shadowAlpha, 0, 255)),
            text);
    }
    drawList->AddText(font, desiredSize, position, color, text);
}

// -----------------------------
//  操作の案内(HintItem)。コントローラーのボタンはコードで描く(絵のファイルは使わない)。
// -----------------------------
namespace {
constexpr float kHintGlyphScale = 1.45f;   // ボタンの高さ = 文字の大きさ × この値
constexpr float kHintGap = 28.0f;          // 項目と項目の間
constexpr float kHintGlyphGap = 7.0f;      // 絵と文の間

bool IsRoundPadButton(const std::string& name)
{
    return name == "A" || name == "B" || name == "X" || name == "Y";
}

float PadGlyphWidth(float fontSize, const std::string& name)
{
    const float h = fontSize * kHintGlyphScale;
    if (IsRoundPadButton(name) || name == "DPad") {
        return h;
    }
    return std::max(h * 1.25f, Measure(fontSize * 0.8f, name.c_str()).x + h * 0.7f);
}

void DrawPadGlyph(ImDrawList* drawList, float fontSize, const ImVec2& p0, const std::string& name, int alpha)
{
    const auto a = [alpha](int v) { return static_cast<ImU32>(std::clamp(v * alpha / 255, 0, 255)); };
    const float h = fontSize * kHintGlyphScale;
    const float w = PadGlyphWidth(fontSize, name);
    const ImU32 dark = IM_COL32(28, 30, 38, a(255));
    const ImU32 edge = IM_COL32(235, 238, 245, a(255));
    const ImVec2 center(p0.x + w * 0.5f, p0.y + h * 0.5f);
    const float thick = std::max(1.0f, h * 0.06f);
    if (IsRoundPadButton(name)) {
        // A = 緑 / B = 赤 / X = 青 / Y = 黄(ゲーム中の札と同じ色)。
        ImU32 letter = IM_COL32(110, 200, 80, a(255));
        if (name == "B") letter = IM_COL32(235, 75, 65, a(255));
        if (name == "X") letter = IM_COL32(70, 145, 240, a(255));
        if (name == "Y") letter = IM_COL32(245, 200, 40, a(255));
        drawList->AddCircleFilled(center, h * 0.5f, dark, 32);
        drawList->AddCircle(center, h * 0.5f - 0.5f, edge, 32, thick);
        const ImVec2 ts = Measure(fontSize * 0.85f, name.c_str());
        Draw(drawList, fontSize * 0.85f, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), letter, name.c_str());
        return;
    }
    const ImVec2 p1(p0.x + w, p0.y + h);
    if (name == "DPad") {
        drawList->AddRectFilled(p0, p1, dark, h * 0.2f);
        const float arm = h * 0.36f;
        const float t = h * 0.14f;
        drawList->AddRectFilled(ImVec2(center.x - t, center.y - arm), ImVec2(center.x + t, center.y + arm), edge, 1.5f);
        drawList->AddRectFilled(ImVec2(center.x - arm, center.y - t), ImVec2(center.x + arm, center.y + t), edge, 1.5f);
        return;
    }
    // 肩・トリガーは上の角を大きく丸める。
    const bool shoulder = (name == "LB" || name == "RB" || name == "LT" || name == "RT");
    const float round = shoulder ? h * 0.36f : h * 0.2f;
    const ImDrawFlags flags = shoulder ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll;
    const bool trigger = (name == "LT" || name == "RT");
    drawList->AddRectFilled(p0, p1, trigger ? IM_COL32(58, 62, 74, a(255)) : dark, round, flags);
    drawList->AddRect(p0, p1, edge, round, flags, thick);
    const ImVec2 ts = Measure(fontSize * 0.8f, name.c_str());
    Draw(drawList, fontSize * 0.8f, ImVec2(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f), IM_COL32(255, 255, 255, a(255)), name.c_str());
}

std::string KeyboardHintText(const HintItem* items, int count)
{
    std::string text;
    for (int i = 0; i < count; ++i) {
        if (i > 0) text += "   ";
        text += items[i].key;
        text += ": ";
        text += items[i].label;
    }
    return text;
}
}

float MeasureHintRow(float fontSize, const HintItem* items, int count, bool usePad)
{
    if (!usePad) {
        return Measure(fontSize, KeyboardHintText(items, count).c_str()).x;
    }
    float width = 0.0f;
    for (int i = 0; i < count; ++i) {
        if (i > 0) width += kHintGap;
        const char* label = items[i].padLabel ? items[i].padLabel : items[i].label;
        if (items[i].pad) width += PadGlyphWidth(fontSize, items[i].pad) + kHintGlyphGap;
        width += Measure(fontSize, label).x;
    }
    return width;
}

void DrawHintRow(ImDrawList* drawList, float fontSize, const ImVec2& position, ImU32 color,
                 const HintItem* items, int count, bool usePad, int shadowAlpha, int alpha)
{
    const int a = std::clamp(alpha, 0, 255);
    const ImU32 faded = (color & 0x00FFFFFF) | (static_cast<ImU32>((((color >> IM_COL32_A_SHIFT) & 0xFF) * a) / 255) << IM_COL32_A_SHIFT);
    const int shadow = std::clamp(shadowAlpha * a / 255, 0, 255);
    if (!usePad) {
        Draw(drawList, fontSize, position, faded, KeyboardHintText(items, count).c_str(), shadow);
        return;
    }
    const float glyphH = fontSize * kHintGlyphScale;
    float x = position.x;
    for (int i = 0; i < count; ++i) {
        if (i > 0) x += kHintGap;
        const char* label = items[i].padLabel ? items[i].padLabel : items[i].label;
        const ImVec2 textSize = Measure(fontSize, label);
        const float rowH = std::max(glyphH, textSize.y);
        if (items[i].pad) {
            DrawPadGlyph(drawList, fontSize, ImVec2(x, position.y + (rowH - glyphH) * 0.5f), items[i].pad, a);
            x += PadGlyphWidth(fontSize, items[i].pad) + kHintGlyphGap;
        }
        Draw(drawList, fontSize, ImVec2(x, position.y + (rowH - textSize.y) * 0.5f), faded, label, shadow);
        x += textSize.x;
    }
}
}
