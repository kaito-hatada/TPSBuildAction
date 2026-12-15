// -----------------------------
//  建築(壁・床・階段)の入力・プレビュー・配置可否の判定と、グリッドと座標の変換。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

// -----------------------------
//  壁建築の入力・プレビュー・配置を更新する。
// -----------------------------
void GameScene::UpdateBuildingSystem()
{
    auto& settings = GameSettings::GetInstance();
    // 自走検証の WHEEL の量は、このフレームで使わなければ捨てる(編集中などに入れた分が後で効かないように)。
    const int injectedWheel = m_debugInjectedWheel;
    m_debugInjectedWheel = 0;
    // 自走検証の HOLD_PLACE は本物の左クリックの代わり(押した瞬間と押している間を作る)。
    const bool injectedPlaceTriggered = m_debugHoldPlace && !m_debugHoldPlacePrev;
    m_debugHoldPlacePrev = m_debugHoldPlace;

    ApplyDebugSettings();

    if (m_gameState != GameState::Playing || m_isDying) {
        // Title/Clear/GameOver中と、やられた後の待ち時間中は建築・編集入力を受け付けない。
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        ClearAimedPieceHighlight();
        return;
    }

    // ダッシュ中は素手(Fortnite と同じ。2026-11-17 依頼者確定)。持っていた建築を覚えておき、ダッシュをやめたら戻す。
    // 編集中はダッシュしても編集のまま。ダッシュ中に編集を抜けたら素手になり、ダッシュをやめた時に戻す。
    UpdateDashBareHands();

    if (settings.IsActionTriggered(InputAction::Edit)) {
        if (m_isWallEditMode) {
            // 編集中の F / B: 今回選んだマスを取り消して、始める前の形のまま抜ける(2026-12-10 依頼者。
            // 決めるのは左クリック / RT / Enter だけ。建築中に始めた編集なら建築中へ戻る)。
            m_isSelectingEditCells = false;
            FinishWallEditByPlayer();
        }
        else if (!TryBeginWallEdit()) {
            NotifyEditBeginDenied();
        }
    }

    if (m_isWallEditMode && TryLeaveEditForBuildButton()) {
        // 押したボタンの建築を持った。プレビューと長押しで置くのは次のフレームから(同じ押下で下の切り替えが二重に効かないように)。
        ClearAimedPieceHighlight();
        return;
    }

    if (m_isWallEditMode) {
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        UpdateWallEditSystem(injectedWheel);
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        // 編集モード中は「カーソルの先を赤くする」対象外(2026-09-17 依頼者確定)。
        ClearAimedPieceHighlight();
        return;
    }

    // 建築を持つ前か(プレイヤーが建築のボタン・切り替えで建築を持ったら、ダッシュをやめる。下の padBuilds の後)。
    const bool wasBuildingBeforeInput = m_isBuildingMode;

    // ダッシュ中(素手)に置くボタンを押した: ダッシュをやめて覚えていた建築を持ち、このフレームで置く(2026-11-24 依頼者)。
    // キーボードは左クリック、コントローラーは RT。素手でダッシュを始めた時(覚えていない時)は何もしない。
    bool dashPlaceTriggered = false;
    if (!m_isBuildingMode && m_dashRestoreBuild && !m_isCreateStageMode && m_pauseUiState == PauseUiState::Gameplay) {
        // コントローラーは RT(置く)。2026-12-10 依頼者(案X): 左クリックと同じボタンにそろえた。
        // 直に割り当てた種類のボタン・RB/LB を押した時は、下の padBuilds でダッシュをやめてその建築を持つ(置かない)。
        const bool keyboardPlace = settings.IsActionTriggered(InputAction::ConfirmEdit) || injectedPlaceTriggered;
        const bool padPlace = settings.IsPadActionTriggered(InputAction::ConfirmEdit);
        if (keyboardPlace || padPlace) {
            ActivateBuildPieceMode(m_dashRestorePieceMode);
            m_dashRestoreBuild = false;
            if (m_playerControllerComponent && m_playerControllerComponent->IsDashActive()) {
                m_playerControllerComponent->CancelDash();
            }
            dashPlaceTriggered = true;
            if (padPlace) {
                m_padBuildHoldAction = InputAction::ConfirmEdit;   // 押し続けると続けて置く
            }
        }
    }

    // 建築キー(壁/床/階段): 同じ種類を建築中にもう一度押すと建築モードを抜けてプレビューを消す。
    // 別の種類のキーならその種類へ切り替える(CreateStage Mode からは通常の建築へ戻す)。
    // 建築のボタンの長押しで置く(2026-11-19 依頼者確定): 素手・別の種類から押したボタンを覚えておき、
    // 長く押し続けたら下で置く(短く押した時はプレビューを持つだけ)。設定の「ゲーム」タブでオフにできる。
    const bool holdPlaceEnabled = settings.IsBuildHoldPlace() && !m_isCreateStageMode;
    const auto beginBuildPress = [this, holdPlaceEnabled](InputAction action, bool isPad) {
        if (!holdPlaceEnabled) {
            return;
        }
        m_buildPressAction = action;
        m_buildPressIsPad = isPad;
        m_buildPressSeconds = 0.0f;
        m_buildPressPlaced = false;
    };
    const auto toggleBuildPiece = [this, &beginBuildPress](InputAction action, BuildPieceMode mode) {
        if (m_isBuildingMode && !m_isCreateStageMode && m_buildPieceMode == mode) {
            m_isBuildingMode = false;
            return;
        }
        ActivateBuildPieceMode(mode);
        beginBuildPress(action, false);
    };
    if (settings.IsActionTriggered(InputAction::BuildWall)) {
        toggleBuildPiece(InputAction::BuildWall, BuildPieceMode::EditableWall);
    }
    if (settings.IsActionTriggered(InputAction::BuildFloor)) {
        toggleBuildPiece(InputAction::BuildFloor, BuildPieceMode::EditableFloor);
    }
    if (settings.IsActionTriggered(InputAction::BuildStair)) {
        toggleBuildPiece(InputAction::BuildStair, BuildPieceMode::PlainStairs);
    }

    // コントローラー(2026-12-10 依頼者・案X。docs/第3回審査会/ボタン操作の統一_案.md): キーマウの流れ(選ぶ→置く)にそろえる。
    // RB＝種類を次へ・LB＝種類を前へ(ホイールと同じ役。素手から押すと前に持っていた種類を出す)、RT＝置く(左クリックと同じ役。
    // 押し続けると続けて置く)、X＝建築をやめる。長押しで置くのはキーマウだけ(RB/LB は選ぶだけ)。
    // 壁・床・階段のボタンを設定で割り当てた時は、キーボードの T/V/R と同じく その種類を持つ・同じ種類ならやめる。
    bool padPlaceTriggered = false;
    if (!m_isCreateStageMode && m_pauseUiState == PauseUiState::Gameplay) {
        const std::pair<InputAction, BuildPieceMode> padBuilds[] = {
            { InputAction::BuildWall, BuildPieceMode::EditableWall },
            { InputAction::BuildFloor, BuildPieceMode::EditableFloor },
            { InputAction::BuildStair, BuildPieceMode::PlainStairs },
        };
        bool buildButtonPressed = false;
        for (const auto& entry : padBuilds) {
            if (!settings.IsPadActionTriggered(entry.first)) {
                continue;
            }
            buildButtonPressed = true;
            if (m_isBuildingMode && m_buildPieceMode == entry.second) {
                m_isBuildingMode = false;
            }
            else if (m_isBuildingMode && IsFortnitePadPlaceOnSwitchActive()) {
                // Fortnite 寄せ(試し): 建築中に別の種類のボタン → その種類に切り替えて、すぐ置く
                // (Fortnite のビルダープロ・ターボ建築と同じ。下の RefreshWallPreview で新しい種類のプレビューを作ってから置く)。
                ActivateBuildPieceMode(entry.second);
                m_padBuildHoldAction = entry.first;
                padPlaceTriggered = true;
            }
            else {
                ActivateBuildPieceMode(entry.second);
            }
        }
        // RT(キーボードの左クリック): プレビュー中は置く。
        if (!buildButtonPressed && m_isBuildingMode && settings.IsPadActionTriggered(InputAction::ConfirmEdit)) {
            m_padBuildHoldAction = InputAction::ConfirmEdit;
            padPlaceTriggered = true;
        }
        const bool cycleNext = settings.IsPadActionTriggered(InputAction::CycleBuild);
        const bool cyclePrev = settings.IsPadActionTriggered(InputAction::CycleBuildPrev);
        if (!buildButtonPressed && (cycleNext || cyclePrev)) {
            if (!m_isBuildingMode) {
                // 素手から: 前に持っていた種類を出す(ダッシュで素手になっている時は覚えている種類。回さない)。
                ActivateBuildPieceMode(m_dashRestoreBuild ? m_dashRestorePieceMode : m_buildPieceMode);
            }
            else {
                const BuildPieceMode order[] = { BuildPieceMode::EditableWall, BuildPieceMode::EditableFloor, BuildPieceMode::PlainStairs };
                int index = 0;
                if (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor) {
                    index = 1;
                }
                else if (m_buildPieceMode == BuildPieceMode::PlainStairs) {
                    index = 2;
                }
                index = (index + (cycleNext ? 1 : 2)) % 3;
                ActivateBuildPieceMode(order[index]);
            }
            m_padBuildHoldAction = InputAction::Count;
        }
        if (settings.IsPadActionTriggered(InputAction::CancelBuild) && m_isBuildingMode) {
            m_isBuildingMode = false;
            m_padBuildHoldAction = InputAction::Count;
        }
    }
    if (m_padBuildHoldAction != InputAction::Count && !settings.IsPadActionPressed(m_padBuildHoldAction)) {
        m_padBuildHoldAction = InputAction::Count;
    }

    // ダッシュ中にプレイヤーが建築を持った(建築のボタン・切り替え): ダッシュをやめて、その建築を持つ(2026-11-17 依頼者確定)。
    // 押している間のダッシュは、ボタンを押し直すまで走らない。ダッシュの前に持っていた建築へは戻さない(今持った物が優先)。
    if (!wasBuildingBeforeInput && m_isBuildingMode && m_playerControllerComponent
        && m_playerControllerComponent->IsDashActive()) {
        m_playerControllerComponent->CancelDash();
        m_dashRestoreBuild = false;
    }

    // マウスホイールでも 壁 → 床 → 階段 → 壁 … と切り替える(建築中だけ。手前へ回すと次、奥へ回すと前)。
    // 仕様: docs/宙に浮く編集とホイール切り替え_仕様書.md §2
    {
        // ImGui の窓(DebugUI・エディタの Hierarchy など)の上で回した時は使わない。エディタは GameView を操作中だけ。
#if GAME_ENABLE_GAME_UI
        const bool overImGuiWindow = ImGui::GetIO().WantCaptureMouse;
#else
        const bool overImGuiWindow = false;
#endif
        const bool wheelForGame = (m_isStageEditorEditor && m_editor)
            ? (m_editor->IsPlaying() && m_editor->IsGameViewFocused())
            : !overImGuiWindow;
        int wheel = injectedWheel;
        if (wheelForGame) {
            wheel += CDirectInput::GetInstance().GetMouseWheelDelta();
        }
        // 練習で建築の切り替えを絞っている間は、ホイールでも切り替えない(2026-11-26)。
        const bool canSwitch = m_isBuildingMode && !m_isCreateStageMode && m_pauseUiState == PauseUiState::Gameplay
            && !settings.IsActionBlocked(InputAction::CycleBuild);
        if (!canSwitch) {
            m_buildWheelRemainder = 0;
        }
        else if (wheel != 0) {
            constexpr int kWheelNotch = 120;   // DirectInput のホイール1目盛り
            m_buildWheelRemainder += wheel;
            const int notches = m_buildWheelRemainder / kWheelNotch;   // 正 = 奥へ、負 = 手前へ
            m_buildWheelRemainder -= notches * kWheelNotch;
            if (notches != 0) {
                const BuildPieceMode order[] = { BuildPieceMode::EditableWall, BuildPieceMode::EditableFloor, BuildPieceMode::PlainStairs };
                int index = 0;
                if (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor) {
                    index = 1;
                }
                else if (m_buildPieceMode == BuildPieceMode::PlainStairs) {
                    index = 2;
                }
                index = (((index - notches) % 3) + 3) % 3;
                ActivateBuildPieceMode(order[index]);
            }
        }
    }

    // [一時診断] プレビュー更新の所要時間を Play→Stop ログ(camera_probe_log)へ出す。
    const auto previewStart = std::chrono::steady_clock::now();
    RefreshWallPreview();
    m_debugPreviewMicros = std::chrono::duration<double, std::micro>(
        std::chrono::steady_clock::now() - previewStart).count();

    // 置けない時、カーソルの先の同じ種類のピース(床なら地面も)を赤くする。
    UpdateAimedPieceHighlight();

    if (m_isCreateStageMode) {
        // CreateStage Mode中は1/2/3キーでPlain Wall/Floor/Stairsを即座に配置する。
        auto& input = CDirectInput::GetInstance();
        if (input.CheckKeyBufferTrigger(DIK_1)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainWall);
        }
        else if (input.CheckKeyBufferTrigger(DIK_2)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainFloor);
        }
        else if (input.CheckKeyBufferTrigger(DIK_3)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainStairs);
        }
    }

    // 長押しの間は、緑のプレビューが出るたびに続けて置く(赤の時は音も警告も出さず待つ)。
    // 建築中に押し始めた時だけ続ける(編集の決定やメニューのクリックを押したままでは置かない)。
    constexpr float kBuildHoldFirstDelaySeconds = 0.18f;   // 普通のクリックで2つ置かないための間
    constexpr float kBuildHoldRepeatSeconds = 0.10f;       // 続けて置く間隔
    // 建築のボタンの長押し: 押し始めた建築を持ったまま m_buildHoldPlaceSeconds より長く押したら置く。
    // 押し続けている間は、左クリックの長押しと同じく続けて置く。離した・建築をやめた・種類が変わった時は終わる。
    bool longPressPlaceTriggered = false;
    if (m_buildPressAction != InputAction::Count) {
        const bool pressHeld = m_buildPressIsPad ? settings.IsPadActionPressed(m_buildPressAction)
            : settings.IsActionPressed(m_buildPressAction);
        if (!pressHeld || !holdPlaceEnabled || !m_isBuildingMode) {
            m_buildPressAction = InputAction::Count;
            m_buildPressPlaced = false;
        }
        else if (!m_buildPressPlaced) {
            m_buildPressSeconds += m_cameraFrameSeconds;
            if (m_buildPressSeconds >= m_buildHoldPlaceSeconds) {
                longPressPlaceTriggered = true;
                m_buildPressPlaced = true;
            }
        }
    }
    const bool placeTriggered = settings.IsActionTriggered(InputAction::ConfirmEdit) || injectedPlaceTriggered || padPlaceTriggered
        || longPressPlaceTriggered || dashPlaceTriggered;
    const bool placeHeld = settings.IsActionPressed(InputAction::ConfirmEdit) || m_debugHoldPlace
        || m_padBuildHoldAction != InputAction::Count
        || (m_buildPressAction != InputAction::Count && m_buildPressPlaced);
    m_buildHoldCooldown = std::max(0.0f, m_buildHoldCooldown - m_cameraFrameSeconds);
    if (!m_isBuildingMode || m_isCreateStageMode || !placeHeld) {
        m_buildHoldArmed = false;
    }

    const bool enterPlace = !settings.IsActionBlocked(InputAction::ConfirmEdit) && CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_RETURN);
    if (m_isBuildingMode && (placeTriggered || enterPlace)) {
        TryPlacePreviewWall();
        if (placeTriggered && !m_isCreateStageMode) {
            m_buildHoldArmed = true;
            m_buildHoldCooldown = kBuildHoldFirstDelaySeconds;
        }
    }
    else if (m_buildHoldArmed && m_buildHoldCooldown <= 0.0f && m_isWallPreviewPlaceable) {
        if (TryPlacePreviewWall(true)) {
            m_buildHoldCooldown = kBuildHoldRepeatSeconds;
        }
    }

    if (settings.IsActionTriggered(InputAction::UndoBuild)) {
        DeleteLastWall();
    }

    if (settings.IsActionTriggered(InputAction::Destroy)) {
        if (!TryDestroyPieceUnderCursor()) {
            NotifyDestroyDenied();
        }
    }
}

bool GameScene::TryLeaveEditForBuildButton()
{
    if (!m_isWallEditMode || m_isCreateStageMode || m_pauseUiState != PauseUiState::Gameplay) {
        return false;
    }
    auto& settings = GameSettings::GetInstance();

    // 編集の操作に使っているキー・ボタンは編集の操作のまま(初めの割り当ての階段「3」はお手本の 3 番と重なるなど)。
    // RB/LB(種類を次/前)は編集中はお手本を選ぶので、編集の操作として扱う(2026-12-10 依頼者・案X。コントローラーでは
    // 「編集中に建築のボタンで編集を終えてその建築を持つ」は無い。キーマウの T/V/R は今のまま)。
    const InputAction editActions[] = {
        InputAction::Edit, InputAction::ConfirmEdit, InputAction::ResetEdit, InputAction::SwitchEditMode,
        InputAction::CycleBuild, InputAction::CycleBuildPrev };
    const auto keyUsedByEdit = [&](const InputBinding& binding) {
        if (binding.device == InputBindingDevice::Keyboard) {
            const int editKeys[] = { DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8, DIK_9, DIK_UP, DIK_DOWN, DIK_RETURN };
            for (int key : editKeys) {
                if (binding.code == key) {
                    return true;
                }
            }
        }
        for (InputAction action : editActions) {
            if (settings.GetBinding(action) == binding) {
                return true;
            }
        }
        return false;
    };
    const auto padUsedByEdit = [&](PadButton button) {
        if (button == PadButton::None || button == PadButton::DPadUp || button == PadButton::DPadDown) {
            return true;
        }
        for (InputAction action : editActions) {
            if (settings.GetPadBinding(action) == button) {
                return true;
            }
        }
        return false;
    };

    const std::pair<InputAction, BuildPieceMode> builds[] = {
        { InputAction::BuildWall, BuildPieceMode::EditableWall },
        { InputAction::BuildFloor, BuildPieceMode::EditableFloor },
        { InputAction::BuildStair, BuildPieceMode::PlainStairs },
    };
    InputAction pressedAction = InputAction::Count;
    bool pressedIsPad = false;
    BuildPieceMode mode = m_buildPieceMode;
    for (const auto& entry : builds) {
        if (!keyUsedByEdit(settings.GetBinding(entry.first)) && settings.IsActionTriggered(entry.first)) {
            pressedAction = entry.first;
            mode = entry.second;
            break;
        }
        if (!padUsedByEdit(settings.GetPadBinding(entry.first)) && settings.IsPadActionTriggered(entry.first)) {
            pressedAction = entry.first;
            pressedIsPad = true;
            mode = entry.second;
            break;
        }
    }
    if (pressedAction == InputAction::Count) {
        return false;
    }

    // 形を変えていれば決める(決められない形なら、理由を出して編集を続ける)。変えていなければそのまま抜ける。
    ConfirmOrExitWallEdit();
    if (m_isWallEditMode) {
        return false;
    }
    ActivateBuildPieceMode(mode);
    // 素手から押した時と同じく、長く押し続けたらそのまま置く(設定の「建築のボタンの長押し」。キーマウだけ)。
    if (!pressedIsPad && settings.IsBuildHoldPlace()) {
        m_buildPressAction = pressedAction;
        m_buildPressIsPad = pressedIsPad;
        m_buildPressSeconds = 0.0f;
        m_buildPressPlaced = false;
    }
    // ダッシュ中に建築を持った時と同じく、ダッシュをやめる(2026-11-17 の決まり)。
    if (m_playerControllerComponent && m_playerControllerComponent->IsDashActive()) {
        m_playerControllerComponent->CancelDash();
    }
    m_dashRestoreBuild = false;
    return true;
}

void GameScene::UpdateWallEditSystem(int injectedWheel)
{
    auto& settings = GameSettings::GetInstance();
    auto& input = CDirectInput::GetInstance();

    // 編集のやり方は1つ: マスをなぞる＋形のお手本(docs/練習場と編集の直し_仕様書.md §2)。

    auto& pad = GamepadInput::GetInstance();
    UpdatePadEditCursor();

    if (settings.IsActionTriggered(InputAction::ResetEdit) || settings.IsPadActionTriggered(InputAction::ResetEdit)) {
        // リセットは、元に戻す物が無くても編集を抜ける(2026-11-17 依頼者「編集を抜けるのにリセットも追加」)。
        ResetCurrentEditTarget();
        FinishWallEditByPlayer();
        return;
    }
    // Enter: 決める(左クリック / RT と同じ。形が変わっていれば決定、変わっていなければやめる。2026-12-10 依頼者)。
    if (!m_isSelectingEditCells && input.CheckKeyBufferTrigger(DIK_RETURN)) {
        ConfirmOrExitWallEdit();
        return;
    }

    // ---- 形のお手本: ホイール / ↑↓ で選び、1〜9 で直接選ぶ(なぞっている間は変えない)----
    // コントローラーは RB＝下(次)・LB＝上(前)。十字キーは使わない(2026-12-10 依頼者・案X。左の親指をスティックから離さない)。
    // 練習で建築の切り替えを絞っていても、編集のお手本は選べるように、割り当てたボタンを直に読む。
    if (!m_isSelectingEditCells) {
        const int kind = GetEditTargetKindIndex();
        const int count = static_cast<int>(EditPatterns::Get().GetList(static_cast<EditPatterns::Kind>(kind)).size());
        int index = m_editPatternIndex[kind];
        const int wheel = input.GetMouseWheelDelta() + injectedWheel;
        const auto padTriggered = [&](InputAction action) {
            const PadButton button = settings.GetPadBinding(action);
            return !settings.IsInputSuppressed() && button != PadButton::None && pad.IsTriggered(button);
        };
        if (wheel > 0 || input.CheckKeyBufferTrigger(DIK_UP) || padTriggered(InputAction::CycleBuildPrev)) {
            index -= 1;
        }
        else if (wheel < 0 || input.CheckKeyBufferTrigger(DIK_DOWN) || padTriggered(InputAction::CycleBuild)) {
            index += 1;
        }
        const int numberKeys[] = { DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8, DIK_9 };
        for (int k = 0; k < 9; ++k) {
            if (input.CheckKeyBufferTrigger(numberKeys[k]) && k < count) {
                index = k;
            }
        }
        // 一番上は「お手本なし」(-1)。端はつながらない。
        index = std::clamp(index, -1, count - 1);
        if (index != m_editPatternIndex[kind]) {
            m_editPatternIndex[kind] = index;
            if (index >= 0) {
                m_editPatternChosen = true;
            }
            // お手本を選ぶと、選んでいるマスがその形に置き換わる(お手本なしなら、始めた時の選び方へ戻る)。
            ApplyEditListSelection();
            RefreshEditOverlay();
            SoundManager::PlaySE(SeId::UiSelect);
        }
    }

    // お手本を選んでいる間はなぞれない(マスは足さない。2026-11-12)。左クリック・RT はそのお手本の形で決める
    // (2026-12-10 依頼者: 決めるのはいつも左クリック / RT。前は警告文を出していた)。
    if (!m_isSelectingEditCells && m_editPatternIndex[GetEditTargetKindIndex()] >= 0) {
        if (input.GetMouseLButtonTrigger() || settings.IsActionTriggered(InputAction::ConfirmEdit)
            || settings.IsPadActionTriggered(InputAction::ConfirmEdit)) {
            ConfirmOrExitWallEdit();
            return;
        }
        TryGetEditCellFromAim(m_hoveredEditCell);
        return;
    }

    // RT を押したまま右スティックでなぞる(離すと決定)。
    const bool selectingEditCell =
        settings.IsActionPressed(InputAction::ConfirmEdit)
        || input.GetMouseLButtonCheck()
        || settings.IsPadActionPressed(InputAction::ConfirmEdit);

    if (selectingEditCell) {
        if (!m_isSelectingEditCells) {
            int startCell = -1;
            TryGetEditCellFromAim(startCell);
            BeginEditDrag(startCell);
        }
        SelectCurrentEditCell();
        RefreshEditOverlay();
        return;
    }

    if (m_isSelectingEditCells) {
        FinishEditDrag();
    }
    else {
        TryGetEditCellFromAim(m_hoveredEditCell);
    }
}

// -----------------------------
//  プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする。
//  壁編集中(マウスでセルを狙う必要がある)は表示に戻すが、ウィンドウ外へ
//  出て操作不能にならないようウィンドウ内固定(ClipCursor)はそのまま維持する。
//  Altキーを押している間は非表示/固定の両方を解放する(デバッグ用の逃げ道)。
// -----------------------------
void GameScene::UpdateCursorCaptureState()
{
    auto& input = CDirectInput::GetInstance();
    // 遊んでいる間(カメラを操作している間)は、マウスの知らせを ImGui に渡さない(2026-11-20 依頼者指摘・案A)。
    // 隠したカーソルのクリックが ImGui に届くと「何もない所のクリック」として選ばれた窓が外れ、エディタの GameView から
    // 外れてカーソルが出ていた(cursor_log.txt で確かめた)。入口(Application::WndProc)で止める。
    // エディタの窓を触る時は Alt を押している間だけ(今までの決まり)。
    const auto blockImGuiMouse = [](bool block) {
#if GAME_ENABLE_IMGUI
        ImGuiSystem::SetMouseInputBlocked(block);
#else
        (void)block;
#endif
    };

    // StageEditer エディタモードはゲーム進行状態(m_gameState)ではなく
    // エディタ自身の状態でカーソルを決める。
    //  隠す(+ウィンドウ内固定)のは「Play 中 かつ GameView パネルを操作中 かつ Alt 非押下」の時だけ。
    //  Edit(frozen)中・他パネル操作中・Alt 長押し中は常にカーソル表示。
    if (m_isStageEditorEditor && m_editor) {
        const bool altHeld = IsAltCursorReleaseHeld();
        const bool controllingGameView = m_editor->IsPlaying() && m_editor->IsGameViewFocused();
        // 壁編集モード中は編集セル選択にマウスを使うのでカーソルを出す(通常プレイと同じ挙動)。
        // コントローラーを最後に使っている間は、編集中でも隠す(仮のカーソルを使うため。2026-11-10 依頼者指摘)。
        const bool hide = controllingGameView && !altHeld && (!m_isWallEditMode || GameSettings::GetInstance().IsFortniteEditView() || GamepadInput::GetInstance().IsLastUsedPad());
        const bool confine = controllingGameView && !altHeld;
        m_cursorHideRequested = hide;
        input.UpdateCursorCapture(hide, confine);
        blockImGuiMouse(confine);
        return;
    }

    // 審査会の観察カメラ(F4)の間は、エディタと同じくマウスでカメラを動かすのでカーソルを出して閉じ込めない。
    // (審査会パネルは Alt を押している間に押す。パネルを出しているだけではカーソルを出さない)
    const bool altHeld = IsAltCursorReleaseHeld() || m_isStageEditerRuntime || IsPresentationObserving();
    const bool isPlaying = (m_gameState == GameState::Playing && m_pauseUiState == PauseUiState::Gameplay);
    // 編集中は、マウスでマスをなぞるためカーソルを出す。ただしコントローラーを最後に使っている間は隠す(仮のカーソルを使うため。
    // マウスを動かすと「最後に使った」がマウスへ変わって、カーソルが出る。2026-11-10 依頼者指摘)。
    // 編集の視点「Fortnite」の編集中は、照準で選ぶのでカーソルを出さない(2026-11-19)。
    const bool shouldHide = isPlaying && (!m_isWallEditMode || GameSettings::GetInstance().IsFortniteEditView() || GamepadInput::GetInstance().IsLastUsedPad()) && !altHeld;
    m_cursorHideRequested = shouldHide;
    const bool shouldConfine = isPlaying && !altHeld;

    input.UpdateCursorCapture(shouldHide, shouldConfine);
    blockImGuiMouse(shouldConfine);
}

// -----------------------------
//  壁プレビューの位置と配置可否を更新する。
// -----------------------------
void GameScene::RefreshWallPreview()
{
    if (!m_wallPreviewObject || !m_wallPreviewComponent) {
        return;
    }

    m_wallPreviewObject->SetActive(m_isBuildingMode);

    if (!m_isBuildingMode) {
        m_isWallPreviewPlaceable = false;
        return;
    }

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    m_wallPreviewHasTarget = TryCreatePreviewPlacement(m_wallPreviewPlacement);
    const PlaceDenyReason denyReason = m_wallPreviewHasTarget ? GetPlacementDenyReason(m_wallPreviewPlacement) : PlaceDenyReason::None;
    m_isWallPreviewPlaceable = m_wallPreviewHasTarget && denyReason == PlaceDenyReason::None;
    // 床でカーソルの先に置ける場所が無い時(1マスより遠い・何にも当たらない)は、プレビューを出さない。
    // 支えが無い所(階段の真上など)も出さない(置こうとした時の警告文は出す。2026-11-11 依頼者確定)。
    // ただし新しい置き方で、乗っている階段の横に照準の向きの階段を出した時は赤で見せる(2026-12-01 依頼者)。
    const bool showUnsupported = IsNewPlacementActive() && m_placementShowUnsupported;
    if (!m_wallPreviewHasTarget || (denyReason == PlaceDenyReason::NoSupport && !showUnsupported)) {
        m_wallPreviewObject->SetActive(false);
        return;
    }

    m_wallPreviewComponent->SetPlacement(m_wallPreviewPlacement);
    m_wallPreviewComponent->SetColor(m_isWallPreviewPlaceable ? kWallPreviewValidColor : kWallPreviewInvalidColor);
    // プレビューの素材は「実際に置いた時の素材」。通常プレイは建築素材(木)、
    // CreateStage Mode(開発用)は今までどおり単色のまま出す。
    m_wallPreviewComponent->SetMaterialKind(m_isCreateStageMode
        ? BuildingMaterialKind::Stage
        : BuildingMaterialKind::Build);
    m_wallPreviewComponent->SetPreviewStyle((m_isWallPreviewPlaceable && !m_isCreateStageMode)
        ? BuildingPreviewStyle::Placeable
        : BuildingPreviewStyle::Blocked);
}

// -----------------------------
//  建築を構えている間、カーソルの先にある「同じ種類」のピースを赤く見せる。
//  赤いプレビューだけだと「そこに何があるのか」が見えないため、置けない時は
//  プレビューを消して対象そのものを赤くする(2026-09-17 依頼者確定)。
// -----------------------------
void GameScene::UpdateAimedPieceHighlight()
{
    ClearAimedPieceHighlight();

    if (!m_isBuildingMode || m_isWallEditMode || m_isCreateStageMode || !m_playerObject) {
        return;
    }
    // 置ける時は水色のプレビューだけ出す(赤くしない)。
    if (m_isWallPreviewPlaceable) {
        return;
    }

    BuildingType heldType = BuildingType::Wall;
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor:
        heldType = BuildingType::Floor;
        break;
    case BuildPieceMode::PlainStairs:
        heldType = BuildingType::Stairs;
        break;
    default:
        heldType = BuildingType::Wall;
        break;
    }

    // 置く所に同じ種類の物がもうある時は、カーソルの線が当たるかどうか(視点)に関係なく、いつもその物を赤く染め、
    // 赤いプレビューは出さない(9/19 依頼者確定の階段の決まり。2026-12-04 依頼者「編集した壁を見ると壁全体に赤い
    // プレビューが出て、通れるマスが見えにくい」で壁・床にも広げた。置いてある物を染めると、編集で開けたマスは
    // 赤くならないので穴が見える)。壁は同じ線の上の物だけ(向きの 0/2・1/3 が同じ)。
    if (m_wallPreviewHasTarget) {
        const BuildingPiecePlacement& want = m_wallPreviewPlacement;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            const BuildingPiecePlacement& p = record.placement;
            if (p.type != heldType || !(p.gridCoord == want.gridCoord) || p.isMarker || p.isRespawnZone || !record.component) {
                continue;
            }
            if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
                continue;
            }
            if (heldType == BuildingType::Wall && (std::abs(p.yawQuarterTurns) % 2) != (std::abs(want.yawQuarterTurns) % 2)) {
                continue;
            }
            record.component->SetAimed(true);
            if (m_wallPreviewObject) {
                m_wallPreviewObject->SetActive(false);
            }
            return;
        }
    }

    // 支えが無くても赤で見せる階段(新しい置き方)は、照準の先の階段を赤くしてプレビューと入れ替えない。
    if (IsNewPlacementActive() && m_placementShowUnsupported && m_wallPreviewHasTarget) {
        return;
    }

    const Vector3 aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    // カーソルが届くのは「キャラから1マス以内」。レイはカメラから撃つので、
    // カメラ〜キャラの距離に1マス分を足した所で打ち切る。
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float maxDistance = (playerPosition - aimOrigin).Length() + gridSize * 1.5f;

    if (BuildingPieceRecord* record = m_buildingManager.FindPieceAlongRay(aimOrigin, aimDirection, maxDistance)) {
        const BuildingPiecePlacement& placement = record->placement;
        const bool isSameKind = (placement.type == heldType)
            && !placement.isMarker
            && !placement.isRespawnZone;
        if (isSameKind && record->component) {
            record->component->SetAimed(true);
            if (m_wallPreviewObject) {
                m_wallPreviewObject->SetActive(false);
            }
            return;
        }
    }

    // 床を持っている時は地面も対象。
    if (heldType == BuildingType::Floor
        && TryShowGroundAimHighlight(aimOrigin, aimDirection, maxDistance)) {
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
    }
}

// -----------------------------
//  赤くしていたピース/地面の目印を元に戻す。ピースは破棄されている場合があるため
//  ポインタを持ち越さず、毎フレーム全ピースのフラグを落としてから付け直す。
// -----------------------------
void GameScene::ClearAimedPieceHighlight()
{
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.component) {
            record.component->SetAimed(false);
        }
    }
    if (m_groundAimHighlightObject) {
        m_groundAimHighlightObject->SetActive(false);
    }
}

// -----------------------------
//  地面(1枚の大きな板)を狙った時は、そのマス1つ分だけを赤い板で示す。
// -----------------------------
bool GameScene::TryShowGroundAimHighlight(const Vector3& origin, const Vector3& direction, float maxDistance)
{
    if (!m_groundAimHighlightObject || !m_groundAimHighlightComponent) {
        return false;
    }
    if (direction.y > -0.0001f) {
        return false;   // 下を向いていない＝地面に当たらない
    }

    const float distance = (kBuildingGroundY - origin.y) / direction.y;
    if (distance < 0.0f || distance > maxDistance) {
        return false;
    }

    const Vector3 hit = origin + direction * distance;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);

    BuildingPiecePlacement placement;
    placement.type = BuildingType::Floor;
    placement.size = Vector3(gridSize, kAimedGroundThickness, gridSize);
    placement.position = Vector3(
        (std::floor(hit.x / gridSize) + 0.5f) * gridSize,
        kBuildingGroundY + kAimedGroundThickness * 0.5f,
        (std::floor(hit.z / gridSize) + 0.5f) * gridSize);
    placement.isEditable = false;
    placement.isFixedGeometry = true;

    m_groundAimHighlightComponent->SetPlacement(placement);
    m_groundAimHighlightComponent->SetColor(kAimedGroundColor);
    m_groundAimHighlightObject->SetActive(true);
    return true;
}

// -----------------------------
//  現在のBuildPieceModeに応じてプレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreatePreviewPlacement() const
{
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor:
        return CreateFloorOrStairsPlacement(BuildingType::Floor);
    case BuildPieceMode::PlainStairs:
        return CreateFloorOrStairsPlacement(BuildingType::Stairs);
    case BuildPieceMode::EditableWall:
    case BuildPieceMode::PlainWall:
    default:
        return CreateWallPreviewPlacement();
    }
}

bool GameScene::TryCreatePreviewPlacement(BuildingPiecePlacement& outPlacement) const
{
    // 新しい置き方(2026-11-24。フリービルドだけ。GameScenePlacement.cpp)。
    if (IsNewPlacementActive()) {
        switch (m_buildPieceMode) {
        case BuildPieceMode::EditableFloor:
        case BuildPieceMode::PlainFloor:
            return TryCreateNewPlacement(BuildingType::Floor, outPlacement);
        case BuildPieceMode::PlainStairs:
            return TryCreateNewPlacement(BuildingType::Stairs, outPlacement);
        default:
            return TryCreateNewPlacement(BuildingType::Wall, outPlacement);
        }
    }
    // 通常プレイの床だけ、カーソル基準の新しい置き方にする(CreateStage Mode のステージ作りは従来どおり)。
    const bool isFloorMode = (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor);
    if (isFloorMode && !m_isCreateStageMode) {
        const bool found = TryCreateCursorFloorPlacement(outPlacement);
        // 床・階段の端に立って端の先の下を見下ろした時、同じ段の床に支えが無く、1段下の床なら支えがある時だけ1段下にする
        // (2026-11-21 依頼者確定。段の違う床どうしは線が合わないので、多くは下に壁がある時)。
        int beyondX = 0, beyondZ = 0, edgeLayer = 0, edgeYaw = 0;
        if (TryGetEdgeLookDown(beyondX, beyondZ, edgeLayer, edgeYaw)) {
            BuildingPiecePlacement same = found ? outPlacement : BuildingPiecePlacement{};
            const bool sameOk = found && m_buildingManager.IsGroundOrSupportReachable(same);
            if (!sameOk) {
                BuildingPiecePlacement lower = CreateFloorOrStairsPlacementAtGrid(
                    BuildingType::Floor, BuildingGridCoord{ beyondX, edgeLayer - 1, beyondZ }, 0);
                lower.isFixedGeometry = false;
                if (m_buildingManager.IsGroundOrSupportReachable(lower)) {
                    outPlacement = lower;
                    return true;
                }
            }
        }
        return found;
    }
    const bool isWallMode = (m_buildPieceMode == BuildPieceMode::EditableWall || m_buildPieceMode == BuildPieceMode::PlainWall);
    if (isWallMode && !m_isCreateStageMode) {
        return TryCreateCursorWallPlacement(outPlacement);
    }

    outPlacement = CreatePreviewPlacement();
    return true;
}

// -----------------------------
//  壁の置き場所(9/16 依頼者指定: カーソルの所に置く)。
//  以前は既存ピースへの接続候補を「キャラからの近さ」で選んでいたため、照準の先ではなく
//  足元のマスの辺(斜めを見た時・マスの端に立った時は横の辺)に出ることがあった。
//  ① 空中で目の前の壁に向かっている時は、その壁の上に積む(従来どおり)。
//  ② 照準(Ray)はキャラから1マスで打ち切る。その中で既存の壁に当たったら、その壁の位置
//     (置けないので赤で出る)。1マスより先の壁は無視する = 遠くに赤プレビューを出さない。
//  ③ 置ける線はキャラの前の辺(今いるマスの前の辺)1本だけ。横は左右1マスまで。
//  ④ 段は、その辺の面と照準が交わる高さで決める(足元の段と、その1段上まで)。
//  ※ 階段は壁配置の遮蔽物にしない(階段越しには壁を置ける)。ただし範囲は上の1マスのまま。
// -----------------------------
bool GameScene::TryCreateCursorWallPlacement(BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }

    const auto applyMode = [&](BuildingPiecePlacement& placement) {
        placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
        placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    };

    constexpr float kWallReachGrid = 0.9f;
    constexpr float kStandingLayerEpsilon = 5.0f;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);   // 1段の高さ(縦はこれで数える)
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float feetY = playerPosition.y - kPlayerFootOffset;
    const int standingLayer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kStandingLayerEpsilon) / rise));
    const Vector3 lookForward = CalculateCameraForward();
    const int yaw = CalculateYawQuarterTurnsFromForward(lookForward);
    const Vector3 aimOrigin = m_tpsCamera->GetAimOrigin();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    // 1段上(前の壁の上)まで。ジャンプ中はいつでも、接地中は照準が下の壁の上の端より上を向き、
    // その段に支えがある時だけ(2026-11-21 依頼者「ジャンプしなくても視点を上げたら置けるように」。9/16 の「接地中は足元の段まで」を変えた)。
    const bool isGrounded = !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded();
    const int topLayer = standingLayer + 1;

    // 置ける線は「今いるマスの前の辺」1本だけ(9/16 依頼者指定 ②)。横は左右1マスまで残す。
    const bool wallRunsAlongZ = (yaw % 2) != 0;
    const float lookAxis = wallRunsAlongZ ? lookForward.x : lookForward.z;
    const int playerLineCell = static_cast<int>(std::floor((wallRunsAlongZ ? playerPosition.x : playerPosition.z) / gridSize));
    const int playerSpanCell = static_cast<int>(std::floor((wallRunsAlongZ ? playerPosition.z : playerPosition.x) / gridSize));
    const int allowedLine = (lookAxis >= 0.0f) ? playerLineCell + 1 : playerLineCell;

    // 足元の段の床の面に照準が当たる距離(見下ろしている時だけ)。
    float planeDistance = -1.0f;
    if (aimDirection.y < -0.0001f) {
        const float planeY = kBuildingGroundY + static_cast<float>(standingLayer) * rise;
        const float t = (planeY - aimOrigin.y) / aimDirection.y;
        if (t > 0.0f) {
            planeDistance = t;
        }
    }

    // ④ 照準(Ray)はキャラから1マスで打ち切る。以前は「カメラ距離+2マス」まで探していたため、
    //    何マスも先の壁に最初に当たってしまい、1マス以内の辺(左の壁とL字になる辺など)を選べなかった。
    const float maxReach = gridSize;
    const float skipDistance = std::max(0.0f, m_tpsCamera->GetDistance() - GetPlayerBodyRadius());
    const float aimReachEnd = m_tpsCamera->GetDistance() + maxReach;
    const float wallSearchEnd = (planeDistance > 0.0f) ? std::min(planeDistance, aimReachEnd) : aimReachEnd;
    float wallHitDistance = 0.0f;
    const BuildingPieceRecord* hitWall = (wallSearchEnd > skipDistance)
        ? m_buildingManager.FindWallAlongRay(aimOrigin + aimDirection * skipDistance, aimDirection, wallSearchEnd - skipDistance, wallHitDistance)
        : nullptr;
    if (hitWall) {
        // 1マス以内の壁に当たった時だけ、その壁の位置(埋まっているので赤)。遠い壁・遠い段は無視する
        //  = 置けない場所に赤プレビューを出さない(③)。
        Vector3 toWall = hitWall->placement.position - playerPosition;
        toWall.y = 0.0f;
        const float nearLimit = maxReach * 1.5f;
        const int hitLayer = hitWall->placement.gridCoord.y;
        if (toWall.LengthSquared() <= nearLimit * nearLimit
            && hitLayer >= standingLayer && hitLayer <= topLayer) {
            outPlacement = CreateWallPlacementAtGrid(hitWall->placement.gridCoord, hitWall->placement.yawQuarterTurns);
            applyMode(outPlacement);
            return true;
        }
    }

    // 段は「候補の壁面と照準が交わる高さ」から決める(足元の段から topLayer まで)。
    //    以前は見上げ30度を超えた時だけ+1だったため、2段の壁の上側を狙っても下の段に出ていた。
    int layer = standingLayer + CalculateCursorVerticalLayerOffset();
    const float planeCoord = static_cast<float>(allowedLine) * gridSize;
    const float axisOrigin = wallRunsAlongZ ? aimOrigin.x : aimOrigin.z;
    const float axisDirection = wallRunsAlongZ ? aimDirection.x : aimDirection.z;
    if (std::abs(axisDirection) > 0.0001f) {
        const float t = (planeCoord - axisOrigin) / axisDirection;
        if (t > 0.0f) {
            const float hitY = aimOrigin.y + aimDirection.y * t;
            layer = static_cast<int>(std::floor((hitY - kBuildingGroundY) / rise));
        }
    }
    layer = std::clamp(layer, standingLayer, topLayer);

    // 照準の先の点(水平位置)。見下ろしている時は足元の段の床の面に当たる点を使う。
    Vector3 target = playerPosition + lookForward * (gridSize * kWallReachGrid);
    if (planeDistance > 0.0f) {
        target = aimOrigin + aimDirection * planeDistance;
    }
    BuildingGridCoord coord = WorldPositionToGridCoord(target, layer, yaw);

    int& line = wallRunsAlongZ ? coord.x : coord.z;
    int& span = wallRunsAlongZ ? coord.z : coord.x;
    line = allowedLine;
    span = std::clamp(span, playerSpanCell - 1, playerSpanCell + 1);

    // ① 壁越しには置かない。候補の辺との間に壁があれば、自分がいるマスの前の辺に戻す
    //    (階段は遮蔽物にしない = 階段越しには置ける。9/16 の例外はそのまま)。
    if (span != playerSpanCell && IsWallBlockedFromPlayer(coord, yaw)) {
        span = playerSpanCell;
    }

    // 接地中に1段上を選んだ時は、そこに支えがある時だけ(下に壁がある・床の端に付くなど)。支えが無ければ足元の段に戻す
    // (何も無い所で見上げただけで、プレビューが出なくなるのを防ぐ)。
    if (isGrounded && coord.y > standingLayer) {
        BuildingPiecePlacement upper = CreateWallPlacementAtGrid(coord, yaw);
        applyMode(upper);
        upper.isFixedGeometry = false;
        if (!m_buildingManager.IsGroundOrSupportReachable(upper)) {
            coord.y = standingLayer;
        }
    }

    // ④ ジャンプ中だけ、その列に壁があればその上に積む(カーソルの左右で列を選べるようにする。
    //    以前は正面の壁の列に固定されていて、右を向いても左の壁にしか出なかった)。
    if (!isGrounded) {
        if (const BuildingPieceRecord* topWall = m_buildingManager.FindHighestWallAtColumn(coord.x, coord.z, yaw)) {
            const int stackedLayer = topWall->placement.gridCoord.y + 1;
            if (stackedLayer > coord.y && stackedLayer <= topLayer) {
                coord.y = stackedLayer;
            }
        }
    }

    // 床・階段の端に立って端の先の下を見下ろしたら、その端から下へぶら下がる壁(1段下)にする(2026-11-21 依頼者確定)。
    // 支えがある時だけ(新しい判定のフリービルドでは床の辺に付く。ほかのステージは今のまま)。
    {
        int beyondX = 0, beyondZ = 0, edgeLayer = 0, edgeYaw = 0;
        if (coord.y == standingLayer && TryGetEdgeLookDown(beyondX, beyondZ, edgeLayer, edgeYaw)
            && ((edgeYaw % 2) != 0) == wallRunsAlongZ && edgeLayer == standingLayer) {
            BuildingGridCoord lower = coord;
            lower.y = standingLayer - 1;
            BuildingPiecePlacement hanging = CreateWallPlacementAtGrid(lower, yaw);
            applyMode(hanging);
            hanging.isFixedGeometry = false;
            if (m_buildingManager.IsGroundOrSupportReachable(hanging)) {
                coord = lower;
            }
        }
    }

    outPlacement = CreateWallPlacementAtGrid(coord, yaw);
    applyMode(outPlacement);
    return true;
}

// -----------------------------
//  床・階段の端に立って、端を越えたすぐ先の下を見下ろしているか(2026-11-21)。
//  照準が足元の段の面に当たる点が、今いるマスの隣のマスにあり、端の線から半マスより近く、
//  そのマスの足元の段に床・階段が無い(端の先が空いている)時。地面の段に立っている時・空中では使わない。
// -----------------------------
bool GameScene::TryGetEdgeLookDown(int& outBeyondX, int& outBeyondZ, int& outStandingLayer, int& outYaw) const
{
    if (!m_playerObject || !m_tpsCamera || m_isCreateStageMode) {
        return false;
    }
    if (m_playerGroundCollisionComponent && !m_playerGroundCollisionComponent->IsGrounded()) {
        return false;
    }
    constexpr float kStandingLayerEpsilon = 5.0f;
    constexpr float kEdgeLookDownReach = 0.5f;   // 端の線から何マス先までを「端のすぐ下」とみなすか
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float feetY = playerPosition.y - kPlayerFootOffset;
    const int standingLayer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kStandingLayerEpsilon) / rise));
    if (standingLayer <= 0) {
        return false;   // 地面の段(下は無い)
    }
    const Vector3 aimOrigin = m_tpsCamera->GetAimOrigin();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    if (aimDirection.y > -0.0001f) {
        return false;
    }
    const float planeY = kBuildingGroundY + static_cast<float>(standingLayer) * rise;
    const float t = (planeY - aimOrigin.y) / aimDirection.y;
    if (t <= 0.0f) {
        return false;
    }
    const Vector3 hit = aimOrigin + aimDirection * t;
    const int playerCellX = static_cast<int>(std::floor(playerPosition.x / gridSize));
    const int playerCellZ = static_cast<int>(std::floor(playerPosition.z / gridSize));
    const int beyondX = static_cast<int>(std::floor(hit.x / gridSize));
    const int beyondZ = static_cast<int>(std::floor(hit.z / gridSize));
    const int dx = beyondX - playerCellX;
    const int dz = beyondZ - playerCellZ;
    if (std::abs(dx) + std::abs(dz) != 1) {
        return false;   // 今いるマスの中・斜めのマス・2マス以上先
    }
    const float past = (dx > 0) ? hit.x - static_cast<float>(playerCellX + 1) * gridSize
        : (dx < 0) ? static_cast<float>(playerCellX) * gridSize - hit.x
        : (dz > 0) ? hit.z - static_cast<float>(playerCellZ + 1) * gridSize
        : static_cast<float>(playerCellZ) * gridSize - hit.z;
    if (past > gridSize * kEdgeLookDownReach) {
        return false;   // 端から遠い(前の段へ伸ばす時の見下ろし方)
    }
    const BuildingGridCoord beyond{ beyondX, standingLayer, beyondZ };
    if (m_buildingManager.FindPieceAtGrid(BuildingType::Floor, beyond)
        || m_buildingManager.FindPieceAtGrid(BuildingType::Stairs, beyond)) {
        return false;   // 端の先も同じ段の足場が続いている
    }
    outBeyondX = beyondX;
    outBeyondZ = beyondZ;
    outStandingLayer = standingLayer;
    outYaw = CalculateYawQuarterTurnsFromForward(Vector3(static_cast<float>(dx), 0.0f, static_cast<float>(dz)));
    return true;
}

// -----------------------------
//  候補の壁の位置との間に、別の壁が挟まっているかを返す(9/16 依頼者指定 ①: 壁越しには置けない)。
//  階段は遮蔽物にしない = 階段越しには今までどおり置ける。
// -----------------------------
bool GameScene::IsWallBlockedFromPlayer(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    if (!m_playerObject) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 candidate = GridCoordToWallWorldPosition(gridCoord, yawQuarterTurns);
    Vector3 toCandidate(candidate.x - playerPosition.x, 0.0f, candidate.z - playerPosition.z);
    const float distance = toCandidate.Length();
    if (distance <= 0.001f) {
        return false;
    }
    toCandidate.Normalize();

    // 候補の位置にある壁そのものに当たらないよう、少し手前で打ち切る。
    const float searchLength = distance - (m_wallThickness * 0.5f + 2.0f);
    if (searchLength <= 0.0f) {
        return false;
    }

    const Vector3 shoulderOrigin(
        playerPosition.x,
        playerPosition.y - kPlayerFootOffset + kPlayerShoulderHeight,
        playerPosition.z);
    float blockDistance = 0.0f;
    return m_buildingManager.FindWallAlongRay(shoulderOrigin, toCandidate, searchLength, blockDistance) != nullptr;
}

// -----------------------------
//  床の置き場所(9/15 依頼者指定)。
//  ① 届くのはキャラのいるマスとその周り1マス(上下も1段)まで。
//  ② まずカーソルが指すマスに出す。1マスより遠い／床の高さの面に当たらない時は置けない(false)。
//  ③ 壁越しには置けない。ただし肩〜頭が壁の上端より上に出ている時は、壁の奥の上端の高さに置く。
//  ④ カーソルが壁に当たったら、壁の真ん中より下なら手前の下側、上(または見上げている)なら手前の上側。
// -----------------------------
bool GameScene::TryCreateCursorFloorPlacement(BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }

    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);   // 1段の高さ(縦はこれで数える)
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float feetY = playerPosition.y - kPlayerFootOffset;
    const float shoulderY = feetY + kPlayerShoulderHeight;
    const int playerCellX = static_cast<int>(std::floor(playerPosition.x / gridSize));
    const int playerCellZ = static_cast<int>(std::floor(playerPosition.z / gridSize));
    // 足元の段 = 足元以下で一番近い床の高さ。ジャンプ中に四捨五入すると足より上の段になり、
    // 見下ろしたカーソルが壁より手前のその面に当たってしまうため切り捨てる(床の上面ぴったりの誤差分だけ余裕を持たせる)。
    constexpr float kStandingLayerEpsilon = 5.0f;
    const int standingLayer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kStandingLayerEpsilon) / rise));

    // 照準の線は、肩越しオフセットを除いたカメラ位置から注視点(キャラ)を通ってカーソルの方向へ伸びる。
    const Vector3 aimOrigin = m_tpsCamera->GetAimOrigin();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    // Fortnite 寄せ(試し)の「床を1マス先」: 少し上を向いた程度(15°まで)は見上げに数えず、前の床を出す。
    const bool floorAhead = IsFortniteFloorAheadActive();
    constexpr float kFloorAheadLookUpSin = 0.26f;   // sin(15°)
    const bool lookingUp = aimDirection.y > (floorAhead ? kFloorAheadLookUpSin : 0.0f);

    const auto tryMakeFloor = [&](int cellX, int layer, int cellZ) {
        if (std::abs(cellX - playerCellX) > 1 || std::abs(cellZ - playerCellZ) > 1 || std::abs(layer - standingLayer) > 1) {
            return false;   // ① キャラの周り1マスより遠い
        }
        outPlacement = CreateFloorOrStairsPlacementAtGrid(BuildingType::Floor, BuildingGridCoord{ cellX, layer, cellZ }, 0);
        return true;
    };

    // 壁の手前(キャラ側)と奥のマス。壁はグリッド線上にあり、yaw 1/3 は X の線、yaw 0/2 は Z の線。
    const auto getWallSideCells = [&](const BuildingPiecePlacement& wall, int& nearX, int& nearZ, int& farX, int& farZ) {
        const BuildingGridCoord& coord = wall.gridCoord;
        if ((std::abs(wall.yawQuarterTurns) % 2) != 0) {
            const bool playerOnLowSide = playerPosition.x < static_cast<float>(coord.x) * gridSize;
            nearX = playerOnLowSide ? coord.x - 1 : coord.x;
            farX = playerOnLowSide ? coord.x : coord.x - 1;
            nearZ = coord.z;
            farZ = coord.z;
        }
        else {
            const bool playerOnLowSide = playerPosition.z < static_cast<float>(coord.z) * gridSize;
            nearZ = playerOnLowSide ? coord.z - 1 : coord.z;
            farZ = playerOnLowSide ? coord.z : coord.z - 1;
            nearX = coord.x;
            farX = coord.x;
        }
    };

    // カーソルが床の高さの面(見下ろし=足元の段 / 見上げ=頭上の段)に当たる距離。
    const int planeLayer = standingLayer + (lookingUp ? 1 : 0);
    const float planeY = kBuildingGroundY + static_cast<float>(planeLayer) * rise;
    float planeDistance = -1.0f;
    if (std::abs(aimDirection.y) > 0.0001f) {
        const float t = (planeY - aimOrigin.y) / aimDirection.y;
        if (t > 0.0f) {
            planeDistance = t;
        }
    }

    // ④ 床の面より手前でカーソルが壁に当たったら、その壁を基準にする。
    //    カメラからキャラまでの間(キャラの後ろ)にある壁は対象外にする。
    const float skipDistance = std::max(0.0f, m_tpsCamera->GetDistance() - GetPlayerBodyRadius());
    // 床の面に当たらない時は3マス先まで壁を探す(床を1マス先の試しの間は、1マス先の分だけ)。
    const float wallSearchEnd = (planeDistance > 0.0f)
        ? planeDistance
        : m_tpsCamera->GetDistance() + gridSize * (floorAhead ? 1.5f : 3.0f);
    float wallHitDistance = 0.0f;
    const BuildingPieceRecord* hitWall = (wallSearchEnd > skipDistance)
        ? m_buildingManager.FindWallAlongRay(aimOrigin + aimDirection * skipDistance, aimDirection, wallSearchEnd - skipDistance, wallHitDistance)
        : nullptr;
    if (hitWall) {
        const BuildingPiecePlacement& wall = hitWall->placement;
        int nearX = 0, nearZ = 0, farX = 0, farZ = 0;
        getWallSideCells(wall, nearX, nearZ, farX, farZ);
        const float wallBottomY = kBuildingGroundY + static_cast<float>(wall.gridCoord.y) * wall.Rise();
        if (shoulderY > wallBottomY + wall.Rise()) {
            // ③ 例外: 肩〜頭が壁の上端より上に出ている時は、壁の奥の上端の高さに置く。
            return tryMakeFloor(farX, wall.gridCoord.y + 1, farZ);
        }
        const float hitY = aimOrigin.y + aimDirection.y * (skipDistance + wallHitDistance);
        const bool upperSide = lookingUp || hitY > wallBottomY + wall.Rise() * 0.5f;
        return tryMakeFloor(nearX, wall.gridCoord.y + (upperSide ? 1 : 0), nearZ);
    }

    if (planeDistance <= 0.0f && !floorAhead) {
        return false;   // ② 床の高さの面に当たらない(水平に近い)= 置けない
    }

    Vector3 planeHit = (planeDistance > 0.0f) ? aimOrigin + aimDirection * planeDistance : playerPosition;
    if (floorAhead && !lookingUp) {
        // Fortnite 寄せ(試し): 照準の当たる所がキャラから1マスより遠い(水平に近い・当たらない)時は、
        // 見ている向きに1マス先の所にする(Fortnite は前を水平に見たまま1マス先に床が出る。動画B 0:05.2〜0:05.7)。
        Vector3 toHit(planeHit.x - playerPosition.x, 0.0f, planeHit.z - playerPosition.z);
        float distance = toHit.Length();
        if (planeDistance <= 0.0f || distance < 0.001f) {
            const Vector3 forward = CalculateCameraForward();
            toHit = Vector3(forward.x, 0.0f, forward.z);
            distance = toHit.Length();
            if (distance < 0.001f) {
                return false;
            }
            toHit = toHit * (gridSize / distance);
        }
        else if (distance > gridSize) {
            toHit = toHit * (gridSize / distance);
        }
        planeHit = Vector3(playerPosition.x + toHit.x, planeHit.y, playerPosition.z + toHit.z);
    }
    else if (planeDistance <= 0.0f) {
        return false;
    }
    const int cellX = static_cast<int>(std::floor(planeHit.x / gridSize));
    const int cellZ = static_cast<int>(std::floor(planeHit.z / gridSize));
    int layer = planeLayer;

    // ③ キャラとそのマスの間に壁があれば壁越し。肩の高さで当たれば置けない。
    //    肩より下だけに当たる(肩〜頭が壁の上端より上に出ている)なら、壁の奥の上端の高さに置く。
    if (cellX != playerCellX || cellZ != playerCellZ) {
        Vector3 toTarget(
            (static_cast<float>(cellX) + 0.5f) * gridSize - playerPosition.x,
            0.0f,
            (static_cast<float>(cellZ) + 0.5f) * gridSize - playerPosition.z);
        const float length = toTarget.Length();
        if (length > 0.001f) {
            toTarget.Normalize();
            float blockDistance = 0.0f;
            const Vector3 shoulderOrigin(playerPosition.x, shoulderY, playerPosition.z);
            if (const BuildingPieceRecord* blockingWall = m_buildingManager.FindWallAlongRay(shoulderOrigin, toTarget, length, blockDistance)) {
                if (lookingUp) {
                    // ④ 見上げている時は、壁越しではなく手前の上側に出す。
                    int nearX = 0, nearZ = 0, farX = 0, farZ = 0;
                    getWallSideCells(blockingWall->placement, nearX, nearZ, farX, farZ);
                    return tryMakeFloor(nearX, blockingWall->placement.gridCoord.y + 1, nearZ);
                }
                return false;
            }
            const Vector3 feetOrigin(playerPosition.x, feetY + 5.0f, playerPosition.z);
            if (const BuildingPieceRecord* lowWall = m_buildingManager.FindWallAlongRay(feetOrigin, toTarget, length, blockDistance)) {
                layer = lowWall->placement.gridCoord.y + 1;
            }
        }
    }

    // 階段の途中に立っていて、その階段の上る側のすぐ先のマスを狙ったら、階段の上面の高さで続けて出す
    // (9/16 依頼者指定 案②)。横・下る側のマスは足元の段(地面)のまま。
    if (const BuildingPieceRecord* standingStairs = m_buildingManager.FindPieceAtGrid(
            BuildingType::Stairs, BuildingGridCoord{ playerCellX, standingLayer, playerCellZ })) {
        const Vector3 uphill = BuildingManager::GetWallForward(standingStairs->placement.yawQuarterTurns);
        const int aheadX = playerCellX + static_cast<int>(std::lround(uphill.x));
        const int aheadZ = playerCellZ + static_cast<int>(std::lround(uphill.z));
        if (cellX == aheadX && cellZ == aheadZ && layer == standingStairs->placement.gridCoord.y) {
            layer = standingStairs->placement.gridCoord.y + 1;
        }
    }

    // 照準が階段のあるマスに当たったら、階段の中(下)ではなく階段の上面の段に出す(9/16 依頼者指定)。
    if (m_buildingManager.FindPieceAtGrid(BuildingType::Stairs, BuildingGridCoord{ cellX, layer, cellZ })) {
        ++layer;
    }

    return tryMakeFloor(cellX, layer, cellZ);
}

// -----------------------------
//  現在の入力状態から壁プレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreateWallPreviewPlacement() const
{
    BuildingPiecePlacement placement;
    if (!TryCreateAttachedWallPlacement(placement) && !TryCreateStackedWallPlacement(placement)) {
        placement = CreateGroundWallPlacement();
    }

    // Plain Wall Modeなら編集不可のただの壁として配置する。
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
    placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    return placement;
}

// -----------------------------
//  Playerが立っている高さに上面を合わせて、Floor/Stairsを配置する。
// -----------------------------
BuildingPiecePlacement GameScene::CreateFloorOrStairsPlacement(BuildingType type) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);   // 1段の高さ(縦はこれで数える)
    // 空中で真下(−60°より下)を向いている時は、階段をキャラの真下のマスに、足元の段で出す
    // (そのまま着地できる。9/15 依頼者指定)。地面に立っている時は従来どおり1マス先。
    if (type == BuildingType::Stairs && !m_isCreateStageMode && m_playerObject
        && m_playerGroundCollisionComponent && !m_playerGroundCollisionComponent->IsGrounded()
        && CalculateCursorAimDirection().y <= std::sin(DegreesToRadians(kStairsBelowAimPitchDegrees))) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        const float feetY = playerPosition.y - kPlayerFootOffset;
        const BuildingGridCoord belowCoord{
            static_cast<int>(std::floor(playerPosition.x / gridSize)),
            static_cast<int>(std::floor((feetY - kBuildingGroundY) / rise)),
            static_cast<int>(std::floor(playerPosition.z / gridSize)) };
        return CreateFloorOrStairsPlacementAtGrid(
            type, belowCoord, CalculateYawQuarterTurnsFromForward(CalculateCameraForward()));
    }
    // 床・階段の端に立って端の先の下を見下ろしたら、端から下へ降りる階段(1段下。高い端が立っている足場の端に付く向き)
    // にする(2026-11-21 依頼者確定。Fortnite の「床の端から下へ降りる階段」)。支えがある時だけ。
    if (type == BuildingType::Stairs) {
        int beyondX = 0, beyondZ = 0, edgeLayer = 0, edgeYaw = 0;
        if (TryGetEdgeLookDown(beyondX, beyondZ, edgeLayer, edgeYaw)) {
            BuildingPiecePlacement down = CreateFloorOrStairsPlacementAtGrid(
                type, BuildingGridCoord{ beyondX, edgeLayer - 1, beyondZ }, (edgeYaw + 2) % 4);
            down.isFixedGeometry = false;
            if (m_buildingManager.IsGroundOrSupportReachable(down)) {
                return down;
            }
        }
    }
    if (type == BuildingType::Floor) {
        BuildingPiecePlacement attachedPlacement;
        if (TryCreateAttachedFloorPlacement(attachedPlacement)) {
            return attachedPlacement;
        }
    }

    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    float standingY = 0.0f;
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
        standingY = basePosition.y;
    }

    // カーソル(カメラ)が向いている水平方向を建築候補の方向として使う。
    // Playerの体の向きはカメラ追従に遊び(デッドゾーン)があり最大45度ずれるため、
    // 画面中央のカーソルと候補位置を一致させるにはカメラ向きを直接使う必要がある。
    const Vector3 forward = CalculateCameraForward();
    // Fortnite同様、置ける場所は常にPlayerの正面&一番近いグリッド1マスにする。
    // (Build Distanceのような固定距離ではなく、現在いるセルから見て必ず1マス先に
    // スナップさせることで、距離設定や立ち位置に関わらず狙った位置へ安定して置ける)
    const Vector3 targetPosition = basePosition + forward * gridSize;

    int gridX = static_cast<int>(std::floor(targetPosition.x / gridSize));
    int gridZ = static_cast<int>(std::floor(targetPosition.z / gridSize));

    // 階段は壁越しに置けないようにする(9/16 依頼者指定 ①)。1マス先との間に壁があれば、
    // キャラが立っているマスに出す(床の TryCreateCursorFloorPlacement と同じ考え方)。
    if (type == BuildingType::Stairs && !m_isCreateStageMode && m_playerObject) {
        const int playerCellX = static_cast<int>(std::floor(basePosition.x / gridSize));
        const int playerCellZ = static_cast<int>(std::floor(basePosition.z / gridSize));
        if (gridX != playerCellX || gridZ != playerCellZ) {
            Vector3 toTarget(
                (static_cast<float>(gridX) + 0.5f) * gridSize - basePosition.x,
                0.0f,
                (static_cast<float>(gridZ) + 0.5f) * gridSize - basePosition.z);
            const float length = toTarget.Length();
            if (length > 0.001f) {
                toTarget.Normalize();
                const Vector3 shoulderOrigin(
                    basePosition.x,
                    basePosition.y - kPlayerFootOffset + kPlayerShoulderHeight,
                    basePosition.z);
                float blockDistance = 0.0f;
                if (m_buildingManager.FindWallAlongRay(shoulderOrigin, toTarget, length, blockDistance)) {
                    gridX = playerCellX;
                    gridZ = playerCellZ;
                }
            }
        }
    }

    // Floor/Stairsは壁と同じグリッド層(gridSize単位)の境界にスナップする。
    // これにより、1つの壁ピースの一番下・一番上のどちらにもぴったり接続できる。
    // カーソルを見上げている間は、Playerが今いる層ではなく1段上(頭上の床/天井)を
    // 候補にする(動画20〜23秒付近の「見上げると頭上の床候補に変わる」挙動)。
    // Stairsは連続設置(登りながら次々に置く)の安定性を優先し、見上げ動作による
    // 層オフセットの対象からは除外する(見上げただけで1段飛ばしになり、
    // 登れない隙間ができてしまうため)。
    const int verticalLayerOffset = (type == BuildingType::Floor) ? CalculateCursorVerticalLayerOffset() : 0;
    int gridY = 0;
    if (m_isCreateStageMode) {
        // ステージ作りは従来どおり四捨五入(常に地面や床の上に立って組むため差が出ない)。
        gridY = static_cast<int>(std::round(standingY / rise));
    }
    else {
        // 通常プレイは足元の段(切り捨て)に固定する。四捨五入だと地面からジャンプしただけで
        // 跳躍の頂点が1マスの半分を超えて1段上の層に切り替わり、着地するとキャラの頭上に
        // 階段/床ができて「階段の下に行く」状態になる(9/17 依頼者指摘)。
        // 足場から外れて落ちている途中は、直前に立っていた面の段で出す。階段を登り切って一歩出た所で
        // 落ち始めると1段下の段に変わり、続けて伸ばすつもりの階段が下に置かれていた(2026-11-16 依頼者 PDF)。
        // 面の高さはマスの段の境目ちょうどなので、少しだけ足して切り捨てる(179.99 を下の段にしない)。
        if (m_playerGroundCollisionComponent && !m_playerGroundCollisionComponent->IsGrounded()
            && m_playerGroundCollisionComponent->GetVerticalVelocity() <= 0.0f
            && m_playerGroundCollisionComponent->GetLastGroundedY() > standingY
            && m_playerGroundCollisionComponent->GetLastGroundedY() - standingY < rise) {   // 1マス以上落ちたら今の高さ
            standingY = m_playerGroundCollisionComponent->GetLastGroundedY() + 1.0f;
        }
        gridY = static_cast<int>(std::floor((standingY - kBuildingGroundY) / rise));
        // ただし階段の上に立っている間は1段上に出す(登りながら続けて置けるようにするため)。
        if (type == BuildingType::Stairs) {
            const int playerCellX = static_cast<int>(std::floor(basePosition.x / gridSize));
            const int playerCellZ = static_cast<int>(std::floor(basePosition.z / gridSize));
            if (m_buildingManager.FindPieceAtGrid(
                    BuildingType::Stairs, BuildingGridCoord{ playerCellX, gridY, playerCellZ }) != nullptr) {
                ++gridY;
            }
        }
    }
    gridY += verticalLayerOffset;
    return CreateFloorOrStairsPlacementAtGrid(
        type,
        BuildingGridCoord{ gridX, gridY, gridZ },
        (type == BuildingType::Stairs) ? CalculateYawQuarterTurnsFromForward(forward) : 0);
}

BuildingPiecePlacement GameScene::CreateGroundWallPlacement() const
{
    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
    }

    // カーソル(カメラ)が向いている水平方向を建築候補の方向として使う
    // (CreateFloorOrStairsPlacementと同じ理由。Playerの体の向きには追従の遊びがある)。
    const Vector3 forward = CalculateCameraForward();
    // Fortnite同様、置ける場所は常にPlayerの正面&一番近いグリッド1マスにする。
    // (Build Distanceのような固定距離ではなく、現在いるセルから見て必ず1マス先に
    // スナップさせることで、距離設定や立ち位置に関わらず狙った位置へ安定して置ける)
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);   // 1段の高さ(縦はこれで数える)
    Vector3 targetPosition = basePosition + forward * gridSize;

    // Playerが今いるグリッド層を基準にし、カーソルを見上げている間は1段上を候補にする
    // (以前は常に層0固定だったため、高い場所に立っている時に壁が置けなかった)。
    const int baseLayerY = static_cast<int>(std::floor((basePosition.y - kBuildingGroundY) / rise));
    const int gridY = baseLayerY + CalculateCursorVerticalLayerOffset();

    const BuildingGridCoord gridCoord = WorldPositionToGridCoord(targetPosition, gridY, m_wallYawQuarterTurns);
    return CreateWallPlacementAtGrid(gridCoord, m_wallYawQuarterTurns);
}

bool GameScene::TryCreateStackedWallPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject || !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded()) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.55f);
    const BuildingPieceRecord* frontWall = m_buildingManager.FindWallInFront(
        playerPosition,
        forward,
        GetScaledBuildMaxDistance(),
        lateralRange);
    if (!frontWall) {
        return false;
    }

    const BuildingPieceRecord* topWall = m_buildingManager.FindHighestWallAtColumn(
        frontWall->placement.gridCoord.x,
        frontWall->placement.gridCoord.z,
        frontWall->placement.yawQuarterTurns);
    if (!topWall) {
        return false;
    }

    placement = topWall->placement;
    placement.gridCoord.y = topWall->placement.gridCoord.y + 1;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    placement.size = m_wallSize;
    placement.levelHeight = GetPlacementLevelHeight();
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    return true;
}

bool GameScene::TryCreateAttachedWallPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPlacementResolverContext context;
    context.buildingManager = &m_buildingManager;
    context.playerPosition = m_playerObject->GetTransform().GetPosition();
    context.playerForward = CalculatePlayerFacingForward();
    context.cameraForward = CalculateCameraForward();
    // 照準は肩越しオフセットを除いたカメラ位置から(画面中央=クロスヘアを通す)。
    context.aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    context.aimDirection = CalculateCursorAimDirection();
    context.gridSize = std::max(1.0f, m_buildGridSpacing);
    context.buildMaxDistance = GetScaledBuildMaxDistance();
    context.cursorVerticalLayerOffset = CalculateCursorVerticalLayerOffset();
    context.createWallPlacement = [this](const BuildingGridCoord& gridCoord, int yawQuarterTurns)
    {
        return CreateWallPlacementAtGrid(gridCoord, yawQuarterTurns);
    };
    context.isPlacementAllowed = [this](const BuildingPiecePlacement& candidate)
    {
        return IsWallPlacementAllowed(candidate);
    };

    BuildingPlacementResolver resolver;
    return resolver.TryCreateAttachedWallPlacement(context, placement);
}

bool GameScene::TryCreateAttachedFloorPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPlacementResolverContext context;
    context.buildingManager = &m_buildingManager;
    context.playerPosition = m_playerObject->GetTransform().GetPosition();
    context.playerForward = CalculatePlayerFacingForward();
    context.cameraForward = CalculateCameraForward();
    // 照準は肩越しオフセットを除いたカメラ位置から(画面中央=クロスヘアを通す)。
    context.aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    context.aimDirection = CalculateCursorAimDirection();
    context.gridSize = std::max(1.0f, m_buildGridSpacing);
    context.buildMaxDistance = GetScaledBuildMaxDistance();
    context.cursorVerticalLayerOffset = CalculateCursorVerticalLayerOffset();
    context.createFloorOrStairsPlacement = [this](BuildingType type, const BuildingGridCoord& gridCoord, int yawQuarterTurns)
    {
        return CreateFloorOrStairsPlacementAtGrid(type, gridCoord, yawQuarterTurns);
    };
    context.isPlacementAllowed = [this](const BuildingPiecePlacement& candidate)
    {
        return IsWallPlacementAllowed(candidate);
    };

    BuildingPlacementResolver resolver;
    return resolver.TryCreateAttachedFloorPlacement(context, placement);
}

BuildingPiecePlacement GameScene::CreateWallPlacementAtGrid(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.size = m_wallSize;
    placement.gridSize = m_buildGridSpacing;
    placement.levelHeight = GetPlacementLevelHeight();   // 壁の高さ(段の高さ)。ふだんは 0 = グリッドと同じ
    placement.wallThickness = m_wallThickness;
    placement.gridCoord = gridCoord;
    placement.yawQuarterTurns = (yawQuarterTurns % 4 + 4) % 4;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
    placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    return placement;
}

BuildingPiecePlacement GameScene::CreateFloorOrStairsPlacementAtGrid(BuildingType type, const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float thickness = (type == BuildingType::Stairs) ? m_stairsThickness : m_floorThickness;

    BuildingPiecePlacement placement;
    placement.type = type;
    placement.gridCoord = gridCoord;
    placement.gridSize = gridSize;
    placement.levelHeight = GetPlacementLevelHeight();   // 床を積む間隔・階段が登る高さ。ふだんは 0 = グリッドと同じ
    placement.size = Vector3(gridSize, thickness, gridSize);
    placement.wallThickness = thickness;
    placement.yawQuarterTurns = (yawQuarterTurns % 4 + 4) % 4;
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableFloor);
    // ステージの固定の形(地面と同じ扱い・崩れない・数えない)にするのはステージ作成モードで置く時だけ。
    // プレイヤーの階段は建築の切り替えが PlainStairs なので、前はいつも固定の形になっていて、
    // 支えの判定が効かず(どこにでも置けた)、X で壊せず、建築の数にも入っていなかった(2026-11-12 依頼者指摘)。
    placement.isFixedGeometry = m_isCreateStageMode
        && (m_buildPieceMode == BuildPieceMode::PlainFloor || m_buildPieceMode == BuildPieceMode::PlainStairs);

    const float worldX = (static_cast<float>(gridCoord.x) + 0.5f) * gridSize;
    const float worldZ = (static_cast<float>(gridCoord.z) + 0.5f) * gridSize;
    const float rise = placement.Rise();
    if (type == BuildingType::Stairs) {
        placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * rise + rise * 0.5f, worldZ);
    }
    else {
        placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * rise - thickness * 0.5f, worldZ);
    }

    return placement;
}

bool GameScene::IsPlacementInPlayerForwardBuildArea(const BuildingPiecePlacement& placement) const
{
    if (m_isCreateStageMode) {
        return true;
    }

    if (!m_playerObject) {
        return false;
    }

    const float gridSize = std::max(1.0f, placement.gridSize);
    const Vector3 forward = CalculatePlayerFacingForward();
    const Vector3 right = RightFromForward(forward);

    Vector3 toPlacement = placement.position - m_playerObject->GetTransform().GetPosition();
    toPlacement.y = 0.0f;
    if (toPlacement.LengthSquared() <= 0.000001f) {
        return true;
    }

    const float forwardDistance = toPlacement.Dot(forward);
    if (forwardDistance < -gridSize * kPlacementRearRejectGridScale) {
        return false;
    }

    const float lateralDistance = std::abs(toPlacement.Dot(right));
    if (lateralDistance > gridSize * kPlacementWideSideGridScale
        && forwardDistance < gridSize * kPlacementWideSideForwardGridScale) {
        return false;
    }

    return true;
}

Vector3 GameScene::CalculateCameraForward() const
{
    Vector3 forward = CameraManager::GetActiveCameraLookat() - CameraManager::GetActiveCameraPosition();
    forward.y = 0.0f;

    if (forward.LengthSquared() <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 1.0f);
    }

    forward.Normalize();
    return forward;
}

Vector3 GameScene::CalculatePlayerFacingForward() const
{
    if (!m_playerObject) {
        return CalculateCameraForward();
    }

    const float yaw = m_playerObject->GetTransform().GetRotation().y - PI;
    Vector3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
    if (forward.LengthSquared() <= 0.000001f) {
        return CalculateCameraForward();
    }

    forward.Normalize();
    return forward;
}

// -----------------------------
//  画面中央カーソル(=カメラの向き)を、ピッチ込みの3Dベクトルで返す。
//  水平方向だけのCalculateCameraForward()と違い、見上げ/見下ろしの度合いを
//  含んだまま返す(縦グリッド層の候補を選ぶために使う)。
// -----------------------------
Vector3 GameScene::CalculateCursorAimDirection() const
{
    Vector3 direction = CameraManager::GetActiveCameraLookat() - CameraManager::GetActiveCameraPosition();
    if (direction.LengthSquared() <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 1.0f);
    }

    direction.Normalize();
    return direction;
}

// -----------------------------
//  カーソルの縦方向の傾きから、狙っているグリッド層のオフセットを求める。
//  水平に近い間はPlayerが今いる層(オフセット0)のままにし、しきい値を超えて
//  見上げた場合だけ1段上(頭上の床/壁)を建築候補にする
//  (動画の「カーソルを上へ向けると頭上の床候補に切り替わる」挙動に対応)。
//  TPSCameraのPitch可動域(約-8.6度〜+65.9度)は見下ろしがほぼ効かないため、
//  見下ろし側のオフセットは扱わない。
// -----------------------------
int GameScene::CalculateCursorVerticalLayerOffset() const
{
    constexpr float kUpwardThresholdDegrees = 30.0f;

    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float pitchDegrees = RadiansToDegrees(std::asin(std::clamp(aimDirection.y, -1.0f, 1.0f)));

    return (pitchDegrees > kUpwardThresholdDegrees) ? 1 : 0;
}

// -----------------------------
//  現在選択中の建築ピースを、カーソルが指す配置候補へ今すぐ置いた場合に
//  成功するかを返す(カーソルUIの色に使う。Build ModeのON/OFFに関わらず、
//  常に最終的な建築可能判定を評価する)。
// -----------------------------
bool GameScene::IsCurrentCursorPlacementValid() const
{
    if (m_gameState != GameState::Playing || m_isWallEditMode) {
        return false;
    }

    BuildingPiecePlacement placement;
    return TryCreatePreviewPlacement(placement) && IsWallPlacementAllowed(placement);
}

// -----------------------------
//  水平方向を4方向の壁向きへ丸める。
// -----------------------------
int GameScene::CalculateYawQuarterTurnsFromForward(const Vector3& forward) const
{
    const float yaw = std::atan2(forward.x, forward.z);
    const int quarterTurns = static_cast<int>(std::round(yaw / (PI * 0.5f)));
    return (quarterTurns % 4 + 4) % 4;
}

// -----------------------------
//  現在のプレビュー位置へ壁を配置する。
// -----------------------------
bool GameScene::TryPlacePreviewWall(bool silentIfDenied)
{
    if (!m_isBuildingMode || m_isWallEditMode) {
        return false;
    }

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    m_wallPreviewHasTarget = TryCreatePreviewPlacement(m_wallPreviewPlacement);
    m_isWallPreviewPlaceable = m_wallPreviewHasTarget && IsWallPlacementAllowed(m_wallPreviewPlacement);
    if (!m_isWallPreviewPlaceable) {
        // 赤いプレビューの所へ置こうとした: 置けない SE を鳴らし、置けない理由を1つ出す
        // (docs/できない理由とゴール矢印_仕様書.md §1.2。プレビューが無い時は何も出さない)。
        if (!silentIfDenied && m_wallPreviewHasTarget && m_gameState == GameState::Playing) {
            SoundManager::PlaySE(SeId::BuildDenied);
            if (!m_isCreateStageMode) {
                if (const char* text = GetPlaceDenyText(GetPlacementDenyReason(m_wallPreviewPlacement))) {
                    ShowStageWarning(text);
                }
            }
        }
        RefreshWallPreview();
        return false;
    }

    GameObject* wallObject = CreateGameObject(m_buildingManager.CreateObjectName(m_wallPreviewPlacement.type));
    if (!wallObject) {
        return false;
    }

    auto* wallComponent = wallObject->AddComponent<BuildingPieceComponent>();
    if (!wallComponent) {
        wallObject->Destroy();
        return false;
    }

    Color pieceColor = kWallPlacedColor;
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
        pieceColor = kFloorPlacedColor;
        break;
    case BuildPieceMode::PlainWall:
        pieceColor = kPlainWallColor;
        break;
    case BuildPieceMode::PlainFloor:
        pieceColor = kPlainFloorColor;
        break;
    case BuildPieceMode::PlainStairs:
        pieceColor = kPlainStairsColor;
        break;
    case BuildPieceMode::EditableWall:
    default:
        pieceColor = kWallPlacedColor;
        break;
    }

    wallComponent->SetPreview(false);
    wallComponent->SetPlacement(m_wallPreviewPlacement);
    wallComponent->ResetWallCells();
    wallComponent->ResetFloorCells();
    wallComponent->SetColor(pieceColor);
    // 通常プレイで Player が置いたピースは、Plain Floor/Stairs(isEditable=false)も
    // 建築素材のテクスチャにする。CreateStage Mode で置く分はステージ素材のまま。
    wallComponent->SetMaterialKind(m_isCreateStageMode
        ? BuildingMaterialKind::Stage
        : BuildingMaterialKind::Build);

    m_wallPreviewPlacement.wallCells = wallComponent->GetWallCells();
    m_wallPreviewPlacement.floorCells = wallComponent->GetFloorCells();
    m_buildingManager.RegisterPlacedPiece(wallObject, wallComponent, m_wallPreviewPlacement);
    // 新しい置き方: 今いるマスに階段を置いたら、真ん中より手前は上に乗る・奥は下に残る(設計 ⑤)。
    if (IsNewPlacementActive() && m_wallPreviewPlacement.type == BuildingType::Stairs) {
        ApplyOwnCellStairsToPlayer(m_wallPreviewPlacement);
    }
    // 落ちている途中で足元へ床を置いたら、その床へ乗れるようにする。
    if (m_wallPreviewPlacement.type == BuildingType::Floor && m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ForgetLedgeFall();
    }
    // CreateStage Mode で置いた分はステージのピースとして扱う(やり直しで消さない・保存する)。
    wallComponent->SetPlayerPlaced(!m_isCreateStageMode);
    m_playerPlacedHistory.push_back({ wallComponent, m_wallPreviewPlacement.type, m_wallPreviewPlacement.gridCoord });

    // 建築バー: この種類を1度でも置いたら、そのスロットを明るく出す。
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
        m_hasPlacedBuildPiece[0] = true;
        break;
    case BuildPieceMode::EditableFloor:
        m_hasPlacedBuildPiece[1] = true;
        break;
    case BuildPieceMode::PlainStairs:
        m_hasPlacedBuildPiece[2] = true;
        break;
    default:
        break;
    }

    RefreshWallPreview();
    SoundManager::PlaySE(SeId::Build);

    // 置いた時の手の動き（参考: Fortnite。鉛筆の右手を置いた所へ突き出す）。
    //  頭より上（1段上の床・壁）に置いた時は右手を上へ突き上げる。
    if (m_playerAnimationComponent && m_playerObject) {
        const float heightAboveFeet = wallComponent->GetPlacement().position.y - m_playerObject->GetTransform().GetPosition().y;
        m_playerAnimationComponent->PlayOverlayClip(
            (heightAboveFeet > std::max(1.0f, m_buildLevelHeight) * 0.8f) ? kBuildPlaceUpClipName : kBuildPlaceClipName);
    }
    return true;
}

// -----------------------------
//  配置済みの最後の壁を削除する。
// -----------------------------
bool GameScene::DeleteLastWall()
{
    // 「ひとつ戻す」はプレイヤーが自分で置いたピースだけを新しい順に消す。
    // 全体の記録の末尾を消すと、置いた物を戻し切った後にステージのピース
    // (最後に生成されるゾーンDの編集壁など)まで消えてしまうため、置いた履歴から戻す。
    while (!m_playerPlacedHistory.empty()) {
        const PlayerPlacedPiece last = m_playerPlacedHistory.back();
        m_playerPlacedHistory.pop_back();

        // 破壊キー・崩壊・やり直し等で既に無くなったピースは飛ばす。
        bool alive = false;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.component == last.component && record.gameObject && !record.gameObject->IsDestroyRequested()
                && record.placement.type == last.type
                && record.placement.gridCoord.x == last.gridCoord.x
                && record.placement.gridCoord.y == last.gridCoord.y
                && record.placement.gridCoord.z == last.gridCoord.z) {
                alive = true;
                break;
            }
        }
        if (!alive) {
            continue;
        }

        if (m_isWallEditMode && m_editTargetWallComponent == last.component) {
            CancelWallEdit();
        }
        m_buildingManager.RemovePiece(last.component);
        // 消したピースに支えられていた建築は、従来どおりまとめて崩壊させる。
        m_buildingManager.CollapseUnsupportedPieces();
        RefreshWallPreview();
        return true;
    }
    return false;
}

// -----------------------------
//  CキーとCreateStageウィンドウのチェックボックスから共通で呼ぶ、
//  ステージ作成モードの切り替え処理。
// -----------------------------
void GameScene::SetCreateStageMode(bool enable)
{
    m_isCreateStageMode = enable;
    m_isBuildingMode = enable;

    if (enable) {
        // 通常のBuild ModeとCreateStage Modeを同時に有効化しない。
        if (m_isWallEditMode) {
            CancelWallEdit();
        }
        m_buildPieceMode = BuildPieceMode::PlainWall;
    }
    else {
        // CreateStage Modeで選択していたPiece種別(Floor/Stairs等)が
        // 通常のBuild Modeへそのまま漏れないようにリセットする。
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }

    RefreshWallPreview();
}

// -----------------------------
//  Bキー・「Build Mode (B)」チェックボックスなど、通常Build Modeへの遷移操作から
//  共通で呼ぶ。CreateStage Mode中だった場合のみ抜けて、選択中のPiece種別
//  (Floor/Stairs等)が通常Build Modeへ漏れないようEditableWallへ戻す。
// -----------------------------
void GameScene::ResetToEditableWallIfLeavingCreateStageMode()
{
    if (m_isCreateStageMode) {
        m_isCreateStageMode = false;
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }
}

// -----------------------------
//  CreateStage Mode中の1/2/3キー、およびCreateStageウィンドウのボタンから
//  共通で呼ぶ、指定した種類のPlainピースをその場へ即座に配置する処理。
// -----------------------------
bool GameScene::QuickPlaceStagePiece(BuildPieceMode mode)
{
    if (!m_isCreateStageMode) {
        return false;
    }

    m_buildPieceMode = mode;
    RefreshWallPreview();
    return TryPlacePreviewWall();
}

// -----------------------------
//  壁配置がゲーム用ルールを満たしているか確認する。
// -----------------------------
bool GameScene::IsWallPlacementAllowed(const BuildingPiecePlacement& placement) const
{
    return GetPlacementDenyReason(placement) == PlaceDenyReason::None;
}

// -----------------------------
//  置けない理由を返す(判定の順番は IsWallPlacementAllowed が使っていた順のまま)。
// 根元判定の入り口
// -----------------------------
GameScene::PlaceDenyReason GameScene::GetPlacementDenyReason(const BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return PlaceDenyReason::OutOfArea;
    }

    // 安い距離判定を先に行う(下の個数上限・スロット重複・根本判定はどれも全ピースを走査する)。
    Vector3 distance = placement.position - m_playerObject->GetTransform().GetPosition();
    distance.y = 0.0f;
    if (distance.LengthSquared() > GetScaledBuildMaxDistance() * GetScaledBuildMaxDistance()) {
        return PlaceDenyReason::TooFar;
    }

    if (!placement.isFixedGeometry && m_buildingManager.GetPlayerPlacedCount() >= GetPlayerPieceLimit()) {
        return PlaceDenyReason::Limit;
    }
    // ステージの上限(今残っている自分の建築の数で数える。壊れた・崩れた分は戻る)。
    if (!placement.isFixedGeometry && !m_isCreateStageMode && GetStageBuildRemaining() == 0) {
        return PlaceDenyReason::StageLimit;
    }

    // 新しい置き方では、置く所は照準(1マスで止める)で決まるので、前の範囲の判定は使わない
    // (今いるマスの階段は真ん中がキャラの後ろになることがある。設計 ⑤)。
    if (!IsNewPlacementActive() && !IsPlacementInPlayerForwardBuildArea(placement)) {
        return PlaceDenyReason::OutOfArea;
    }

    if (!m_buildingManager.CanPlace(placement)) {
        return PlaceDenyReason::Occupied;
    }

    // 迫る壁の板と重なる位置・建築禁止の範囲には置けない(ステージ作成モードは対象外)。
    if (!m_isCreateStageMode) {
        switch (GetStagePlacementBlock(placement)) {
        case StagePlacementBlock::OutsideStage: return PlaceDenyReason::OutsideStage;
        case StagePlacementBlock::NoBuildZone:  return PlaceDenyReason::NoBuildZone;
        case StagePlacementBlock::Crusher:      return PlaceDenyReason::Crusher;
        case StagePlacementBlock::CrusherTop:   return PlaceDenyReason::CrusherTop;
        default: break;
        }
    }

    // 根本(Root/Support)判定: 空中への単独建築を禁止する。Create Stage Mode中
    // (レベルデザイン用にステージ固定ジオメトリを手動配置している間)だけこの
    // 判定を免除する。Plain Wall/Floor/Stairs(isFixedGeometry)であっても、
    // 通常プレイ中に置く場合は他のピースと同様に根本判定の対象にする
    // (isFixedGeometryだけで免除すると、通常プレイ中でもStairs/Floorが
    // 常に空中配置できてしまっていたため)。
    if (!m_isCreateStageMode && !m_buildingManager.IsGroundOrSupportReachable(placement)) {
        return PlaceDenyReason::NoSupport;
    }

    return PlaceDenyReason::None;
}

int GameScene::GetStageBuildRemaining() const
{
    if (!m_stageObjectsActive || m_stageObjects.buildLimit <= 0) {
        return -1;
    }
    const int used = static_cast<int>(m_buildingManager.GetPlayerPlacedCount());
    return std::max(0, m_stageObjects.buildLimit - used);
}

namespace {
// 「これ以上は建てられない（○個まで）」の文(今のステージの上限を入れて作る。GetPlaceDenyText は static なのでここに持つ)。
std::string& PlaceDenyLimitText()
{
    static std::string text;
    return text;
}
}

// -----------------------------
//  自分の建築(壁・床・階段の合計)を全部でいくつまで建てられるか(2026-11-21)。
//  フリービルドは 300、ほかは 64(ステージごとの「建てられる数」BUILD_LIMIT とは別の、全体の上限)。
//  自走検証の古いテスト用ステージは、フリービルドの扱いでも 64 のまま(今までのテストの数え方を変えない)。
// -----------------------------
std::size_t GameScene::GetPlayerPieceLimit() const
{
    const std::size_t limit = (IsFreeBuildStage() && !m_useLegacyTestStage) ? kFreeBuildMaxPlayerPieces : kMaxWallCount;
    char text[128];
    std::snprintf(text, sizeof(text), kPlaceDenyLimitFormat, static_cast<int>(limit));
    PlaceDenyLimitText() = text;
    return limit;
}

const char* GameScene::GetPlaceDenyText(PlaceDenyReason reason)
{
    switch (reason) {
    case PlaceDenyReason::TooFar:       return kPlaceDenyTooFar;
    case PlaceDenyReason::Limit:        return PlaceDenyLimitText().empty() ? kPlaceDenyLimitGlyphs : PlaceDenyLimitText().c_str();
    case PlaceDenyReason::StageLimit:   return kPlaceDenyStageLimit;
    case PlaceDenyReason::OutOfArea:    return kPlaceDenyOutOfArea;
    case PlaceDenyReason::Occupied:     return kPlaceDenyOccupied;
    case PlaceDenyReason::OutsideStage: return kStageWarningOutsideBuild;
    case PlaceDenyReason::NoBuildZone:  return kStageWarningNoBuild;
    case PlaceDenyReason::Crusher:      return kPlaceDenyCrusher;
    case PlaceDenyReason::CrusherTop:   return kPlaceDenyCrusherTop;
    case PlaceDenyReason::NoSupport:    return kPlaceDenyNoSupport;
    case PlaceDenyReason::None:
    default:                            return nullptr;
    }
}

const char* GameScene::GetPlaceDenyName(PlaceDenyReason reason)
{
    switch (reason) {
    case PlaceDenyReason::TooFar:       return "TooFar";
    case PlaceDenyReason::Limit:        return "Limit";
    case PlaceDenyReason::StageLimit:   return "StageLimit";
    case PlaceDenyReason::OutOfArea:    return "OutOfArea";
    case PlaceDenyReason::Occupied:     return "Occupied";
    case PlaceDenyReason::OutsideStage: return "OutsideStage";
    case PlaceDenyReason::NoBuildZone:  return "NoBuildZone";
    case PlaceDenyReason::Crusher:      return "Crusher";
    case PlaceDenyReason::CrusherTop:   return "CrusherTop";
    case PlaceDenyReason::NoSupport:    return "NoSupport";
    case PlaceDenyReason::None:
    default:                            return "None";
    }
}

BuildingGridCoord GameScene::WorldPositionToGridCoord(const Vector3& worldPosition, int gridY, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    BuildingGridCoord coord;
    coord.y = gridY;

    const bool wallRunsAlongZ = (std::abs(yawQuarterTurns) % 2) != 0;
    if (wallRunsAlongZ) {
        coord.x = static_cast<int>(std::round(worldPosition.x / gridSize));
        coord.z = static_cast<int>(std::floor(worldPosition.z / gridSize));
    }
    else {
        coord.x = static_cast<int>(std::floor(worldPosition.x / gridSize));
        coord.z = static_cast<int>(std::round(worldPosition.z / gridSize));
    }

    return coord;
}

Vector3 GameScene::GridCoordToWallWorldPosition(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const bool wallRunsAlongZ = (std::abs(yawQuarterTurns) % 2) != 0;
    const float worldX = wallRunsAlongZ
        ? static_cast<float>(gridCoord.x) * gridSize
        : (static_cast<float>(gridCoord.x) + 0.5f) * gridSize;
    const float worldZ = wallRunsAlongZ
        ? (static_cast<float>(gridCoord.z) + 0.5f) * gridSize
        : static_cast<float>(gridCoord.z) * gridSize;

    const float rise = std::max(1.0f, m_buildLevelHeight);
    return Vector3(
        worldX,
        kBuildingGroundY + (static_cast<float>(gridCoord.y) + 0.5f) * rise,
        worldZ);
}

// -----------------------------
//  これから置く建築の levelHeight(1段の高さ)。ふだんは 0(= グリッドと同じ。今までと同じ値のまま保存・比べられるように)。
//  フリービルドの試しで「壁の高さの割合」が 1 より小さい時だけ、グリッド × 割合 を入れる(2026-11-21)。
// -----------------------------
float GameScene::GetPlacementLevelHeight() const
{
    return (std::abs(m_buildLevelHeight - m_buildGridSpacing) > 0.01f) ? m_buildLevelHeight : 0.0f;
}

void GameScene::NormalizeBuildingGridSettings()
{
    m_buildGridSpacing = SnapGridSizeToMultipleOfThree(m_buildGridSpacing);
    m_wallThickness = std::clamp(m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    m_floorThickness = std::clamp(m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    m_stairsThickness = std::clamp(m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    // 1段の高さ = グリッド × 壁の高さの割合(ふだんは 1。フリービルドの試しで 0.5〜1.0)。
    m_buildLevelRatio = std::clamp(m_buildLevelRatio, 0.5f, 1.0f);
    m_buildLevelHeight = std::max(1.0f, m_buildGridSpacing * m_buildLevelRatio);
    m_wallSize = Vector3(m_buildGridSpacing, m_buildLevelHeight, m_wallThickness);
    m_buildDistance = std::clamp(m_buildDistance, 1.0f, 900.0f);
    m_buildMaxDistance = std::clamp(std::max(m_buildMaxDistance, m_buildDistance), 1.0f, 1200.0f);
    m_editDistance = std::clamp(m_editDistance, 1.0f, 900.0f);
}

void GameScene::RefreshPlacedWallsForGridSettings()
{
    for (BuildingPieceRecord& record : m_buildingManager.GetMutablePieces()) {
        if (!record.component || record.placement.isMarker) {
            continue;
        }

        if (record.placement.isFixedGeometry) {
            // ステージ側で固定配置した障害物は、建築ツールのライブ設定変更で
            // サイズや位置がズレないようにここで除外する。
            continue;
        }

        // 床・階段も、グリッドを変えたら同じマス(gridCoord)のまま新しい大きさ・位置にする(2026-11-17 依頼者指定)。
        // 厚みはその建築の物のまま。グリッドが変わった時だけ作り直す(毎フレーム呼ばれるため・ほかの値は触らない)。
        // 位置の式は置く時(CreateFloorOrStairsPlacementAtGrid)と同じ。編集で開けたマスなどはそのまま残る。
        if (record.placement.type == BuildingType::Floor || record.placement.type == BuildingType::Stairs) {
            // 壁の高さの割合(1段の高さ)を変えた時も作り直す(2026-11-21)。
            if (record.placement.gridSize == m_buildGridSpacing && record.placement.levelHeight == GetPlacementLevelHeight()) {
                continue;
            }
            const float gridSize = std::max(1.0f, m_buildGridSpacing);
            const float thickness = record.placement.size.y;
            const BuildingGridCoord& c = record.placement.gridCoord;
            record.placement.gridSize = gridSize;
            record.placement.levelHeight = GetPlacementLevelHeight();
            const float rise = record.placement.Rise();
            record.placement.size = Vector3(gridSize, thickness, gridSize);
            record.placement.position = Vector3(
                (static_cast<float>(c.x) + 0.5f) * gridSize,
                (record.placement.type == BuildingType::Stairs)
                    ? static_cast<float>(c.y) * rise + rise * 0.5f
                    : static_cast<float>(c.y) * rise - thickness * 0.5f,
                (static_cast<float>(c.z) + 0.5f) * gridSize);
            record.component->SetPlacement(record.placement);
            m_buildingManager.InvalidateRootCache();
            continue;
        }
        if (record.placement.type != BuildingType::Wall) {
            continue;
        }

        // この関数は ApplyDebugSettings 経由で毎フレーム呼ばれる。値が変わっていない時まで
        // 根元判定のキャッシュを捨てると、全ピース総当たりの作り直しが毎フレーム走り、
        // ピース数が多いステージで大きく重くなる(9/18 新チュートリアルで 1 フレーム 250ms)。
        const Vector3 newPosition = GridCoordToWallWorldPosition(record.placement.gridCoord, record.placement.yawQuarterTurns);
        if (record.placement.size == m_wallSize
            && record.placement.gridSize == m_buildGridSpacing
            && record.placement.wallThickness == m_wallThickness
            && record.placement.levelHeight == GetPlacementLevelHeight()
            && record.placement.position == newPosition) {
            continue;
        }
        record.placement.size = m_wallSize;
        record.placement.gridSize = m_buildGridSpacing;
        record.placement.levelHeight = GetPlacementLevelHeight();
        record.placement.wallThickness = m_wallThickness;
        record.placement.position = newPosition;
        record.component->SetPlacement(record.placement);
        m_buildingManager.InvalidateRootCache();
    }
}

// -----------------------------
//  ダッシュ中は素手(Fortnite と同じ。2026-11-17 依頼者確定)。
//  ・建築を持ってダッシュを始めたら素手にし、持っていた建築を覚える。ダッシュをやめたら(止まった・もう一度押した・離した)戻す。
//  ・編集中はダッシュしても編集のまま。ダッシュ中に編集を抜けて建築中に戻ったら、そこで素手にする(やめた時に戻す)。
//  ・ダッシュ中にプレイヤーが建築を持った時は UpdateBuildingSystem の中でダッシュをやめる(ここでは素手にしない)。
// -----------------------------
void GameScene::UpdateDashBareHands()
{
    const bool dashing = m_playerControllerComponent && m_playerControllerComponent->IsDashActive() && !m_isCreateStageMode;
    if (m_isWallEditMode) {
        return;   // 編集中は編集のまま(終わった後にここで決める)
    }
    if (dashing && m_isBuildingMode) {
        if (!m_dashRestoreBuild) {
            m_dashRestoreBuild = true;
            m_dashRestorePieceMode = m_buildPieceMode;
        }
        m_isBuildingMode = false;
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
    }
    else if (!dashing && m_dashRestoreBuild) {
        m_dashRestoreBuild = false;
        if (!m_isBuildingMode) {
            ActivateBuildPieceMode(m_dashRestorePieceMode);
        }
    }
}

// -----------------------------
//  ダッシュ中のカメラの揺れ(見た目だけ。2026-11-17 依頼者確定。docs/第3回審査会/動画の読み取り_1117/ダッシュのカメラの揺れ_1117.md)。
//  縦の向きだけを、足が着いたコマで一番上を向くように揺らす(角度 = 片側 m_dashBobDegrees × cos(1歩の中の位置))。
//  入りと抜けは m_dashBobBlendSeconds でなめらかに。空中・壁に押し付けて進んでいない時・設定でオフの時は揺らさない。
//  編集中のダッシュも揺らす(ダッシュしているのが分かるように統一)。
// -----------------------------
void GameScene::UpdateDashCameraBob(float deltaSeconds)
{
    if (!m_tpsCamera) {
        return;
    }
    const float phase = m_playerAnimationComponent ? m_playerAnimationComponent->GetDashStepPhase() : -1.0f;
    const bool grounded = !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded();
    const bool want = GameSettings::GetInstance().IsDashCameraBob()
        && m_gameState == GameState::Playing && !m_isDying
        && m_playerControllerComponent && m_playerControllerComponent->IsDashing()
        && grounded && phase >= 0.0f
        && !m_playerAnimationComponent->IsDashBlockedByWall();
    const float blend = std::max(0.01f, m_dashBobBlendSeconds);
    m_dashBobWeight = std::clamp(m_dashBobWeight + (want ? 1.0f : -1.0f) * deltaSeconds / blend, 0.0f, 1.0f);
    if (phase >= 0.0f) {
        m_dashBobPhase = phase;   // 走りが終わっても、最後の位置から抜けていく
    }
    float offset = 0.0f;
    if (m_dashBobWeight > 0.0f) {
        constexpr float kTwoPi = 6.28318530718f;
        constexpr float kDegToRad = 3.14159265358979f / 180.0f;
        offset = m_dashBobWeight * std::clamp(m_dashBobDegrees, 0.0f, 3.0f) * kDegToRad * std::cos(kTwoPi * m_dashBobPhase);
    }
    m_tpsCamera->SetViewPitchOffset(offset);
    UpdateDashFov(deltaSeconds);
}

// -----------------------------
//  ダッシュ中に視野を広げる(2026-12-04 依頼者。Fortnite と同じ。docs/第3回審査会/動画の読み取り_1203/Fortnite歩きとダッシュ_60fps.md §2.4)。
//  ダッシュを始めると m_dashFovSeconds 秒で tan(視野の半分) を m_dashFovScale 倍まで広げ、やめると同じ秒数で戻す。
//  編集しながらダッシュしている時も広げる。演出カメラ・やられた演出の間・設定でオフの時は広げない。
//  演出のズーム(CameraFov::SetDegrees)とは別の倍率として持つので、ぶつからない。
// -----------------------------
void GameScene::UpdateDashFov(float deltaSeconds)
{
    const bool want = GameSettings::GetInstance().IsDashFov()
        && m_gameState == GameState::Playing && !m_isDying && !IsStageCueCameraPlaying()
        && m_playerControllerComponent && m_playerControllerComponent->IsDashing();
    const float seconds = std::max(0.01f, m_dashFovSeconds);
    m_dashFovWeight = std::clamp(m_dashFovWeight + (want ? 1.0f : -1.0f) * deltaSeconds / seconds, 0.0f, 1.0f);
    const float eased = m_dashFovWeight * m_dashFovWeight * (3.0f - 2.0f * m_dashFovWeight);
    CameraFov::SetDashTanScale(1.0f + (std::clamp(m_dashFovScale, 1.0f, 1.5f) - 1.0f) * eased);
}
