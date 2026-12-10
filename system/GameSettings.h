#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>

#include "system/GamepadInput.h"

enum class InputAction
{
    MoveForward,
    MoveBackward,
    MoveLeft,
    MoveRight,
    Jump,
    Sprint,
    Crouch,
    Climb,
    BuildWall,
    BuildFloor,
    BuildStair,
    Edit,
    ConfirmEdit,
    ResetEdit,
    Destroy,
    UndoBuild,
    Pause,
    SwitchEditMode,   // 編集中に「マスを選ぶ ⇔ リストから選ぶ」を切り替える(docs/編集の見直し_仕様書.md §4.4)
    // コントローラーだけで使う(2026-11-11 依頼者確定の流れ。キーボードは同じキーで建築をやめる・ホイールで切り替える)。
    CancelBuild,      // 建築をやめて素手に戻る(初め Y)
    CycleBuild,       // 建築の種類を 壁→床→階段 と切り替える。素手なら前の種類で建築を始める(初め RB。2026-12-10 から。前は LB)
    CancelEdit,       // 使わない(2026-12-10 から編集の B が「取り消して出る」。設定ファイルの名前を読めるように残す)
    // 2026-12-10 依頼者(docs/第3回審査会/ボタン操作の統一_案.md 案X): RB＝種類を次へ(CycleBuild)・LB＝種類を前へ(これ)。
    // 素手から押すと前に持っていた種類を出す。編集中はお手本の 下(次)・上(前) にも使う。
    CycleBuildPrev,
    Count
};

// 編集のやり方(docs/編集の見直し_仕様書.md §4)。Cells=マスをなぞって選ぶ(今まで) / List=編集リストから形を選ぶ。
enum class EditInputMode
{
    Cells,
    List
};

enum class InputBindingDevice
{
    None,
    Keyboard,
    MouseButton
};

struct InputBinding
{
    InputBindingDevice device = InputBindingDevice::None;
    int code = 0;

    bool operator==(const InputBinding& other) const
    {
        return device == other.device && code == other.code;
    }
};

// -----------------------------
//  ゲームモード(難易度)。ヒントをどれだけ出すかだけが変わる。
//  どのヒントを出すかの表は GameScene::IsHintEnabled にまとめてある。
//  仕様: docs/ゲームモード_仕様.md
// -----------------------------
enum class GameDifficulty
{
    Beginner,      // 初心者: ヒント全あり
    Intermediate,  // 中級者: 一部のヒントのみ
    Expert,        // 上級者: ヒントなし
    Count
};

// 表示名(日本語)と、設定ファイルへ書く名前。
const char* GetDifficultyDisplayName(GameDifficulty difficulty);
const char* GetDifficultyDescription(GameDifficulty difficulty);
const char* GetDifficultySaveName(GameDifficulty difficulty);
bool TryParseDifficultyName(const std::string& name, GameDifficulty& outDifficulty);

struct GameSettingsSnapshot
{
    std::array<InputBinding, static_cast<std::size_t>(InputAction::Count)> bindings{};
    GameDifficulty difficulty = GameDifficulty::Beginner;
    int mouseSensitivityXPercent = 35;
    int mouseSensitivityYPercent = 35;
    EditInputMode editMode = EditInputMode::Cells;
    // コントローラー(docs/コントローラー対応_仕様書.md)。
    std::array<PadButton, static_cast<std::size_t>(InputAction::Count)> padBindings{};
    // 右スティックでカメラが回る速さ(100 = 標準)。横(X)と縦(Y)で分ける(11/09 依頼者指摘)。
    int stickSensitivityXPercent = 100;
    int stickSensitivityYPercent = 100;
    // 編集中に右スティックでカーソルが動く速さ(視点とは別。100 = 11/10 までの速さ。初め 60。2026-11-11 依頼者確定)。
    int editSensitivityXPercent = 60;
    int editSensitivityYPercent = 60;
    bool stickInvertY = false;           // 右スティックの上下を逆にする
    // スティックのデッドゾーン(倒した量の％。初め 10。2026-11-11 依頼者確定)。
    int leftDeadZonePercent = 10;
    int rightDeadZonePercent = 10;
    // ダッシュの入力(2026-11-17 依頼者確定): true = 切り替え(1回押すと、もう一度押す・建築を持つ・止まるまで走る。初め)/
    // false = 押している間だけ。キーボードとコントローラーで同じ。
    bool dashToggle = true;
    // ダッシュ中のカメラの小さな揺れ(足が着くたびにうなずく。見た目だけ。初めはオン)。
    bool dashCameraBob = true;
    // ダッシュ中に視野を広げる(Fortnite と同じ。2026-12-04 依頼者。初めはオン。酔いやすい人はオフ)。
    bool dashFov = true;
    // 建築のボタンを長押しすると置く(単押しはプレビューを持つだけ。2026-11-19 依頼者確定。初めはオン)。
    bool buildHoldPlace = true;
    // 編集の視点(2026-11-19 依頼者確定): true = Fortnite(編集中もカメラが回り、画面の真ん中の照準でマスを選ぶ。初め)/
    // false = 今まで(カメラを止めて、カーソルでマスを選ぶ)。
    bool fortniteEditView = true;

    // 設定画面で「保存していない変更があるか」を比べるため。
    bool operator==(const GameSettingsSnapshot&) const = default;
};

class GameSettings
{
public:
    static GameSettings& GetInstance();

    void Load();
    bool Save() const;
    void ResetToDefault();

    GameSettingsSnapshot CreateSnapshot() const;
    static GameSettingsSnapshot CreateDefaultSnapshot();
    void ApplySnapshot(const GameSettingsSnapshot& snapshot);

    bool IsActionPressed(InputAction action) const;
    bool IsActionTriggered(InputAction action) const;

    // StageEditerでImGui入力欄を編集中など、ゲーム側のアクション入力を一時的に
    // 無効化したいフレームで立てる。true の間 IsActionPressed/Triggered は常に false を返す。
    void SetInputSuppressed(bool suppressed) { m_inputSuppressed = suppressed; }
    bool IsInputSuppressed() const { return m_inputSuppressed; }
    // チュートリアルの練習で、今の行の間だけ使えない操作(1ビット = InputAction の番号。2026-11-26)。
    // 立っている操作は IsActionPressed/Triggered と IsPadAction* が false を返す。0 で全部使える。
    void SetBlockedActions(std::uint32_t mask) { m_blockedActions = mask; }
    std::uint32_t GetBlockedActions() const { return m_blockedActions; }
    bool IsActionBlocked(InputAction action) const
    {
        const auto index = static_cast<std::uint32_t>(action);
        return index < 32u && ((m_blockedActions >> index) & 1u) != 0;
    }

    const InputBinding& GetBinding(InputAction action) const;
    bool SetBinding(InputAction action, const InputBinding& binding, bool replaceExisting);
    std::optional<InputAction> FindActionByBinding(const InputBinding& binding, InputAction ignoredAction) const;
    std::optional<InputBinding> PollTriggeredBinding(bool includeEscape) const;

    GameDifficulty GetDifficulty() const { return m_difficulty; }
    void SetDifficulty(GameDifficulty difficulty);

    EditInputMode GetEditMode() const { return m_editMode; }
    void SetEditMode(EditInputMode mode) { m_editMode = mode; }

    // ダッシュの入力(切り替え / 押している間)と、ダッシュ中のカメラの揺れ(2026-11-17)。
    bool IsDashToggle() const { return m_dashToggle; }
    void SetDashToggle(bool toggle) { m_dashToggle = toggle; }
    bool IsDashCameraBob() const { return m_dashCameraBob; }
    void SetDashCameraBob(bool on) { m_dashCameraBob = on; }
    bool IsDashFov() const { return m_dashFov; }
    void SetDashFov(bool on) { m_dashFov = on; }
    // 建築のボタンの長押しで置く・編集の視点(2026-11-19)。
    bool IsBuildHoldPlace() const { return m_buildHoldPlace; }
    void SetBuildHoldPlace(bool on) { m_buildHoldPlace = on; }
    bool IsFortniteEditView() const { return m_fortniteEditView; }
    void SetFortniteEditView(bool on) { m_fortniteEditView = on; }

    int GetMouseSensitivityXPercent() const { return m_mouseSensitivityXPercent; }
    int GetMouseSensitivityYPercent() const { return m_mouseSensitivityYPercent; }
    void SetMouseSensitivityXPercent(int value);
    void SetMouseSensitivityYPercent(int value);
    float GetMouseSensitivityXScale() const;
    float GetMouseSensitivityYScale() const;

    // ---- コントローラー(docs/コントローラー対応_仕様書.md) ----
    // ボタンの割り当て(アクションごとに1つ)。ジャンプ・編集・壊す・戻す・ポーズ・よじ登りは、
    // キーボードと同じように IsActionPressed/Triggered でも読める。建築・編集のなぞる/リセット・ダッシュは
    // 使う場所で意味が変わる(押した瞬間に置く・押し込みで走り続ける)ので、IsPadAction* で読む。
    PadButton GetPadBinding(InputAction action) const;
    void SetPadBinding(InputAction action, PadButton button);
    bool IsPadActionPressed(InputAction action) const;
    bool IsPadActionTriggered(InputAction action) const;
    bool IsPadActionReleased(InputAction action) const;
    static PadButton DefaultPadBinding(InputAction action);
    // キーボードと同じ読み方をするアクションか(上の説明)。
    static bool IsPadSharedAction(InputAction action);
    int GetStickSensitivityXPercent() const { return m_stickSensitivityXPercent; }
    int GetStickSensitivityYPercent() const { return m_stickSensitivityYPercent; }
    void SetStickSensitivityPercent(int x, int y);
    static constexpr int kStickSensitivityMin = 10;
    static constexpr int kStickSensitivityMax = 300;
    int GetEditSensitivityXPercent() const { return m_editSensitivityXPercent; }
    int GetEditSensitivityYPercent() const { return m_editSensitivityYPercent; }
    void SetEditSensitivityPercent(int x, int y);
    static constexpr int kDeadZonePercentMax = 50;
    // コントローラーの設定(割り当て・感度・反転・デッドゾーン)だけを初めの値に戻す。
    static void ResetPadSettings(GameSettingsSnapshot& snapshot);
    // コントローラーの設定画面に出す名前と説明(日本語)。
    static const char* GetPadActionDisplayName(InputAction action);
    static const char* GetPadActionDescription(InputAction action);
    bool IsStickInvertY() const { return m_stickInvertY; }
    void SetStickInvertY(bool invert) { m_stickInvertY = invert; }
    int GetLeftDeadZonePercent() const { return m_leftDeadZonePercent; }
    int GetRightDeadZonePercent() const { return m_rightDeadZonePercent; }
    void SetDeadZonePercents(int left, int right);

    static const char* GetActionName(InputAction action);
    static const char* GetActionDisplayName(InputAction action);
    static const char* GetActionCategoryName(InputAction action);
    static const char* GetBindingDisplayName(const InputBinding& binding);

private:
    GameSettings();

    static std::size_t ToIndex(InputAction action);
    static bool IsValidAction(InputAction action);
    static bool IsValidBinding(const InputBinding& binding);
    static InputBinding DefaultBinding(InputAction action);
    static std::optional<InputAction> ActionFromName(const std::string& name);
    static const char* BindingDeviceName(InputBindingDevice device);
    static std::optional<InputBindingDevice> BindingDeviceFromName(const std::string& name);

    bool IsBindingPressed(const InputBinding& binding) const;
    bool IsBindingTriggered(const InputBinding& binding) const;

    std::array<InputBinding, static_cast<std::size_t>(InputAction::Count)> m_bindings{};
    GameDifficulty m_difficulty = GameDifficulty::Beginner;
    int m_mouseSensitivityXPercent = 35;
    int m_mouseSensitivityYPercent = 35;
    EditInputMode m_editMode = EditInputMode::Cells;
    bool m_inputSuppressed = false;
    std::uint32_t m_blockedActions = 0;
    std::array<PadButton, static_cast<std::size_t>(InputAction::Count)> m_padBindings{};
    int m_stickSensitivityXPercent = 100;
    int m_stickSensitivityYPercent = 100;
    int m_editSensitivityXPercent = 60;
    int m_editSensitivityYPercent = 60;
    bool m_stickInvertY = false;
    int m_leftDeadZonePercent = 10;
    int m_rightDeadZonePercent = 10;
    bool m_dashToggle = true;
    bool m_dashCameraBob = true;
    bool m_dashFov = true;
    bool m_buildHoldPlace = true;
    bool m_fortniteEditView = true;
};
