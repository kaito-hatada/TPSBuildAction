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
bool GameScene::IsPresentationFrozen() const
{
    return PresentationMode::IsActive() && m_presentationPaused && !m_isStageEditorEditor
        && m_gameState == GameState::Playing;
}

bool GameScene::IsPresentationPanelCapturingMouse() const
{
#if GAME_ENABLE_IMGUI
    if (!PresentationMode::IsPanelVisible() || m_isStageEditorEditor || ImGui::GetCurrentContext() == nullptr) {
        return false;
    }
    return ImGui::GetIO().WantCaptureMouse;
#else
    return false;
#endif
}

// F2: パネルを出し入れ / F3: 一時停止と再開。審査会モードのゲーム中だけ。
void GameScene::UpdatePresentationInput()
{
    if (!PresentationMode::IsActive() || m_isStageEditorEditor) {
        return;
    }
    auto& input = CDirectInput::GetInstance();
    if (input.CheckKeyBufferTrigger(DIK_F2)) {
        PresentationMode::SetPanelVisible(!PresentationMode::IsPanelVisible());
    }
    if (input.CheckKeyBufferTrigger(DIK_F3)) {
        PresentationSetPaused(!m_presentationPaused);
    }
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

bool GameScene::PresentationReplayStartCue()
{
    for (int i = 0; i < static_cast<int>(m_stageObjects.camCues.size()); ++i) {
        if (m_stageObjects.camCues[static_cast<std::size_t>(i)].startOnSpawn) {
            return PresentationReplayCue(i);
        }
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
    m_forcedTextUiIndex = index;
    return true;
}

void GameScene::PresentationRestartStage()
{
    m_presentationPaused = false;
    RestartFromResultScreen();
}

void GameScene::PresentationGoToStage(StageId stageId)
{
    m_presentationPaused = false;
    StageSelection::SetSelectedStageId(stageId);
    StageSelection::ClearStageEditorEditor();
    StageSelection::ClearStageEditerRuntime();
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

// 次の人へ: パネルの設定を初めに戻してタイトルへ。
void GameScene::PresentationGoToTitle()
{
    m_presentationPaused = false;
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
    if (!PresentationMode::IsActive() || m_isStageEditorEditor) {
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
    const ImGuiWindowFlags flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoNavInputs | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings;
    bool open = true;
    if (!ImGui::Begin(U8(u8"審査会パネル（F2 で隠す）###PresentationPanel"), &open, flags)) {
        ImGui::End();
        return;
    }
    if (!open) {
        PresentationMode::SetPanelVisible(false);
    }

    ImGui::Text(U8(u8"ステージ: %s"), GetStageDisplayName(m_currentStageId));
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
        const char* labels[] = { U8(u8"チュートリアル1"), U8(u8"2"), U8(u8"3"), U8(u8"ステージ1") };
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

    // ---- 見せ方 ----
    ImGui::SeparatorText(U8(u8"見せ方"));
    bool collision = PresentationMode::IsCollisionViewOn();
    if (ImGui::Checkbox(U8(u8"当たり判定を見せる"), &collision)) {
        PresentationMode::SetCollisionView(collision);
    }
    bool hudHidden = PresentationMode::IsHudHidden();
    if (ImGui::Checkbox(U8(u8"HUD を隠す（ハート・進行バー・操作ガイド）"), &hudHidden)) {
        PresentationMode::SetHudHidden(hudHidden);
    }
    bool infiniteLives = PresentationMode::IsInfiniteLives();
    if (ImGui::Checkbox(U8(u8"ハートが減らない"), &infiniteLives)) {
        PresentationMode::SetInfiniteLives(infiniteLives);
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
//                        |restart|lives on|off|collision on|off|hud on|off|clear|gameover|panel on|off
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
