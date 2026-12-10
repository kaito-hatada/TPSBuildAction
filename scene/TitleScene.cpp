// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "scene/TitleScene.h"

#include <algorithm>

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"
#include "system/GamepadInput.h"
#include "system/ImGuiSystem.h"
#include "system/Scene/SceneManager.h"
#include "system/ShadowMap.h"
#include "system/SkyRenderer.h"
#include "system/Sound/SoundManager.h"
#include "system/PresentationMode.h"
#include "system/imgui/imgui.h"
#include "system/C3DShape.h"   // BuildingPieceComponent が持つ Box の中身
#include "Component/Building/BuildingPieceComponent.h"
#if GAME_ENABLE_DEBUG_UI
#include <cstdio>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>
#include <wincodec.h>
#include <wrl/client.h>
#include <ScreenGrab.h>
#include "system/DebugOutputPath.h"
#include "system/DebugUI.h"
#endif

#pragma endregion

namespace {
// メニューと操作案内の文言。OnInitでフォントへ焼くよう頼むため、ここへまとめる。
// 2026-12-07 依頼者「ゲーム開始→ゲームをはじめる、ゲーム終了→ゲームをおわる」。
const char* const kMenuLabels[] = {
    reinterpret_cast<const char*>(u8"ゲームをはじめる"),
    reinterpret_cast<const char*>(u8"ゲームをおわる"),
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

// タイトルだけで使うカメラの名前。
const char* const kTitleCameraName = "TitleCamera";
// 1フレームの秒数の上限(止まった後に大きく飛ばないように)。
constexpr float kMaxFrameSeconds = 0.05f;

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  自走検証用の撮影(開発用のビルドだけ)。環境変数 TPS_TITLE_SHOTS="2,5.5,9" の秒数で
//  画面を debug_output/title_<秒>.png に撮り、最後を撮ったら終わる(タイトルには台本が無いため)。
// -----------------------------
struct TitleShotState
{
    std::vector<float> times;
    std::size_t next = 0;
    float elapsed = 0.0f;
};
TitleShotState g_titleShots;

void LoadTitleShotTimes()
{
    g_titleShots = TitleShotState{};
    std::stringstream list(DebugOutput::GetEnv("TPS_TITLE_SHOTS"));
    std::string item;
    while (std::getline(list, item, ',')) {
        try {
            g_titleShots.times.push_back(std::stof(item));
        }
        catch (...) {
        }
    }
}

void CaptureTitleShot(const std::string& name)
{
    IDXGISwapChain* swapChain = Renderer::GetSwapChain();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
        return;
    }
    const std::wstring path = std::filesystem::path(DebugOutput::Path(name + ".png")).wstring();
    DirectX::SaveWICTextureToFile(Renderer::GetDeviceContext(), backBuffer.Get(), GUID_ContainerFormatPng, path.c_str());
}

void UpdateTitleShots(float dt)
{
    if (g_titleShots.next >= g_titleShots.times.size()) {
        return;
    }
    g_titleShots.elapsed += dt;
    if (g_titleShots.elapsed < g_titleShots.times[g_titleShots.next]) {
        return;
    }
    char name[32];
    std::snprintf(name, sizeof(name), "title_%05.1f", g_titleShots.times[g_titleShots.next]);
    CaptureTitleShot(name);
    ++g_titleShots.next;
    if (g_titleShots.next >= g_titleShots.times.size()) {
        PostMessage(Application::GetWindow(), WM_CLOSE, 0, 0);
    }
}
#endif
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
    LoadTitleShotTimes();
    if (!g_titleShots.times.empty()) {
        // 撮る時はデバッグ用の窓を隠す(本番の見た目で撮る)。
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

    // 雲海の空。ステージの雲と同じ物(雲の上に浮かぶ世界)。
    SkyRenderer::SetCloudsEnabled(true);

    // 光: 道の先の地平線の近くに朝日。逆光でも面が暗くなりすぎないよう、まわりの明るさを上げる。
    m_savedLight = Renderer::GetLight();
    m_lightSaved = true;
    {
        LIGHT light = m_savedLight;
        const Vector3 sun = TitleBuildShow::GetSunDirection();
        light.Direction = Vector4(-sun.x, -sun.y, -sun.z, 0.0f);
        light.Ambient = Color(0.45f, 0.45f, 0.5f, 1.0f);
        light.Diffuse = Color(1.0f, 0.93f, 0.82f, 1.0f);
        Renderer::SetLight(light);
    }

    // タイトル専用のカメラ。
    CameraManager::RemoveCamera(kTitleCameraName);
    if (CameraManager::CreateCamera(kTitleCameraName)) {
        CameraManager::SetActiveCamera(kTitleCameraName);
    }

    // タイトル名の板(① 〜 ③)と道の演出(④)。
    m_wordWall.Init([this](const char* name) { return CreateGameObject(name); });
    m_show.Init([this](const char* name) { return CreateGameObject(name); });
    // ④ のキャラはロゴの O の真ん中の壁を編集して開け、くぐって奥へ行く。
    m_show.SetLogoDoor(m_wordWall.GetLogoDoorWall(), m_wordWall.GetLogoDoorBottom());
    m_particles.Clear();
    m_phase = ShowPhase::Word;
    m_menuClock = 0.0f;
    UpdateShow(0.0f);

    // Title専用BGM。GameSceneのBGM(BgmId::Game)とは別IDのため、
    // StageSelect/GameSceneへ進んで初めて切り替わる。
    SoundManager::PlayBGM(BgmId::Title, true);
}

void TitleScene::OnUpdate(uint64_t deltatime)
{
    const float dt = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, kMaxFrameSeconds);
#if GAME_ENABLE_DEBUG_UI
    // 撮影は前のフレームの絵(画面へ出した後の絵)を撮る。
    UpdateTitleShots(dt);
#endif
    UpdateShow(dt);
    UpdateMenuInput();
}

void TitleScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    // 影のパス(ピースの影を島へ落とす。課題「落ち影」と同じシャドウマップ)。
    if (ShadowMap::BeginPass(m_show.GetShadowFocus())) {
        DrawShadowCasters(0);
        ShadowMap::EndPass();
    }

    // カメラの行列を送り、空を先に描く(深度を書かないので、この後の物が手前に出る)。
    CameraManager::Draw();
    SkyRenderer::Draw(CameraManager::GetViewMatrix(), CameraManager::GetProjectionMatrix());
}

void TitleScene::OnDrawAfterGameObjects(uint64_t deltatime)
{
    (void)deltatime;
    // ③ の後のロゴ(板と同じ奥行き。手前の扉・道・キャラの後ろに見える)。
    m_wordWall.DrawLogo();
    // 飛んでいるピース(水色に光る半透明のプレビュー)は、ほかの物を描いた後にまとめて描く。
    BuildingPieceComponent::DrawDeferredPreviews();

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float centerX = screenWidth * 0.5f;
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    // 光の粒 → ③ の完成の光 → メニュー → 操作案内の順に重ねる。
    m_particles.Draw(drawList, CameraManager::GetViewMatrix(), CameraManager::GetProjectionMatrix(), screenWidth, screenHeight);
    m_wordWall.DrawOverlay(drawList, CameraManager::GetViewMatrix(), CameraManager::GetProjectionMatrix(), screenWidth, screenHeight);
    DrawMenu(centerX, screenHeight * 0.83f);
    DrawKeyHints();
}

void TitleScene::OnDispose()
{
    // 光とカメラを元に戻す(ゲームの画面はふだんの光で描く)。
    if (m_lightSaved) {
        Renderer::SetLight(m_savedLight);
        m_lightSaved = false;
    }
    CameraManager::RemoveCamera(kTitleCameraName);
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void TitleScene::UpdateShow(float dt)
{
    m_menuClock += dt;
    m_wordWall.Update(dt, m_particles, m_random);
    m_show.Update(dt, m_particles, m_random);
    // ④ の道が崩れる時、キャラが編集した O の真ん中の壁も一緒に崩す(2026-12-07 依頼者)。
    if (m_show.IsRoadCollapsing()) {
        m_wordWall.WarnLogoDoors();
    }
    if (m_show.ShouldBreakLogoDoor()) {
        m_wordWall.BreakLogoDoors(m_particles, m_random);
    }
    // ① 〜 ③ → ④ → 文字の壁が崩れる → ① へ(止まらずにくり返す)。
    switch (m_phase) {
    case ShowPhase::Word:
        if (m_wordWall.IsComplete()) {
            m_show.Begin();
            m_phase = ShowPhase::Road;
        }
        break;
    case ShowPhase::Road:
        if (m_show.IsFinished()) {
            m_wordWall.BeginCollapse(m_random);
            m_phase = ShowPhase::Collapse;
        }
        break;
    case ShowPhase::Collapse:
        if (m_wordWall.IsCollapseFinished()) {
            m_wordWall.Restart();
            m_show.Restart();
            m_phase = ShowPhase::Word;
        }
        break;
    }
    m_particles.Update(dt);

    Vector3 position;
    Vector3 lookat;
    m_show.GetCameraPose(position, lookat);
    if (Camera* camera = CameraManager::FindCamera(kTitleCameraName)) {
        camera->SetPosition(position);
        camera->SetLookat(lookat);
    }
}

void TitleScene::UpdateMenuInput()
{
    auto& input = CDirectInput::GetInstance();
    // コントローラー: 十字ボタン・左スティックで選び、A で決定(docs/コントローラー対応_仕様書.md §2.2)。
    const auto& pad = GamepadInput::GetInstance();

    const int itemCount = static_cast<int>(MenuItem::Count);
    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W) || pad.MenuUp() || pad.IsTriggered(PadButton::LB)) {
        m_selectedIndex = (m_selectedIndex + itemCount - 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S) || pad.MenuDown() || pad.IsTriggered(PadButton::RB)) {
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

void TitleScene::DrawMenu(float centerX, float menuCenterY) const
{
    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    // ゲームの文字の帯(DrawHudTextPlate)と同じ、斜めに切った紺の帯に黄色の差し色で並べる。
    const float scale = std::max(0.75f, static_cast<float>(Application::GetHeight()) / 720.0f);
    const float itemFontSize = 26.0f * scale;
    const float itemHeight = 50.0f * scale;
    const int itemCount = static_cast<int>(MenuItem::Count);
    const float top = menuCenterY - itemHeight * static_cast<float>(itemCount) * 0.5f;

    for (int i = 0; i < itemCount; ++i) {
        const bool isSelected = (i == m_selectedIndex);
        const ImVec2 textSize = SceneText::Measure(itemFontSize, kMenuLabels[i]);
        const ImVec2 center(centerX, top + itemHeight * (static_cast<float>(i) + 0.5f));
        // 選んでいる行だけ帯を濃く・幅を広く。
        const ImVec2 plateSize(std::max(textSize.x, 170.0f * scale) + (isSelected ? 30.0f * scale : 0.0f), textSize.y);
        DrawHudTextPlate(drawList, center, plateSize, itemFontSize, isSelected ? 1.0f : 0.55f,
            isSelected ? IM_COL32(255, 214, 90, 255) : IM_COL32(120, 140, 170, 255));
        const ImU32 textColor = isSelected ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 206, 220, 255);
        SceneText::Draw(drawList, itemFontSize, ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
            textColor, kMenuLabels[i]);

        // 選んでいる方には、帯を囲む黄色い枠と、枠の左の ▶ を点滅させる
        // (2026-12-07 依頼者「フォーカスしているボタンに点滅マーク」「ボタンのフレームも点滅させる」)。
        if (isSelected) {
            const float blink = 0.5f + 0.5f * std::cos(m_menuClock * 6.0f);
            const int alpha = static_cast<int>(70.0f + 185.0f * blink);
            const ImU32 blinkColor = IM_COL32(255, 214, 90, alpha);

            // 枠: DrawHudTextPlate の帯と同じ斜めの形を、少し外へ広げてなぞる。
            const float pad = 5.0f * scale;
            const float halfW = plateSize.x * 0.5f + itemFontSize * 0.6f + itemFontSize * 0.2f + pad;
            const float halfH = plateSize.y * 0.5f + itemFontSize * 0.14f + pad;
            const float slant = halfH * 0.45f;
            drawList->AddQuad(ImVec2(center.x - halfW + slant, center.y - halfH), ImVec2(center.x + halfW + slant, center.y - halfH),
                ImVec2(center.x + halfW - slant, center.y + halfH), ImVec2(center.x - halfW - slant, center.y + halfH),
                blinkColor, 2.5f * scale);

            // ▶: 枠の左。少し右へ寄って戻る。
            const float h = itemFontSize * 0.42f;
            const float nudge = 4.0f * scale * blink;
            const float right = center.x - halfW - slant - 8.0f * scale + nudge;
            drawList->AddTriangleFilled(ImVec2(right - h * 1.1f, center.y - h), ImVec2(right - h * 1.1f, center.y + h),
                ImVec2(right, center.y), blinkColor);
        }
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

    SceneText::DrawHintRow(drawList, kHintFontSize, textPos, IM_COL32(220, 224, 236, 255), items, 2, usePad, 180);
}

#pragma endregion
