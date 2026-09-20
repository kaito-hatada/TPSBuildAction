// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/StageClearScene.h"

#include <cstdio>

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/scenemanager.h"
#include "system/Sound/SoundManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

namespace {
// メニューと操作案内の文言。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
const char* const kMenuLabels[] = {
    "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\xBB\xE3\x83\xAC\xE3\x82\xAF\xE3\x83\x88\xE3\x81\xB8",  // ステージセレクトへ
    "\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\x88\xE3\x83\xAB\xE3\x81\xB8",  // タイトルへ
};

// W/S(または上下キー): 選択   Enter/Space: 決定
const char* const kHintText =
    "W/S: "
    "\xE9\x81\xB8\xE6\x8A\x9E" "   Enter/Space: "
    "\xE6\xB1\xBA\xE5\xAE\x9A";

// 全角の「！！」込みで見出しを表示する。
const char* const kHeadline = "StageClear\xEF\xBC\x81\xEF\xBC\x81";  // StageClear！！
}

// -----------------------------
//  static関数。
// -----------------------------
#pragma region static関数

void StageClearScene::SetClearTimeSeconds(float clearTimeSeconds)
{
    s_clearTimeSeconds = clearTimeSeconds;
}

#pragma endregion

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void StageClearScene::OnInit()
{
    m_selectedIndex = 0;

    // 背景画像(ロード画面と同じ内装を使い回す)。無い場合は従来の単色背景になる。
    m_background.Load("assets/texture/Loading_BG.png");

    // 表示する日本語をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
    for (const char* label : kMenuLabels) {
        ImGuiSystem::RequestHudGlyphs(label);
    }
    ImGuiSystem::RequestHudGlyphs(kHintText);
    ImGuiSystem::RequestHudGlyphs(kHeadline);

    SoundManager::PlaySE(SeId::UiSelect);
}

void StageClearScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    UpdateMenuInput();
}

void StageClearScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float centerX = screenWidth * 0.5f;

    DrawBackground();
    // 「真ん中よりちょい上」に見出し+クリアタイムを配置する。
    DrawClearText(centerX, screenHeight * 0.32f);
    DrawMenu(centerX, screenHeight * 0.64f);
    DrawKeyHints();
}

void StageClearScene::OnDispose()
{
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void StageClearScene::UpdateMenuInput()
{
    auto& input = CDirectInput::GetInstance();

    const int itemCount = static_cast<int>(MenuItem::Count);
    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W)) {
        m_selectedIndex = (m_selectedIndex + itemCount - 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S)) {
        m_selectedIndex = (m_selectedIndex + 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }

    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);
    if (!confirmPressed) {
        return;
    }

    SoundManager::PlaySE(SeId::UiSelect);

    switch (static_cast<MenuItem>(m_selectedIndex)) {
    // ステージ選択・タイトルは重い読み込みが無いため、ロード画面を挟まず直接切り替える。
    case MenuItem::StageSelect:
        SceneManager::RequestSceneChange("StageSelectScene");
        break;
    case MenuItem::Title:
        SceneManager::RequestSceneChange("TitleScene");
        break;
    default:
        break;
    }
}

void StageClearScene::DrawBackground() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    if (m_background.DrawCover(screenWidth, screenHeight)) {
        // 見出し・メニューを載せるので、Titleより濃いめの暗幕にする。
        SceneBackground::DrawScrim(screenWidth, screenHeight, 110, 165);
        return;
    }

    // 画像が無い場合は従来どおりの単色背景。
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        IM_COL32(16, 22, 18, 255));
}

void StageClearScene::DrawClearText(float centerX, float centerY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kHeadlineFontSize = 52.0f;
    const ImVec2 headlineSize = SceneText::Measure(kHeadlineFontSize, kHeadline);
    SceneText::Draw(
        drawList, kHeadlineFontSize,
        ImVec2(centerX - headlineSize.x * 0.5f, centerY - headlineSize.y * 0.5f),
        IM_COL32(150, 240, 170, 255),
        kHeadline, 180);

    char clearTimeText[64];
    std::snprintf(clearTimeText, sizeof(clearTimeText), "Clear Time: %.2f s", s_clearTimeSeconds);

    constexpr float kSubFontSize = 24.0f;
    const ImVec2 subSize = SceneText::Measure(kSubFontSize, clearTimeText);
    SceneText::Draw(
        drawList, kSubFontSize,
        ImVec2(centerX - subSize.x * 0.5f, centerY + headlineSize.y * 0.5f + 16.0f),
        IM_COL32(236, 240, 232, 255),
        clearTimeText, 170);
}

void StageClearScene::DrawMenu(float centerX, float menuCenterY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kItemFontSize = 24.0f;
    constexpr float kItemHeight = 44.0f;
    constexpr float kBoxWidth = 280.0f;
    const int itemCount = static_cast<int>(MenuItem::Count);
    const float boxHeight = kItemHeight * itemCount;

    const ImVec2 boxMin(centerX - kBoxWidth * 0.5f, menuCenterY - boxHeight * 0.5f);
    const ImVec2 boxMax(centerX + kBoxWidth * 0.5f, menuCenterY + boxHeight * 0.5f);

    drawList->AddRectFilled(boxMin, boxMax, IM_COL32(20, 30, 24, 220), 6.0f);
    drawList->AddRect(boxMin, boxMax, IM_COL32(150, 190, 160, 255), 6.0f, 0, 2.0f);

    for (int i = 0; i < itemCount; ++i) {
        const float itemTop = boxMin.y + kItemHeight * i;
        const bool isSelected = (i == m_selectedIndex);

        if (isSelected) {
            drawList->AddRectFilled(
                ImVec2(boxMin.x + 6.0f, itemTop + 4.0f),
                ImVec2(boxMax.x - 6.0f, itemTop + kItemHeight - 4.0f),
                IM_COL32(120, 255, 160, 90), 4.0f);
        }

        const ImU32 textColor = isSelected ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 210, 200, 255);
        const ImVec2 textSize = SceneText::Measure(kItemFontSize, kMenuLabels[i]);
        SceneText::Draw(
            drawList, kItemFontSize,
            ImVec2(centerX - textSize.x * 0.5f, itemTop + (kItemHeight - textSize.y) * 0.5f),
            textColor,
            kMenuLabels[i]);
    }
}

void StageClearScene::DrawKeyHints() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kHintFontSize = 19.0f;
    const ImVec2 textSize = SceneText::Measure(kHintFontSize, kHintText);

    constexpr float kMargin = 18.0f;
    const ImVec2 textPos(
        screenWidth - kMargin - textSize.x,
        screenHeight - kMargin - textSize.y);

    SceneText::Draw(drawList, kHintFontSize, textPos, IM_COL32(200, 214, 204, 255), kHintText, 150);
}

#pragma endregion
