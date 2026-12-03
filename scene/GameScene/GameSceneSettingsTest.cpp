// -----------------------------
//  設定のテストとプレビュー(2026-11-21 依頼者確定。docs/第3回審査会/設定のテストとプレビュー.md)。
//  テスト: 設定画面で選んだ行の値だけを今のゲームに入れて遊んでみる。テスト中はクイックホイール
//          (コントローラーは右スティックの押し込み・キーボードは Tab)で 設定に戻る・切り替え・この設定に決める・キャンセル。
//          ホイールを開いていない時の Esc / Menu は、その設定の行へ一度に戻る。
//  プレビュー: 一部の行(ダッシュのカメラの揺れ・建築のボタンの長押し・編集の視点)で、録った映像を右の説明欄に流す。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

#ifndef SETTINGS_JP
#define SETTINGS_JP(text) reinterpret_cast<const char*>(u8##text)
#endif

// ---- テストできる行 ----

GameScene::SettingTestId GameScene::GetSelectedSettingTestId() const
{
    switch (m_settingsTab) {
    case SettingsTab::Game: {
        // 0 難易度は外す(途中で変えるとハートの数などが変わるため)。
        constexpr SettingTestId kGameRows[] = { SettingTestId::None, SettingTestId::DashToggle, SettingTestId::DashBob,
            SettingTestId::BuildHoldPlace, SettingTestId::EditView, SettingTestId::DashFov };
        return (m_gameSettingsRow >= 0 && m_gameSettingsRow < static_cast<int>(std::size(kGameRows)))
            ? kGameRows[m_gameSettingsRow] : SettingTestId::None;
    }
    case SettingsTab::Mouse:
        return (m_selectedMouseSensitivityAxis == MouseSensitivityAxis::X) ? SettingTestId::MouseSensX : SettingTestId::MouseSensY;
    case SettingsTab::Controller: {
        // 行の並びは DrawControllerSettingsUI と同じ(割り当ての行・初めに戻すはテストしない)。
        constexpr SettingTestId kPadRows[] = { SettingTestId::PadSensX, SettingTestId::PadSensY, SettingTestId::PadEditSensX,
            SettingTestId::PadEditSensY, SettingTestId::PadInvertY, SettingTestId::PadDeadLeft, SettingTestId::PadDeadRight };
        return (m_controllerSettingsRow >= 0 && m_controllerSettingsRow < static_cast<int>(std::size(kPadRows)))
            ? kPadRows[m_controllerSettingsRow] : SettingTestId::None;
    }
    default:
        return SettingTestId::None;
    }
}

const char* GameScene::GetSettingTestName(SettingTestId id)
{
    switch (id) {
    case SettingTestId::DashToggle: return SETTINGS_JP("ダッシュの入力");
    case SettingTestId::DashBob: return SETTINGS_JP("ダッシュのカメラの揺れ");
    case SettingTestId::DashFov: return SETTINGS_JP("ダッシュで視野を広げる");
    case SettingTestId::BuildHoldPlace: return SETTINGS_JP("建築のボタンの長押し");
    case SettingTestId::EditView: return SETTINGS_JP("編集の視点");
    case SettingTestId::MouseSensX: return SETTINGS_JP("カメラの感度(横)");
    case SettingTestId::MouseSensY: return SETTINGS_JP("カメラの感度(縦)");
    case SettingTestId::PadSensX: return SETTINGS_JP("右スティックの感度(X)");
    case SettingTestId::PadSensY: return SETTINGS_JP("右スティックの感度(Y)");
    case SettingTestId::PadEditSensX: return SETTINGS_JP("編集の感度(X)");
    case SettingTestId::PadEditSensY: return SETTINGS_JP("編集の感度(Y)");
    case SettingTestId::PadInvertY: return SETTINGS_JP("右スティックの上下を逆にする");
    case SettingTestId::PadDeadLeft: return SETTINGS_JP("左スティックのデッドゾーン");
    case SettingTestId::PadDeadRight: return SETTINGS_JP("右スティックのデッドゾーン");
    default: return "";
    }
}

bool GameScene::IsSettingTestOnOff(SettingTestId id)
{
    return id == SettingTestId::DashToggle || id == SettingTestId::DashBob || id == SettingTestId::DashFov || id == SettingTestId::BuildHoldPlace
        || id == SettingTestId::EditView || id == SettingTestId::PadInvertY;
}

int GameScene::ReadSettingTestValue(const GameSettingsSnapshot& s, SettingTestId id)
{
    switch (id) {
    case SettingTestId::DashToggle: return s.dashToggle ? 1 : 0;
    case SettingTestId::DashBob: return s.dashCameraBob ? 1 : 0;
    case SettingTestId::DashFov: return s.dashFov ? 1 : 0;
    case SettingTestId::BuildHoldPlace: return s.buildHoldPlace ? 1 : 0;
    case SettingTestId::EditView: return s.fortniteEditView ? 1 : 0;
    case SettingTestId::MouseSensX: return s.mouseSensitivityXPercent;
    case SettingTestId::MouseSensY: return s.mouseSensitivityYPercent;
    case SettingTestId::PadSensX: return s.stickSensitivityXPercent;
    case SettingTestId::PadSensY: return s.stickSensitivityYPercent;
    case SettingTestId::PadEditSensX: return s.editSensitivityXPercent;
    case SettingTestId::PadEditSensY: return s.editSensitivityYPercent;
    case SettingTestId::PadInvertY: return s.stickInvertY ? 1 : 0;
    case SettingTestId::PadDeadLeft: return s.leftDeadZonePercent;
    case SettingTestId::PadDeadRight: return s.rightDeadZonePercent;
    default: return 0;
    }
}

void GameScene::WriteSettingTestValue(GameSettingsSnapshot& s, SettingTestId id, int value)
{
    switch (id) {
    case SettingTestId::DashToggle: s.dashToggle = value != 0; break;
    case SettingTestId::DashBob: s.dashCameraBob = value != 0; break;
    case SettingTestId::DashFov: s.dashFov = value != 0; break;
    case SettingTestId::BuildHoldPlace: s.buildHoldPlace = value != 0; break;
    case SettingTestId::EditView: s.fortniteEditView = value != 0; break;
    case SettingTestId::MouseSensX: s.mouseSensitivityXPercent = value; break;
    case SettingTestId::MouseSensY: s.mouseSensitivityYPercent = value; break;
    case SettingTestId::PadSensX: s.stickSensitivityXPercent = value; break;
    case SettingTestId::PadSensY: s.stickSensitivityYPercent = value; break;
    case SettingTestId::PadEditSensX: s.editSensitivityXPercent = value; break;
    case SettingTestId::PadEditSensY: s.editSensitivityYPercent = value; break;
    case SettingTestId::PadInvertY: s.stickInvertY = value != 0; break;
    case SettingTestId::PadDeadLeft: s.leftDeadZonePercent = value; break;
    case SettingTestId::PadDeadRight: s.rightDeadZonePercent = value; break;
    default: break;
    }
}

std::string GameScene::FormatSettingTestValue(SettingTestId id, int value)
{
    switch (id) {
    case SettingTestId::DashToggle: return value != 0 ? SETTINGS_JP("切り替え") : SETTINGS_JP("押している間");
    case SettingTestId::DashBob: return value != 0 ? SETTINGS_JP("オン") : SETTINGS_JP("オフ");
    case SettingTestId::DashFov: return value != 0 ? SETTINGS_JP("オン") : SETTINGS_JP("オフ");
    case SettingTestId::BuildHoldPlace: return value != 0 ? SETTINGS_JP("置く") : SETTINGS_JP("置かない");
    case SettingTestId::EditView: return value != 0 ? SETTINGS_JP("Fortnite") : SETTINGS_JP("カーソル");
    case SettingTestId::PadInvertY: return value != 0 ? SETTINGS_JP("オン") : SETTINGS_JP("オフ");
    default: return std::to_string(value) + "%";
    }
}

// ---- テストの始まりと終わり ----

void GameScene::ApplySettingTestValue(int value)
{
    auto& settings = GameSettings::GetInstance();
    GameSettingsSnapshot live = settings.CreateSnapshot();
    WriteSettingTestValue(live, m_settingTestId, value);
    settings.ApplySnapshot(live);   // 保存はしない(決める時だけ)
    ApplyDebugSettings();
    m_settingTestApplied = value;
}

bool GameScene::BeginSettingTest()
{
    const SettingTestId id = GetSelectedSettingTestId();
    if (id == SettingTestId::None || !m_hasEditingSettings) {
        return false;
    }
    m_settingTestId = id;
    m_settingTestBefore = ReadSettingTestValue(GameSettings::GetInstance().CreateSnapshot(), id);
    m_settingTestValue = ReadSettingTestValue(m_editingSettings, id);
    m_settingTestEditing = m_editingSettings;
    m_settingTestTab = m_settingsTab;
    m_settingTestRow = (m_settingsTab == SettingsTab::Game) ? m_gameSettingsRow
        : (m_settingsTab == SettingsTab::Mouse) ? ((m_selectedMouseSensitivityAxis == MouseSensitivityAxis::X) ? 0 : 1)
        : m_controllerSettingsRow;
    ClosePreview();
    ApplySettingTestValue(m_settingTestValue);
    ResumeGameplay();
    m_settingTestActive = true;
    m_settingWheelOpen = false;
    m_settingWheelIndex = 0;
    SoundManager::PlaySE(SeId::UiSelect);
    return true;
}

void GameScene::ReturnToTestedSetting()
{
    if (!m_settingTestActive) {
        return;
    }
    // ゲームの値はテストの前へ戻し、試していた値は設定画面の「保存していない変更」として残す(保存すれば入る)。
    ApplySettingTestValue(m_settingTestBefore);
    m_settingTestActive = false;
    m_settingWheelOpen = false;
    if (m_isWallEditMode) {
        CancelWallEdit();
    }
    m_editingSettings = m_settingTestEditing;
    WriteSettingTestValue(m_editingSettings, m_settingTestId, m_settingTestValue);
    m_hasEditingSettings = true;
    m_settingsTab = m_settingTestTab;
    if (m_settingTestTab == SettingsTab::Game) {
        m_gameSettingsRow = m_settingTestRow;
    }
    else if (m_settingTestTab == SettingsTab::Mouse) {
        m_selectedMouseSensitivityAxis = (m_settingTestRow == 0) ? MouseSensitivityAxis::X : MouseSensitivityAxis::Y;
    }
    else {
        m_controllerSettingsRow = m_settingTestRow;
        m_controllerSettingsColumn = 0;
        m_controllerSettingsScrollToRow = true;
    }
    m_confirmDialog = PauseConfirmDialog::None;
    m_keyConfigMessage.clear();
    m_pauseUiState = PauseUiState::Settings;
    SoundManager::PlaySE(SeId::UiSelect);
}

void GameScene::ToggleSettingTest()
{
    if (!m_settingTestActive) {
        return;
    }
    // 2つから選ぶ行は反対の値へ。数値の行は「試している値」と「テストの前の値」を入れ替える(比べられるように)。
    const int next = IsSettingTestOnOff(m_settingTestId)
        ? (m_settingTestApplied != 0 ? 0 : 1)
        : (m_settingTestApplied == m_settingTestValue ? m_settingTestBefore : m_settingTestValue);
    ApplySettingTestValue(next);
}

void GameScene::ConfirmSettingTest()
{
    if (!m_settingTestActive) {
        return;
    }
    // 今ゲームに入っている値(切り替えた後なら切り替えた値)を、その行だけ保存する。ほかの行は保存しない。
    GameSettings::GetInstance().Save();
    m_keyConfigMessage = kUiSettingsApplied;
    m_settingTestActive = false;
    m_settingWheelOpen = false;
    SoundManager::PlaySE(SeId::UiSelect);
}

void GameScene::CancelSettingTest()
{
    if (!m_settingTestActive) {
        return;
    }
    ApplySettingTestValue(m_settingTestBefore);
    m_settingTestActive = false;
    m_settingWheelOpen = false;
    SoundManager::PlaySE(SeId::UiSelect);
}

void GameScene::ExecuteSettingWheelItem(int index)
{
    switch (index) {
    case 0: ReturnToTestedSetting(); break;
    case 1: ToggleSettingTest(); m_settingWheelOpen = false; break;
    case 2: ConfirmSettingTest(); break;
    case 3: CancelSettingTest(); break;
    default: break;
    }
}

// ---- テスト中の入力(ゲーム中。UpdatePauseUiInput から) ----

void GameScene::UpdateSettingTestInput()
{
    auto& input = CDirectInput::GetInstance();
    auto& settings = GameSettings::GetInstance();
    const auto& pad = GamepadInput::GetInstance();
    const PadButton pausePadButton = settings.GetPadBinding(InputAction::Pause);
    const bool pausePressed = input.CheckKeyBufferTrigger(DIK_ESCAPE) || settings.IsActionTriggered(InputAction::Pause)
        || (pausePadButton != PadButton::None && pad.IsTriggered(pausePadButton));
    const bool wheelPressed = input.CheckKeyBufferTrigger(DIK_TAB) || pad.IsTriggered(PadButton::RStick);

    if (!m_settingWheelOpen) {
        if (pausePressed) {
            ReturnToTestedSetting();   // その設定の行へ一度に戻る
        }
        else if (wheelPressed && m_gameState == GameState::Playing) {
            m_settingWheelOpen = true;
            m_settingWheelIndex = 0;
            m_settingWheelMouseX = 0.0f;
            m_settingWheelMouseY = 0.0f;
            SoundManager::PlaySE(SeId::UiSelect);
        }
        return;
    }

    // ---- ホイールを開いている間(ゲームは止まる) ----
    if (pausePressed || wheelPressed) {
        m_settingWheelOpen = false;   // 閉じるだけ(テストは続く)
        return;
    }
    // 欄は上(0)・右(1)・下(2)・左(3)。右スティック・矢印・マウスの向きで選ぶ。
    int picked = -1;
    const float rx = pad.GetRightX();
    const float ry = pad.GetRightY();
    if (rx * rx + ry * ry > 0.5f * 0.5f) {
        picked = (std::abs(rx) > std::abs(ry)) ? (rx > 0.0f ? 1 : 3) : (ry > 0.0f ? 0 : 2);
    }
    if (input.CheckKeyBufferTrigger(DIK_UP)) picked = 0;
    if (input.CheckKeyBufferTrigger(DIK_RIGHT)) picked = 1;
    if (input.CheckKeyBufferTrigger(DIK_DOWN)) picked = 2;
    if (input.CheckKeyBufferTrigger(DIK_LEFT)) picked = 3;
    m_settingWheelMouseX += static_cast<float>(input.GetMouseMoveX());
    m_settingWheelMouseY += static_cast<float>(input.GetMouseMoveY());
    if (m_settingWheelMouseX * m_settingWheelMouseX + m_settingWheelMouseY * m_settingWheelMouseY > 40.0f * 40.0f) {
        picked = (std::abs(m_settingWheelMouseX) > std::abs(m_settingWheelMouseY))
            ? (m_settingWheelMouseX > 0.0f ? 1 : 3) : (m_settingWheelMouseY < 0.0f ? 0 : 2);
        m_settingWheelMouseX = 0.0f;
        m_settingWheelMouseY = 0.0f;
    }
    if (picked >= 0 && picked != m_settingWheelIndex) {
        m_settingWheelIndex = picked;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    const bool confirm = pad.IsTriggered(PadButton::A) || input.CheckKeyBufferTrigger(DIK_RETURN)
        || input.CheckKeyBufferTrigger(DIK_SPACE) || input.GetMouseButtonTrigger(0);
    if (confirm) {
        ExecuteSettingWheelItem(m_settingWheelIndex);
    }
}

// ---- プレビュー ----

const char* GameScene::GetSelectedPreviewName() const
{
    if (m_settingsTab != SettingsTab::Game) {
        return nullptr;
    }
    switch (m_gameSettingsRow) {
    case 2: return "DashBob";
    case 3: return "BuildHoldPlace";
    case 4: return "EditView";
    case 5: return "DashFov";
    default: return nullptr;
    }
}

void GameScene::ClosePreview()
{
    if (m_preview) {
        m_preview->Close();
    }
    m_previewName.clear();
    m_previewMissing = false;
}

void GameScene::TogglePreview()
{
    const char* name = GetSelectedPreviewName();
    if (!name) {
        return;
    }
    if (m_previewName == name) {
        ClosePreview();   // もう一度押したら止める
        return;
    }
    ClosePreview();
    if (!m_preview) {
        m_preview = std::make_unique<VideoPreview>();
    }
    m_previewName = name;
    const std::string path = std::string("assets/preview/") + name + ".mp4";
    m_previewMissing = !m_preview->Open(std::wstring(path.begin(), path.end()));
    SoundManager::PlaySE(SeId::UiSelect);
}

// ---- 台本(Debug / Develop だけ) ----

#if GAME_ENABLE_DEBUG_UI
bool GameScene::ExecuteDebugScriptSettingTestCommand(const std::string& command, std::istringstream& args)
{
    const auto fail = [this](const std::string& message) {
        m_debugScriptStatus = message;
        m_debugScriptActive = false;
    };
    const auto parseId = [](const std::string& name) {
        if (name == "dashToggle") return SettingTestId::DashToggle;
        if (name == "dashBob") return SettingTestId::DashBob;
        if (name == "dashFov") return SettingTestId::DashFov;
        if (name == "holdPlace") return SettingTestId::BuildHoldPlace;
        if (name == "editView") return SettingTestId::EditView;
        if (name == "mouseX") return SettingTestId::MouseSensX;
        if (name == "padX") return SettingTestId::PadSensX;
        if (name == "padDeadLeft") return SettingTestId::PadDeadLeft;
        return SettingTestId::None;
    };
    if (command == "SETTING_SELECT") {
        // SETTING_SELECT game|mouse|controller <行> … 設定画面を開いてその行を選ぶ(ポーズ → 設定)。
        std::string tab;
        int row = 0;
        args >> tab >> row;
        OpenPauseMenu();
        OpenSettings();
        if (tab == "game") { m_settingsTab = SettingsTab::Game; m_gameSettingsRow = row; }
        else if (tab == "mouse") { m_settingsTab = SettingsTab::Mouse; m_selectedMouseSensitivityAxis = (row == 0) ? MouseSensitivityAxis::X : MouseSensitivityAxis::Y; }
        else { m_settingsTab = SettingsTab::Controller; m_controllerSettingsRow = row; }
        m_debugScriptStatus = "SETTING_SELECT: OK";
        return true;
    }
    if (command == "SETTING_EDIT") {
        // SETTING_EDIT <名前> <値> … 設定画面の中の値だけ変える(保存しない)。
        std::string name;
        int value = 0;
        args >> name >> value;
        WriteSettingTestValue(m_editingSettings, parseId(name), value);
        m_debugScriptStatus = "SETTING_EDIT: OK";
        return true;
    }
    if (command == "SETTING_TEST") {
        // SETTING_TEST … 設定画面のテストのボタンを押す。
        if (!BeginSettingTest()) fail("SETTING_TEST: cannot test this row");
        else m_debugScriptStatus = "SETTING_TEST: OK";
        return true;
    }
    if (command == "SETTING_WHEEL") {
        // SETTING_WHEEL open|close|<0〜3> … ホイールを開く・閉じる・欄を選んで決める。
        std::string what;
        args >> what;
        if (what == "open") { m_settingWheelOpen = m_settingTestActive; m_settingWheelIndex = 0; }
        else if (what == "close") { m_settingWheelOpen = false; }
        else { m_settingWheelIndex = std::clamp(std::atoi(what.c_str()), 0, 3); ExecuteSettingWheelItem(m_settingWheelIndex); }
        m_debugScriptStatus = "SETTING_WHEEL: OK";
        return true;
    }
    if (command == "SETTING_TEST_ESC") {
        // テスト中の Esc / Menu と同じ(ホイールが開いていれば閉じる、閉じていれば設定の行へ戻る)。
        if (m_settingWheelOpen) m_settingWheelOpen = false;
        else ReturnToTestedSetting();
        m_debugScriptStatus = "SETTING_TEST_ESC: OK";
        return true;
    }
    if (command == "ASSERT_SETTING_TEST") {
        // ASSERT_SETTING_TEST <テスト中 0|1> [<ホイール 0|1>]
        int want = 0;
        int wantWheel = -1;
        args >> want >> wantWheel;
        if (m_settingTestActive != (want != 0) || (wantWheel >= 0 && m_settingWheelOpen != (wantWheel != 0))) {
            fail("ASSERT_SETTING_TEST: active " + std::to_string(m_settingTestActive ? 1 : 0) + " wheel " + std::to_string(m_settingWheelOpen ? 1 : 0));
        }
        else m_debugScriptStatus = "ASSERT_SETTING_TEST: OK";
        return true;
    }
    if (command == "ASSERT_SETTING_LIVE" || command == "ASSERT_SETTING_EDITING") {
        // ASSERT_SETTING_LIVE <名前> <値> … 今ゲームに入っている値。ASSERT_SETTING_EDITING は設定画面の中の値。
        std::string name;
        int want = 0;
        args >> name >> want;
        const SettingTestId id = parseId(name);
        const int got = (command == "ASSERT_SETTING_LIVE")
            ? ReadSettingTestValue(GameSettings::GetInstance().CreateSnapshot(), id) : ReadSettingTestValue(m_editingSettings, id);
        if (id == SettingTestId::None || got != want) fail(command + ": " + name + " want " + std::to_string(want) + " got " + std::to_string(got));
        else m_debugScriptStatus = command + ": OK";
        return true;
    }
    if (command == "PREVIEW_TOGGLE") {
        TogglePreview();
        m_debugScriptStatus = "PREVIEW_TOGGLE: " + m_previewName + (m_previewMissing ? " missing" : "");
        return true;
    }
    if (command == "PREVIEW_OPEN_FILE") {
        // PREVIEW_OPEN_FILE <パス> … 決まった名前ではなく、そのファイルを流す(再生の確かめ用)。
        std::string path;
        args >> path;
        ClosePreview();
        if (!m_preview) m_preview = std::make_unique<VideoPreview>();
        m_previewName = "test";
        m_previewMissing = !m_preview->Open(std::wstring(path.begin(), path.end()));
        m_debugScriptStatus = std::string("PREVIEW_OPEN_FILE: ") + (m_previewMissing ? "missing" : "OK");
        return true;
    }
    if (command == "ASSERT_PREVIEW_VIDEO") {
        // ASSERT_PREVIEW_VIDEO <開いている 0|1> [<最低のコマ数>]
        int want = 0;
        int minFrames = 0;
        args >> want >> minFrames;
        const bool open = m_preview && m_preview->IsOpen();
        const int frames = open ? m_preview->GetFramesShown() : 0;
        if (open != (want != 0) || frames < minFrames) {
            fail("ASSERT_PREVIEW_VIDEO: open " + std::to_string(open ? 1 : 0) + " frames " + std::to_string(frames)
                + (m_previewMissing ? " missing" : ""));
        }
        else m_debugScriptStatus = "ASSERT_PREVIEW_VIDEO: OK frames " + std::to_string(frames);
        return true;
    }
    if (command == "PREVIEW_UPDATE") {
        // PREVIEW_UPDATE <秒> … 描かなくても(自走検証の透明な窓でも)映像を進める。
        float seconds = 0.0f;
        args >> seconds;
        if (m_preview) m_preview->Update(seconds);
        m_debugScriptStatus = "PREVIEW_UPDATE: OK";
        return true;
    }
    return false;
}
#endif
