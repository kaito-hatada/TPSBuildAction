// -----------------------------
//  審査会モード(docs/審査会モード_仕様書.md)。
//  Develop を ShinsaMode.bat(起動の引数 --shinsa)で起動した時だけ動く。ゲーム中は F2 で「審査会パネル」を出し入れし、
//  一時停止・ゆっくり再生・演出や文の出し直し・ワープ・ステージの移動などを、話しながら操作する。F3 は一時停止だけ。
//  パネルのボタンと台本の PRESENTATION_ACTION は、同じ関数(Presentation*)を呼ぶ。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "scene/LoadingScene.h"
#include "system/imgui/imgui.h"
#include "system/FrameProfiler.h"

using namespace GameSceneInternal;

namespace
{
// パネルから飛べるステージ(審査会で遊ぶ順)。
const StageId kPresentationStages[] = { StageId::Tutorial1, StageId::Tutorial2, StageId::Tutorial3, StageId::Stage1 };

const char* U8(const char8_t* text) { return reinterpret_cast<const char*>(text); }
}

// -----------------------------
//  状態の判定
// -----------------------------
// 審査会パネルの道具を今使えるか。ゲームはいつも。エディタは Play 中だけ(編集中は SceneView などを使う)。
bool GameScene::IsPresentationToolsUsable() const
{
    return !m_isStageEditorEditor || (m_editor && m_editor->IsPlaying());
}

bool GameScene::IsPresentationFrozen() const
{
    return PresentationMode::ToolsEnabled() && m_presentationPaused && IsPresentationToolsUsable()
        && m_gameState == GameState::Playing;
}

bool GameScene::IsPresentationPanelCapturingMouse() const
{
#if GAME_ENABLE_IMGUI
    if (!PresentationMode::IsPanelVisible() || !IsPresentationToolsUsable() || ImGui::GetCurrentContext() == nullptr) {
        return false;
    }
    return ImGui::GetIO().WantCaptureMouse;
#else
    return false;
#endif
}

// F2: パネルを出し入れ / F3: 一時停止と再開 / F4: 観察カメラ。審査会モードのゲーム中だけ。
void GameScene::UpdatePresentationInput()
{
    if (!PresentationMode::ToolsEnabled() || !IsPresentationToolsUsable()) {
        return;
    }
    auto& input = CDirectInput::GetInstance();
    if (input.CheckKeyBufferTrigger(DIK_F2)) {
        PresentationMode::SetPanelVisible(!PresentationMode::IsPanelVisible());
    }
    if (input.CheckKeyBufferTrigger(DIK_F3)) {
        PresentationSetPaused(!m_presentationPaused);
    }
    if (input.CheckKeyBufferTrigger(DIK_F4)) {
        PresentationSetObserving(!m_presentationObserving);
    }
    UpdatePresentationObserveCamera();
}

// -----------------------------
//  観察カメラ(F4)。キャラのカメラとは別のカメラで、操作はステージエディタの SceneView と同じ
//  (StageEditorPanels.cpp のカメラ操作に合わせる)。
//    ホイール           : ズーム(寄り切るとそのまま前へ進む)
//    Alt + 左ドラッグ   : 回す
//    中ボタンドラッグ   : 注視点を上下左右へ
//    右ドラッグ(上下)   : ズーム微調整
//    Alt + WASD         : 注視点を動かす
//  観察中はキャラを動かさず、建築・編集もしない(マウスとキーをカメラに使うため)。ゲームの時間は進む。
// -----------------------------
void GameScene::PresentationSetObserving(bool on)
{
#if GAME_ENABLE_DEBUG_UI
    if (on == m_presentationObserving) {
        return;
    }
    if (on) {
        if (!PresentationMode::ToolsEnabled() || !m_tpsCamera || m_gameState != GameState::Playing) {
            return;
        }
        // 観察カメラは初めて使う時に作る(位置と注視点を毎フレーム決めるだけなので、演出カメラと同じ型)。
        if (!m_observeCamera) {
            auto observeCamera = std::make_unique<CueCamera>();
            CueCamera* raw = observeCamera.get();
            if (!CameraManager::RegisterCamera("ObserveCamera", std::move(observeCamera))) {
                return;
            }
            m_observeCamera = raw;
        }
        // 今のキャラのカメラの位置から始める(切り替えた瞬間に画面が飛ばないように)。
        CancelWallEdit();
        const Vector3 lookat = m_tpsCamera->GetLookat();
        const Vector3 offset = m_tpsCamera->GetPosition() - lookat;
        const float length = offset.Length();
        m_observeTarget = lookat;
        m_observeDistance = std::clamp(length, 60.0f, 30000.0f);
        if (length > 0.001f) {
            m_observeYaw = std::atan2(offset.x, offset.z);
            m_observePitch = std::clamp(std::asin(std::clamp(offset.y / length, -1.0f, 1.0f)), -1.45f, 1.45f);
        }
        m_presentationObserving = true;
        UpdatePresentationObserveCamera();
        return;
    }
    m_presentationObserving = false;
    GameSettings::GetInstance().SetInputSuppressed(false);
    if (!IsStageCueCameraPlaying() && !m_isDying) {
        CameraManager::SetActiveCamera("TPSCamera");
    }
#else
    (void)on;
#endif
}

void GameScene::UpdatePresentationObserveCamera()
{
#if GAME_ENABLE_DEBUG_UI
    if (!IsPresentationObserving() || !m_observeCamera) {
        return;
    }
    // クリア・ゲームオーバーの画面になったら終える(画面のメニューを選べるように)。
    if (m_gameState != GameState::Playing) {
        PresentationSetObserving(false);
        return;
    }
    const float cp = std::cos(m_observePitch);
    const float cy = std::cos(m_observeYaw);
    const float sy = std::sin(m_observeYaw);
    const Vector3 viewForward(-cp * sy, -std::sin(m_observePitch), -cp * cy);
    const Vector3 right(cy, 0.0f, -sy);
#if GAME_ENABLE_IMGUI
    // パネルの上でのマウス操作はパネルに使う。
    if (ImGui::GetCurrentContext() != nullptr && !ImGui::GetIO().WantCaptureMouse) {
        const ImGuiIO& io = ImGui::GetIO();
        constexpr float kDistanceMin = 10.0f;
        constexpr float kDistanceMax = 30000.0f;
        const auto zoomBy = [&](float exponent) {
            exponent = std::clamp(exponent, -8.0f, 8.0f);
            const float want = m_observeDistance * std::pow(0.85f, exponent);
            if (want >= kDistanceMin) {
                m_observeDistance = std::min(want, kDistanceMax);
                return;
            }
            m_observeDistance = kDistanceMin;
            if (exponent > 0.0f) {
                const float step = std::max(40.0f, m_buildGridSpacing * 0.7f) * exponent;
                m_observeTarget += viewForward * step;
            }
        };
        if (io.MouseWheel != 0.0f) {
            zoomBy(io.MouseWheel);
        }
        if (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            m_observeYaw += io.MouseDelta.x * 0.01f;
            m_observePitch = std::clamp(m_observePitch + io.MouseDelta.y * 0.01f, -1.45f, 1.45f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
            const float panScale = std::max(m_observeDistance * 0.0016f, 0.25f);
            m_observeTarget += right * (io.MouseDelta.x * panScale) + Vector3(0.0f, 1.0f, 0.0f) * (io.MouseDelta.y * panScale);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f) && io.MouseDelta.y != 0.0f) {
            zoomBy(-io.MouseDelta.y * 0.06f);
        }
        if (io.KeyAlt && !io.WantTextInput) {
            Vector3 flatForward(viewForward.x, 0.0f, viewForward.z);
            const float flatLen = flatForward.Length();
            if (flatLen > 1e-4f) {
                flatForward = flatForward * (1.0f / flatLen);
            }
            Vector3 move(0.0f, 0.0f, 0.0f);
            if (ImGui::IsKeyDown(ImGuiKey_W)) move += flatForward;
            if (ImGui::IsKeyDown(ImGuiKey_S)) move -= flatForward;
            if (ImGui::IsKeyDown(ImGuiKey_D)) move -= right;
            if (ImGui::IsKeyDown(ImGuiKey_A)) move += right;
            m_observeTarget += move * std::max(m_observeDistance * 0.02f, 6.0f);
        }
    }
#endif
    const float cp2 = std::cos(m_observePitch);
    const Vector3 dir(cp2 * std::sin(m_observeYaw), std::sin(m_observePitch), cp2 * std::cos(m_observeYaw));
    m_observeCamera->SetPosition(m_observeTarget + dir * m_observeDistance);
    m_observeCamera->SetLookat(m_observeTarget);
    // キャラは動かさない。ステージの演出カメラ・やられた時のカメラの間はそちらを優先する。
    GameSettings::GetInstance().SetInputSuppressed(true);
    if (!IsStageCueCameraPlaying() && !m_isDying) {
        CameraManager::SetActiveCamera("ObserveCamera");
    }
#endif
}

// -----------------------------
//  ボタンの処理
// -----------------------------
void GameScene::PresentationSetPaused(bool paused)
{
    m_presentationPaused = paused && m_gameState == GameState::Playing;
}

// 区間の始め(ワープ先)。スタートと、ステージにあるチェックポイント(リスポーンゾーンの復活地点)を並んだ順に。
std::vector<GameScene::PresentationWarpPoint> GameScene::GetPresentationWarpPoints() const
{
    std::vector<PresentationWarpPoint> points;
    points.push_back({ U8(u8"スタート"), GetStageSpawnPosition() });
    int number = 1;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.placement.isRespawnZone) {
            continue;
        }
        const Vector3 p = record.placement.respawnPoint;
        bool duplicate = false;
        for (const PresentationWarpPoint& existing : points) {
            const Vector3 d = existing.position - p;
            if (d.x * d.x + d.y * d.y + d.z * d.z < 1.0f) {
                duplicate = true;
                break;
            }
        }
        if (duplicate) {
            continue;
        }
        points.push_back({ std::string(U8(u8"チェックポイント ")) + std::to_string(number), p });
        ++number;
    }
    return points;
}

bool GameScene::PresentationWarpTo(int index)
{
    const std::vector<PresentationWarpPoint> points = GetPresentationWarpPoints();
    if (!m_playerObject || index < 0 || index >= static_cast<int>(points.size()) || m_gameState != GameState::Playing || m_isDying) {
        return false;
    }
    const Vector3 position = points[static_cast<std::size_t>(index)].position;
    CancelWallEdit();
    m_playerObject->GetTransform().SetPosition(position);
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(position.y);
    }
    if (m_playerControllerComponent) {
        m_playerControllerComponent->StopMoveCoast();
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetYaw(m_initialTpsCameraYaw);
        m_tpsCamera->SnapToTarget();
    }
    // やられた時は、ワープした所から始める(スタートへ飛んだ時はチェックポイントを消す)。
    m_hasCheckpoint = index > 0;
    m_checkpointRespawnPosition = position;
    return true;
}

bool GameScene::PresentationReplayCue(int index)
{
    if (index < 0 || index >= static_cast<int>(m_stageObjects.camCues.size()) || m_gameState != GameState::Playing || m_isDying) {
        return false;
    }
    m_presentationPaused = false;
    // 演出はキャラのカメラの位置から始まるので、観察カメラは終える。
    PresentationSetObserving(false);
    StopStageCamCue();
    // その演出の間だけ出す文(cue=)も、もう一度出せるように戻す。
    const std::string& name = m_stageObjects.camCues[static_cast<std::size_t>(index)].name;
    for (std::size_t i = 0; i < m_stageObjects.texts.size() && i < m_textUiRuntime.size(); ++i) {
        if (!name.empty() && m_stageObjects.texts[i].cue == name) {
            m_textUiRuntime[i] = TextUiRuntime();
        }
    }
    StartStageCamCue(index);
    return m_stageCueActive == index;
}

// 開始の演出: ステージの最初と同じに、俯瞰カメラと一緒にスタートで出る文(ステージ名・説明)も出す。
bool GameScene::PresentationReplayStartCue()
{
    for (int i = 0; i < static_cast<int>(m_stageObjects.camCues.size()); ++i) {
        if (!m_stageObjects.camCues[static_cast<std::size_t>(i)].startOnSpawn) {
            continue;
        }
        if (!PresentationReplayCue(i)) {
            return false;
        }
        // スタートの範囲に入った時に出る文(演出の間だけ出す文 cue= は、演出が出す)。
        const Vector3 spawn = GetStageSpawnPosition();
        for (int t = 0; t < static_cast<int>(m_stageObjects.texts.size()); ++t) {
            const TextUiDef& d = m_stageObjects.texts[static_cast<std::size_t>(t)];
            const Vector3 size = d.areaMax - d.areaMin;
            const bool hasArea = size.x > 0.0f && size.y > 0.0f && size.z > 0.0f;
            const bool atSpawn = hasArea
                && spawn.x >= d.areaMin.x && spawn.x <= d.areaMax.x
                && spawn.y >= d.areaMin.y && spawn.y <= d.areaMax.y
                && spawn.z >= d.areaMin.z && spawn.z <= d.areaMax.z;
            if (d.cue.empty() && atSpawn) {
                PresentationReplayText(t);
            }
        }
        return true;
    }
    return false;
}

bool GameScene::PresentationReplayText(int index)
{
    if (index < 0 || index >= static_cast<int>(m_stageObjects.texts.size()) || m_gameState != GameState::Playing) {
        return false;
    }
    const TextUiDef& d = m_stageObjects.texts[static_cast<std::size_t>(index)];
    // 演出の間だけ出す文は、その演出ごともう一度出す。
    if (!d.cue.empty()) {
        for (int i = 0; i < static_cast<int>(m_stageObjects.camCues.size()); ++i) {
            if (m_stageObjects.camCues[static_cast<std::size_t>(i)].name == d.cue) {
                return PresentationReplayCue(i);
            }
        }
        return false;
    }
    m_presentationPaused = false;
    if (m_textUiRuntime.size() != m_stageObjects.texts.size()) {
        m_textUiRuntime.resize(m_stageObjects.texts.size());
    }
    m_textUiRuntime[static_cast<std::size_t>(index)] = TextUiRuntime();
    if (std::find(m_forcedTextUiIndices.begin(), m_forcedTextUiIndices.end(), index) == m_forcedTextUiIndices.end()) {
        m_forcedTextUiIndices.push_back(index);
    }
    return true;
}

void GameScene::PresentationRestartStage()
{
    m_presentationPaused = false;
    PresentationSetObserving(false);
    RestartFromResultScreen();
}

void GameScene::PresentationGoToStage(StageId stageId)
{
    m_presentationPaused = false;
    PresentationSetObserving(false);
    StageSelection::SetSelectedStageId(stageId);
    StageSelection::ClearStageEditorEditor();
    StageSelection::ClearStageEditerRuntime();
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

// 次の人へ: パネルの設定を初めに戻してタイトルへ。
void GameScene::PresentationGoToTitle()
{
    m_presentationPaused = false;
    PresentationSetObserving(false);
    PresentationMode::SetPanelVisible(false);
    PresentationMode::SetTimeScale(1.0f);
    PresentationMode::SetInfiniteLives(false);
    PresentationMode::SetCollisionView(false);
    PresentationMode::SetHudHidden(false);
    SceneManager::RequestSceneChangeWithFade("TitleScene");
}

void GameScene::PresentationShowResult(bool gameOver)
{
    if (m_gameState != GameState::Playing || m_isDying) {
        return;
    }
    m_presentationPaused = false;
    PresentationSetObserving(false);
    StopStageCamCue();
    CancelWallEdit();
    if (gameOver) {
        m_livesRemaining = 0;
        EnterGameState(GameState::GameOver);
    }
    else {
        EnterGameState(GameState::Clear);
    }
}

void GameScene::PresentationOpenEditor()
{
    m_presentationPaused = false;
    PresentationSetObserving(false);
    PresentationMode::SetPanelVisible(false);
    StageSelection::EnterStageEditorEditor(m_currentStageId);
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

// -----------------------------
//  審査会パネル(ImGui の窓1つ)。
// -----------------------------
void GameScene::DrawPresentationPanel()
{
#if GAME_ENABLE_IMGUI
    if (!PresentationMode::ToolsEnabled() || !IsPresentationToolsUsable()) {
        return;
    }
    // 一時停止中は、パネルを隠していても上に小さく出す(止まっていることが分かるように)。
    if (IsPresentationFrozen()) {
        float vpX, vpY, vpW, vpH;
        GetGameUiViewport(vpX, vpY, vpW, vpH);
        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const float fontPx = std::round(18.0f * ImGuiSystem::GetHudScale());
        const char* text = U8(u8"II  一時停止中（F3 で再開）");
        const ImVec2 size = font->CalcTextSizeA(fontPx, 10000.0f, 0.0f, text);
        const ImVec2 center(vpX + vpW * 0.5f, vpY + 96.0f * ImGuiSystem::GetHudScale());
        DrawHudTextPlate(drawList, center, size, fontPx, 1.0f);
        drawList->AddText(font, fontPx, ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), IM_COL32(255, 255, 255, 245), text);
    }
    if (!PresentationMode::IsPanelVisible()) {
        return;
    }

    const float screenWidth = static_cast<float>(Application::GetWidth());
    ImGui::SetNextWindowPos(ImVec2(screenWidth - 16.0f, 16.0f), ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
    ImGui::SetNextWindowBgAlpha(0.92f);
    // キーボードでボタンが押されないようにする(遊んでいる人の Space などでパネルが動かないように)。
    ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
    // パネルを押せるのは、Alt を押してカーソルを出している間と観察カメラの間だけ。
    // それ以外はカーソルが隠れてキャラのカメラを回しているので、見えないカーソルでパネルが押されないようにする。
    // エディタではカーソルがいつも出ているので、いつでも押せる。
    const bool interactive = m_isStageEditorEditor || IsAltCursorReleaseHeld() || IsPresentationObserving();
    if (!interactive) {
        flags |= ImGuiWindowFlags_NoInputs;
    }
    bool open = true;
    if (!ImGui::Begin(U8(u8"審査会パネル（F2 で隠す）###PresentationPanel"), &open, flags)) {
        ImGui::End();
        return;
    }
    if (!open) {
        PresentationMode::SetPanelVisible(false);
    }

    ImGui::Text(U8(u8"ステージ: %s"), GetStageDisplayName(m_currentStageId));
    ImGui::TextDisabled("%s", interactive ? U8(u8"マウスで押せます")
        : U8(u8"Alt を押している間、マウスで押せます"));
    const bool playing = m_gameState == GameState::Playing && !m_isDying;

    // ---- 時間 ----
    ImGui::SeparatorText(U8(u8"時間"));
    if (ImGui::Button(m_presentationPaused ? U8(u8"再開する（F3）") : U8(u8"一時停止（F3）"), ImVec2(150.0f, 0.0f))) {
        PresentationSetPaused(!m_presentationPaused);
    }
    ImGui::SameLine();
    ImGui::TextUnformatted(U8(u8"速さ"));
    const float speeds[] = { 1.0f, 0.5f, 0.25f };
    const char* speedLabels[] = { "1x", "0.5x", "0.25x" };
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        if (ImGui::RadioButton(speedLabels[i], std::abs(PresentationMode::GetTimeScale() - speeds[i]) < 0.01f)) {
            PresentationMode::SetTimeScale(speeds[i]);
        }
    }

    // ---- 演出と文 ----
    ImGui::SeparatorText(U8(u8"演出と文をもう一度"));
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button(U8(u8"開始の演出（ゴールへ飛ぶカメラ）"), ImVec2(-FLT_MIN, 0.0f))) {
        PresentationReplayStartCue();
    }
    // 練習の説明の札を、もう一度1行目から出す(2026-11-26。説明を飛ばした後に見せ直す用)。
    if (!m_stageObjects.lessons.empty() && ImGui::Button(U8(u8"練習の説明（やることリストを最初から）"), ImVec2(-FLT_MIN, 0.0f))) {
        ResetLessonState();
    }
    const int cueCount = static_cast<int>(m_stageObjects.camCues.size());
    if (cueCount > 0) {
        m_presentationCueIndex = std::clamp(m_presentationCueIndex, 0, cueCount - 1);
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::BeginCombo("##cue", m_stageObjects.camCues[static_cast<std::size_t>(m_presentationCueIndex)].name.c_str())) {
            for (int i = 0; i < cueCount; ++i) {
                if (ImGui::Selectable(m_stageObjects.camCues[static_cast<std::size_t>(i)].name.c_str(), i == m_presentationCueIndex)) {
                    m_presentationCueIndex = i;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button(U8(u8"演出を出す"))) {
            PresentationReplayCue(m_presentationCueIndex);
        }
    }
    const int textCount = static_cast<int>(m_stageObjects.texts.size());
    if (textCount > 0) {
        m_presentationTextIndex = std::clamp(m_presentationTextIndex, 0, textCount - 1);
        // 一覧は文の中身で見せる(長い文は途中まで)。
        const auto textLabel = [this](int i) {
            const TextUiDef& d = m_stageObjects.texts[static_cast<std::size_t>(i)];
            std::string label = d.text;
            if (label.size() > 60) {
                // UTF-8 の途中で切らないよう、文字の頭まで戻す。
                std::size_t cut = 60;
                while (cut > 0 && (static_cast<unsigned char>(label[cut]) & 0xC0) == 0x80) {
                    --cut;
                }
                label = label.substr(0, cut) + "...";
            }
            return label + "##" + std::to_string(i);
        };
        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::BeginCombo("##text", textLabel(m_presentationTextIndex).c_str())) {
            for (int i = 0; i < textCount; ++i) {
                if (ImGui::Selectable(textLabel(i).c_str(), i == m_presentationTextIndex)) {
                    m_presentationTextIndex = i;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SameLine();
        if (ImGui::Button(U8(u8"文を出す"))) {
            PresentationReplayText(m_presentationTextIndex);
        }
    }

    // ---- 移動 ----
    ImGui::SeparatorText(U8(u8"移動"));
    const std::vector<PresentationWarpPoint> points = GetPresentationWarpPoints();
    m_presentationWarpIndex = std::clamp(m_presentationWarpIndex, 0, std::max(0, static_cast<int>(points.size()) - 1));
    ImGui::SetNextItemWidth(220.0f);
    if (!points.empty() && ImGui::BeginCombo("##warp", points[static_cast<std::size_t>(m_presentationWarpIndex)].label.c_str())) {
        for (int i = 0; i < static_cast<int>(points.size()); ++i) {
            if (ImGui::Selectable(points[static_cast<std::size_t>(i)].label.c_str(), i == m_presentationWarpIndex)) {
                m_presentationWarpIndex = i;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (ImGui::Button(U8(u8"ここへ移動"))) {
        PresentationWarpTo(m_presentationWarpIndex);
    }
    ImGui::EndDisabled();
    if (ImGui::Button(U8(u8"このステージを最初から"), ImVec2(-FLT_MIN, 0.0f))) {
        PresentationRestartStage();
    }

    // ---- ステージ ----
    // エディタでは出さない(ステージの切り替えは上のバーの scene、クリア画面の「次のステージへ」)。
    if (!m_isStageEditorEditor) {
    ImGui::SeparatorText(U8(u8"ステージへ飛ぶ"));
    int currentOrder = -1;
    for (int i = 0; i < 4; ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        const StageId id = kPresentationStages[i];
        if (id == m_currentStageId) {
            currentOrder = i;
        }
        const char* labels[] = { U8(u8"チュートリアル1"), U8(u8"チュートリアル2"), U8(u8"チュートリアル3"), U8(u8"ステージ1") };
        if (ImGui::Button(labels[i])) {
            PresentationGoToStage(id);
        }
    }
    ImGui::BeginDisabled(currentOrder <= 0);
    if (ImGui::Button(U8(u8"前のステージへ"))) {
        PresentationGoToStage(kPresentationStages[currentOrder - 1]);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(currentOrder < 0 || currentOrder >= 3);
    if (ImGui::Button(U8(u8"次のステージへ"))) {
        PresentationGoToStage(kPresentationStages[currentOrder + 1]);
    }
    ImGui::EndDisabled();
    }

    // ---- 見せ方 ----
    ImGui::SeparatorText(U8(u8"見せ方"));
    bool observing = m_presentationObserving;
    ImGui::BeginDisabled(!playing && !observing);
    if (ImGui::Checkbox(U8(u8"観察カメラ（F4）"), &observing)) {
        PresentationSetObserving(observing);
    }
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", U8(u8"キャラのカメラとは別のカメラ（操作はステージエディタと同じ）。\n"
            u8"ホイール: ズーム　Alt＋左ドラッグ: 回す　中ボタンドラッグ: 平行移動\n"
            u8"右ドラッグ: ズーム　Alt＋WASD: 移動\n観察中はキャラを動かさず、建築もしません。"));
    }
    if (m_presentationObserving) {
        ImGui::TextDisabled("%s", U8(u8"ホイール ズーム／Alt＋左ドラッグ 回す／中ドラッグ 平行移動／Alt＋WASD 移動"));
    }
    bool collision = PresentationMode::IsCollisionViewOn();
    if (ImGui::Checkbox(U8(u8"当たり判定を見せる"), &collision)) {
        PresentationMode::SetCollisionView(collision);
    }
    // 根元判定のつながり(GameSceneRootView.cpp)。
    DrawRootViewPresentationRows();
    bool hudHidden = PresentationMode::IsHudHidden();
    if (ImGui::Checkbox(U8(u8"HUD を隠す（ハート・進行バー・操作ガイド）"), &hudHidden)) {
        PresentationMode::SetHudHidden(hudHidden);
    }
    bool infiniteLives = PresentationMode::IsInfiniteLives();
    if (ImGui::Checkbox(U8(u8"ハートが減らない"), &infiniteLives)) {
        PresentationMode::SetInfiniteLives(infiniteLives);
    }
    // 建築の置き方(2026-12-07 依頼者「講評会でおかしくなったら前の置き方へすぐ戻せるように」)。
    if (IsFreeBuildStage() || UsesStagePlacementRule()) {
        int placeRule = GetPlacementRule();
        ImGui::TextUnformatted(U8(u8"建築の置き方"));
        ImGui::SameLine();
        bool placeChanged = ImGui::RadioButton(U8(u8"カーソルとカメラの向きで決める"), &placeRule, 2);
        ImGui::SameLine();
        placeChanged |= ImGui::RadioButton(U8(u8"目の前1マス（初期）"), &placeRule, 1);
        if (placeChanged) {
            SetPlacementRule(placeRule);
            m_aimLastValid = false;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", U8(u8"カーソルとカメラの向きで決める = カーソルの線で置くマスを、カメラの向きで壁・階段の向きを決める。\n目の前1マス（初期） = 前からの置き方。おかしい時はこちらへ戻す。"));
        }
    }
    // FPS の計測(部分ごとの時間。2026-11-19)。審査会で「60FPS を保っている」と見せる時に使う。
    bool frameProfiler = FrameProfiler::IsOverlayVisible();
    if (ImGui::Checkbox(U8(u8"FPS の計測を出す（F6）"), &frameProfiler)) {
        FrameProfiler::SetOverlayVisible(frameProfiler);
    }

    // ---- 画面 ----
    ImGui::SeparatorText(U8(u8"画面を出す"));
    ImGui::BeginDisabled(!playing);
    if (ImGui::Button(U8(u8"クリア画面"))) {
        PresentationShowResult(false);
    }
    ImGui::SameLine();
    if (ImGui::Button(U8(u8"ゲームオーバー画面"))) {
        PresentationShowResult(true);
    }
    ImGui::EndDisabled();

    // ---- その他 ----
    // エディタでは出さない(もうエディタにいる。タイトルへは上のバーの Title かポーズから)。
    if (m_isStageEditorEditor) {
        ImGui::End();
        return;
    }
    ImGui::SeparatorText(U8(u8"その他"));
    if (ImGui::Button(U8(u8"エディタで開く"))) {
        PresentationOpenEditor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", U8(u8"このステージをステージエディタで開きます。\nエディタの上のバーの「Title」で審査会モードのタイトルへ戻れます。"));
    }
    ImGui::SameLine();
    if (ImGui::Button(U8(u8"次の人へ（タイトルへ）"))) {
        PresentationGoToTitle();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", U8(u8"パネルの設定を初めに戻して、タイトルへ戻ります。"));
    }
    ImGui::End();
#endif
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本の命令(審査会モード)。
//    PRESENTATION on|off                  … 審査会モードに入る/出る(自走検証用。起動の引数の代わり)
//    PRESENTATION_ACTION pause|resume|speed <倍率>|startcue|cue <番号>|text <名前>|warp <番号>
//                        |restart|lives on|off|collision on|off|hud on|off|clear|gameover|panel on|off|observe on|off
//    ASSERT_OBSERVING 0|1                 … 観察カメラ(F4)に切り替わっているか
//    ASSERT_STAGE_UNLOCKED <ステージ名> 0|1 … ステージセレクトで選べるか
//    ASSERT_PRESENTATION_FROZEN 0|1       … パネルの一時停止で止まっているか
//    ASSERT_TEXT_SHOWING <名前> 0|1        … その文が今出ているか
//    ASSERT_WARP_POINTS <数>              … 移動先の数(スタート＋チェックポイント)
// -----------------------------
bool GameScene::ExecutePresentationScriptCommand(const std::string& command, std::istringstream& args)
{
    const auto fail = [this](const std::string& message) {
        m_debugScriptStatus = message;
        m_debugScriptActive = false;
    };
    const auto ok = [this](const std::string& name) {
        m_debugScriptStatus = name + ": OK";
    };
    const auto findText = [this](const std::string& name) -> int {
        for (int i = 0; i < static_cast<int>(m_stageObjects.texts.size()); ++i) {
            if (m_stageObjects.texts[static_cast<std::size_t>(i)].name == name) return i;
        }
        return -1;
    };

    if (command == "PRESENTATION") {
        std::string value;
        args >> value;
        PresentationMode::SetActive(value == "on");
        ok(command);
        return true;
    }
    if (command == "PRESENTATION_ACTION") {
        std::string action, value;
        args >> action >> value;
        const bool on = value == "on";
        bool done = true;
        if (action == "pause") PresentationSetPaused(true);
        else if (action == "resume") PresentationSetPaused(false);
        else if (action == "speed") PresentationMode::SetTimeScale(std::clamp(static_cast<float>(std::atof(value.c_str())), 0.05f, 1.0f));
        else if (action == "startcue") done = PresentationReplayStartCue();
        else if (action == "cue") done = PresentationReplayCue(std::atoi(value.c_str()));
        else if (action == "text") done = PresentationReplayText(findText(value));
        else if (action == "warp") done = PresentationWarpTo(std::atoi(value.c_str()));
        else if (action == "restart") PresentationRestartStage();
        else if (action == "lives") PresentationMode::SetInfiniteLives(on);
        else if (action == "collision") PresentationMode::SetCollisionView(on);
        else if (action == "hud") PresentationMode::SetHudHidden(!on);
        else if (action == "panel") PresentationMode::SetPanelVisible(on);
        else if (action == "clear") PresentationShowResult(false);
        else if (action == "gameover") PresentationShowResult(true);
        else if (action == "observe") {
            PresentationSetObserving(on);
            done = m_presentationObserving == on;
        }
        else if (action == "observe_orbit") {
            // observe_orbit <回す(ラジアン)> <上下(ラジアン)> <距離の倍率> … マウスの代わりに観察カメラを動かす(撮影用)
            float pitchDelta = 0.0f, distanceScale = 1.0f;
            args >> pitchDelta >> distanceScale;
            m_observeYaw += static_cast<float>(std::atof(value.c_str()));
            m_observePitch = std::clamp(m_observePitch + pitchDelta, -1.45f, 1.45f);
            m_observeDistance = std::clamp(m_observeDistance * std::max(0.05f, distanceScale), 10.0f, 30000.0f);
            done = m_presentationObserving;
        }
        else {
            fail("PRESENTATION_ACTION: unknown " + action);
            return true;
        }
        if (!done) {
            fail("PRESENTATION_ACTION: " + action + " " + value + " failed");
            return true;
        }
        ok(command + " " + action);
        return true;
    }
    if (command == "ASSERT_STAGE_UNLOCKED") {
        std::string name;
        int expected = 1;
        args >> name >> expected;
        StageId stageId = StageId::Tutorial1;
        if (!TryParseStageDebugName(name, stageId)) {
            fail("ASSERT_STAGE_UNLOCKED: bad stage " + name);
            return true;
        }
        const bool unlocked = IsStageUnlocked(stageId);
        if (unlocked != (expected != 0)) {
            fail("ASSERT_STAGE_UNLOCKED: " + name + " got " + std::to_string(unlocked ? 1 : 0));
            return true;
        }
        ok(command);
        return true;
    }
    if (command == "ASSERT_PRESENTATION_FROZEN") {
        int expected = 1;
        args >> expected;
        if (IsPresentationFrozen() != (expected != 0)) {
            fail("ASSERT_PRESENTATION_FROZEN: got " + std::to_string(IsPresentationFrozen() ? 1 : 0));
            return true;
        }
        ok(command);
        return true;
    }
    if (command == "ASSERT_TEXT_SHOWING") {
        std::string name;
        int expected = 1;
        args >> name >> expected;
        const int index = findText(name);
        if (index < 0) {
            fail("ASSERT_TEXT_SHOWING: no text " + name);
            return true;
        }
        const bool showing = index < static_cast<int>(m_textUiRuntime.size())
            && m_textUiRuntime[static_cast<std::size_t>(index)].state >= 1
            && m_textUiRuntime[static_cast<std::size_t>(index)].state <= 2;
        if (showing != (expected != 0)) {
            fail("ASSERT_TEXT_SHOWING: " + name + " got " + std::to_string(showing ? 1 : 0));
            return true;
        }
        ok(command);
        return true;
    }
    if (command == "ASSERT_OBSERVING") {
        int expected = 1;
        args >> expected;
        const bool observing = IsPresentationObserving() && CameraManager::IsActiveCamera("ObserveCamera");
        if (observing != (expected != 0)) {
            fail("ASSERT_OBSERVING: got " + std::to_string(observing ? 1 : 0));
            return true;
        }
        ok(command);
        return true;
    }
    if (command == "ASSERT_WARP_POINTS") {
        int expected = 0;
        args >> expected;
        const int count = static_cast<int>(GetPresentationWarpPoints().size());
        if (count != expected) {
            fail("ASSERT_WARP_POINTS: got " + std::to_string(count));
            return true;
        }
        ok(command);
        return true;
    }
    return false;
}
#endif
