// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/StageSelectScene.h"

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/GameSettings.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/SceneManager.h"
#include "system/Sound/SoundManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

namespace {
// 情報パネルのラベルと操作案内。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
const char* const kHighScoreLabel = "\xE3\x83\x8F\xE3\x82\xA4\xE3\x82\xB9\xE3\x82\xB3\xE3\x82\xA2";  // ハイスコア
const char* const kClearTimeLabel = "\xE3\x82\xAF\xE3\x83\xAA\xE3\x82\xA2\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\xA0";  // クリアタイム

// W/S: 選択   Enter/Space: 決定   Esc: 戻る
// ゲームモード(難易度)の見出しと、操作案内に足す文言。
const char* const kDifficultyLabel = "\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x89";
const char* const kDifficultyHint = "\x20\x20\x20\x41\x2f\x44\x3a\x20\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x89";

const char* const kHintText =
    "W/S: "
    "\xE9\x81\xB8\xE6\x8A\x9E" "   Enter/Space: "
    "\xE6\xB1\xBA\xE5\xAE\x9A" "   Esc: "
    "\xE6\x88\xBB\xE3\x82\x8B";
}

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void StageSelectScene::OnInit()
{
    m_selectedIndex = 0;
    StageSelection::SetSelectedStageId(StageId::Tutorial);

    // SELECT1: チュートリアルステージ。ハイスコア/クリアタイムはまだ
    // スコア計算を実装していないため、値は空のまま(隣に表示するための空間だけ確保)。
    m_stages[0] = StageEntry{
        "\xE3\x83\x81\xE3\x83\xA5\xE3\x83\xBC\xE3\x83\x88\xE3\x83\xAA\xE3\x82\xA2\xE3\x83\xAB\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8",  // チュートリアルステージ
        true,
        StageId::Tutorial,
        "\xE5\xA3\x81\xE5\xBB\xBA\xE7\xAF\x89\xE3\x82\x92\xE4\xBD\xBF\xE3\x81\xA3\xE3\x81\x9F\xE3\x83\x81\xE3\x83\xA5\xE3\x83\xBC\xE3\x83\x88\xE3\x83\xAA\xE3\x82\xA2\xE3\x83\xAB\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x81\xA7\xE3\x81\x99\xE3\x80\x82",  // 壁建築を使ったチュートリアルステージです。
        "",
        ""
    };

    // SELECT2: 応用ステージ。チュートリアルの次に遊ぶので、すぐ下に並べる。
    m_stages[1] = StageEntry{
        reinterpret_cast<const char*>(u8"ステージ1"),
        true,
        StageId::Stage1,
        reinterpret_cast<const char*>(u8"チュートリアルで学んだ操作を組み合わせて進むステージです。"),
        "",
        ""
    };

    // SELECT3: 最初に作ったチュートリアル(4ゾーン)。資料の Before/After 撮影用に残す。
    m_stages[2] = StageEntry{
        reinterpret_cast<const char*>(u8"プロトタイプステージ"),
        true,
        StageId::Prototype,
        reinterpret_cast<const char*>(u8"最初に作ったチュートリアルです。"),
        "",
        ""
    };

    // SELECT4: 建築・編集確認用。制限時間とGoalを持たず、地面だけで自由に検証する。
    m_stages[3] = StageEntry{
        "\xE3\x83\x95\xE3\x83\xAA\xE3\x83\xBC\xE3\x83\x93\xE3\x83\xAB\xE3\x83\x89\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8",  // フリービルドステージ
        true,
        StageId::FreeBuild,
        "No time limit. Ground-only stage for build/edit checks.",
        "None",
        "No Limit"
    };

    // SELECT5: 未実装枠。一覧・情報ともに"None"を表示するだけにする。
    for (int i = 4; i < kStageCount; ++i) {
        m_stages[i] = StageEntry{
            "NONE",
            false,
            StageId::Tutorial,
            "None",
            "None",
            "None"
        };
    }

    // 背景画像(ロード画面と同じ内装を使い回す)。無い場合は従来の単色背景になる。
    m_background.Load("assets/texture/Loading_BG.png");

    // 表示する日本語をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
    ImGuiSystem::RequestHudGlyphs(kHighScoreLabel);
    ImGuiSystem::RequestHudGlyphs(kClearTimeLabel);
    ImGuiSystem::RequestHudGlyphs(kHintText);
    ImGuiSystem::RequestHudGlyphs(kDifficultyLabel);
    ImGuiSystem::RequestHudGlyphs(kDifficultyHint);
    for (int i = 0; i < static_cast<int>(GameDifficulty::Count); ++i) {
        ImGuiSystem::RequestHudGlyphs(GetDifficultyDisplayName(static_cast<GameDifficulty>(i)));
    }
    for (const StageEntry& stage : m_stages) {
        ImGuiSystem::RequestHudGlyphs(stage.listLabel.c_str());
        ImGuiSystem::RequestHudGlyphs(stage.description.c_str());
    }
}

void StageSelectScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    UpdateSelectionInput();
}

void StageSelectScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    if (m_background.DrawCover(screenWidth, screenHeight)) {
        // 一覧・情報パネルを載せるので、Titleより濃いめの暗幕にする。
        SceneBackground::DrawScrim(screenWidth, screenHeight, 110, 165);
    }
    else {
        // 画像が無い場合は従来どおりの単色背景。
        ImGui::GetForegroundDrawList()->AddRectFilled(
            ImVec2(0.0f, 0.0f),
            ImVec2(screenWidth, screenHeight),
            IM_COL32(18, 22, 34, 255));
    }

    DrawTitleText(screenWidth * 0.5f);

    const float panelTop = screenHeight * 0.22f;
    const float panelHeight = screenHeight * 0.58f;

    const float listPanelX = screenWidth * 0.07f;
    const float listPanelWidth = screenWidth * 0.36f;
    DrawStageListPanel(listPanelX, panelTop, listPanelWidth, panelHeight);

    const float infoPanelX = listPanelX + listPanelWidth + screenWidth * 0.04f;
    const float infoPanelWidth = screenWidth * 0.93f - infoPanelX;
    DrawStageInfoPanel(infoPanelX, panelTop, infoPanelWidth, panelHeight);

    DrawKeyHints();
}

void StageSelectScene::OnDispose()
{
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void StageSelectScene::UpdateSelectionInput()
{
    auto& input = CDirectInput::GetInstance();

    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W)) {
        m_selectedIndex = (m_selectedIndex + kStageCount - 1) % kStageCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S)) {
        m_selectedIndex = (m_selectedIndex + 1) % kStageCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }

    // A/D でゲームモード(難易度)を切り替える。選んだ内容は GameSettings.txt へ保存する。
    auto& settings = GameSettings::GetInstance();
    const int difficultyCount = static_cast<int>(GameDifficulty::Count);
    int difficultyIndex = static_cast<int>(settings.GetDifficulty());
    if (input.CheckKeyBufferTrigger(DIK_A) || input.CheckKeyBufferTrigger(DIK_LEFT)) {
        difficultyIndex = (difficultyIndex + difficultyCount - 1) % difficultyCount;
        settings.SetDifficulty(static_cast<GameDifficulty>(difficultyIndex));
        settings.Save();
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_D) || input.CheckKeyBufferTrigger(DIK_RIGHT)) {
        difficultyIndex = (difficultyIndex + 1) % difficultyCount;
        settings.SetDifficulty(static_cast<GameDifficulty>(difficultyIndex));
        settings.Save();
        SoundManager::PlaySE(SeId::UiSelect);
    }

    if (input.CheckKeyBufferTrigger(DIK_ESCAPE)) {
        SoundManager::PlaySE(SeId::UiSelect);
        // タイトルは重い読み込みが無いため、ロード画面を挟まず直接切り替える。
        SceneManager::RequestSceneChange("TitleScene");
        return;
    }

    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);
    if (!confirmPressed) {
        return;
    }

    // NONE枠(未実装)は選択しても何も起きない。
    if (!m_stages[m_selectedIndex].hasStage) {
        return;
    }

    SoundManager::PlaySE(SeId::UiSelect);
    StageSelection::SetSelectedStageId(m_stages[m_selectedIndex].stageId);
    // 起動時(Debug/Develop)にエディタのフラグが立ったままだと GameScene がエディタとして開くため、
    // タイトルからの本編の流れでは必ず通常プレイとして始める。
    StageSelection::ClearStageEditorEditor();
    StageSelection::ClearStageEditerRuntime();
    // GameScene はモデル・ステージの読み込みが重いため、ここだけロード画面を挟む。
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

void StageSelectScene::DrawTitleText(float centerX) const
{
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kTitleFontSize = 40.0f;
    const char* title = "StageSelect";
    const ImVec2 titleSize = SceneText::Measure(kTitleFontSize, title);
    SceneText::Draw(
        drawList, kTitleFontSize,
        ImVec2(centerX - titleSize.x * 0.5f, screenHeight * 0.08f),
        IM_COL32(246, 240, 228, 255),
        title, 170);
}

void StageSelectScene::DrawStageListPanel(float panelX, float panelY, float panelWidth, float panelHeight) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    const ImVec2 panelMin(panelX, panelY);
    const ImVec2 panelMax(panelX + panelWidth, panelY + panelHeight);

    // 一覧全体を囲うフレーム。
    drawList->AddRectFilled(panelMin, panelMax, IM_COL32(20, 24, 40, 220), 6.0f);
    drawList->AddRect(panelMin, panelMax, IM_COL32(150, 160, 190, 255), 6.0f, 0, 2.0f);

    constexpr float kItemFontSize = 22.0f;
    constexpr float kLeftPadding = 24.0f;
    const float rowHeight = panelHeight / static_cast<float>(kStageCount);

    for (int i = 0; i < kStageCount; ++i) {
        const StageEntry& stage = m_stages[i];
        const float rowTop = panelMin.y + rowHeight * i;
        const bool isSelected = (i == m_selectedIndex);

        if (isSelected) {
            drawList->AddRectFilled(
                ImVec2(panelMin.x + 6.0f, rowTop + 4.0f),
                ImVec2(panelMax.x - 6.0f, rowTop + rowHeight - 4.0f),
                IM_COL32(120, 190, 255, 90), 4.0f);
        }

        ImU32 textColor = IM_COL32(190, 194, 205, 255);
        if (isSelected) {
            textColor = IM_COL32(255, 255, 255, 255);
        }
        else if (!stage.hasStage) {
            textColor = IM_COL32(120, 124, 136, 255);
        }

        const ImVec2 textSize = SceneText::Measure(kItemFontSize, stage.listLabel.c_str());
        SceneText::Draw(
            drawList, kItemFontSize,
            ImVec2(panelMin.x + kLeftPadding, rowTop + (rowHeight - textSize.y) * 0.5f),
            textColor,
            stage.listLabel.c_str());
    }
}

void StageSelectScene::DrawStageInfoPanel(float panelX, float panelY, float panelWidth, float panelHeight) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    const ImVec2 panelMin(panelX, panelY);
    const ImVec2 panelMax(panelX + panelWidth, panelY + panelHeight);

    // 情報側にも一覧と同じフレームを付ける。
    drawList->AddRectFilled(panelMin, panelMax, IM_COL32(20, 24, 40, 220), 6.0f);
    drawList->AddRect(panelMin, panelMax, IM_COL32(150, 160, 190, 255), 6.0f, 0, 2.0f);

    const StageEntry& stage = m_stages[m_selectedIndex];

    constexpr float kLabelFontSize = 22.0f;
    constexpr float kLeftPadding = 28.0f;
    // ラベルの隣に実際の値(ハイスコア/クリアタイム)を配置するための空間。
    constexpr float kValueColumnOffset = 200.0f;
    constexpr float kRowSpacing = 44.0f;

    const float highScoreY = panelMin.y + 28.0f;
    const float clearTimeY = highScoreY + kRowSpacing;

    SceneText::Draw(
        drawList, kLabelFontSize,
        ImVec2(panelMin.x + kLeftPadding, highScoreY),
        IM_COL32(210, 214, 224, 255),
        kHighScoreLabel);
    SceneText::Draw(
        drawList, kLabelFontSize,
        ImVec2(panelMin.x + kLeftPadding + kValueColumnOffset, highScoreY),
        IM_COL32(235, 238, 245, 255),
        stage.highScoreValueText.c_str());

    SceneText::Draw(
        drawList, kLabelFontSize,
        ImVec2(panelMin.x + kLeftPadding, clearTimeY),
        IM_COL32(210, 214, 224, 255),
        kClearTimeLabel);
    SceneText::Draw(
        drawList, kLabelFontSize,
        ImVec2(panelMin.x + kLeftPadding + kValueColumnOffset, clearTimeY),
        IM_COL32(235, 238, 245, 255),
        stage.clearTimeValueText.c_str());

    // 説明文はハイスコア/クリアタイムの下に配置する。
    constexpr float kDescriptionFontSize = 19.0f;
    const float descriptionY = clearTimeY + kRowSpacing + 20.0f;
    SceneText::Draw(
        drawList, kDescriptionFontSize,
        ImVec2(panelMin.x + kLeftPadding, descriptionY),
        IM_COL32(200, 204, 214, 255),
        stage.description.c_str());
}

void StageSelectScene::DrawKeyHints() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kHintFontSize = 19.0f;
    const std::string hintText = std::string(kHintText) + kDifficultyHint;
    const ImVec2 textSize = SceneText::Measure(kHintFontSize, hintText.c_str());

    constexpr float kMargin = 18.0f;
    const ImVec2 textPos(
        screenWidth - kMargin - textSize.x,
        screenHeight - kMargin - textSize.y);

    SceneText::Draw(drawList, kHintFontSize, textPos, IM_COL32(190, 194, 206, 255), hintText.c_str(), 150);

    // 今のゲームモード(難易度)。左下に出す。
    const GameDifficulty difficulty = GameSettings::GetInstance().GetDifficulty();
    std::string modeText = std::string(kDifficultyLabel) + ": " + GetDifficultyDisplayName(difficulty);
    const ImVec2 modeSize = SceneText::Measure(kHintFontSize, modeText.c_str());
    SceneText::Draw(drawList, kHintFontSize,
        ImVec2(kMargin, screenHeight - kMargin - modeSize.y),
        IM_COL32(242, 204, 38, 255), modeText.c_str(), 170);
}

#pragma endregion
