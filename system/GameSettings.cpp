#include "system/GameSettings.h"
#include "DebugOutputPath.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#include "system/CDirectInput.h"

namespace
{
constexpr const char* kSettingsFileName = "GameSettings.txt";
constexpr float kSensitivityUnit = 0.0001f;

int ClampPercent(int value)
{
    return std::clamp(value, 0, 100);
}

const char* KeyNameFromCode(int code)
{
    switch (code) {
    case DIK_ESCAPE: return "ESC";
    case DIK_1: return "1";
    case DIK_2: return "2";
    case DIK_3: return "3";
    case DIK_4: return "4";
    case DIK_5: return "5";
    case DIK_6: return "6";
    case DIK_7: return "7";
    case DIK_8: return "8";
    case DIK_9: return "9";
    case DIK_0: return "0";
    case DIK_MINUS: return "-";
    case DIK_EQUALS: return "=";
    case DIK_BACK: return "BACKSPACE";
    case DIK_TAB: return "TAB";
    case DIK_Q: return "Q";
    case DIK_W: return "W";
    case DIK_E: return "E";
    case DIK_R: return "R";
    case DIK_T: return "T";
    case DIK_Y: return "Y";
    case DIK_U: return "U";
    case DIK_I: return "I";
    case DIK_O: return "O";
    case DIK_P: return "P";
    case DIK_LBRACKET: return "[";
    case DIK_RBRACKET: return "]";
    case DIK_RETURN: return "ENTER";
    case DIK_LCONTROL: return "LEFT CTRL";
    case DIK_A: return "A";
    case DIK_S: return "S";
    case DIK_D: return "D";
    case DIK_F: return "F";
    case DIK_G: return "G";
    case DIK_H: return "H";
    case DIK_J: return "J";
    case DIK_K: return "K";
    case DIK_L: return "L";
    case DIK_SEMICOLON: return ";";
    case DIK_APOSTROPHE: return "'";
    case DIK_GRAVE: return "`";
    case DIK_LSHIFT: return "LEFT SHIFT";
    case DIK_BACKSLASH: return "\\";
    case DIK_Z: return "Z";
    case DIK_X: return "X";
    case DIK_C: return "C";
    case DIK_V: return "V";
    case DIK_B: return "B";
    case DIK_N: return "N";
    case DIK_M: return "M";
    case DIK_COMMA: return ",";
    case DIK_PERIOD: return ".";
    case DIK_SLASH: return "/";
    case DIK_RSHIFT: return "RIGHT SHIFT";
    case DIK_MULTIPLY: return "NUM *";
    case DIK_LMENU: return "LEFT ALT";
    case DIK_SPACE: return "SPACE";
    case DIK_CAPITAL: return "CAPS LOCK";
    case DIK_F1: return "F1";
    case DIK_F2: return "F2";
    case DIK_F3: return "F3";
    case DIK_F4: return "F4";
    case DIK_F5: return "F5";
    case DIK_F6: return "F6";
    case DIK_F7: return "F7";
    case DIK_F8: return "F8";
    case DIK_F9: return "F9";
    case DIK_F10: return "F10";
    case DIK_NUMLOCK: return "NUM LOCK";
    case DIK_SCROLL: return "SCROLL LOCK";
    case DIK_NUMPAD7: return "NUM 7";
    case DIK_NUMPAD8: return "NUM 8";
    case DIK_NUMPAD9: return "NUM 9";
    case DIK_SUBTRACT: return "NUM -";
    case DIK_NUMPAD4: return "NUM 4";
    case DIK_NUMPAD5: return "NUM 5";
    case DIK_NUMPAD6: return "NUM 6";
    case DIK_ADD: return "NUM +";
    case DIK_NUMPAD1: return "NUM 1";
    case DIK_NUMPAD2: return "NUM 2";
    case DIK_NUMPAD3: return "NUM 3";
    case DIK_NUMPAD0: return "NUM 0";
    case DIK_DECIMAL: return "NUM .";
    case DIK_F11: return "F11";
    case DIK_F12: return "F12";
    case DIK_RCONTROL: return "RIGHT CTRL";
    case DIK_RMENU: return "RIGHT ALT";
    case DIK_HOME: return "HOME";
    case DIK_UP: return "UP";
    case DIK_PRIOR: return "PAGE UP";
    case DIK_LEFT: return "LEFT";
    case DIK_RIGHT: return "RIGHT";
    case DIK_END: return "END";
    case DIK_DOWN: return "DOWN";
    case DIK_NEXT: return "PAGE DOWN";
    case DIK_INSERT: return "INSERT";
    case DIK_DELETE: return "DELETE";
    default: break;
    }

    thread_local std::string name;
    name = "KEY " + std::to_string(code);
    return name.c_str();
}

const char* MouseNameFromCode(int code)
{
    switch (code) {
    case 0: return "MOUSE LEFT";
    case 1: return "MOUSE RIGHT";
    case 2: return "MOUSE MIDDLE";
    case 3: return "MOUSE 4";
    case 4: return "MOUSE 5";
    default: break;
    }

    thread_local std::string name;
    name = "MOUSE " + std::to_string(code + 1);
    return name.c_str();
}
}

GameSettings& GameSettings::GetInstance()
{
    static GameSettings instance;
    return instance;
}

GameSettings::GameSettings()
{
    ResetToDefault();
}

// -----------------------------
//  ゲームモード(難易度)の名前。表示は日本語、保存は英語の短い名前にする。
// -----------------------------
const char* GetDifficultyDisplayName(GameDifficulty difficulty)
{
    switch (difficulty) {
    case GameDifficulty::Intermediate: return "\xE4\xB8\xAD\xE7\xB4\x9A\xE8\x80\x85";   // 中級者
    case GameDifficulty::Expert:       return "\xE4\xB8\x8A\xE7\xB4\x9A\xE8\x80\x85";   // 上級者
    default:                           return "\xE5\x88\x9D\xE5\xBF\x83\xE8\x80\x85";   // 初心者
    }
}

const char* GetDifficultyDescription(GameDifficulty difficulty)
{
    switch (difficulty) {
    // 矢印と操作の札を消す(ステージの説明とカメラ演出は残る)
    case GameDifficulty::Intermediate:
        return "\xE7\x9F\xA2\xE5\x8D\xB0\xE3\x81\xA8\xE6\x93\x8D\xE4\xBD\x9C\xE3\x81\xAE\xE6\x9C\xAD\xE3\x82\x92\xE6\xB6\x88\xE3\x81\x99";
    // ヒントをすべて消す
    case GameDifficulty::Expert:
        return "\xE3\x83\x92\xE3\x83\xB3\xE3\x83\x88\xE3\x82\x92\xE3\x81\x99\xE3\x81\xB9\xE3\x81\xA6\xE6\xB6\x88\xE3\x81\x99";
    // ヒントをすべて出す
    default:
        return "\xE3\x83\x92\xE3\x83\xB3\xE3\x83\x88\xE3\x82\x92\xE3\x81\x99\xE3\x81\xB9\xE3\x81\xA6\xE5\x87\xBA\xE3\x81\x99";
    }
}

const char* GetDifficultySaveName(GameDifficulty difficulty)
{
    switch (difficulty) {
    case GameDifficulty::Intermediate: return "Intermediate";
    case GameDifficulty::Expert:       return "Expert";
    default:                           return "Beginner";
    }
}

bool TryParseDifficultyName(const std::string& name, GameDifficulty& outDifficulty)
{
    if (name == "Beginner")     { outDifficulty = GameDifficulty::Beginner;     return true; }
    if (name == "Intermediate") { outDifficulty = GameDifficulty::Intermediate; return true; }
    if (name == "Expert")       { outDifficulty = GameDifficulty::Expert;       return true; }
    return false;
}

void GameSettings::SetDifficulty(GameDifficulty difficulty)
{
    if (static_cast<int>(difficulty) < 0 || difficulty >= GameDifficulty::Count) {
        return;
    }
    m_difficulty = difficulty;
}


void GameSettings::Load()
{
    ResetToDefault();

    std::ifstream file(kSettingsFileName);
    if (!file) {
        return;
    }

    int version = 1;
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream stream(line);
        std::string key;
        stream >> key;
        if (key.empty() || key[0] == '#') {
            continue;
        }

        if (key == "Version") {
            stream >> version;
            continue;
        }

        if (key == "Difficulty") {
            std::string name;
            GameDifficulty parsed = GameDifficulty::Beginner;
            if ((stream >> name) && TryParseDifficultyName(name, parsed)) {
                m_difficulty = parsed;
            }
            continue;
        }

        if (key == "EditMode") {
            std::string name;
            if (stream >> name) {
                m_editMode = (name == "List") ? EditInputMode::List : EditInputMode::Cells;
            }
            continue;
        }

        // ダッシュの入力と、ダッシュ中のカメラの揺れ(2026-11-17。行が無い古いファイルは初めの値 = 切り替え・揺れあり)。
        if (key == "DashToggle") {
            int value = 1;
            if (stream >> value) {
                m_dashToggle = value != 0;
            }
            continue;
        }
        if (key == "DashCameraBob") {
            int value = 1;
            if (stream >> value) {
                m_dashCameraBob = value != 0;
            }
            continue;
        }
        if (key == "DashFov") {
            int value = 1;
            if (stream >> value) {
                m_dashFov = value != 0;
            }
            continue;
        }
        // 建築のボタンの長押しで置く・編集の視点(2026-11-19。行が無い古いファイルは初めの値 = 長押しで置く・Fortnite)。
        if (key == "BuildHoldPlace") {
            int value = 1;
            if (stream >> value) {
                m_buildHoldPlace = value != 0;
            }
            continue;
        }
        if (key == "EditView") {
            std::string name;
            if (stream >> name) {
                m_fortniteEditView = (name != "Cursor");
            }
            continue;
        }

        if (key == "MouseSensitivityX") {
            int value = 0;
            if (stream >> value) {
                SetMouseSensitivityXPercent(value);
            }
            continue;
        }

        if (key == "MouseSensitivityY") {
            int value = 0;
            if (stream >> value) {
                SetMouseSensitivityYPercent(value);
            }
            continue;
        }

        // ---- コントローラー ----
        if (key == "PadBind") {
            std::string actionName, buttonName;
            if (stream >> actionName >> buttonName) {
                const auto action = ActionFromName(actionName);
                if (action) {
                    m_padBindings[ToIndex(*action)] = GamepadInput::ButtonFromName(buttonName);
                }
            }
            continue;
        }
        if (key == "StickSensitivity") {
            // 11/09 より前の設定ファイル(横と縦が1つ)。両方に同じ値を入れる。
            int value = 0;
            if (stream >> value) {
                SetStickSensitivityPercent(value, value);
            }
            continue;
        }
        if (key == "StickSensitivityX" || key == "StickSensitivityY") {
            int value = 0;
            if (stream >> value) {
                if (key == "StickSensitivityX") SetStickSensitivityPercent(value, m_stickSensitivityYPercent);
                else SetStickSensitivityPercent(m_stickSensitivityXPercent, value);
            }
            continue;
        }
        if (key == "StickInvertY") {
            int value = 0;
            if (stream >> value) {
                m_stickInvertY = (value != 0);
            }
            continue;
        }
        if (key == "PadEditSensitivityX" || key == "PadEditSensitivityY") {
            int value = 0;
            if (stream >> value) {
                if (key == "PadEditSensitivityX") SetEditSensitivityPercent(value, m_editSensitivityYPercent);
                else SetEditSensitivityPercent(m_editSensitivityXPercent, value);
            }
            continue;
        }
        // 版1の PadDeadZone(XInput の生の値)は読まない(％の初めの値 10 にする。2026-11-11 依頼者確定)。
        if (key == "PadDeadZonePercent") {
            int left = 0, right = 0;
            if (stream >> left >> right) {
                SetDeadZonePercents(left, right);
            }
            continue;
        }

        if (key == "Bind") {
            std::string actionName;
            std::string deviceName;
            int code = 0;
            if (!(stream >> actionName >> deviceName >> code)) {
                continue;
            }

            const auto action = ActionFromName(actionName);
            const auto device = BindingDeviceFromName(deviceName);
            if (!action || !device) {
                continue;
            }

            const InputBinding binding{ *device, code };
            if (IsValidBinding(binding)) {
                SetBinding(*action, binding, true);
            }
        }
    }

    // 版1の設定ファイル: コントローラーの建築・編集の流れが変わったので、編集(Y→B)・建築をやめる(Y)・
    // 建築の切り替え(LB)は新しい初めの値にする(2026-11-11 依頼者確定。docs/コントローラー対応_仕様書.md §9)。
    if (version < 2) {
        for (InputAction action : { InputAction::Edit, InputAction::CancelBuild, InputAction::CycleBuild }) {
            m_padBindings[ToIndex(action)] = DefaultPadBinding(action);
        }
    }
    // 版2までの設定ファイル: 「編集をやめる」(Y)を足した(2026-11-11)。
    if (version < 3) {
        m_padBindings[ToIndex(InputAction::CancelEdit)] = DefaultPadBinding(InputAction::CancelEdit);
    }
    // 版3までの設定ファイル: コントローラーの操作をキーマウの流れ(選ぶ→置く)にそろえた(2026-12-10 依頼者。案X)。
    // RB/LB＝種類を次/前・RT＝置く・X＝やめる・Y＝壊す・十字キーは使わない。コントローラーの割り当ては全部初めの値にする。
    if (version < 4) {
        for (std::size_t i = 0; i < ToIndex(InputAction::Count); ++i) {
            m_padBindings[i] = DefaultPadBinding(static_cast<InputAction>(i));
        }
    }
}

bool GameSettings::Save() const
{
    // テストごとに書き出し先を分けている時(TPS_OUTPUT_DIR)は、そこへ書く(同時に流している別のテストの設定を変えないように)。
    std::ofstream file(DebugOutput::IsRedirected() ? DebugOutput::Path(kSettingsFileName) : std::string(kSettingsFileName));
    if (!file) {
        return false;
    }

    file << "Version 4\n";
    file << "Difficulty " << GetDifficultySaveName(m_difficulty) << "\n";
    file << "EditMode " << (m_editMode == EditInputMode::List ? "List" : "Cells") << "\n";
    file << "DashToggle " << (m_dashToggle ? 1 : 0) << '\n';
    file << "DashCameraBob " << (m_dashCameraBob ? 1 : 0) << '\n';
    file << "DashFov " << (m_dashFov ? 1 : 0) << '\n';
    file << "BuildHoldPlace " << (m_buildHoldPlace ? 1 : 0) << '\n';
    file << "EditView " << (m_fortniteEditView ? "Fortnite" : "Cursor") << '\n';
    file << "MouseSensitivityX " << m_mouseSensitivityXPercent << '\n';
    file << "MouseSensitivityY " << m_mouseSensitivityYPercent << '\n';
    for (std::size_t i = 0; i < m_bindings.size(); ++i) {
        const auto action = static_cast<InputAction>(i);
        const InputBinding& binding = m_bindings[i];
        file << "Bind " << GetActionName(action) << ' '
            << BindingDeviceName(binding.device) << ' ' << binding.code << '\n';
    }
    // コントローラー(docs/コントローラー対応_仕様書.md)。
    for (std::size_t i = 0; i < m_padBindings.size(); ++i) {
        file << "PadBind " << GetActionName(static_cast<InputAction>(i)) << ' '
            << GamepadInput::GetButtonName(m_padBindings[i]) << '\n';
    }
    file << "StickSensitivityX " << m_stickSensitivityXPercent << '\n';
    file << "StickSensitivityY " << m_stickSensitivityYPercent << '\n';
    file << "PadEditSensitivityX " << m_editSensitivityXPercent << '\n';
    file << "PadEditSensitivityY " << m_editSensitivityYPercent << '\n';
    file << "StickInvertY " << (m_stickInvertY ? 1 : 0) << '\n';
    file << "PadDeadZonePercent " << m_leftDeadZonePercent << ' ' << m_rightDeadZonePercent << '\n';
    return true;
}

void GameSettings::ResetToDefault()
{
    for (std::size_t i = 0; i < m_bindings.size(); ++i) {
        m_bindings[i] = DefaultBinding(static_cast<InputAction>(i));
        m_padBindings[i] = DefaultPadBinding(static_cast<InputAction>(i));
    }
    m_difficulty = GameDifficulty::Beginner;
    m_mouseSensitivityXPercent = 35;
    m_mouseSensitivityYPercent = 35;
    m_editMode = EditInputMode::Cells;
    m_dashToggle = true;
    m_dashCameraBob = true;
    m_dashFov = true;
    m_buildHoldPlace = true;
    m_fortniteEditView = true;
    const GameSettingsSnapshot defaults;
    m_stickSensitivityXPercent = defaults.stickSensitivityXPercent;
    m_stickSensitivityYPercent = defaults.stickSensitivityYPercent;
    m_editSensitivityXPercent = defaults.editSensitivityXPercent;
    m_editSensitivityYPercent = defaults.editSensitivityYPercent;
    m_stickInvertY = false;
    SetDeadZonePercents(defaults.leftDeadZonePercent, defaults.rightDeadZonePercent);
}

GameSettingsSnapshot GameSettings::CreateSnapshot() const
{
    GameSettingsSnapshot snapshot;
    snapshot.bindings = m_bindings;
    snapshot.difficulty = m_difficulty;
    snapshot.mouseSensitivityXPercent = m_mouseSensitivityXPercent;
    snapshot.mouseSensitivityYPercent = m_mouseSensitivityYPercent;
    snapshot.editMode = m_editMode;
    snapshot.padBindings = m_padBindings;
    snapshot.stickSensitivityXPercent = m_stickSensitivityXPercent;
    snapshot.stickSensitivityYPercent = m_stickSensitivityYPercent;
    snapshot.editSensitivityXPercent = m_editSensitivityXPercent;
    snapshot.editSensitivityYPercent = m_editSensitivityYPercent;
    snapshot.stickInvertY = m_stickInvertY;
    snapshot.leftDeadZonePercent = m_leftDeadZonePercent;
    snapshot.rightDeadZonePercent = m_rightDeadZonePercent;
    snapshot.dashToggle = m_dashToggle;
    snapshot.dashCameraBob = m_dashCameraBob;
    snapshot.dashFov = m_dashFov;
    snapshot.buildHoldPlace = m_buildHoldPlace;
    snapshot.fortniteEditView = m_fortniteEditView;
    return snapshot;
}

GameSettingsSnapshot GameSettings::CreateDefaultSnapshot()
{
    GameSettingsSnapshot snapshot;
    for (std::size_t i = 0; i < snapshot.bindings.size(); ++i) {
        snapshot.bindings[i] = DefaultBinding(static_cast<InputAction>(i));
        snapshot.padBindings[i] = DefaultPadBinding(static_cast<InputAction>(i));
    }
    snapshot.difficulty = GameDifficulty::Beginner;
    snapshot.mouseSensitivityXPercent = 35;
    snapshot.mouseSensitivityYPercent = 35;
    return snapshot;
}

void GameSettings::ApplySnapshot(const GameSettingsSnapshot& snapshot)
{
    m_bindings = snapshot.bindings;
    SetDifficulty(snapshot.difficulty);
    m_mouseSensitivityXPercent = ClampPercent(snapshot.mouseSensitivityXPercent);
    m_mouseSensitivityYPercent = ClampPercent(snapshot.mouseSensitivityYPercent);
    m_editMode = snapshot.editMode;
    m_padBindings = snapshot.padBindings;
    SetStickSensitivityPercent(snapshot.stickSensitivityXPercent, snapshot.stickSensitivityYPercent);
    SetEditSensitivityPercent(snapshot.editSensitivityXPercent, snapshot.editSensitivityYPercent);
    m_stickInvertY = snapshot.stickInvertY;
    SetDeadZonePercents(snapshot.leftDeadZonePercent, snapshot.rightDeadZonePercent);
    m_dashToggle = snapshot.dashToggle;
    m_dashCameraBob = snapshot.dashCameraBob;
    m_dashFov = snapshot.dashFov;
    m_buildHoldPlace = snapshot.buildHoldPlace;
    m_fortniteEditView = snapshot.fortniteEditView;
}

// -----------------------------
//  コントローラー(docs/コントローラー対応_仕様書.md §2)。
// -----------------------------
PadButton GameSettings::DefaultPadBinding(InputAction action)
{
    switch (action) {
    case InputAction::Jump:       return PadButton::A;
    case InputAction::Sprint:     return PadButton::LStick;
    // 2026-12-10 依頼者(案X): 壁・床・階段を直に持つボタンは初めは無し(設定で割り当てれば使える)。
    // RB/LB で種類を回し(ホイールと同じ役)、RT で置く(左クリックと同じ役)。
    case InputAction::Edit:       return PadButton::B;     // 素手・建築中に押すと編集を始め、編集中に押すと取り消して出る
    case InputAction::CancelBuild: return PadButton::X;
    case InputAction::CycleBuild: return PadButton::RB;
    case InputAction::CycleBuildPrev: return PadButton::LB;
    case InputAction::ConfirmEdit: return PadButton::RT;   // 建築中は置く・編集中は押したままなぞる／お手本で決める
    case InputAction::ResetEdit:  return PadButton::LT;    // 編集中: 全部閉じて抜ける(右クリックと同じ)
    case InputAction::Destroy:    return PadButton::Y;
    case InputAction::UndoBuild:  return PadButton::View;
    case InputAction::Pause:      return PadButton::Menu;
    default:                      return PadButton::None;
    }
}

bool GameSettings::IsPadSharedAction(InputAction action)
{
    switch (action) {
    case InputAction::Jump:
    case InputAction::Edit:
    case InputAction::Destroy:
    case InputAction::UndoBuild:
    case InputAction::Pause:
    case InputAction::Climb:
        return true;
    default:
        return false;
    }
}

PadButton GameSettings::GetPadBinding(InputAction action) const
{
    return IsValidAction(action) ? m_padBindings[ToIndex(action)] : PadButton::None;
}

void GameSettings::SetPadBinding(InputAction action, PadButton button)
{
    if (IsValidAction(action)) {
        m_padBindings[ToIndex(action)] = button;
    }
}

bool GameSettings::IsPadActionPressed(InputAction action) const
{
    const PadButton button = GetPadBinding(action);
    return !m_inputSuppressed && !IsActionBlocked(action) && button != PadButton::None && GamepadInput::GetInstance().IsDown(button);
}

bool GameSettings::IsPadActionTriggered(InputAction action) const
{
    const PadButton button = GetPadBinding(action);
    return !m_inputSuppressed && !IsActionBlocked(action) && button != PadButton::None && GamepadInput::GetInstance().IsTriggered(button);
}

bool GameSettings::IsPadActionReleased(InputAction action) const
{
    const PadButton button = GetPadBinding(action);
    return !m_inputSuppressed && button != PadButton::None && GamepadInput::GetInstance().IsReleased(button);
}

void GameSettings::SetStickSensitivityPercent(int x, int y)
{
    m_stickSensitivityXPercent = std::clamp(x, kStickSensitivityMin, kStickSensitivityMax);
    m_stickSensitivityYPercent = std::clamp(y, kStickSensitivityMin, kStickSensitivityMax);
}

void GameSettings::ResetPadSettings(GameSettingsSnapshot& snapshot)
{
    for (std::size_t i = 0; i < snapshot.padBindings.size(); ++i) {
        snapshot.padBindings[i] = DefaultPadBinding(static_cast<InputAction>(i));
    }
    const GameSettingsSnapshot defaults;
    snapshot.stickSensitivityXPercent = defaults.stickSensitivityXPercent;
    snapshot.stickSensitivityYPercent = defaults.stickSensitivityYPercent;
    snapshot.editSensitivityXPercent = defaults.editSensitivityXPercent;
    snapshot.editSensitivityYPercent = defaults.editSensitivityYPercent;
    snapshot.stickInvertY = defaults.stickInvertY;
    snapshot.leftDeadZonePercent = defaults.leftDeadZonePercent;
    snapshot.rightDeadZonePercent = defaults.rightDeadZonePercent;
}

void GameSettings::SetEditSensitivityPercent(int x, int y)
{
    m_editSensitivityXPercent = std::clamp(x, kStickSensitivityMin, kStickSensitivityMax);
    m_editSensitivityYPercent = std::clamp(y, kStickSensitivityMin, kStickSensitivityMax);
}

void GameSettings::SetDeadZonePercents(int left, int right)
{
    m_leftDeadZonePercent = std::clamp(left, 0, kDeadZonePercentMax);
    m_rightDeadZonePercent = std::clamp(right, 0, kDeadZonePercentMax);
    // XInput のスティックの値は ±32767。％をその値へ直して渡す(トリガーは今までどおり固定)。
    const auto toRaw = [](int percent) { return percent * 32767 / 100; };
    GamepadInput::GetInstance().SetDeadZones(toRaw(m_leftDeadZonePercent), toRaw(m_rightDeadZonePercent),
        GamepadInput::kDefaultTriggerDeadZone);
}

bool GameSettings::IsActionPressed(InputAction action) const
{
    if (m_inputSuppressed || !IsValidAction(action) || IsActionBlocked(action)) {
        return false;
    }
    return IsBindingPressed(m_bindings[ToIndex(action)])
        || (IsPadSharedAction(action) && IsPadActionPressed(action));
}

bool GameSettings::IsActionTriggered(InputAction action) const
{
    if (m_inputSuppressed || !IsValidAction(action) || IsActionBlocked(action)) {
        return false;
    }
    return IsBindingTriggered(m_bindings[ToIndex(action)])
        || (IsPadSharedAction(action) && IsPadActionTriggered(action));
}

const InputBinding& GameSettings::GetBinding(InputAction action) const
{
    return m_bindings[ToIndex(action)];
}

bool GameSettings::SetBinding(InputAction action, const InputBinding& binding, bool replaceExisting)
{
    if (!IsValidAction(action) || !IsValidBinding(binding)) {
        return false;
    }

    const auto existingAction = FindActionByBinding(binding, action);
    if (existingAction) {
        if (!replaceExisting) {
            return false;
        }
        m_bindings[ToIndex(*existingAction)] = InputBinding{};
    }

    m_bindings[ToIndex(action)] = binding;
    return true;
}

std::optional<InputAction> GameSettings::FindActionByBinding(const InputBinding& binding, InputAction ignoredAction) const
{
    if (!IsValidBinding(binding) || binding.device == InputBindingDevice::None) {
        return std::nullopt;
    }

    for (std::size_t i = 0; i < m_bindings.size(); ++i) {
        const auto action = static_cast<InputAction>(i);
        if (action == ignoredAction) {
            continue;
        }
        if (m_bindings[i] == binding) {
            return action;
        }
    }
    return std::nullopt;
}

std::optional<InputBinding> GameSettings::PollTriggeredBinding(bool includeEscape) const
{
    auto& input = CDirectInput::GetInstance();
    for (int key = 0; key < 256; ++key) {
        if (!includeEscape && key == DIK_ESCAPE) {
            continue;
        }
        if (input.CheckKeyBufferTrigger(key)) {
            return InputBinding{ InputBindingDevice::Keyboard, key };
        }
    }

    for (int button = 0; button < 8; ++button) {
        if (input.GetMouseButtonTrigger(button)) {
            return InputBinding{ InputBindingDevice::MouseButton, button };
        }
    }
    return std::nullopt;
}

void GameSettings::SetMouseSensitivityXPercent(int value)
{
    m_mouseSensitivityXPercent = ClampPercent(value);
}

void GameSettings::SetMouseSensitivityYPercent(int value)
{
    m_mouseSensitivityYPercent = ClampPercent(value);
}

float GameSettings::GetMouseSensitivityXScale() const
{
    return static_cast<float>(m_mouseSensitivityXPercent) * kSensitivityUnit;
}

float GameSettings::GetMouseSensitivityYScale() const
{
    return static_cast<float>(m_mouseSensitivityYPercent) * kSensitivityUnit;
}

const char* GameSettings::GetActionName(InputAction action)
{
    switch (action) {
    case InputAction::MoveForward: return "MoveForward";
    case InputAction::MoveBackward: return "MoveBackward";
    case InputAction::MoveLeft: return "MoveLeft";
    case InputAction::MoveRight: return "MoveRight";
    case InputAction::Jump: return "Jump";
    case InputAction::Sprint: return "Sprint";
    case InputAction::Crouch: return "Crouch";
    case InputAction::Climb: return "Climb";
    case InputAction::BuildWall: return "BuildWall";
    case InputAction::BuildFloor: return "BuildFloor";
    case InputAction::BuildStair: return "BuildStair";
    case InputAction::Edit: return "Edit";
    case InputAction::ConfirmEdit: return "ConfirmEdit";
    case InputAction::ResetEdit: return "ResetEdit";
    case InputAction::Destroy: return "Destroy";
    case InputAction::UndoBuild: return "UndoBuild";
    case InputAction::Pause: return "Pause";
    case InputAction::SwitchEditMode: return "SwitchEditMode";
    case InputAction::CancelBuild: return "CancelBuild";
    case InputAction::CycleBuild: return "CycleBuild";
    case InputAction::CancelEdit: return "CancelEdit";
    case InputAction::CycleBuildPrev: return "CycleBuildPrev";
    default: return "Unknown";
    }
}

// 設定画面の文字(日本語。11/09 依頼者指摘で英語から直した)。
#define GS_JP(text) reinterpret_cast<const char*>(u8##text)

const char* GameSettings::GetActionDisplayName(InputAction action)
{
    switch (action) {
    case InputAction::MoveForward: return GS_JP("前へ進む");
    case InputAction::MoveBackward: return GS_JP("後ろへ下がる");
    case InputAction::MoveLeft: return GS_JP("左へ動く");
    case InputAction::MoveRight: return GS_JP("右へ動く");
    case InputAction::Jump: return GS_JP("ジャンプ");
    case InputAction::Sprint: return GS_JP("ダッシュ");
    case InputAction::Crouch: return GS_JP("しゃがむ");
    case InputAction::Climb: return GS_JP("よじ登る");
    case InputAction::BuildWall: return GS_JP("壁を置く");
    case InputAction::BuildFloor: return GS_JP("床を置く");
    case InputAction::BuildStair: return GS_JP("階段を置く");
    case InputAction::Edit: return GS_JP("編集");
    case InputAction::ConfirmEdit: return GS_JP("編集: マスをなぞる");
    case InputAction::ResetEdit: return GS_JP("編集: 元に戻す");
    case InputAction::Destroy: return GS_JP("壊す");
    case InputAction::UndoBuild: return GS_JP("置いた物を戻す");
    case InputAction::Pause: return GS_JP("ポーズ");
    case InputAction::SwitchEditMode: return GS_JP("編集のやり方を切り替え");
    case InputAction::CancelBuild: return GS_JP("建築をやめる");
    case InputAction::CycleBuild: return GS_JP("建築の種類を次へ");
    case InputAction::CancelEdit: return GS_JP("編集をやめる");
    case InputAction::CycleBuildPrev: return GS_JP("建築の種類を前へ");
    default: return "?";
    }
}

const char* GameSettings::GetActionCategoryName(InputAction action)
{
    switch (action) {
    case InputAction::MoveForward:
    case InputAction::MoveBackward:
    case InputAction::MoveLeft:
    case InputAction::MoveRight:
    case InputAction::Jump:
    case InputAction::Sprint:
    case InputAction::Crouch:
    case InputAction::Climb:
        return GS_JP("移動");
    case InputAction::BuildWall:
    case InputAction::BuildFloor:
    case InputAction::BuildStair:
    case InputAction::CycleBuild:
    case InputAction::CycleBuildPrev:
    case InputAction::CancelBuild:
    case InputAction::Destroy:
    case InputAction::UndoBuild:
        return GS_JP("建築");
    case InputAction::Edit:
    case InputAction::ConfirmEdit:
    case InputAction::ResetEdit:
    case InputAction::CancelEdit:
    case InputAction::SwitchEditMode:
        return GS_JP("編集");
    case InputAction::Pause:
        return GS_JP("全般");
    default:
        return GS_JP("そのほか");
    }
}

// コントローラーの設定画面の名前。キーボードと動きが違う所(押し込みで走り続ける・押した瞬間に置く)を名前に入れる。
const char* GameSettings::GetPadActionDisplayName(InputAction action)
{
    switch (action) {
    case InputAction::Sprint: return GS_JP("ダッシュ(押し込み)");
    case InputAction::Edit: return GS_JP("編集を始める / 取り消す");
    case InputAction::ConfirmEdit: return GS_JP("置く / 編集で決める");
    case InputAction::BuildWall: return GS_JP("壁を持つ");
    case InputAction::BuildFloor: return GS_JP("床を持つ");
    case InputAction::BuildStair: return GS_JP("階段を持つ");
    default: return GetActionDisplayName(action);
    }
}

// 右の説明欄に出す文。
const char* GameSettings::GetPadActionDescription(InputAction action)
{
    switch (action) {
    case InputAction::Jump: return GS_JP("ジャンプします。");
    case InputAction::Sprint: return GS_JP("押すと走り出し、止まるまで走り続けます。");
    case InputAction::BuildWall: return GS_JP("押すと壁のプレビューを出します（初めは割り当て無し。RB / LB で種類を回せます）。壁を持っている時にもう一度押すと建築をやめます。置くのは「置く」のボタンです。");
    case InputAction::BuildFloor: return GS_JP("押すと床のプレビューを出します（初めは割り当て無し。RB / LB で種類を回せます）。床を持っている時にもう一度押すと建築をやめます。置くのは「置く」のボタンです。");
    case InputAction::BuildStair: return GS_JP("押すと階段のプレビューを出します（初めは割り当て無し。RB / LB で種類を回せます）。階段を持っている時にもう一度押すと建築をやめます。置くのは「置く」のボタンです。");
    case InputAction::CycleBuild: return GS_JP("建築中に押すと、種類を 壁→床→階段 の順で次へ切り替えます。素手の時は、前に持っていた種類を出します。編集中は、お手本を1つ下へ選びます。");
    case InputAction::CycleBuildPrev: return GS_JP("建築中に押すと、種類を 階段→床→壁 の順で前へ切り替えます。素手の時は、前に持っていた種類を出します。編集中は、お手本を1つ上へ選びます。");
    case InputAction::CancelBuild: return GS_JP("建築をやめて素手に戻ります。");
    case InputAction::Edit: return GS_JP("狙っている壁・床の編集を始めます。編集中にもう一度押すと、今回選んだマスを取り消して、始める前の形のまま抜けます。建築中に始めた時は、終わると建築中に戻ります。");
    case InputAction::ConfirmEdit: return GS_JP("建築中に押すと置きます。押し続けると続けて置きます。編集中は、押したまま照準（編集の視点が「カーソル」の時は右スティックのカーソル）でマスをなぞり、離すと決まります。お手本を選んでいる時は、押すとその形で決まります。");
    case InputAction::ResetEdit: return GS_JP("編集中に押すと、全部のマスを閉じた形に戻して編集を抜けます。");
    case InputAction::CancelEdit: return GS_JP("編集中に押すと、形を決めずに編集をやめます。建築中に始めた編集なら建築中に戻ります。(初め Y。建築をやめるのと同じボタン)");
    case InputAction::Destroy: return GS_JP("狙っている自分の建築を壊します。");
    case InputAction::UndoBuild: return GS_JP("最後に置いた物を戻します。");
    case InputAction::Pause: return GS_JP("ポーズの画面を開きます。");
    default: return "";
    }
}

#undef GS_JP

const char* GameSettings::GetBindingDisplayName(const InputBinding& binding)
{
    if (binding.device == InputBindingDevice::Keyboard) {
        return KeyNameFromCode(binding.code);
    }
    if (binding.device == InputBindingDevice::MouseButton) {
        return MouseNameFromCode(binding.code);
    }
    return "-";
}

std::size_t GameSettings::ToIndex(InputAction action)
{
    return static_cast<std::size_t>(action);
}

bool GameSettings::IsValidAction(InputAction action)
{
    return ToIndex(action) < ToIndex(InputAction::Count);
}

bool GameSettings::IsValidBinding(const InputBinding& binding)
{
    if (binding.device == InputBindingDevice::None) {
        return true;
    }
    if (binding.device == InputBindingDevice::Keyboard) {
        return binding.code >= 0 && binding.code < 256;
    }
    if (binding.device == InputBindingDevice::MouseButton) {
        return binding.code >= 0 && binding.code < 8;
    }
    return false;
}

InputBinding GameSettings::DefaultBinding(InputAction action)
{
    switch (action) {
    case InputAction::MoveForward: return { InputBindingDevice::Keyboard, DIK_W };
    case InputAction::MoveBackward: return { InputBindingDevice::Keyboard, DIK_S };
    case InputAction::MoveLeft: return { InputBindingDevice::Keyboard, DIK_A };
    case InputAction::MoveRight: return { InputBindingDevice::Keyboard, DIK_D };
    case InputAction::Jump: return { InputBindingDevice::Keyboard, DIK_SPACE };
    case InputAction::Sprint: return { InputBindingDevice::Keyboard, DIK_LSHIFT };
    case InputAction::Crouch: return { InputBindingDevice::Keyboard, DIK_LCONTROL };
    case InputAction::Climb: return { InputBindingDevice::Keyboard, DIK_E };
    case InputAction::BuildWall: return { InputBindingDevice::Keyboard, DIK_B };
    case InputAction::BuildFloor: return { InputBindingDevice::Keyboard, DIK_C };
    case InputAction::BuildStair: return { InputBindingDevice::Keyboard, DIK_3 };
    case InputAction::Edit: return { InputBindingDevice::Keyboard, DIK_F };
    case InputAction::ConfirmEdit: return { InputBindingDevice::MouseButton, 0 };
    case InputAction::ResetEdit: return { InputBindingDevice::MouseButton, 1 };
    case InputAction::Destroy: return { InputBindingDevice::Keyboard, DIK_X };
    case InputAction::UndoBuild: return { InputBindingDevice::Keyboard, DIK_BACK };
    case InputAction::Pause: return { InputBindingDevice::Keyboard, DIK_ESCAPE };
    case InputAction::SwitchEditMode: return { InputBindingDevice::Keyboard, DIK_TAB };
    default: return {};
    }
}

std::optional<InputAction> GameSettings::ActionFromName(const std::string& name)
{
    for (std::size_t i = 0; i < ToIndex(InputAction::Count); ++i) {
        const auto action = static_cast<InputAction>(i);
        if (name == GetActionName(action)) {
            return action;
        }
    }
    return std::nullopt;
}

const char* GameSettings::BindingDeviceName(InputBindingDevice device)
{
    switch (device) {
    case InputBindingDevice::Keyboard: return "Keyboard";
    case InputBindingDevice::MouseButton: return "Mouse";
    default: return "None";
    }
}

std::optional<InputBindingDevice> GameSettings::BindingDeviceFromName(const std::string& name)
{
    if (name == "Keyboard") {
        return InputBindingDevice::Keyboard;
    }
    if (name == "Mouse") {
        return InputBindingDevice::MouseButton;
    }
    if (name == "None") {
        return InputBindingDevice::None;
    }
    return std::nullopt;
}

bool GameSettings::IsBindingPressed(const InputBinding& binding) const
{
    auto& input = CDirectInput::GetInstance();
    if (binding.device == InputBindingDevice::Keyboard) {
        return input.CheckKeyBuffer(binding.code);
    }
    if (binding.device == InputBindingDevice::MouseButton) {
        return input.GetMouseButtonCheck(binding.code);
    }
    return false;
}

bool GameSettings::IsBindingTriggered(const InputBinding& binding) const
{
    auto& input = CDirectInput::GetInstance();
    if (binding.device == InputBindingDevice::Keyboard) {
        return input.CheckKeyBufferTrigger(binding.code);
    }
    if (binding.device == InputBindingDevice::MouseButton) {
        return input.GetMouseButtonTrigger(binding.code);
    }
    return false;
}
