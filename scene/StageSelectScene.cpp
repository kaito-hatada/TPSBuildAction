// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/StageSelectScene.h"

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/GamepadInput.h"
#include "system/GameSettings.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/SceneManager.h"
#include "system/Sound/SoundManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

namespace {
const char* u8s(const char8_t* text) { return reinterpret_cast<const char*>(text); }
}

namespace {
// 情報パネルのラベルと操作案内。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
const char* const kHighScoreLabel = "\xE3\x83\x8F\xE3\x82\xA4\xE3\x82\xB9\xE3\x82\xB3\xE3\x82\xA2";  // ハイスコア
const char* const kClearTimeLabel = "\xE3\x82\xAF\xE3\x83\xAA\xE3\x82\xA2\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\xA0";  // クリアタイム

// W/S: 選択   Enter/Space: 決定   Esc: 戻る
// ゲームモード(難易度)の見出しと、操作案内に足す文言。
const char* const kDifficultyLabel = "\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x89";
const char* const kDifficultyHint = "\x20\x20\x20\x41\x2f\x44\x3a\x20\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x89";
// まだ選べないチュートリアル(2・3)を選んでいる時に出す文。
const char* const kLockedMessage = reinterpret_cast<const char*>(u8"チュートリアル1 から順に遊ぶと選べるようになります");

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
    SceneManager::BeginFadeIn();
    m_selectedIndex = 0;
    StageSelection::SetSelectedStageId(StageId::Tutorial1);

    // SELECT1〜3: チュートリアル(移動・建築・編集)。初めて遊ぶ時は 1 からだけ選べ、
    // 1 をクリアしたら 2、2 をクリアしたら 3 へ続けて進む(docs/チュートリアル3分割_仕様書.md)。
    // ハイスコア/クリアタイムはまだスコア計算を実装していないため、値は空のまま(隣に表示するための空間だけ確保)。
    // 説明文は各チュートリアルの最初に出す文と同じ(文は仮。実機確認の時に依頼者が確認する)。
    m_stages[0] = StageEntry{
        GetStageDisplayName(StageId::Tutorial1),
        true,
        StageId::Tutorial1,
        reinterpret_cast<const char*>(u8"走る・跳ぶ・ダッシュでゴールを目指せ！！"),
        "",
        ""
    };
    m_stages[1] = StageEntry{
        GetStageDisplayName(StageId::Tutorial2),
        true,
        StageId::Tutorial2,
        reinterpret_cast<const char*>(u8"壁・床・階段を置いて道を作れ！！"),
        "",
        ""
    };
    m_stages[2] = StageEntry{
        GetStageDisplayName(StageId::Tutorial3),
        true,
        StageId::Tutorial3,
        reinterpret_cast<const char*>(u8"壁と床を編集して通り道を開けろ！！"),
        "",
        ""
    };

    // SELECT4: 応用ステージ。チュートリアル3 の次に遊ぶので、すぐ下に並べる。
    m_stages[3] = StageEntry{
        GetStageDisplayName(StageId::Stage1),
        true,
        StageId::Stage1,
        reinterpret_cast<const char*>(u8"チュートリアルで学んだ操作を組み合わせて進むステージです。"),
        "",
        ""
    };

    // SELECT5: 最初に作ったチュートリアル(4ゾーン)。資料の Before/After 撮影用に残す。
    m_stages[4] = StageEntry{
        GetStageDisplayName(StageId::Prototype),
        true,
        StageId::Prototype,
        reinterpret_cast<const char*>(u8"最初に作ったチュートリアルです。"),
        "",
        ""
    };

    // SELECT6: 建築・編集確認用。制限時間とGoalを持たず、地面だけで自由に検証する。
    m_stages[5] = StageEntry{
        GetStageDisplayName(StageId::FreeBuild),
        true,
        StageId::FreeBuild,
        reinterpret_cast<const char*>(u8"制限時間なし。地面だけで建築・編集を確かめるステージです。"),
        reinterpret_cast<const char*>(u8"なし"),
        reinterpret_cast<const char*>(u8"制限なし")
    };
    // 通しのチュートリアル(StageId::Tutorial)は一覧に出さない(自動テストとエディタで使う)。

    // 背景画像(ロード画面と同じ内装を使い回す)。無い場合は従来の単色背景になる。
    m_background.Load("assets/texture/Loading_BG.png");

    // 表示する日本語をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
    ImGuiSystem::RequestHudGlyphs(kHighScoreLabel);
    ImGuiSystem::RequestHudGlyphs(kClearTimeLabel);
    ImGuiSystem::RequestHudGlyphs(u8s(u8"上下: 選択 左右: モード 戻る 決定 選択"));
    ImGuiSystem::RequestHudGlyphs(kHintText);
    ImGuiSystem::RequestHudGlyphs(kDifficultyLabel);
    ImGuiSystem::RequestHudGlyphs(kDifficultyHint);
    ImGuiSystem::RequestHudGlyphs(kLockedMessage);
    ImGuiSystem::RequestHudGlyphs(reinterpret_cast<const char*>(u8"ステージセレクト"));
    for (int i = 0; i < static_cast<int>(GameDifficulty::Count); ++i) {
        ImGuiSystem::RequestHudGlyphs(GetDifficultyDisplayName(static_cast<GameDifficulty>(i)));
    }
    for (const StageEntry& stage : m_stages) {
        ImGuiSystem::RequestHudGlyphs(stage.listLabel.c_str());
        ImGuiSystem::RequestHudGlyphs(stage.description.c_str());
        ImGuiSystem::RequestHudGlyphs(stage.highScoreValueText.c_str());
        ImGuiSystem::RequestHudGlyphs(stage.clearTimeValueText.c_str());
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
    // コントローラー: 上下でステージ、左右で難易度、A で決定、B で戻る(docs/コントローラー対応_仕様書.md §2.2)。
    const auto& pad = GamepadInput::GetInstance();

    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W) || pad.MenuUp()) {
        m_selectedIndex = (m_selectedIndex + kStageCount - 1) % kStageCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S) || pad.MenuDown()) {
        m_selectedIndex = (m_selectedIndex + 1) % kStageCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }

    // A/D でゲームモード(難易度)を切り替える。選んだ内容は GameSettings.txt へ保存する。
    auto& settings = GameSettings::GetInstance();
    const int difficultyCount = static_cast<int>(GameDifficulty::Count);
    int difficultyIndex = static_cast<int>(settings.GetDifficulty());
    if (input.CheckKeyBufferTrigger(DIK_A) || input.CheckKeyBufferTrigger(DIK_LEFT) || pad.MenuLeft()) {
        difficultyIndex = (difficultyIndex + difficultyCount - 1) % difficultyCount;
        settings.SetDifficulty(static_cast<GameDifficulty>(difficultyIndex));
        settings.Save();
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_D) || input.CheckKeyBufferTrigger(DIK_RIGHT) || pad.MenuRight()) {
        difficultyIndex = (difficultyIndex + 1) % difficultyCount;
        settings.SetDifficulty(static_cast<GameDifficulty>(difficultyIndex));
        settings.Save();
        SoundManager::PlaySE(SeId::UiSelect);
    }

    if (input.CheckKeyBufferTrigger(DIK_ESCAPE) || pad.MenuBack()) {
        SoundManager::PlaySE(SeId::UiSelect);
        // タイトルは重い読み込みが無いため、ロード画面を挟まず直接切り替える。
        SceneManager::RequestSceneChange("TitleScene");
        return;
    }

    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE)
        || pad.MenuConfirm();
    if (!confirmPressed) {
        return;
    }

    // NONE枠(未実装)は選択しても何も起きない。
    if (!m_stages[m_selectedIndex].hasStage) {
        return;
    }
    // まだ選べないチュートリアル(1〜3 を通しでクリアする前の 2・3)は始めない。理由は情報パネルに出ている。
    if (!IsStageUnlocked(m_stages[m_selectedIndex].stageId)) {
        SoundManager::PlaySE(SeId::BuildDenied);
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
    const char* title = reinterpret_cast<const char*>(u8"ステージセレクト");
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

        const bool locked = stage.hasStage && !IsStageUnlocked(stage.stageId);
        ImU32 textColor = IM_COL32(190, 194, 205, 255);
        if (locked) {
            // まだ選べないチュートリアルは暗くする(選んでいる時も少しだけ明るくするだけ)。
            textColor = isSelected ? IM_COL32(170, 174, 186, 255) : IM_COL32(110, 114, 126, 255);
        }
        else if (isSelected) {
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

        if (locked) {
            DrawLockIcon(drawList, ImVec2(panelMax.x - 34.0f, rowTop + rowHeight * 0.5f), textColor);
        }
    }
}

// -----------------------------
//  まだ選べないステージの横に出す鍵の印(フォントに鍵の字が無いので図形で描く)。center は鍵の中心。
// -----------------------------
void StageSelectScene::DrawLockIcon(ImDrawList* drawList, const ImVec2& center, ImU32 color)
{
    constexpr float kBodyHalfWidth = 9.0f;
    constexpr float kBodyHeight = 13.0f;
    constexpr float kShackleRadius = 6.0f;
    constexpr float kPi = 3.14159265f;
    const ImVec2 bodyMin(center.x - kBodyHalfWidth, center.y - 2.0f);
    const ImVec2 bodyMax(center.x + kBodyHalfWidth, center.y - 2.0f + kBodyHeight);
    // 上の輪(半円＋両脇の縦線)。
    drawList->PathArcTo(ImVec2(center.x, bodyMin.y - 4.0f), kShackleRadius, kPi, kPi * 2.0f, 12);
    drawList->PathLineTo(ImVec2(center.x + kShackleRadius, bodyMin.y));
    drawList->PathStroke(color, 0, 2.5f);
    drawList->AddLine(ImVec2(center.x - kShackleRadius, bodyMin.y - 4.0f), ImVec2(center.x - kShackleRadius, bodyMin.y), color, 2.5f);
    // 胴体と鍵穴。
    drawList->AddRectFilled(bodyMin, bodyMax, color, 2.0f);
    drawList->AddCircleFilled(ImVec2(center.x, center.y + 3.5f), 2.2f, IM_COL32(20, 24, 40, 255));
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

    // まだ選べないチュートリアルは、選べるようになる条件を説明の下に出す。
    if (stage.hasStage && !IsStageUnlocked(stage.stageId)) {
        DrawLockIcon(drawList, ImVec2(panelMin.x + kLeftPadding + 9.0f, descriptionY + 52.0f), IM_COL32(242, 204, 38, 255));
        SceneText::Draw(
            drawList, kDescriptionFontSize,
            ImVec2(panelMin.x + kLeftPadding + 30.0f, descriptionY + 40.0f),
            IM_COL32(242, 204, 38, 255),
            kLockedMessage);
    }
}

void StageSelectScene::DrawKeyHints() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    // コントローラーを最後に使っている時は、ボタンの絵で案内する(11/10 依頼者指摘)。
    constexpr float kHintFontSize = 19.0f;
    const bool usePad = GamepadInput::GetInstance().IsLastUsedPad();
    const SceneText::HintItem items[] = {
        { "DPad", "W/S", u8s(u8"選択"), u8s(u8"上下: 選択") },
        { "A", "Enter/Space", u8s(u8"決定"), nullptr },
        { "B", "Esc", u8s(u8"戻る"), nullptr },
        { "DPad", "A/D", u8s(u8"モード"), u8s(u8"左右: モード") },
    };
    const float rowWidth = SceneText::MeasureHintRow(kHintFontSize, items, 4, usePad);
    const float rowHeight = SceneText::Measure(kHintFontSize, items[0].label).y;

    constexpr float kMargin = 18.0f;
    const ImVec2 textPos(
        screenWidth - kMargin - rowWidth,
        screenHeight - kMargin - rowHeight - (usePad ? kHintFontSize * 0.3f : 0.0f));

    SceneText::DrawHintRow(drawList, kHintFontSize, textPos, IM_COL32(190, 194, 206, 255), items, 4, usePad, 150);

    // 今のゲームモード(難易度)。左下に出す。
    const GameDifficulty difficulty = GameSettings::GetInstance().GetDifficulty();
    std::string modeText = std::string(kDifficultyLabel) + ": " + GetDifficultyDisplayName(difficulty);
    const ImVec2 modeSize = SceneText::Measure(kHintFontSize, modeText.c_str());
    SceneText::Draw(drawList, kHintFontSize,
        ImVec2(kMargin, screenHeight - kMargin - modeSize.y),
        IM_COL32(242, 204, 38, 255), modeText.c_str(), 170);
}

#pragma endregion
