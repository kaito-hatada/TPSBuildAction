// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/TitleScene.h"

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CDirectInput.h"
#include "system/GamepadInput.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/SceneManager.h"
#include "system/Sound/SoundManager.h"
#include "system/PresentationMode.h"
#include "system/imgui/imgui.h"
#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
#endif

#pragma endregion

namespace {
// メニューと操作案内の文言。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
const char* const kMenuLabels[] = {
    "\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE9\x96\x8B\xE5\xA7\x8B",   // ゲーム開始
    "\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE7\xB5\x82\xE4\xBA\x86",  // ゲーム終了
};

// W/S(または上下キー): 選択   Enter/Space: 決定
// 日本語は u8 で書く(普通の文字列だと実行時の文字コードが CP932 になって化ける。2026-11-10 の化けの原因)。
const char* const kHintSelect = reinterpret_cast<const char*>(u8"選択");
const char* const kHintConfirm = reinterpret_cast<const char*>(u8"決定");
const char* const kHintSelectPad = reinterpret_cast<const char*>(u8"上下: 選択");
const char* const kHintText =
    "W/S: "
    "\xE9\x81\xB8\xE6\x8A\x9E" "   Enter/Space: "
    "\xE6\xB1\xBA\xE5\xAE\x9A";
}

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void TitleScene::OnInit()
{
    SceneManager::BeginFadeIn();
    m_selectedIndex = 0;
#if GAME_ENABLE_DEBUG_UI
    // 審査会モードでエディタから戻った時も、デバッグ用の窓(FPS など)は出さない。
    if (PresentationMode::IsActive()) {
        DebugUI::SetAllVisible(false);
        DebugUI::SetInfoWindowVisible(false);
    }
#endif

    // 表示する日本語をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
    for (const char* label : kMenuLabels) {
        ImGuiSystem::RequestHudGlyphs(label);
    }
    ImGuiSystem::RequestHudGlyphs(kHintText);
    ImGuiSystem::RequestHudGlyphs(reinterpret_cast<const char*>(u8"上下: 選択"));

    // 背景画像。見つからない場合も従来の単色背景で起動できるようにする。
    m_background.Load("assets/texture/Title_BG.png");

    // Title専用BGM。GameSceneのBGM(BgmId::Game)とは別IDのため、
    // StageSelect/GameSceneへ進んで初めて切り替わる。
    SoundManager::PlayBGM(BgmId::Title, true);
}

void TitleScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    UpdateMenuInput();
}

void TitleScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float centerX = screenWidth * 0.5f;

    DrawBackground();
    // 「真ん中よりちょい上」にタイトルを配置する。
    DrawTitleText(centerX, screenHeight * 0.38f);
    DrawMenu(centerX, screenHeight * 0.72f);
    DrawKeyHints();
}

void TitleScene::OnDispose()
{
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void TitleScene::UpdateMenuInput()
{
    auto& input = CDirectInput::GetInstance();
    // コントローラー: 十字ボタン・左スティックで選び、A で決定(docs/コントローラー対応_仕様書.md §2.2)。
    const auto& pad = GamepadInput::GetInstance();

    const int itemCount = static_cast<int>(MenuItem::Count);
    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W) || pad.MenuUp()) {
        m_selectedIndex = (m_selectedIndex + itemCount - 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S) || pad.MenuDown()) {
        m_selectedIndex = (m_selectedIndex + 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }

    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE)
        || pad.MenuConfirm();
    if (!confirmPressed) {
        return;
    }

    SoundManager::PlaySE(SeId::UiSelect);

    switch (static_cast<MenuItem>(m_selectedIndex)) {
    case MenuItem::StartGame:
        // ステージ選択は重い読み込みが無いため、ロード画面を挟まず直接切り替える。
        SceneManager::RequestSceneChange("StageSelectScene");
        break;
    case MenuItem::QuitGame:
        // ウィンドウの閉じるボタン(WM_CLOSE -> DefWindowProcのDestroyWindow -> WM_DESTROY ->
        // PostQuitMessage)と同じ経路でアプリケーションを終了させる。
        PostMessage(Application::GetWindow(), WM_CLOSE, 0, 0);
        break;
    default:
        break;
    }
}

void TitleScene::DrawBackground() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    if (m_background.DrawCover(screenWidth, screenHeight)) {
        // 背景の明るい壁の上でも文字が読めるように暗幕を重ねる
        // (下側はメニューが載るので少し濃くする)。
        SceneBackground::DrawScrim(screenWidth, screenHeight, 55, 120);
        return;
    }

    // 画像が無い場合は従来どおりの単色背景。
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        IM_COL32(18, 22, 34, 255));
}

void TitleScene::DrawTitleText(float centerX, float titleCenterY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kTitleFontSize = 56.0f;
    const char* title = "TPSBuildAction";
    const ImVec2 titleSize = SceneText::Measure(kTitleFontSize, title);
    const ImVec2 titlePos(centerX - titleSize.x * 0.5f, titleCenterY - titleSize.y * 0.5f);

    // 背景の明るい壁とタイトル文字が同じ明るさにならないよう、
    // 文字の高さにだけ薄い帯を敷く(画面全体を暗くせずに読みやすくする)。
    {
        const float screenWidth = static_cast<float>(Application::GetWidth());
        constexpr float kBandHalfHeight = 78.0f;
        constexpr int kBandAlpha = 105;
        drawList->AddRectFilledMultiColor(
            ImVec2(0.0f, titleCenterY - kBandHalfHeight),
            ImVec2(screenWidth, titleCenterY),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0),
            IM_COL32(0, 0, 0, kBandAlpha), IM_COL32(0, 0, 0, kBandAlpha));
        drawList->AddRectFilledMultiColor(
            ImVec2(0.0f, titleCenterY),
            ImVec2(screenWidth, titleCenterY + kBandHalfHeight),
            IM_COL32(0, 0, 0, kBandAlpha), IM_COL32(0, 0, 0, kBandAlpha),
            IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
    }

    // 背景画像の上でも文字が沈まないよう、影を敷いてから本体を描く。
    SceneText::Draw(drawList, kTitleFontSize, titlePos, IM_COL32(246, 240, 228, 255), title, 170);
}

void TitleScene::DrawMenu(float centerX, float menuCenterY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kItemFontSize = 26.0f;
    constexpr float kItemHeight = 46.0f;
    constexpr float kBoxWidth = 260.0f;
    const int itemCount = static_cast<int>(MenuItem::Count);
    const float boxHeight = kItemHeight * itemCount;

    const ImVec2 boxMin(centerX - kBoxWidth * 0.5f, menuCenterY - boxHeight * 0.5f);
    const ImVec2 boxMax(centerX + kBoxWidth * 0.5f, menuCenterY + boxHeight * 0.5f);

    // 画像1に合わせた囲い枠。
    drawList->AddRectFilled(boxMin, boxMax, IM_COL32(20, 24, 40, 220), 6.0f);
    drawList->AddRect(boxMin, boxMax, IM_COL32(150, 160, 190, 255), 6.0f, 0, 2.0f);

    for (int i = 0; i < itemCount; ++i) {
        const float itemTop = boxMin.y + kItemHeight * i;
        const bool isSelected = (i == m_selectedIndex);

        if (isSelected) {
            drawList->AddRectFilled(
                ImVec2(boxMin.x + 6.0f, itemTop + 4.0f),
                ImVec2(boxMax.x - 6.0f, itemTop + kItemHeight - 4.0f),
                IM_COL32(120, 190, 255, 90), 4.0f);
        }

        const ImU32 textColor = isSelected ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 194, 205, 255);
        const ImVec2 textSize = SceneText::Measure(kItemFontSize, kMenuLabels[i]);
        SceneText::Draw(
            drawList, kItemFontSize,
            ImVec2(centerX - textSize.x * 0.5f, itemTop + (kItemHeight - textSize.y) * 0.5f),
            textColor,
            kMenuLabels[i]);
    }
}

void TitleScene::DrawKeyHints() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    // コントローラーを最後に使っている時は、ボタンの絵で案内する(11/10 依頼者指摘)。
    constexpr float kHintFontSize = 19.0f;
    const bool usePad = GamepadInput::GetInstance().IsLastUsedPad();
    const SceneText::HintItem items[] = {
        { "DPad", "W/S", kHintSelect, kHintSelectPad },
        { "A", "Enter/Space", kHintConfirm, nullptr },
    };
    const float rowWidth = SceneText::MeasureHintRow(kHintFontSize, items, 2, usePad);
    const float rowHeight = SceneText::Measure(kHintFontSize, kHintSelect).y;

    constexpr float kMargin = 18.0f;
    const ImVec2 textPos(
        screenWidth - kMargin - rowWidth,
        screenHeight - kMargin - rowHeight - (usePad ? kHintFontSize * 0.3f : 0.0f));

    SceneText::DrawHintRow(drawList, kHintFontSize, textPos, IM_COL32(190, 194, 206, 255), items, 2, usePad, 150);
}

#pragma endregion
