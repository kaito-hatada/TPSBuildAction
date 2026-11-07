#include "GamepadInput.h"

#include <algorithm>
#include <cmath>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <Xinput.h>

#include "system/CDirectInput.h"

#pragma comment(lib, "xinput.lib")

namespace {

// トリガーを「押した」とみなす深さ(0〜1)。
constexpr float kTriggerPressThreshold = 0.5f;
// メニューで左スティックを「倒した」とみなす量。
constexpr float kMenuStickThreshold = 0.6f;
// つながっていない時、何フレームごとに探し直すか(XInputGetState は外れている番号に毎回聞くと重い)。
constexpr int kReconnectIntervalFrames = 60;

int ToRawStick(float v)
{
    return static_cast<int>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f));
}

} // namespace

GamepadInput& GamepadInput::GetInstance()
{
    static GamepadInput instance;
    return instance;
}

std::uint16_t GamepadInput::ButtonMask(PadButton button)
{
    switch (button) {
    case PadButton::A:         return XINPUT_GAMEPAD_A;
    case PadButton::B:         return XINPUT_GAMEPAD_B;
    case PadButton::X:         return XINPUT_GAMEPAD_X;
    case PadButton::Y:         return XINPUT_GAMEPAD_Y;
    case PadButton::LB:        return XINPUT_GAMEPAD_LEFT_SHOULDER;
    case PadButton::RB:        return XINPUT_GAMEPAD_RIGHT_SHOULDER;
    case PadButton::View:      return XINPUT_GAMEPAD_BACK;
    case PadButton::Menu:      return XINPUT_GAMEPAD_START;
    case PadButton::LStick:    return XINPUT_GAMEPAD_LEFT_THUMB;
    case PadButton::RStick:    return XINPUT_GAMEPAD_RIGHT_THUMB;
    case PadButton::DPadUp:    return XINPUT_GAMEPAD_DPAD_UP;
    case PadButton::DPadDown:  return XINPUT_GAMEPAD_DPAD_DOWN;
    case PadButton::DPadLeft:  return XINPUT_GAMEPAD_DPAD_LEFT;
    case PadButton::DPadRight: return XINPUT_GAMEPAD_DPAD_RIGHT;
    default:                   return 0;
    }
}

bool GamepadInput::IsDownIn(const RawState& state, PadButton button) const
{
    if (button == PadButton::LT || button == PadButton::RT) {
        const int raw = (button == PadButton::LT) ? state.lt : state.rt;
        return ApplyTriggerDeadZone(raw) >= kTriggerPressThreshold;
    }
    const std::uint16_t mask = ButtonMask(button);
    return mask != 0 && (state.buttons & mask) != 0;
}

bool GamepadInput::IsDown(PadButton button) const
{
    return m_connected && IsDownIn(m_raw, button);
}

bool GamepadInput::IsTriggered(PadButton button) const
{
    return m_connected && IsDownIn(m_raw, button) && !IsDownIn(m_prevRaw, button);
}

bool GamepadInput::IsReleased(PadButton button) const
{
    return m_connected && !IsDownIn(m_raw, button) && IsDownIn(m_prevRaw, button);
}

void GamepadInput::ApplyStickDeadZone(int rawX, int rawY, int deadZone, float& outX, float& outY)
{
    // 丸いデッドゾーン: 真ん中からの距離がデッドゾーンより内なら 0、外ならデッドゾーンの端を 0 として 1 まで引き伸ばす。
    const float x = static_cast<float>(rawX);
    const float y = static_cast<float>(rawY);
    const float magnitude = std::sqrt(x * x + y * y);
    const float dz = static_cast<float>(std::clamp(deadZone, 0, 32000));
    if (magnitude <= dz || magnitude <= 0.0f) {
        outX = outY = 0.0f;
        return;
    }
    const float scaled = std::min(1.0f, (magnitude - dz) / (32767.0f - dz));
    outX = std::clamp(x / magnitude * scaled, -1.0f, 1.0f);
    outY = std::clamp(y / magnitude * scaled, -1.0f, 1.0f);
}

float GamepadInput::ApplyTriggerDeadZone(int raw) const
{
    const float dz = static_cast<float>(std::clamp(m_triggerDeadZone, 0, 250));
    const float v = static_cast<float>(std::clamp(raw, 0, 255));
    if (v <= dz) {
        return 0.0f;
    }
    return std::min(1.0f, (v - dz) / (255.0f - dz));
}

void GamepadInput::SetDeadZones(int leftStick, int rightStick, int trigger)
{
    m_leftDeadZone = std::clamp(leftStick, 0, 32000);
    m_rightDeadZone = std::clamp(rightStick, 0, 32000);
    m_triggerDeadZone = std::clamp(trigger, 0, 250);
}

void GamepadInput::Update()
{
    m_prevRaw = m_raw;

    if (CDirectInput::IsAutomationLaunch()) {
        // 自走検証の時は本物のコントローラーを読まない(台本・遠隔検証の値を使う)。
        m_connected = m_injectedConnected;
        m_raw = m_injected;
    }
    else {
        // ---- ここだけが本物のコントローラーを読む所 ----
        XINPUT_STATE state{};
        bool found = false;
        if (m_userIndex >= 0 && XInputGetState(static_cast<DWORD>(m_userIndex), &state) == ERROR_SUCCESS) {
            found = true;
        }
        else if (--m_reconnectWait <= 0) {
            m_reconnectWait = kReconnectIntervalFrames;
            for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
                if (XInputGetState(i, &state) == ERROR_SUCCESS) {
                    m_userIndex = static_cast<int>(i);
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            m_userIndex = -1;
            state = {};
        }
        m_connected = found;
        m_raw.buttons = state.Gamepad.wButtons;
        m_raw.lx = state.Gamepad.sThumbLX;
        m_raw.ly = state.Gamepad.sThumbLY;
        m_raw.rx = state.Gamepad.sThumbRX;
        m_raw.ry = state.Gamepad.sThumbRY;
        m_raw.lt = state.Gamepad.bLeftTrigger;
        m_raw.rt = state.Gamepad.bRightTrigger;
    }
    m_justDisconnected = (m_prevConnected && !m_connected);
    m_prevConnected = m_connected;
    if (!m_connected) {
        m_raw = RawState();
    }

    ApplyStickDeadZone(m_raw.lx, m_raw.ly, m_leftDeadZone, m_lx, m_ly);
    ApplyStickDeadZone(m_raw.rx, m_raw.ry, m_rightDeadZone, m_rx, m_ry);
    m_lt = ApplyTriggerDeadZone(m_raw.lt);
    m_rt = ApplyTriggerDeadZone(m_raw.rt);

    // メニュー: 十字ボタンを押した瞬間か、左スティックをしきい値の外へ倒した瞬間。
    const float menuX = m_lx;
    const float menuY = m_ly;
    m_menuUp = IsTriggered(PadButton::DPadUp) || (menuY >= kMenuStickThreshold && m_prevMenuY < kMenuStickThreshold);
    m_menuDown = IsTriggered(PadButton::DPadDown) || (menuY <= -kMenuStickThreshold && m_prevMenuY > -kMenuStickThreshold);
    m_menuRight = IsTriggered(PadButton::DPadRight) || (menuX >= kMenuStickThreshold && m_prevMenuX < kMenuStickThreshold);
    m_menuLeft = IsTriggered(PadButton::DPadLeft) || (menuX <= -kMenuStickThreshold && m_prevMenuX > -kMenuStickThreshold);
    m_prevMenuX = menuX;
    m_prevMenuY = menuY;

    // 最後に触った方: コントローラーのボタン・スティック・トリガーが動いたらコントローラー、
    // キーボードのキーかマウスが動いたらキーボードとマウス。
    bool padActive = false;
    for (int b = 0; b < static_cast<int>(PadButton::Count); ++b) {
        if (IsTriggered(static_cast<PadButton>(b))) {
            padActive = true;
            break;
        }
    }
    padActive = padActive || std::abs(m_lx) + std::abs(m_ly) + std::abs(m_rx) + std::abs(m_ry) > 0.3f;
    auto& input = CDirectInput::GetInstance();
    bool keyboardActive = input.GetMouseMoveX() != 0 || input.GetMouseMoveY() != 0 || input.GetMouseWheelDelta() != 0;
    for (int k = 1; k < 256 && !keyboardActive; ++k) {
        keyboardActive = input.CheckKeyBufferTrigger(k);
    }
    for (int b = 0; b < 3 && !keyboardActive; ++b) {
        keyboardActive = input.GetMouseButtonTrigger(b);
    }
    if (padActive) {
        m_lastUsedPad = true;
    }
    else if (keyboardActive) {
        m_lastUsedPad = false;
    }
}

void GamepadInput::SetInjectedButton(PadButton button, bool down)
{
    if (button == PadButton::LT || button == PadButton::RT) {
        SetInjectedTrigger(button == PadButton::LT, down ? 1.0f : 0.0f);
        return;
    }
    const std::uint16_t mask = ButtonMask(button);
    if (down) {
        m_injected.buttons = static_cast<std::uint16_t>(m_injected.buttons | mask);
    }
    else {
        m_injected.buttons = static_cast<std::uint16_t>(m_injected.buttons & ~mask);
    }
}

void GamepadInput::SetInjectedStick(bool left, float x, float y)
{
    if (left) {
        m_injected.lx = ToRawStick(x);
        m_injected.ly = ToRawStick(y);
    }
    else {
        m_injected.rx = ToRawStick(x);
        m_injected.ry = ToRawStick(y);
    }
}

void GamepadInput::SetInjectedTrigger(bool left, float value)
{
    const int raw = static_cast<int>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    if (left) {
        m_injected.lt = raw;
    }
    else {
        m_injected.rt = raw;
    }
}

void GamepadInput::ClearInjected()
{
    m_injected = RawState();
}

const char* GamepadInput::GetButtonName(PadButton button)
{
    switch (button) {
    case PadButton::A:         return "A";
    case PadButton::B:         return "B";
    case PadButton::X:         return "X";
    case PadButton::Y:         return "Y";
    case PadButton::LB:        return "LB";
    case PadButton::RB:        return "RB";
    case PadButton::LT:        return "LT";
    case PadButton::RT:        return "RT";
    case PadButton::View:      return "View";
    case PadButton::Menu:      return "Menu";
    case PadButton::LStick:    return "LS";
    case PadButton::RStick:    return "RS";
    case PadButton::DPadUp:    return "DPadUp";
    case PadButton::DPadDown:  return "DPadDown";
    case PadButton::DPadLeft:  return "DPadLeft";
    case PadButton::DPadRight: return "DPadRight";
    default:                   return "None";
    }
}

PadButton GamepadInput::ButtonFromName(const std::string& name)
{
    for (int b = 0; b < static_cast<int>(PadButton::Count); ++b) {
        if (name == GetButtonName(static_cast<PadButton>(b))) {
            return static_cast<PadButton>(b);
        }
    }
    return PadButton::None;
}
