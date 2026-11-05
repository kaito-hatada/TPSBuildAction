// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/LoadingScene.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include "Application.h"
#include "system/Scene/SceneManager.h"
#include "system/imgui/imgui.h"

#pragma endregion

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

// 「Loading...」と進捗の%表示の文字サイズ。
constexpr float kStatusFontSize = 19.0f;
}

// -----------------------------
//  外部から次Sceneを指定するための関数。
// -----------------------------
#pragma region Scene遷移

void LoadingScene::SetNextScene(const std::string& sceneName)
{
    if (!sceneName.empty()) {
        s_nextSceneName = sceneName;
    }
}

void LoadingScene::RequestSceneChangeWithLoading(const std::string& nextSceneName)
{
    SetNextScene(nextSceneName);
    // 今の画面を暗くしてからロード画面へ入る。
    SceneManager::RequestSceneChangeWithFade("LoadingScene");
}

#pragma endregion

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

void LoadingScene::OnInit()
{
    m_state = LoadingState::FadeIn;
    m_elapsedTime = 0.0f;
    m_iconRotationDegrees = 0.0f;
    m_textDotTimer = 0.0f;
    m_textDotCount = 0;
    m_transitionRequested = false;
    m_readyToPrepare = false;
    m_sceneLoaded = false;
    m_fadeOutElapsed = 0.0f;
    m_shownAt = std::chrono::steady_clock::now();

    // 背景画像(Titleと同じ内装の雰囲気)。見つからない場合も従来の単色背景で動く。
    m_background.Load("assets/texture/Loading_BG.png");

#if GAME_ENABLE_DEBUG_UI
    m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        });
#endif
}

void LoadingScene::OnUpdate(uint64_t deltatime)
{
    // Loading中は入力を一切読まないため、Player操作やSceneスキップ入力は
    // 自然に無効化される(仕様書26項)。

    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    m_elapsedTime += deltaSeconds;

    UpdateAnimationTimers(deltaSeconds);

    switch (m_state) {
    case LoadingState::FadeIn:
        if (m_elapsedTime >= m_fadeInDuration) {
            m_state = LoadingState::Loading;
        }
        break;

    case LoadingState::Loading:
        // 2026-11-06: 先に読み込み、決まった待ちは読み込みの時間と重ねる
        // (ロード画面を出してから最低 m_minimumDisplayTime 秒は見せる。読み込みが長ければ待ちは足さない)。
        if (!m_sceneLoaded) {
            // ロード画面を1回描いてから読み込む(読み込みの間は描画が止まるため)。
            if (!m_readyToPrepare) {
                m_readyToPrepare = true;
                break;
            }
            if (SceneManager::PrepareScene(s_nextSceneName)) {
                m_sceneLoaded = true;
            }
            else if (!m_transitionRequested) {
                m_transitionRequested = true;
                SceneManager::RequestSceneChange(s_nextSceneName);
            }
            break;
        }
        // 読み込みで止まった時間も数えるため、時計で測る。
        if (GetRealElapsedSeconds() >= m_minimumDisplayTime) {
            m_state = LoadingState::FadeOut;
            m_fadeOutElapsed = 0.0f;
        }
        break;

    case LoadingState::FadeOut:
        // 読み込みで止まった直後の長い1フレームでフェードを飛ばさないよう、進める時間に上限を付ける。
        m_fadeOutElapsed += std::min(deltaSeconds, 1.0f / 30.0f);
        if (!m_transitionRequested && m_fadeOutElapsed >= m_fadeOutDuration) {
            // 二重Scene変更防止: 一度だけ切り替え要求を発行する。
            m_transitionRequested = true;
            SceneManager::RequestPreparedSceneChange();
        }
        break;
    }
}

void LoadingScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float centerX = screenWidth * 0.5f;
    const float centerY = screenHeight * 0.5f;

    DrawBackground();
    DrawLoadingIcon(centerX, centerY - 10.0f);
    DrawLoadingText(centerX, centerY + 46.0f);
    DrawProgressBar(centerX, centerY + 76.0f);
    DrawFadeInOverlay();
    DrawFadeOutOverlay();
}

void LoadingScene::OnDispose()
{
#if GAME_ENABLE_DEBUG_UI
    if (m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }
#endif
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void LoadingScene::UpdateAnimationTimers(float deltaSeconds)
{
    // FPS依存にならないよう、deltaTimeベースで回転させる。
    m_iconRotationDegrees += m_iconRotationSpeedDegrees * deltaSeconds;
    if (m_iconRotationDegrees > 360.0f) {
        m_iconRotationDegrees = std::fmod(m_iconRotationDegrees, 360.0f);
    }

    constexpr float kDotIntervalSeconds = 0.4f;
    m_textDotTimer += deltaSeconds;
    while (m_textDotTimer >= kDotIntervalSeconds) {
        m_textDotTimer -= kDotIntervalSeconds;
        m_textDotCount = (m_textDotCount + 1) % 4;
    }
}

float LoadingScene::CalculateProgress() const
{
    // 時間で進め、読み込みが終わるまでは 90% で止めておく。
    const float progress = std::clamp(GetRealElapsedSeconds() / std::max(0.01f, m_minimumDisplayTime), 0.0f, 1.0f);
    return m_sceneLoaded ? progress : std::min(progress, 0.9f);
}

float LoadingScene::GetRealElapsedSeconds() const
{
    return std::chrono::duration<float>(std::chrono::steady_clock::now() - m_shownAt).count();
}

void LoadingScene::DrawBackground() const
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    if (m_background.DrawCover(screenWidth, screenHeight)) {
        // ロード表示(アイコン・進捗バー)は画面中央に重なるため、
        // Titleより少し濃い暗幕にして文字を読みやすくする。
        SceneBackground::DrawScrim(screenWidth, screenHeight, 75, 135);
    }
    else {
        // 画像が無い場合は従来どおりの単色背景。
        drawList->AddRectFilled(
            ImVec2(0.0f, 0.0f),
            ImVec2(screenWidth, screenHeight),
            IM_COL32(12, 14, 20, 255));
    }

    const char* title = "LOADING";
    constexpr float kTitleFontSize = 40.0f;
    const ImVec2 titleSize = SceneText::Measure(kTitleFontSize, title);
    const ImVec2 titlePos(screenWidth * 0.5f - titleSize.x * 0.5f, screenHeight * 0.5f - 130.0f);
    SceneText::Draw(drawList, kTitleFontSize, titlePos, IM_COL32(246, 240, 228, 255), title, 170);
}

void LoadingScene::DrawLoadingIcon(float centerX, float centerY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    constexpr float kRadius = 22.0f;
    constexpr float kThickness = 5.0f;
    constexpr float kArcSpanDegrees = 260.0f;

    // 背景の薄いリング。
    drawList->AddCircle(ImVec2(centerX, centerY), kRadius, IM_COL32(70, 74, 90, 255), 48, kThickness);

    // 時間経過で回転する明るいアーク(FPS非依存)。
    const float startAngle = m_iconRotationDegrees * kDegToRad;
    const float endAngle = startAngle + kArcSpanDegrees * kDegToRad;
    drawList->PathArcTo(ImVec2(centerX, centerY), kRadius, startAngle, endAngle, 32);
    drawList->PathStroke(IM_COL32(120, 190, 255, 255), 0, kThickness);
}

void LoadingScene::DrawLoadingText(float centerX, float centerY) const
{
    std::string text = "Loading";
    text.append(static_cast<std::size_t>(m_textDotCount), '.');

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const ImVec2 textSize = SceneText::Measure(kStatusFontSize, text.c_str());
    SceneText::Draw(
        drawList, kStatusFontSize,
        ImVec2(centerX - textSize.x * 0.5f, centerY),
        IM_COL32(222, 226, 234, 255),
        text.c_str(), 150);
}

void LoadingScene::DrawProgressBar(float centerX, float centerY) const
{
    constexpr float kBarWidth = 260.0f;
    constexpr float kBarHeight = 8.0f;

    const float progress = CalculateProgress();

    const ImVec2 barMin(centerX - kBarWidth * 0.5f, centerY);
    const ImVec2 barMax(centerX + kBarWidth * 0.5f, centerY + kBarHeight);
    const ImVec2 fillMax(barMin.x + kBarWidth * progress, barMax.y);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(barMin, barMax, IM_COL32(40, 42, 52, 255), 3.0f);
    if (progress > 0.0f) {
        drawList->AddRectFilled(barMin, fillMax, IM_COL32(120, 190, 255, 255), 3.0f);
    }
    drawList->AddRect(barMin, barMax, IM_COL32(90, 94, 108, 255), 3.0f);

    char percentText[8]{};
    std::snprintf(percentText, sizeof(percentText), "%d%%", static_cast<int>(progress * 100.0f));
    const ImVec2 percentSize = SceneText::Measure(kStatusFontSize, percentText);
    SceneText::Draw(
        drawList, kStatusFontSize,
        ImVec2(barMax.x + 10.0f, centerY - percentSize.y * 0.5f + kBarHeight * 0.5f),
        IM_COL32(222, 226, 234, 255),
        percentText, 150);
}

// 次のSceneを読み込み終えたら、ロード画面全体を黒くする。
void LoadingScene::DrawFadeOutOverlay() const
{
    if (m_state != LoadingState::FadeOut) {
        return;
    }
    const float x = std::clamp(m_fadeOutElapsed / std::max(0.01f, m_fadeOutDuration), 0.0f, 1.0f);
    const float alpha = x * x * (3.0f - 2.0f * x);
    ImGui::GetForegroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(static_cast<float>(Application::GetWidth()), static_cast<float>(Application::GetHeight())),
        IM_COL32(0, 0, 0, static_cast<int>(alpha * 255.0f)));
}

void LoadingScene::DrawFadeInOverlay() const
{
    float alpha = 0.0f;
    if (m_state == LoadingState::FadeIn) {
        alpha = 1.0f - std::clamp(m_elapsedTime / std::max(0.01f, m_fadeInDuration), 0.0f, 1.0f);
    }

    if (alpha <= 0.0f) {
        return;
    }

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const int alphaByte = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(screenWidth, screenHeight),
        IM_COL32(0, 0, 0, alphaByte));
}

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Loading設定確認用DebugUI。Debug/Develop限定。
// -----------------------------
void LoadingScene::DrawDebugWindow()
{
    ImGui::Begin("Loading Debug");

    const char* stateText = (m_state == LoadingState::Loading) ? "Loading"
        : (m_state == LoadingState::FadeOut) ? "FadeOut" : "FadeIn";

    ImGui::Text("Current State: %s", stateText);
    ImGui::Text("Next Scene: %s", s_nextSceneName.c_str());
    ImGui::Text("Elapsed Time: %.2f s", m_elapsedTime);
    ImGui::Text("Current Progress: %.0f %%", CalculateProgress() * 100.0f);
    ImGui::Text("Transition Requested: %s", m_transitionRequested ? "true" : "false");

    ImGui::SliderFloat("Minimum Display Time", &m_minimumDisplayTime, 0.5f, 4.0f);
    ImGui::SliderFloat("Fade In Time", &m_fadeInDuration, 0.05f, 1.0f);
    ImGui::SliderFloat("Fade Out Time", &m_fadeOutDuration, 0.05f, 1.0f);
    ImGui::SliderFloat("Loading Icon Rotation Speed", &m_iconRotationSpeedDegrees, 30.0f, 720.0f);

    ImGui::End();
}
#endif
