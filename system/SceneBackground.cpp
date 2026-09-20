// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "system/SceneBackground.h"

#include <algorithm>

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
