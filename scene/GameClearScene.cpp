// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/GameClearScene.h"

#include <algorithm>
#include <cstdio>

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/SceneManager.h"
#include "system/Sound/SoundManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

namespace {
// メニューと操作案内の文言。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
const char* const kStageSelectLabel =
    "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\xBB\xE3\x83\xAC\xE3\x82\xAF\xE3\x83\x88\xE3\x81\xB8";  // ステージセレクトへ
const char* const kTitleLabel = "\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\x88\xE3\x83\xAB\xE3\x81\xB8";  // タイトルへ
// 「次のステージへ（チュートリアル2　建築）」の前半と括弧。
const char* const kNextStageLabel = reinterpret_cast<const char*>(u8"次のステージへ");
const char* const kNextStageOpen = reinterpret_cast<const char*>(u8"（");
const char* const kNextStageClose = reinterpret_cast<const char*>(u8"）");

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

void GameClearScene::SetClearTimeSeconds(float clearTimeSeconds)
{
    s_clearTimeSeconds = clearTimeSeconds;
}

#pragma endregion

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void GameClearScene::OnInit()
{
    m_selectedIndex = 0;
    BuildMenu();
#if GAME_ENABLE_DEBUG_UI
    m_autoNextFrameCount = 0;
#endif

    // 背景画像(ロード画面と同じ内装を使い回す)。無い場合は従来の単色背景になる。
    m_background.Load("assets/texture/Loading_BG.png");

    // 表示する日本語をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
    for (const std::string& label : m_menuLabels) {
        ImGuiSystem::RequestHudGlyphs(label.c_str());
    }
    ImGuiSystem::RequestHudGlyphs(kHintText);
    ImGuiSystem::RequestHudGlyphs(kHeadline);

    SoundManager::PlaySE(SeId::UiSelect);
}

void GameClearScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
#if GAME_ENABLE_DEBUG_UI
    // 自走検証(TPS_ENABLE_DEBUG_SCRIPT=1 かつ TPS_AUTO_NEXT_STAGE=1)の時だけ、少し待ってから
    // 「次のステージへ」を決定する。台本は GameScene の中でしか動かないため(普通の起動では動かない)。
    if (!m_menuItems.empty() && m_menuItems.front() == MenuItem::NextStage
        && CDirectInput::IsAutomationLaunch()) {
        char value[8]{};
        const DWORD length = GetEnvironmentVariableA("TPS_AUTO_NEXT_STAGE", value, sizeof(value));
        if (length == 1 && value[0] == '1' && ++m_autoNextFrameCount >= 30) {
            ConfirmMenuItem(MenuItem::NextStage);
            return;
        }
    }
#endif
    UpdateMenuInput();
}

void GameClearScene::OnDraw(uint64_t deltatime)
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

void GameClearScene::OnDispose()
{
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

// -----------------------------
//  メニューを組み立てる。クリアしたステージに「次」がある時(チュートリアル1〜3)だけ、
//  「次のステージへ（次のステージ名）」を一番上に足し、最初から選んだ状態にする(Enter 1回で進める)。
// -----------------------------
void GameClearScene::BuildMenu()
{
    m_menuItems.clear();
    m_menuLabels.clear();
    if (TryGetNextStageId(StageSelection::GetSelectedStageId(), m_nextStageId)) {
        m_menuItems.push_back(MenuItem::NextStage);
        m_menuLabels.push_back(std::string(kNextStageLabel) + kNextStageOpen
            + GetStageDisplayName(m_nextStageId) + kNextStageClose);
    }
    m_menuItems.push_back(MenuItem::StageSelect);
    m_menuLabels.push_back(kStageSelectLabel);
    m_menuItems.push_back(MenuItem::Title);
    m_menuLabels.push_back(kTitleLabel);
}

void GameClearScene::ConfirmMenuItem(MenuItem item)
{
    switch (item) {
    case MenuItem::NextStage:
        // ステージセレクトから始めた時と同じく、ロード画面を挟んで GameScene を始める。
        StageSelection::BeginNextStageFromClear(m_nextStageId);
        StageSelection::ClearStageEditorEditor();
        StageSelection::ClearStageEditerRuntime();
        LoadingScene::RequestSceneChangeWithLoading("GameScene");
        break;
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

void GameClearScene::UpdateMenuInput()
{
    auto& input = CDirectInput::GetInstance();

    const int itemCount = static_cast<int>(m_menuItems.size());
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
    if (m_selectedIndex >= 0 && m_selectedIndex < itemCount) {
        ConfirmMenuItem(m_menuItems[m_selectedIndex]);
    }
}

void GameClearScene::DrawBackground() const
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

void GameClearScene::DrawClearText(float centerX, float centerY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kHeadlineFontSize = 52.0f;
    const ImVec2 headlineSize = SceneText::Measure(kHeadlineFontSize, kHeadline);
    SceneText::Draw(
        drawList, kHeadlineFontSize,
        ImVec2(centerX - headlineSize.x * 0.5f, centerY - headlineSize.y * 0.5f),
        IM_COL32(150, 240, 170, 255),
        kHeadline, 180);

    // クリアタイムの表示はしない(依頼者の指示。値自体は SetClearTimeSeconds で
    // 受け取ったまま保持しておく)。
}

void GameClearScene::DrawMenu(float centerX, float menuCenterY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kItemFontSize = 24.0f;
    constexpr float kItemHeight = 44.0f;
    // 「次のステージへ（チュートリアル2　建築）」が入るよう、一番長い項目に合わせて枠を広げる。
    constexpr float kMinBoxWidth = 280.0f;
    constexpr float kBoxSidePadding = 48.0f;
    const int itemCount = static_cast<int>(m_menuItems.size());
    float boxWidth = kMinBoxWidth;
    for (const std::string& label : m_menuLabels) {
        boxWidth = std::max(boxWidth, SceneText::Measure(kItemFontSize, label.c_str()).x + kBoxSidePadding);
    }
    const float boxHeight = kItemHeight * itemCount;

    const ImVec2 boxMin(centerX - boxWidth * 0.5f, menuCenterY - boxHeight * 0.5f);
    const ImVec2 boxMax(centerX + boxWidth * 0.5f, menuCenterY + boxHeight * 0.5f);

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
        const char* label = m_menuLabels[i].c_str();
        const ImVec2 textSize = SceneText::Measure(kItemFontSize, label);
        SceneText::Draw(
            drawList, kItemFontSize,
            ImVec2(centerX - textSize.x * 0.5f, itemTop + (kItemHeight - textSize.y) * 0.5f),
            textColor,
            label);
    }
}

void GameClearScene::DrawKeyHints() const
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
