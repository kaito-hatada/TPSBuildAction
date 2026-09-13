// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/GameOverScene.h"

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/Scene/scenemanager.h"
#include "system/Sound/SoundManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void GameOverScene::OnInit()
{
    m_transitionRequested = false;
    SoundManager::PlaySE(SeId::UiSelect);
}

void GameOverScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    UpdateInput();
}

void GameOverScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float centerX = screenWidth * 0.5f;
    const float centerY = screenHeight * 0.46f;

    DrawBackground();
    DrawGameOverText(centerX, centerY);
    DrawKeyHints();
}

void GameOverScene::OnDispose()
{
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void GameOverScene::UpdateInput()
{
    if (m_transitionRequested) {
        return;
    }

    auto& input = CDirectInput::GetInstance();
    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);
    if (!confirmPressed) {
        return;
    }

    m_transitionRequested = true;
    SoundManager::PlaySE(SeId::UiSelect);
    // ステージ選択へ戻す(タイトル/ステージセレクト/ゲームシーンという
    // 既存のScene構成に沿い、そこから再度ゲームシーンへ挑戦してもらう)。
    // ステージ選択は重い読み込みが無いため、ロード画面を挟まず直接切り替える。
    SceneManager::RequestSceneChange("StageSelectScene");
}

void GameOverScene::DrawBackground() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        IM_COL32(24, 14, 16, 255));
}

void GameOverScene::DrawGameOverText(float centerX, float centerY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();

    constexpr float kHeadlineFontSize = 52.0f;
    const char* headline = "GAME OVER";
    const ImVec2 headlineSize = font->CalcTextSizeA(kHeadlineFontSize, 10000.0f, 0.0f, headline);
    drawList->AddText(
        font, kHeadlineFontSize,
        ImVec2(centerX - headlineSize.x * 0.5f, centerY - headlineSize.y * 0.5f),
        IM_COL32(235, 120, 120, 255),
        headline);

    constexpr float kSubFontSize = 20.0f;
    const char* subline = "Time's up";
    const ImVec2 subSize = font->CalcTextSizeA(kSubFontSize, 10000.0f, 0.0f, subline);
    drawList->AddText(
        font, kSubFontSize,
        ImVec2(centerX - subSize.x * 0.5f, centerY + headlineSize.y * 0.5f + 14.0f),
        IM_COL32(200, 190, 190, 255),
        subline);
}

void GameOverScene::DrawKeyHints() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    const char* hintText = "Enter/Space: Back to Stage Select";

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const ImVec2 textSize = ImGui::CalcTextSize(hintText);

    constexpr float kMargin = 18.0f;
    const ImVec2 textPos(
        screenWidth - kMargin - textSize.x,
        screenHeight - kMargin - textSize.y);

    drawList->AddText(textPos, IM_COL32(210, 200, 200, 255), hintText);
}

#pragma endregion
