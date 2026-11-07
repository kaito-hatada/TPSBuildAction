#pragma once

// -----------------------------
//  Xbox 型コントローラー(XInput)の入力(docs/コントローラー対応_仕様書.md)。
//  読み取りはこのクラスの Update だけで行い、ほかの処理は「読み取った値」だけを使う。
//  自走検証(CDirectInput::IsAutomationLaunch)の時は本物のコントローラーを読まず、
//  台本・遠隔検証から差し替えた値(SetInjected*)を使う。読み取り以外は本物と同じ道を通る。
// -----------------------------

#include <array>
#include <cstdint>
#include <string>

// コントローラーのボタン(トリガーもボタンとして扱う: 半分より奥へ押したら「押した」)。
enum class PadButton
{
    A, B, X, Y,
    LB, RB, LT, RT,
    View, Menu,
    LStick, RStick,
    DPadUp, DPadDown, DPadLeft, DPadRight,
    Count,
    None = -1
};

class GamepadInput
{
public:
    static GamepadInput& GetInstance();

    // 1フレームに1回、キーボード・マウスの読み取りの後に呼ぶ。
    void Update();

    // ---- 読み取った値(デッドゾーンを掛けた後) ----
    bool IsConnected() const { return m_connected; }
    // このフレームに外れたか(遊んでいる途中で外れたらポーズにする)。
    bool JustDisconnected() const { return m_justDisconnected; }
    bool IsDown(PadButton button) const;
    bool IsTriggered(PadButton button) const;   // 押した瞬間
    bool IsReleased(PadButton button) const;    // 離した瞬間
    // スティック(-1〜1。上が +Y)。デッドゾーンの中は 0、外は 0 から始まるように引き伸ばす。
    float GetLeftX() const { return m_lx; }
    float GetLeftY() const { return m_ly; }
    float GetRightX() const { return m_rx; }
    float GetRightY() const { return m_ry; }
    // トリガー(0〜1)。
    float GetLeftTrigger() const { return m_lt; }
    float GetRightTrigger() const { return m_rt; }

    // ---- メニュー用(十字ボタンと左スティック。スティックは倒した瞬間だけ) ----
    bool MenuUp() const { return m_menuUp; }
    bool MenuDown() const { return m_menuDown; }
    bool MenuLeft() const { return m_menuLeft; }
    bool MenuRight() const { return m_menuRight; }
    bool MenuConfirm() const { return IsTriggered(PadButton::A); }
    bool MenuBack() const { return IsTriggered(PadButton::B); }

    // 最後に触ったのがコントローラーか(画面の札をコントローラーの形にする)。
    bool IsLastUsedPad() const { return m_lastUsedPad; }
    void SetLastUsedPad(bool pad) { m_lastUsedPad = pad; }

    // ---- 生の値(デッドゾーンを掛ける前。XInput と同じ単位) ----
    int GetRawLeftX() const { return m_raw.lx; }
    int GetRawLeftY() const { return m_raw.ly; }
    int GetRawRightX() const { return m_raw.rx; }
    int GetRawRightY() const { return m_raw.ry; }
    int GetRawLeftTrigger() const { return m_raw.lt; }
    int GetRawRightTrigger() const { return m_raw.rt; }

    // ---- デッドゾーン(XInput と同じ単位。初めは Microsoft の標準の値) ----
    void SetDeadZones(int leftStick, int rightStick, int trigger);
    int GetLeftDeadZone() const { return m_leftDeadZone; }
    int GetRightDeadZone() const { return m_rightDeadZone; }
    int GetTriggerDeadZone() const { return m_triggerDeadZone; }
    static constexpr int kDefaultLeftDeadZone = 7849;
    static constexpr int kDefaultRightDeadZone = 8689;
    static constexpr int kDefaultTriggerDeadZone = 30;

    // ---- 台本・遠隔検証からの差し替え(自走検証の時だけ効く) ----
    void SetInjectedButton(PadButton button, bool down);
    void SetInjectedStick(bool left, float x, float y);    // -1〜1
    void SetInjectedTrigger(bool left, float value);       // 0〜1
    void ClearInjected();
    void SetInjectedConnected(bool connected) { m_injectedConnected = connected; }

    // ボタンの名前(設定ファイル・台本・画面の札)。
    static const char* GetButtonName(PadButton button);
    static PadButton ButtonFromName(const std::string& name);

private:
    GamepadInput() = default;

    struct RawState
    {
        std::uint16_t buttons = 0;   // XINPUT_GAMEPAD_* のビット
        int lx = 0, ly = 0, rx = 0, ry = 0;   // -32768〜32767
        int lt = 0, rt = 0;                   // 0〜255
    };
    static std::uint16_t ButtonMask(PadButton button);
    bool IsDownIn(const RawState& state, PadButton button) const;
    static void ApplyStickDeadZone(int rawX, int rawY, int deadZone, float& outX, float& outY);
    float ApplyTriggerDeadZone(int raw) const;

    RawState m_raw;
    RawState m_prevRaw;
    RawState m_injected;
    bool m_injectedConnected = false;   // 自走検証では、台本の PAD_CONNECT 1 でつなぐまで外れている
    bool m_connected = false;
    bool m_prevConnected = false;
    bool m_justDisconnected = false;
    int m_userIndex = -1;            // つながっているコントローラーの番号(0〜3)
    int m_reconnectWait = 0;         // つながっていない時、何フレームごとに探すか
    float m_lx = 0.0f, m_ly = 0.0f, m_rx = 0.0f, m_ry = 0.0f, m_lt = 0.0f, m_rt = 0.0f;
    float m_prevMenuX = 0.0f, m_prevMenuY = 0.0f;
    bool m_menuUp = false, m_menuDown = false, m_menuLeft = false, m_menuRight = false;
    bool m_lastUsedPad = false;
    int m_leftDeadZone = kDefaultLeftDeadZone;
    int m_rightDeadZone = kDefaultRightDeadZone;
    int m_triggerDeadZone = kDefaultTriggerDeadZone;
};
