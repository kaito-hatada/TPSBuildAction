#pragma once

#include <array>
#include <optional>
#include <string>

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

    const InputBinding& GetBinding(InputAction action) const;
    bool SetBinding(InputAction action, const InputBinding& binding, bool replaceExisting);
    std::optional<InputAction> FindActionByBinding(const InputBinding& binding, InputAction ignoredAction) const;
    std::optional<InputBinding> PollTriggeredBinding(bool includeEscape) const;

    GameDifficulty GetDifficulty() const { return m_difficulty; }
    void SetDifficulty(GameDifficulty difficulty);

    EditInputMode GetEditMode() const { return m_editMode; }
    void SetEditMode(EditInputMode mode) { m_editMode = mode; }

    int GetMouseSensitivityXPercent() const { return m_mouseSensitivityXPercent; }
    int GetMouseSensitivityYPercent() const { return m_mouseSensitivityYPercent; }
    void SetMouseSensitivityXPercent(int value);
    void SetMouseSensitivityYPercent(int value);
    float GetMouseSensitivityXScale() const;
    float GetMouseSensitivityYScale() const;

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
};
