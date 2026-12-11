// -----------------------------
//  プレイヤーとカメラ、ゲームの進行(クリア/ゲームオーバー・死亡と復活・ガイド・ポーズ操作)。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

// -----------------------------
//  体の当たり判定の形(高さ3段: 脚・胴・頭。10/3 依頼者確定「案B」)。
// -----------------------------
PlayerBodyShape GameScene::MakePlayerBodyShape() const
{
    PlayerBodyShape shape;
    shape.torsoRadius = m_playerCollisionRadius;
    shape.torsoTop = m_playerCollisionHeight;
    shape.legRadius = (m_playerLegRadius > 0.0f) ? m_playerLegRadius : m_playerCollisionRadius;
    shape.legTop = std::clamp(m_playerLegHeight, 1.0f, m_playerCollisionHeight);
    shape.headRadius = m_playerHeadRadius;
    shape.headTop = std::max(m_playerHeadTopHeight, m_playerCollisionHeight);
    return shape;
}

void GameScene::NormalizePlayerBodyShape()
{
    m_playerCollisionRadius = std::clamp(m_playerCollisionRadius, 1.0f, 120.0f);
    m_playerCollisionHeight = std::clamp(m_playerCollisionHeight, 1.0f, 300.0f);
    // 脚の半径が設定ファイルに無い時は、今までどおり胴と同じ太さにする(動きを変えない)。
    if (m_playerLegRadius <= 0.0f) {
        m_playerLegRadius = m_playerCollisionRadius;
    }
    m_playerLegRadius = std::clamp(m_playerLegRadius, 1.0f, 120.0f);
    m_playerLegHeight = std::clamp(m_playerLegHeight, 1.0f, m_playerCollisionHeight);
    m_playerHeadRadius = std::clamp(m_playerHeadRadius, 1.0f, 60.0f);
    m_playerHeadTopHeight = std::clamp(m_playerHeadTopHeight, m_playerCollisionHeight, 300.0f);
}

void GameScene::ApplyPlayerDebugParameters()
{
    m_playerMoveSpeed = std::clamp(m_playerMoveSpeed, 1.0f, 600.0f);
    m_playerSprintSpeed = std::clamp(std::max(m_playerSprintSpeed, m_playerMoveSpeed), 1.0f, 900.0f);
    m_playerSideSpeedScale = std::clamp(m_playerSideSpeedScale, 0.1f, 1.0f);
    m_playerBackSpeedScale = std::clamp(m_playerBackSpeedScale, 0.1f, 1.0f);
    m_playerWalkStopSeconds = std::clamp(m_playerWalkStopSeconds, 0.0f, 0.3f);
    m_playerDashStopSeconds = std::clamp(m_playerDashStopSeconds, 0.0f, 0.3f);
    m_playerDashRampSeconds = std::clamp(m_playerDashRampSeconds, 0.0f, 1.0f);
    m_playerJumpPower = std::clamp(m_playerJumpPower, 0.0f, 1200.0f);
    m_playerGravity = std::clamp(m_playerGravity, 0.0f, 2400.0f);
    NormalizePlayerBodyShape();
    m_playerFootSupportMargin = std::clamp(m_playerFootSupportMargin, 0.0f, 120.0f);
    m_playerStairsStepUpHeight = std::clamp(m_playerStairsStepUpHeight, 0.0f, 90.0f);
    m_tpsMouseSensitivity = std::clamp(m_tpsMouseSensitivity, 0.0001f, 0.02f);

    m_buildingManager.SetStairsStepUpHeight(GetScaledStairsStepUpHeight());
    m_buildingManager.SetPlayerBodyShape(MakePlayerBodyShape());

    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetMoveSpeed(m_playerMoveSpeed);
        m_playerControllerComponent->SetDashSpeedMultiplier(m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
        m_playerControllerComponent->SetDirectionSpeedScale(m_playerSideSpeedScale, m_playerBackSpeedScale);
        m_playerControllerComponent->SetStopSeconds(m_playerWalkStopSeconds, m_playerDashStopSeconds);
        m_playerControllerComponent->SetDashRampSeconds(m_playerDashRampSeconds);
        m_playerControllerComponent->SetJumpVelocity(GetScaledJumpPower());
        m_playerControllerComponent->SetYawFollowDeadzoneDegrees(m_playerYawFollowDeadzoneDegrees);
        m_playerControllerComponent->SetYawFollowTurnSpeedDegrees(m_playerYawFollowTurnSpeedDegrees);
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->SetGravity(GetScaledGravity());
        m_playerGroundCollisionComponent->SetPlayerRadius(GetPlayerBodyRadius());
        m_playerGroundCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
        m_playerGroundCollisionComponent->SetFootSupportMargin(m_playerFootSupportMargin);
    }
    if (m_playerBuildingCollisionComponent) {
        m_playerBuildingCollisionComponent->SetBodyShape(MakePlayerBodyShape());
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
    }
    // 歩き・走りのアニメの見た目(Fortnite 寄せの欄で変え、Apply To Stage で保存する値。2026-11-18)。
    if (m_playerAnimationComponent) {
        // 移動のアニメの組を先に変える(変わった時はクリップを読み直す。下の見た目の値はその後に入れる)。
        m_playerAnimationComponent->SetMoveClipSet(m_animMoveClipSet);
        PlayerAnimationSetupDesc& anim = m_playerAnimationComponent->GetLocomotionSetup();
        anim.matchPlaybackToMoveSpeed = m_animMatchSpeed;
        anim.walkLeanDegrees = std::clamp(m_animWalkLean, -10.0f, 30.0f);
        anim.dashLeanDegrees = std::clamp(m_animDashLean, -10.0f, 40.0f);
        anim.backLeanDegrees = std::clamp(m_animBackLean, -20.0f, 30.0f);
        anim.walkArmSwingScale = std::clamp(m_animWalkSwing, 0.0f, 2.5f);
        anim.dashArmSwingScale = std::clamp(m_animDashSwing, 0.0f, 2.5f);
        anim.backArmSwingScale = std::clamp(m_animBackSwing, 0.0f, 2.5f);
        anim.walkElbowSwingScale = std::clamp(m_animWalkElbowSwing, 0.0f, 2.5f);
        anim.dashElbowSwingScale = std::clamp(m_animDashElbowSwing, 0.0f, 2.5f);
        anim.backElbowSwingScale = std::clamp(m_animBackElbowSwing, 0.0f, 2.5f);
    }

    UpdateCameraDistanceAndCollision();
}

// -----------------------------
//  建築物を貫通させないためのCamera Collisionと、Groundに潜り込ませないための
//  制限を計算し、TPSCameraへ反映する。Build/ステージ作成モード中の距離
//  ズームアウトは不要のため廃止し、Camera距離は常にm_tpsCameraDistanceを使う。
// -----------------------------
void GameScene::UpdateCameraDistanceAndCollision()
{
    if (!m_tpsCamera || !m_playerObject) {
        return;
    }

    m_tpsCamera->SetDistance(m_tpsCameraDistance);
    // 肩越しの横オフセット L = 最大距離 × 0.157(docs/カメラ_仕様書.md §2.1)。
    // 距離を変えても画面上の寄り具合が変わらないよう、距離に比例させる。
    m_tpsCamera->SetLateralOffset(m_tpsCameraDistance * kCameraLateralOffsetRatio);

    Vector3 targetOffset(0.0f, m_tpsCameraTargetHeight, 0.0f);
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    float ceilingBottomY = 0.0f;
    if (m_buildingManager.TryGetNearestCeilingBottomY(playerPosition, GetPlayerBodyRadius(), playerPosition.y, ceilingBottomY)) {
        constexpr float kPivotCeilingClearance = 40.0f;
        constexpr float kMinimumTargetHeight = 6.0f;
        const float maxTargetHeightUnderCeiling = ceilingBottomY - playerPosition.y - kPivotCeilingClearance;
        targetOffset.y = std::clamp(maxTargetHeightUnderCeiling, kMinimumTargetHeight, m_tpsCameraTargetHeight);
    }
    m_tpsCamera->SetTargetOffset(targetOffset);

    // --- 遮蔽プローブはこの1本だけ(docs/カメラ_仕様書.md §3) ---
    //  pivot(Player 真上) から「遮蔽が無い時にカメラが座る点」へ球スイープする。
    //  現在のカメラ位置も現在のアーム長も入力に使わないため、出力が入力へ戻る
    //  フィードバック経路が存在しない = 距離の往復(グワングワン)が構造的に起きない。
    //  縮む側を即時・伸びる側だけ補間する非対称処理は TPSCamera 側が持つ。
    const Vector3 pivot = m_tpsCamera->GetPivotPosition();
    const Vector3 desiredCameraPos = m_tpsCamera->GetDesiredCameraPosition();
    const Vector3 toDesired = desiredCameraPos - pivot;
    const float segmentLength =
        std::sqrt(toDesired.x * toDesired.x + toDesired.y * toDesired.y + toDesired.z * toDesired.z);
    if (segmentLength < 1.0f) {
        m_tpsCamera->SetArmClearFraction(1.0f);
        return;
    }
    const Vector3 direction = toDesired * (1.0f / segmentLength);

    // [修正4] 球スイープ半径。半径 r で掃査するとカメラ中心は必ず全ての面から
    //  r 以上離れることが幾何的に保証されるため、「面に触れる前に先回りして避ける」が
    //  制御を増やさずに手に入る(依頼者提案の狙いを1本のプローブで実現)。
    //  ニアクリップ面(1.0)の対角半径は約 1.5 なので、貫通防止にはこれで十分。
    //  ※ 一度 12 を試したが、Player 身長 40 に対して大きすぎて階段の帯が実質 28 厚に
    //     なり、開けた場所でも不要に寄ってしまった。参考実装(UE)も身長比 6% 程度。
    constexpr float kCameraProbeRadius = 6.0f;
    constexpr float kCollisionMargin = 2.0f;     // 面からさらに離す余裕

    // 最小アーム(下限クランプ)は設けない。カメラは掃査の当たり位置より奥へは絶対に置かない。
    //  一度「最小 0.55」を入れたが、背後のせり上がる斜面に 0.2 で当たっているのに 0.55 まで
    //  押し出し、斜面を突き抜けて階段の裏側にカメラを置いていた(依頼者ログ: 217 フレーム中
    //  216 がこの下限で押し出し)。下限を入れた目的(注視点が足元へ沈んで貼り付く)は
    //  TPSCamera::UpdatePivotFollow の下側クランプで解決済み。仕様書 §2 のとおり下限なし。

    float clearFraction = 1.0f;
    float hitDistance = segmentLength;
    // [一時診断] 掃査の内訳を毎フレーム記録する(原因確定後に撤去)。
    BuildingManager::CameraProbeDebugInfo probeDebug;
    bool hit = m_buildingManager.FindNearestPieceHitDistance(
        pivot, direction, segmentLength, hitDistance,
        kCameraProbeRadius, /*forCamera=*/true, &probeDebug);
    // 迫る壁の板もカメラを通さない(板の裏へ回り込んで画面が板で埋まらないように)
    float crusherHitDistance = segmentLength;
    if (FindNearestCrusherHitDistance(pivot, direction, segmentLength, kCameraProbeRadius, crusherHitDistance)
        && (!hit || crusherHitDistance < hitDistance)) {
        hit = true;
        hitDistance = crusherHitDistance;
    }
    if (hit) {
        clearFraction = std::clamp((hitDistance - kCollisionMargin) / segmentLength, 0.0f, 1.0f);
    }
    m_tpsCamera->SetArmClearFraction(clearFraction);

    // [一時診断] 直近フレームのカメラ掃査状態。StageEditorController が標本化する。
    m_cameraProbeDebug = probeDebug;
    m_cameraProbeDebugHit = hit;
    m_cameraProbeDebugClearFraction = clearFraction;
    m_cameraProbeDebugPivot = pivot;
    m_cameraProbeDebugSegmentLength = segmentLength;
    m_cameraProbeDebugPlayerY = playerPosition.y;
}

void GameScene::ResetPlayerPosition()
{
    if (!m_playerObject) {
        return;
    }

    // StageEditer の Play では、エディタで置いた PlayerSpawn マーカー位置へ出す。
    // マーカーが無ければ従来のハードコード値へフォールバックする。
    const Vector3 spawnPosition =
        m_hasEditorSpawnOverride ? m_editorSpawnOverride : m_stageSpawnPosition;
    m_playerObject->GetTransform().SetPosition(spawnPosition);
    // 位置だけでなく向きも初期化する。Stop / Clear・GameOver リトライで、
    // プレイ終了時のプレイヤー / カメラの向きが残らないようにする。
    m_playerObject->GetTransform().SetRotation(Vector3(
        DegreesToRadians(kPlayerInitialRotationDegrees.x),
        DegreesToRadians(kPlayerInitialRotationDegrees.y),
        DegreesToRadians(kPlayerInitialRotationDegrees.z)));
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(spawnPosition.y);
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetYaw(m_initialTpsCameraYaw);
        m_tpsCamera->SetPitch(m_initialTpsCameraPitch);
        m_tpsCamera->SnapToTarget();   // スポーン位置へ即座に合わせる(縦追従の残差を消す)
    }
}

void GameScene::TeleportPlayerToDebugPosition()
{
    if (!m_playerObject) {
        return;
    }

    m_playerObject->GetTransform().SetPosition(m_playerTeleportPosition);
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(m_playerTeleportPosition.y);
    }
}

// -----------------------------
//  Clear/GameOverの入力待ちと、ゴール到達/落下判定を行う。
// -----------------------------
void GameScene::UpdateGameStateSystem(uint64_t deltatime)
{
    auto& input = CDirectInput::GetInstance();
    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);

    switch (m_gameState) {
    case GameState::Playing: {
        // やられた後の待ち時間中は、ゴール・落下・タイマーを止める(待ち時間の後に復活かゲームオーバー)。
        const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
        // 迫る壁はやられて復活を待つ間も動かし続ける。テキストUIも同じ。
        // ただし、やられた瞬間(演出の ① 止まる)だけは止める。
        const bool deathFreeze = m_isDying && m_deathFeedbackEnabled && m_deathElapsed < kDeathFreezeSeconds;
        if (!deathFreeze) {
            UpdateCrushers(deltaSeconds);
            UpdateRisingSpikes(deltaSeconds);
            UpdateTurrets(deltaSeconds);
            UpdateTextUi(deltaSeconds);
        }
        if (UpdateDeathSequence(deltaSeconds)) {
            break;
        }
        m_respawnInvincibleRemaining = std::max(0.0f, m_respawnInvincibleRemaining - deltaSeconds);
        UpdateStageBoundsFeedback(deltaSeconds);
        UpdateTutorialGuide();
        UpdateStageGuide();
        UpdateStageProgress(deltaSeconds);
        if (!m_isDying) {
            UpdateRespawnZones();
        }
        ResolvePlayerVsCrushers();
        UpdateSpikeFields();
        if (m_isDying) {
            break;   // 溝のとげにやられた
        }
        if (IsPlayerNearGoal()) {
            // Goalとタイマーの競合防止: Goal到達を落下判定・タイマー更新より先に
            // 判定し、必ず先にタイマーを止めてからClearへ入る。これにより、
            // 同じフレームでタイマーが0になっていてもGameOverへは飛ばない。
            m_isStageTimerRunning = false;
            EnterGameState(GameState::Clear);
        }
        else if (HasPlayerFallen()) {
            // 落下もライフを1つ失ってスタート位置からやり直す(ライフが尽きたらゲームオーバー)。
            KillPlayer(DeathCause::Fall, GetStageSpawnPosition());
        }
        else {
            UpdateStageTimer(deltatime);
        }
        break;
    }
    case GameState::Clear:
    case GameState::GameOver:
        // ゲームオーバー画面もクリア画面と同じ作り(帯が降りてメニュー。2026-11-06)。
        (void)confirmPressed;
        UpdateClearScreen(static_cast<float>(deltatime) / 1000000.0f);
        break;
    }
}

bool GameScene::TryGetEditorChainNextStage(StageId& outNext) const
{
    return m_isStageEditorEditor && m_editor && m_gameState == GameState::Clear
        && TryGetNextStageId(m_currentStageId, outNext);
}

void GameScene::ConfirmResultScreen()
{
    if ((m_gameState == GameState::Clear || m_gameState == GameState::GameOver) && !m_clearMenuItems.empty()) {
        const int index = std::clamp(m_clearMenuIndex, 0, static_cast<int>(m_clearMenuItems.size()) - 1);
        ConfirmClearMenuItem(m_clearMenuItems[static_cast<std::size_t>(index)]);
        return;
    }
    RestartFromResultScreen();
}

// -----------------------------
//  クリア画面(docs/クリア画面とフェード_仕様書.md)。画面は切り替えず、ゲーム画面の上に重ねる。
//  メニュー: 次のステージへ(次がある時だけ。最初に選んである)/もう一度/ステージセレクトへ/タイトルへ。
//  エディタの Play でも同じ(ステージセレクト・タイトルへはエディタを閉じて移る。2026-12-01)。
// -----------------------------
void GameScene::BeginClearScreen(bool gameOver)
{
    m_clearScreenElapsed = 0.0f;
    m_clearMenuIndex = 0;
    m_clearActionPending = false;
    m_clearMenuItems.clear();
    m_clearMenuLabels.clear();
    // ゲームオーバー画面も同じ作り。帯は赤く、メニューに「次のステージへ」は無い(もう一度は最初から・ハート満タン)。
    m_resultIsGameOver = gameOver;

    const bool hasNext = !gameOver && (m_isStageEditorEditor
        ? TryGetEditorChainNextStage(m_clearNextStageId)
        : TryGetNextStageId(m_currentStageId, m_clearNextStageId));
    if (hasNext) {
        m_clearMenuItems.push_back(ClearMenuItem::NextStage);
        m_clearMenuLabels.push_back(std::string(kClearTextNextOpen)
            + GetStageDisplayName(m_clearNextStageId) + kClearTextNextClose);
    }
    m_clearMenuItems.push_back(ClearMenuItem::Retry);
    m_clearMenuLabels.push_back(kClearTextRetry);
    // エディタの Play でも出す(エディタを閉じて移る。2026-12-01 依頼者「エディタにも全部の機能を」)。
    {
        m_clearMenuItems.push_back(ClearMenuItem::StageSelect);
        m_clearMenuLabels.push_back(kClearTextStageSelect);
        m_clearMenuItems.push_back(ClearMenuItem::Title);
        m_clearMenuLabels.push_back(kClearTextTitle);
    }
    // ステージに入る時に焼いてあるが、エディタで開き直した時などのために念のため頼む(新しい字が無ければ何もしない)。
    RequestClearScreenGlyphs();
}

// クリア画面の字をフォントへ焼くよう頼む(焼いていない字は「?」になる)。
// 焼き直しは重いので、クリアの瞬間ではなくステージに入る時(まだ画面が黒い時)に頼む。
void GameScene::RequestClearScreenGlyphs()
{
    for (const char* text : { kClearTextNextOpen, kClearTextNextClose, kClearTextRetry, kClearTextStageSelect,
             kClearTextTitle, kClearTextLife, kClearTextHint, kClearTextUnapplied }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
    ImGuiSystem::RequestHudGlyphs(reinterpret_cast<const char*>(u8"上下: 選択"));
    // やられた時の死因の文も先に焼く(初めて撃たれた時に止まらないように)。
    for (const DeathCauseInfo& info : kDeathCauseInfos) {
        ImGuiSystem::RequestHudGlyphs(info.message);
    }
    ImGuiSystem::RequestHudGlyphs(GetStageDisplayName(m_currentStageId));
    StageId next = StageId::Tutorial;
    if (TryGetNextStageId(m_currentStageId, next)) {
        ImGuiSystem::RequestHudGlyphs(GetStageDisplayName(next));
    }
    // 設定画面の見出し・ボタンの割り当て待ちの文も(ポーズの途中で焼き直して止まらないように)。
    RequestSettingsScreenGlyphs();
}

void GameScene::UpdateClearScreen(float deltaSeconds)
{
    // 重い1フレームで帯の動きを飛ばさないよう、1フレームで進める時間に上限を付ける。
    const float before = m_clearScreenElapsed;
    m_clearScreenElapsed += std::clamp(deltaSeconds, 0.0f, 1.0f / 30.0f);
    // 帯が降りて止まった所で音を鳴らす。
    const float landSeconds = kClearBannerStartSeconds + kClearBannerSeconds;
    if (before < landSeconds && m_clearScreenElapsed >= landSeconds) {
        SoundManager::PlaySE(m_resultIsGameOver ? SeId::GameOver : SeId::StageClear);
    }
    // メニューが出るまでは入力を受けない(ゴールへ跳び込んだ時の Space で決めてしまわないように)。
    if (m_clearActionPending || m_clearMenuItems.empty() || m_clearScreenElapsed < kClearMenuStartSeconds) {
        return;
    }

#if GAME_ENABLE_DEBUG_UI
    // 自走検証(TPS_ENABLE_DEBUG_SCRIPT=1 かつ TPS_AUTO_NEXT_STAGE=1)の時だけ、メニューが出てから
    // 「次のステージへ」を決定する(チュートリアルを続けて進むテスト用)。
    if (!m_isStageEditorEditor && m_clearMenuItems.front() == ClearMenuItem::NextStage
        && CDirectInput::IsAutomationLaunch() && m_clearScreenElapsed >= kClearMenuStartSeconds + kClearMenuSeconds) {
        char value[8]{};
        const DWORD length = GetEnvironmentVariableA("TPS_AUTO_NEXT_STAGE", value, sizeof(value));
        if (length == 1 && value[0] == '1') {
            ConfirmClearMenuItem(ClearMenuItem::NextStage);
            return;
        }
    }
#endif

    auto& input = CDirectInput::GetInstance();
    const int itemCount = static_cast<int>(m_clearMenuItems.size());
    if (input.CheckKeyBufferTrigger(DIK_UP) || input.CheckKeyBufferTrigger(DIK_W) || GamepadInput::GetInstance().MenuUp() || GamepadInput::GetInstance().IsTriggered(PadButton::LB)) {
        m_clearMenuIndex = (m_clearMenuIndex + itemCount - 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    else if (input.CheckKeyBufferTrigger(DIK_DOWN) || input.CheckKeyBufferTrigger(DIK_S) || GamepadInput::GetInstance().MenuDown() || GamepadInput::GetInstance().IsTriggered(PadButton::RB)) {
        m_clearMenuIndex = (m_clearMenuIndex + 1) % itemCount;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    // コントローラー: 十字ボタン・左スティックで選び、A で決定(docs/コントローラー対応_仕様書.md §2.2)。
    if (input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE) || GamepadInput::GetInstance().MenuConfirm()) {
        SoundManager::PlaySE(SeId::UiSelect);
        ConfirmResultScreen();
    }
    else if (input.CheckKeyBufferTrigger(DIK_R)) {
        // R はいつでも「もう一度」(今までのエディタのクリア表示と同じ)。
        SoundManager::PlaySE(SeId::UiSelect);
        ConfirmClearMenuItem(ClearMenuItem::Retry);
    }
}

void GameScene::ConfirmClearMenuItem(ClearMenuItem item)
{
    if (m_clearActionPending) {
        return;
    }
    // エディタの Play はフェードを使わない(GameView の中だけで、すぐ試せる方がよい)。
    if (m_isStageEditorEditor) {
        RunClearMenuItem(item);
        return;
    }
    m_clearActionPending = true;
    m_clearPendingItem = item;
    m_screenFadingOut = true;
}

void GameScene::RunClearMenuItem(ClearMenuItem item)
{
    switch (item) {
    case ClearMenuItem::NextStage:
        if (m_isStageEditorEditor) {
            // 本編の「次のステージへ」と同じ流れを、エディタのまま試せるようにする。
            if (m_editor) {
                m_editor->RequestPlayNextStage(m_clearNextStageId);
            }
            return;
        }
        // ステージセレクトから始めた時と同じく、ロード画面を挟んで GameScene を始める。
        StageSelection::BeginNextStageFromClear(m_clearNextStageId);
        StageSelection::ClearStageEditorEditor();
        StageSelection::ClearStageEditerRuntime();
        // 画面はもう暗くしてあるので、もう一度暗くせずロード画面へ。
        LoadingScene::SetNextScene("GameScene");
        SceneManager::RequestSceneChange("LoadingScene");
        break;
    case ClearMenuItem::Retry:
        RestartFromResultScreen();
        // 真っ黒からフェードインして始める。
        m_screenFadingOut = false;
        break;
    // ステージ選択・タイトルは重い読み込みが無いため、ロード画面を挟まず直接切り替える。
    // エディタの Play では、エディタを閉じて移る(Apply していない変更があれば確かめる。2026-12-01 依頼者)。
    case ClearMenuItem::StageSelect:
        if (m_isStageEditorEditor && m_editor) {
            m_editor->RequestLeaveToStageSelect(m_currentStageId);
            return;
        }
        SceneManager::RequestSceneChange("StageSelectScene");
        break;
    case ClearMenuItem::Title:
        if (m_isStageEditorEditor && m_editor) {
            m_editor->RequestLeaveToTitle();
            return;
        }
        SceneManager::RequestSceneChange("TitleScene");
        break;
    }
}

void GameScene::UpdateScreenFade(float deltaSeconds)
{
    // ロード直後の長い1フレームでフェードインを飛ばさないよう、1フレームで進める時間に上限を付ける。
    const float dt = std::clamp(deltaSeconds, 0.0f, 1.0f / 30.0f);
    if (m_screenFadingOut) {
        m_screenFadeAlpha = std::min(1.0f, m_screenFadeAlpha + dt / kScreenFadeOutSeconds);
        if (m_screenFadeAlpha >= 1.0f && m_clearActionPending) {
            m_clearActionPending = false;
            RunClearMenuItem(m_clearPendingItem);
        }
        return;
    }
    m_screenFadeAlpha = std::max(0.0f, m_screenFadeAlpha - dt / kScreenFadeInSeconds);
}

// -----------------------------
//  ステージの範囲の警告(画面上部の文・見えない壁の赤い格子・SE)。
// -----------------------------
void GameScene::ShowStageWarning(const char* text)
{
    // 同じ文を出している最中に出し直す時(押し付け続けている間)は、フェードインをやり直さず残り時間だけ延ばす。
    if (m_stageWarningText != text || m_stageWarningRemaining <= 0.0f) {
        m_stageWarningShownSeconds = 0.0f;
    }
    m_stageWarningText = text;
    m_stageWarningRemaining = GetStageWarningSeconds(text);
}

float GameScene::GetStageWarningSeconds(const char* text)
{
    // UTF-8 の文字数(続きのバイト 10xxxxxx は数えない)に比例して長くする。
    int chars = 0;
    for (const char* p = text; p && *p; ++p) {
        if ((static_cast<unsigned char>(*p) & 0xC0u) != 0x80u) {
            ++chars;
        }
    }
    return std::min(kStageWarningMaxSeconds, kStageWarningBaseSeconds + kStageWarningSecondsPerChar * static_cast<float>(chars));
}

void GameScene::UpdateStageBoundsFeedback(float deltaSeconds)
{
    m_stageWarningRemaining = std::max(0.0f, m_stageWarningRemaining - deltaSeconds);
    m_stageWarningShownSeconds += deltaSeconds;
    m_stageBoundsSeCooldown = std::max(0.0f, m_stageBoundsSeCooldown - deltaSeconds);
    if (m_isDying || !m_playerBuildingCollisionComponent || !m_playerBuildingCollisionComponent->WasBlockedByStageBounds()) {
        return;
    }
    // 見えない壁にぶつかった: 近くの外周を赤い格子で光らせ、警告文を出す。
    // 押し付けている間は出し続け、SE は間を空けて鳴らす。
    if (m_stageBoundaryRender) {
        m_stageBoundaryRender->Flash();
    }
    ShowStageWarning(kStageWarningOutsideMove);
    if (m_stageBoundsSeCooldown <= 0.0f) {
        SoundManager::PlaySE(SeId::StageBoundary);
        m_stageBoundsSeCooldown = kStageBoundarySeInterval;
    }
}

// -----------------------------
//  Clear/GameOver 画面から Enter/Space でやり直す。
// -----------------------------
void GameScene::RestartFromResultScreen()
{
    // プレイヤーが建てたピース(階段・床など編集できない種類も含む)を消してから始める。
    RemovePlayerPlacedPieces();
    // StageEditer の Play テスト中は、Play 中に開けた壁の穴・建てた壁を
    // Play 開始時点へ戻してから再スタートする(authored 形状ピースは触らない)。
    if (m_isStageEditorEditor && m_editor) {
        m_editor->RestartEditableToPlayStart();
    }
    // 本編は、編集した壁・床をステージを読み込んだ時の形へ戻す。
    else if (GetStageProfile(m_currentStageId).usesObjectsFile) {
        RestoreEditablePiecesTo(m_stageStartEditablePieces);
    }
    RestartStage();
}

// -----------------------------
//  プレイヤーが置いたピースを全部消す(CreateStage Mode で置いたステージのピースは残す)。
// -----------------------------
void GameScene::RemovePlayerPlacedPieces()
{
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.component && record.component->IsPlayerPlaced()
            && record.gameObject && !record.gameObject->IsDestroyRequested()) {
            toRemove.push_back(record.component);
        }
    }
    for (BuildingPieceComponent* component : toRemove) {
        if (m_editTargetWallComponent == component) {
            CancelWallEdit();
        }
        m_buildingManager.RemovePiece(component);
    }
    m_playerPlacedHistory.clear();
}

// -----------------------------
//  制限時間タイマーを更新する。0秒に達したら1回だけGameOverScene遷移を発行する。
// -----------------------------
void GameScene::UpdateStageTimer(uint64_t deltatime)
{
    if (!m_isStageTimerRunning) {
        return;
    }

    // Loading完了直後は、Playerが実際にWASDで動き出すまでタイマーを15.0のまま
    // 止めておく(ロード時間の揺れや、操作に慣れる間の待ち時間が制限時間を
    // 圧迫しないようにするため)。一度動き出したら、以降はGoal/GameOverまで
    // ずっと減少を続ける(立ち止まっても時間を止め直したりはしない)。
    if (!m_hasPlayerStartedMoving) {
        if (!IsPlayerProvidingMovementInput()) {
            return;
        }
        m_hasPlayerStartedMoving = true;
    }

    const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
    // クリアタイムはタイマーの ON/OFF に関わらず数える。OFF の時は残り時間を減らさない(ライフ制のみ)。
    m_stageElapsedSeconds += deltaSeconds;
    if (!DoesCurrentStageUseTimeLimit()) {
        return;
    }
    m_stageTimeRemaining -= deltaSeconds;

    if (m_stageTimeRemaining <= 0.0f) {
        m_stageTimeRemaining = 0.0f;
        m_isStageTimerRunning = false;
        EnterGameState(GameState::GameOver);
    }
}

// -----------------------------
//  WASDのいずれかが押されているか(タイマー開始トリガー用)。
// -----------------------------
bool GameScene::IsPlayerProvidingMovementInput() const
{
    auto& settings = GameSettings::GetInstance();
    return settings.IsActionPressed(InputAction::MoveForward)
        || settings.IsActionPressed(InputAction::MoveBackward)
        || settings.IsActionPressed(InputAction::MoveLeft)
        || settings.IsActionPressed(InputAction::MoveRight);
}

void GameScene::UpdatePauseUiInput()
{
    auto& input = CDirectInput::GetInstance();
    auto& settings = GameSettings::GetInstance();

    // コントローラーのボタンの割り当てを待っている間は、ほかの操作(戻る・タブ)をしない。
    if (m_waitingPadBindAction != InputAction::Count) {
        UpdatePadBindWait();
        return;
    }

    if (m_waitingForInputAction != InputAction::Count) {
        if (input.CheckKeyBufferTrigger(DIK_ESCAPE)) {
            m_waitingForInputAction = InputAction::Count;
            m_waitingForBindingMouseRelease = false;
            m_ignoreNextMouseLeftBinding = false;
            m_keyConfigMessage = kUiKeyChangeCanceled;
            return;
        }

        if (m_waitingForBindingMouseRelease) {
            bool anyMouseButtonPressed = false;
            for (int button = 0; button < 8; ++button) {
                anyMouseButtonPressed = anyMouseButtonPressed || input.GetMouseButtonCheck(button);
            }
            if (anyMouseButtonPressed) {
                return;
            }

            m_waitingForBindingMouseRelease = false;
            return;
        }

        const auto binding = settings.PollTriggeredBinding(false);
        if (!binding) {
            return;
        }

        if (m_ignoreNextMouseLeftBinding
            && binding->device == InputBindingDevice::MouseButton
            && binding->code == 0) {
            m_ignoreNextMouseLeftBinding = false;
            return;
        }
        m_ignoreNextMouseLeftBinding = false;

        m_pendingBindingAction = m_waitingForInputAction;
        m_pendingBinding = *binding;
        m_waitingForInputAction = InputAction::Count;

        for (std::size_t i = 0; i < m_editingSettings.bindings.size(); ++i) {
            const auto action = static_cast<InputAction>(i);
            if (action == m_pendingBindingAction) {
                continue;
            }
            if (m_editingSettings.bindings[i] == *binding) {
                m_conflictingBindingAction = action;
                m_confirmDialog = PauseConfirmDialog::ReplaceBinding;
                return;
            }
        }

        CommitPendingBinding(false);
        return;
    }

    if (m_confirmDialog != PauseConfirmDialog::None) {
        return;
    }
    // ポーズでステージセレクト・タイトルへ決めた後の黒いフェードの間は、ポーズを閉じない(2026-11-24)。
    if (m_clearActionPending && m_pauseUiState != PauseUiState::Gameplay) {
        return;
    }

    if (m_pauseUiState == PauseUiState::Gameplay) {
        // 設定のテスト中は、Esc / Menu で設定の行へ戻り、Tab / 右スティックの押し込みでクイックホイール(2026-11-21)。
        if (m_settingTestActive) {
            UpdateSettingTestInput();
            return;
        }
        // 遊んでいる途中でコントローラーが外れた時もポーズにする(docs/コントローラー対応_仕様書.md §3)。
        // エディタの Play もコントローラーで遊べるので同じ(2026-12-01 依頼者「エディタにも全部の機能を」)。
        const bool padLost = GamepadInput::GetInstance().JustDisconnected();
        if (m_gameState == GameState::Playing && (settings.IsActionTriggered(InputAction::Pause) || padLost)) {
            OpenPauseMenu();
        }
        return;
    }

    // ポーズのボタン(コントローラーの Menu)は、ゲームの入力が止まっていても読む。エディタの Play では、ポーズ画面を出すと
    // ゲーム画面がフォーカスを失って入力が止まり(SetInputSuppressed)、IsActionTriggered(Pause) が常に false になって、
    // Menu で戻れなかった(B と Esc は直接読むので効いていた。2026-11-10 依頼者指摘)。
    const PadButton pausePadButton = settings.GetPadBinding(InputAction::Pause);
    const bool pausePadTriggered = pausePadButton != PadButton::None && GamepadInput::GetInstance().IsTriggered(pausePadButton);
    if (input.CheckKeyBufferTrigger(DIK_ESCAPE) || settings.IsActionTriggered(InputAction::Pause) || pausePadTriggered
        || GamepadInput::GetInstance().MenuBack()) {
        StepBackPauseUi();
    }
}

void GameScene::OpenPauseMenu()
{
    m_pauseUiState = PauseUiState::PauseMenu;
    m_confirmDialog = PauseConfirmDialog::None;
    m_pauseMenuIndex = 0;   // コントローラーで選ぶ項目は、開くたびに一番上(CONTINUE)から
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    if (m_isWallEditMode) {
        CancelWallEdit();
    }
}

void GameScene::ResumeGameplay()
{
    m_pauseUiState = PauseUiState::Gameplay;
    m_confirmDialog = PauseConfirmDialog::None;
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    m_hasEditingSettings = false;
}

void GameScene::OpenSettings()
{
    m_editingSettings = GameSettings::GetInstance().CreateSnapshot();
    m_hasEditingSettings = true;
    // コントローラーで開いた時は CONTROLLER タブから(マウス・キーボードの設定はコントローラーでは使わないため)。
    m_settingsTab = GamepadInput::GetInstance().IsLastUsedPad() ? SettingsTab::Controller : SettingsTab::Mouse;
    m_pauseUiState = PauseUiState::Settings;
    m_keyConfigMessage.clear();
    m_controllerSettingsRow = 0;
    m_controllerSettingsColumn = 0;
    m_controllerSettingsScrollToRow = true;
}

// 保存していない変更があるか(開いた時の設定と比べる。元に戻せば無くなる)。
bool GameScene::HasUnsavedSettings() const
{
    return m_hasEditingSettings && !(m_editingSettings == GameSettings::GetInstance().CreateSnapshot());
}

void GameScene::LeaveSettingsToPauseMenu()
{
    CancelEditedSettings();
    m_hasEditingSettings = false;
    m_pauseUiState = PauseUiState::PauseMenu;
}

void GameScene::StepBackPauseUi()
{
    if (m_pauseUiState == PauseUiState::Settings) {
        // 保存していない変更がある時は、捨ててよいか聞く(11/09 依頼者指摘)。
        if (HasUnsavedSettings()) {
            m_confirmDialog = PauseConfirmDialog::LeaveUnsaved;
            return;
        }
        LeaveSettingsToPauseMenu();
        return;
    }

    if (m_pauseUiState == PauseUiState::PauseMenu) {
        ResumeGameplay();
    }
}

void GameScene::ApplyEditedSettings()
{
    if (!m_hasEditingSettings) {
        return;
    }
    GameSettings::GetInstance().ApplySnapshot(m_editingSettings);
    GameSettings::GetInstance().Save();
    ApplyDebugSettings();
    m_keyConfigMessage = kUiSettingsApplied;
}

void GameScene::CancelEditedSettings()
{
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    m_confirmDialog = PauseConfirmDialog::None;
    m_pendingBindingAction = InputAction::Count;
    m_conflictingBindingAction = InputAction::Count;
    m_waitingPadBindAction = InputAction::Count;
    m_pendingPadBindAction = InputAction::Count;
    m_pendingPadBindButton = PadButton::None;
    m_keyConfigMessage.clear();
}

// -----------------------------
//  コントローラーのボタンの割り当て(Fortnite と同じ流れ。11/09 依頼者の録画)。
//  行を選んで A(またはクリック)→「どれかボタンを押してください」→ 押したボタンにする。B / Esc でやめる。
//  ほかの操作にも割り当ててあるボタンなら確かめる(決定すると同じボタンで両方の操作をする)。
// -----------------------------
void GameScene::BeginPadBindWait(InputAction action)
{
    m_waitingPadBindAction = action;
    m_waitingPadBindReleased = false;
    m_keyConfigMessage.clear();
}

void GameScene::UpdatePadBindWait()
{
    const auto& pad = GamepadInput::GetInstance();
    m_settingsPadConsumed = true;   // 待っている間のコントローラーの入力は、設定画面の操作に使わない

    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_ESCAPE)) {
        m_waitingPadBindAction = InputAction::Count;
        return;
    }
    // 始めた時の A を離すまでは、次のボタンを読まない。
    if (!m_waitingPadBindReleased) {
        bool anyDown = false;
        for (int b = 0; b < static_cast<int>(PadButton::Count); ++b) {
            anyDown = anyDown || pad.IsDown(static_cast<PadButton>(b));
        }
        m_waitingPadBindReleased = !anyDown;
        return;
    }
    if (pad.IsTriggered(PadButton::Menu)) {
        m_waitingPadBindAction = InputAction::Count;
        SoundManager::PlaySE(SeId::UiSelect);
        return;
    }
    for (int b = 0; b < static_cast<int>(PadButton::Count); ++b) {
        const PadButton button = static_cast<PadButton>(b);
        if (button == PadButton::Menu || !pad.IsTriggered(button)) {
            continue;
        }
        const InputAction action = m_waitingPadBindAction;
        m_waitingPadBindAction = InputAction::Count;
        SoundManager::PlaySE(SeId::UiSelect);
        // 同じボタンを使っている、ほかの操作があるか。
        for (InputAction other : kPadSettingsBindActions) {
            if (other != action && m_editingSettings.padBindings[static_cast<std::size_t>(other)] == button) {
                m_pendingPadBindAction = action;
                m_pendingPadBindButton = button;
                m_confirmDialog = PauseConfirmDialog::PadBindConflict;
                return;
            }
        }
        CommitPadBinding(action, button);
        return;
    }
}

void GameScene::CommitPadBinding(InputAction action, PadButton button)
{
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= m_editingSettings.padBindings.size()) {
        return;
    }
    m_editingSettings.padBindings[index] = button;
    m_keyConfigMessage = std::string(GameSettings::GetPadActionDisplayName(action)) + " = " + GetPadButtonDisplayNameJp(button);
    m_pendingPadBindAction = InputAction::Count;
    m_pendingPadBindButton = PadButton::None;
}

void GameScene::BeginBindingWait(InputAction action)
{
    m_waitingForInputAction = action;
    m_waitingForBindingMouseRelease = true;
    m_ignoreNextMouseLeftBinding = true;
    m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(action)) + kUiPressKeyForBinding;
}

void GameScene::CommitPendingBinding(bool replaceExisting)
{
    if (m_pendingBindingAction == InputAction::Count) {
        return;
    }

    const std::size_t targetIndex = static_cast<std::size_t>(m_pendingBindingAction);
    if (targetIndex >= m_editingSettings.bindings.size()) {
        return;
    }

    bool hasConflict = false;
    for (std::size_t i = 0; i < m_editingSettings.bindings.size(); ++i) {
        const auto action = static_cast<InputAction>(i);
        if (action == m_pendingBindingAction) {
            continue;
        }
        if (m_editingSettings.bindings[i] == m_pendingBinding) {
            hasConflict = true;
            if (replaceExisting) {
                m_editingSettings.bindings[i] = InputBinding{};
            }
        }
    }

    if (!hasConflict || replaceExisting) {
        m_editingSettings.bindings[targetIndex] = m_pendingBinding;
        m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(m_pendingBindingAction))
            + " = " + GameSettings::GetBindingDisplayName(m_pendingBinding);
    }
    else {
        m_keyConfigMessage = kUiKeyAlreadyAssigned;
    }

    m_pendingBindingAction = InputAction::Count;
    m_conflictingBindingAction = InputAction::Count;
    m_confirmDialog = PauseConfirmDialog::None;
}

void GameScene::ActivateBuildPieceMode(BuildPieceMode mode)
{
    if (m_isWallEditMode) {
        CancelWallEdit();
    }

    m_isCreateStageMode = false;
    m_isBuildingMode = true;
    m_buildPieceMode = mode;
    RefreshWallPreview();
}

// -----------------------------
//  ゲーム進行状態を切り替え、Player操作の有効/無効を合わせる。
// -----------------------------
void GameScene::EnterGameState(GameState newState)
{
    m_gameState = newState;
    if (newState == GameState::Clear || newState == GameState::GameOver) {
        BeginClearScreen(newState == GameState::GameOver);
    }

    // Playing以外はPlayerの移動・重力更新を止め、その場に固定する。
    const bool playerControlEnabled = (newState == GameState::Playing);
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(playerControlEnabled);
        if (!playerControlEnabled) {
            m_playerControllerComponent->ClearInputState();
        }
    }
    if (m_playerGroundCollisionComponent) {
        // クリア画面の間は画面にキャラが見えているので、跳びながらゴールしても空中で止めず着地させる。
        m_playerGroundCollisionComponent->SetEnabled(playerControlEnabled || newState == GameState::Clear);
    }

    // StageEditer エディタの Play 中は、クリア・ゲームオーバーの画面を重ねるだけ(Stop で編集へ戻る)。
    if (m_isStageEditorEditor) {
        return;
    }

    // ゲームオーバーも画面を切り替えず、ゲームオーバー画面を重ねる(BeginClearScreen。2026-11-06)。
    if (newState == GameState::Clear) {
        // Goal到達によるステージクリア。画面は切り替えず、クリア画面を重ねる(BeginClearScreen)。
        // ステージセレクトへ戻った時にクリアしたステージを選んでおく
        // (自走検証の DebugStage.txt で開いた時は、ステージセレクトで選んだステージと違うため)。
        StageSelection::SetSelectedStageId(m_currentStageId);
        // チュートリアル3 は、初めのうちは 1 → 2 → 3 と続けて進まないと遊べない。
        // なので 3 をクリアした ＝ 1〜3 を通しでクリアした、として記録する(以後は 2・3 も選べる)。
        // 審査会モードは記録を書かない(次の人も 1 から。docs/審査会モード_仕様書.md)。
        if (m_currentStageId == StageId::Tutorial3 && !m_isStageEditerRuntime && !PresentationMode::IsActive()) {
            PlayerProgress::MarkTutorialCompleted();
        }
    }
}

// -----------------------------
//  Playerをスタート位置へ戻し、Playing状態(タイマー15秒)を開始する。
// -----------------------------
void GameScene::RestartStage()
{
    // カメラ演出は再生中なら止め、やり直し後にもう一度1回だけ再生できるようにする。
    StopTutorialCameraCue();
    m_cameraCuePlayed = false;
    // 砲台の弾で壊れたステージのピースを作り直す(エディタの Stop もここを通る)。
    RestoreBrokenStagePieces();
    ResetStageObjectState();
    ResetPlayerPosition();
    // ダッシュで広げた視野も戻す(エディタの Stop で GameView の視野が広いまま残らないように。2026-12-04)。
    m_dashFovWeight = 0.0f;
    CameraFov::SetDashTanScale(1.0f);
    // ゴールの方向の矢印の音: 始めてすぐは鳴らさない(docs/できない理由とゴール矢印_仕様書.md §3.3)。
    m_guideSoundCooldown = 1.5f;
    m_guideIndicator = GuideIndicator::None;
    CancelWallEdit();
    m_isBuildingMode = false;
    m_guideWaypointIndex = 0;
    m_stageProgress01 = 0.0f;
    m_stageProgressTarget01 = 0.0f;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }

    // タイマーは表示上15.0(m_stageTimeLimitSeconds)にリセットするが、
    // 実際に減り始めるのはPlayerが最初にWASDで動き出した瞬間から
    // (UpdateStageTimer側でIsPlayerProvidingMovementInput()を見て制御する)。
    m_stageTimeRemaining = m_stageTimeLimitSeconds;
    // タイマーを使わない時もクリアタイムを数えるため、ゴールのあるステージでは常に動かす
    // (残り時間を減らすかどうかは UpdateStageTimer が DoesCurrentStageUseTimeLimit で決める)。
    m_isStageTimerRunning = DoesCurrentStageUseGoal();
    m_stageElapsedSeconds = 0.0f;
    m_hasPlayerStartedMoving = false;
    m_gameOverSceneRequested = false;

    // ライフを満タンに戻し、やられた後の待ち時間・死因の表示を消す。
    m_livesRemaining = m_lifeStock;
    m_isDying = false;
    m_deathElapsed = 0.0f;
    m_deathMessageRemaining = 0.0f;
    // やられた時の演出(跳ねたキャラ・黒い丸・カメラ・止めた動く壁)も消す。
    m_playerDownHidden = false;
    m_respawnIrisElapsed = -1.0f;
    if (m_playerAnimationComponent) {
        m_playerAnimationComponent->SetDrawOverride(false);
    }
    EndDeathCamera();
    m_deathCrusherIndex = -1;
    // チェックポイントも消す(やり直しは最初から)。
    m_hasCheckpoint = false;
    m_respawnInvincibleRemaining = 0.0f;

    EnterGameState(GameState::Playing);
}

// -----------------------------
//  PlayerがゴールのXZ範囲内に入っているか確認する。
// -----------------------------
bool GameScene::IsPlayerNearGoal() const
{
    if (!DoesCurrentStageUseGoal() || !m_playerObject) {
        return false;
    }

    Vector3 distance = m_playerObject->GetTransform().GetPosition() - m_goalPosition;
    // 高台の上のゴールに、真下の地面から XZ だけ重なっても到達にしない。
    if (std::abs(distance.y) > std::max(1.0f, m_buildGridSpacing)) {
        return false;
    }
    distance.y = 0.0f;
    return distance.LengthSquared() <= m_goalReachRadius * m_goalReachRadius;
}

// -----------------------------
//  Playerが落下死判定ラインを下回ったか確認する。
// -----------------------------
bool GameScene::HasPlayerFallen() const
{
    if (!m_playerObject) {
        return false;
    }

    return m_playerObject->GetTransform().GetPosition().y <= m_stageFallDeathY;
}

// -----------------------------
//  やられた時の共通処理。ライフを1つ減らし、死因を表示する間だけ操作を止めてから
//  respawnPosition へ戻す(UpdateDeathSequence)。ライフが尽きたら待ち時間の後にゲームオーバー。
// -----------------------------
void GameScene::KillPlayer(DeathCause cause, const Vector3& respawnPosition)
{
    if (m_isDying || m_gameState != GameState::Playing || !m_playerObject) {
        return;
    }
    // 復活直後の無敵中は、とげ・砲台の弾ではやられない(落下は無敵でも防げないので対象外)。
    if ((cause == DeathCause::Spike || cause == DeathCause::Shot) && IsRespawnInvincible()) {
        return;
    }

    m_lastDeathCause = cause;
    m_hasDiedSinceRestart = true;
    StopStageCamCue();
    // チェックポイント(リスポーンゾーン)を通過済みなら、死因ごとの既定の戻り先よりそちらを優先する。
    m_pendingRespawnPosition = m_hasCheckpoint ? m_checkpointRespawnPosition : respawnPosition;
#if GAME_ENABLE_DEBUG_UI
    // 調査用: やられた所・戻る所を debug_output/death_history.txt に残す(復活した所でまたやられる不具合の調査。2026-11-12)。
    {
        std::error_code ec;
        std::filesystem::create_directories(DebugOutput::Dir(), ec);
        std::ofstream log(DebugOutput::Path("death_history.txt"), std::ios::app);
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        log << "die stage=" << static_cast<int>(m_currentStageId) << " cause=" << static_cast<int>(cause)
            << " at=" << p.x << ',' << p.y << ',' << p.z
            << " respawnTo=" << m_pendingRespawnPosition.x << ',' << m_pendingRespawnPosition.y << ',' << m_pendingRespawnPosition.z
            << " checkpoint=" << (m_hasCheckpoint ? 1 : 0) << " crusher=" << m_deathCrusherIndex << '\n';
    }
#endif
    // 審査会パネルの「ハートが減らない」の間は減らさない(遊んでいる途中でゲームオーバーにしない)。
    if (UsesLives() && !PresentationMode::IsInfiniteLives()) {
        m_livesRemaining = std::max(0, m_livesRemaining - 1);
    }
    StopTutorialCameraCue();
    CancelWallEdit();

    const bool outOfLives = UsesLives() && m_livesRemaining <= 0;
    if (!m_deathFeedbackEnabled && !outOfLives) {
        // Before 撮影用: 従来どおり、表示も待ち時間も無くその場で戻す。
        RespawnPlayer();
        return;
    }

    m_isDying = true;
    m_deathElapsed = 0.0f;
    m_deathMessageRemaining = m_deathFeedbackEnabled ? kDeathMessageSeconds : 0.0f;
    // 待ち時間中は動けない(建築・編集は UpdateBuildingSystem 側で止める)。
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(false);
    }

    // やられた時の共通の演出(kDeath* の定数)。落下でやられた時は、もう画面の下にいるので跳ねない。
    m_deathHop = (cause != DeathCause::Fall);
    m_deathPosition = m_playerObject->GetTransform().GetPosition();
    m_playerDownHidden = false;
    m_respawnIrisElapsed = -1.0f;
    // やられた時に向いていた向きのまま止める(カメラの方へは振り向かない。2026-11-09 依頼者指定)。
    m_deathFacingYaw = m_playerObject->GetTransform().GetRotation().y;
    if (m_deathFeedbackEnabled) {
        BeginDeathCamera();
    }
    SoundManager::PlaySE(SeId::PlayerDown);
    UpdateDeathPose();
}

// -----------------------------
//  やられた時のカメラ(2026-11-06 依頼者確定 D1 案A)。TPS カメラから演出カメラへ切り替え、
//  やられた所の真上へ上がってから後ろへ引いた所へ動き、やられた所を見下ろす。
//  溝の中で顔が大写しになる・動く壁の板の中に入る、を防ぐ。動く先は壁を抜けない所まで。
//  落下でやられた時は、その場で止めてやられた所を見る。
// -----------------------------
void GameScene::BeginDeathCamera()
{
    if (!m_cueCamera || !m_tpsCamera) {
        return;
    }
    const Vector3 startPos = m_tpsCamera->GetPosition();
    const Vector3 startLook = m_tpsCamera->GetLookat();
    const Vector3 focus = m_deathPosition + Vector3(0.0f, kDeathCameraFocusHeight, 0.0f);
    Vector3 endPos = startPos;
    constexpr float kProbeRadius = 6.0f;
    // やられた所の上に天井(橋・床の板など)がある時は上がらず、今のカメラの位置のまま、やられた所を見るだけにする
    // (天井のすぐ下まで上がって引くと、カメラが天井にぶつかったように見えた。2026-11-09 依頼者指摘)。
    // 真上だけを細く調べる(太く調べると、橋の横の溝でやられた時に橋の端をかすめて「天井あり」になり、
    // カメラが溝の低い所に残っていた)。
    constexpr float kCeilingProbeRadius = 1.0f;
    float ceilingHit = kDeathCameraRise;
    const bool ceilingAbove = m_buildingManager.FindNearestPieceHitDistance(
        focus, Vector3(0.0f, 1.0f, 0.0f), kDeathCameraRise, ceilingHit, kCeilingProbeRadius, true);
    if (m_deathHop && !ceilingAbove) {
        constexpr float kMargin = 8.0f;
        // ① 真上へ(上に天井が無いことは確かめてある)。
        const float rise = kDeathCameraRise;
        const Vector3 high = focus + Vector3(0.0f, rise, 0.0f);
        // ② 今のカメラのいる方へ水平に引く。壁・動く壁の板の手前で止める。
        Vector3 back = startPos - focus;
        back.y = 0.0f;
        if (back.LengthSquared() < 1.0f) {
            const Vector3 forward = m_tpsCamera->GetForward();
            back = Vector3(-forward.x, 0.0f, -forward.z);
        }
        back.Normalize();
        float pull = kDeathCameraBack;
        float wallHit = pull;
        if (m_buildingManager.FindNearestPieceHitDistance(high, back, pull, wallHit, kProbeRadius, true)) {
            pull = std::min(pull, std::max(0.0f, wallHit - kMargin));
        }
        float crusherHit = pull;
        if (FindNearestCrusherHitDistance(high, back, pull, kProbeRadius, crusherHit)) {
            pull = std::min(pull, std::max(0.0f, crusherHit - kMargin));
        }
        endPos = high + back * pull;
    }
    std::vector<CueCamera::Key> keys;
    keys.push_back({ startPos, startLook, 0.0f });
    keys.push_back({ endPos, focus, kDeathCameraMoveSeconds });
    m_cueCamera->SetKeys(keys);
    m_cueCamera->Evaluate(0.0f);
    CameraManager::SetActiveCamera("CueCamera");
    m_deathCameraActive = true;
}

void GameScene::EndDeathCamera()
{
    if (!m_deathCameraActive) {
        return;
    }
    m_deathCameraActive = false;
    CameraManager::SetActiveCamera("TPSCamera");
}

// -----------------------------
//  やられた時の演出の区切り(やられてからの秒)。
// -----------------------------
float GameScene::GetDeathHopEndSeconds() const
{
    return kDeathFreezeSeconds + (m_deathHop ? GetDeathHopSeconds() : 0.0f);
}

// ② の長さ。見比べる3つの形(D2)ごとに違う。
float GameScene::GetDeathHopSeconds() const
{
    switch (m_deathHopStyle) {
    case 1:  return kDeathBlinkSeconds;
    case 2:  return kDeathShortHopSeconds;
    default: return kDeathHopSeconds;
    }
}

float GameScene::GetDeathRespawnSeconds() const
{
    return GetDeathHopEndSeconds() + kDeathIrisCloseSeconds;
}

// 黒い丸の開き具合。1 = 開いている(丸を描かない)、0 = 閉じて真っ黒。
float GameScene::GetDeathIrisOpenness() const
{
    if (m_isDying && m_deathFeedbackEnabled) {
        const float t = (m_deathElapsed - GetDeathHopEndSeconds()) / kDeathIrisCloseSeconds;
        if (t <= 0.0f) return 1.0f;
        // 閉じる時は、最後に急いで閉じる(始めはゆっくり)。
        const float x = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - x * x;
    }
    if (m_respawnIrisElapsed >= 0.0f) {
        const float t = (m_respawnIrisElapsed - kDeathIrisHoldSeconds) / kDeathIrisOpenSeconds;
        if (t <= 0.0f) return 0.0f;
        const float x = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - (1.0f - x) * (1.0f - x);
    }
    return 1.0f;
}

// ② 跳ねて落ちる間の、キャラの見た目の位置と向き。当たり判定の位置(GameObject)は動かさないので、
// カメラもその場に止まったまま見ていられる。
void GameScene::UpdateDeathPose()
{
    if (!m_playerAnimationComponent) {
        return;
    }
    if (!m_isDying || !m_deathFeedbackEnabled) {
        m_playerAnimationComponent->SetDrawOverride(false);
        return;
    }
    // 落下でやられた時は、見た目を差し替えず、そのまま落ちていくのを見せる。
    if (!m_deathHop) {
        m_playerAnimationComponent->SetDrawOverride(false);
        m_playerDownHidden = m_deathElapsed >= GetDeathHopEndSeconds();
        return;
    }
    // ② が終わったら、復活するまで消しておく。
    if (m_deathElapsed >= GetDeathHopEndSeconds()) {
        m_playerAnimationComponent->SetDrawOverride(false);
        m_playerDownHidden = true;
        return;
    }
    const float hopSeconds = GetDeathHopSeconds();
    const float t = std::clamp(m_deathElapsed - kDeathFreezeSeconds, 0.0f, hopSeconds);
    // 跳ねずに、その場で点滅する形(D2 の見比べ用 1)。
    if (m_deathHopStyle == 1) {
        m_playerAnimationComponent->SetDrawOverride(true, m_deathPosition, m_deathFacingYaw);
        m_playerDownHidden = m_deathElapsed > kDeathFreezeSeconds
            && std::fmod(t, kDeathBlinkPeriodSeconds) >= kDeathBlinkPeriodSeconds * 0.5f;
        return;
    }
    // 頂点を ② の 1/3 の所にする放物線: y = v0 t - g t^2 / 2。低く短く跳ねる形(2)は高さと長さだけ違う。
    const float height = (m_deathHopStyle == 2) ? kDeathShortHopHeight : kDeathHopHeight;
    const float peakTime = hopSeconds / 3.0f;
    const float gravity = 2.0f * height / (peakTime * peakTime);
    const float v0 = gravity * peakTime;
    const float y = v0 * t - 0.5f * gravity * t * t;
    m_playerAnimationComponent->SetDrawOverride(true, m_deathPosition + Vector3(0.0f, y, 0.0f), m_deathFacingYaw);
    m_playerDownHidden = false;
}

bool GameScene::UpdateDeathSequence(float deltaSeconds)
{
    m_deathMessageRemaining = std::max(0.0f, m_deathMessageRemaining - deltaSeconds);
    if (m_respawnIrisElapsed >= 0.0f) {
        m_respawnIrisElapsed += std::max(0.0f, deltaSeconds);
        if (m_respawnIrisElapsed >= kDeathIrisHoldSeconds + kDeathIrisOpenSeconds) {
            m_respawnIrisElapsed = -1.0f;
        }
    }
#if GAME_ENABLE_DEBUG_UI
    if (m_debugRespawnTraceFrames > 0 && m_playerObject) {
        --m_debugRespawnTraceFrames;
        std::ofstream log(DebugOutput::Path("death_history.txt"), std::ios::app);
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        log << "  after-respawn pos=" << p.x << ',' << p.y << ',' << p.z << (m_isDying ? " dying" : "") << '\n';
    }
#endif
    if (!m_isDying) {
        return false;
    }

    m_deathElapsed += std::max(0.0f, deltaSeconds);
    UpdateDeathPose();
    // 消す指定はこのフレームのうちに効かせる(次のフレームの頭で効かせると、跳ね終わった1フレームだけ
    // 見た目の位置の差し替えが外れたキャラが当たり判定の位置(溝の底など)に描かれ、残像に見える。11/06 依頼者指摘)。
    if (m_playerAnimationComponent) {
        m_playerAnimationComponent->SetModelHidden(m_playerDownHidden);
    }
#if GAME_ENABLE_DEBUG_UI
    // 検証用: やられた演出の間に、キャラが当たり判定の位置(溝の底など)にそのまま描かれたフレームを数える
    // (見た目の位置の差し替えも、消す指定も無いまま描かれる = 残像)。
    if (m_deathHop && m_deathFeedbackEnabled && m_playerAnimationComponent
        && !m_playerAnimationComponent->HasDrawOverride() && !m_playerAnimationComponent->IsModelHidden()) {
        ++m_debugDeathGhostFrames;
    }
#endif
    if (m_deathCameraActive && m_cueCamera) {
        m_cueCamera->Evaluate(m_deathElapsed);
    }

    // ハートが尽きた: 跳ねて落ちた後、丸を閉じずにゲームオーバー画面を出す。
    if (UsesLives() && m_livesRemaining <= 0) {
        if (m_deathElapsed < (m_deathFeedbackEnabled ? GetDeathHopEndSeconds() : kDeathFreezeSeconds)) {
            return true;
        }
        m_isDying = false;
        m_isStageTimerRunning = false;
        m_playerDownHidden = m_deathFeedbackEnabled;
        if (m_playerAnimationComponent) {
            m_playerAnimationComponent->SetDrawOverride(false);
            m_playerAnimationComponent->SetModelHidden(m_playerDownHidden);   // このフレームのうちに消す(残像を出さない)
        }
        EnterGameState(GameState::GameOver);
        return true;
    }

    if (m_deathElapsed < GetDeathRespawnSeconds()) {
        return true;
    }

    RespawnPlayer();
    // 真っ黒の所から、復活地点で丸く開く。
    m_respawnIrisElapsed = m_deathFeedbackEnabled ? 0.0f : -1.0f;
    return true;
}

void GameScene::RespawnPlayer()
{
    m_isDying = false;
    m_deathElapsed = 0.0f;
    m_playerDownHidden = false;
    if (m_playerAnimationComponent) {
        m_playerAnimationComponent->SetDrawOverride(false);
    }
    // 真っ黒の間に TPS カメラへ戻す(この後、復活地点へ合わせる)。やった動く壁も動かしてよい。
    EndDeathCamera();
    m_deathCrusherIndex = -1;
    if (!m_playerObject) {
        return;
    }

    m_playerObject->GetTransform().SetPosition(m_pendingRespawnPosition);
    // 復活で飛んだ分を「歩いた動き」として壁で押し返したり、1フレーム前の位置(やられた所)へ戻したりしない(2026-11-12)。
    if (m_playerBuildingCollisionComponent) {
        m_playerBuildingCollisionComponent->ForgetPreviousPosition();
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(m_pendingRespawnPosition.y);
    }
    if (m_playerControllerComponent) {
        m_playerControllerComponent->StopMoveCoast();
        m_playerControllerComponent->SetEnabled(true);
    }
    if (m_tpsCamera) {
        // 本番ステージの復活地点(スタート / Cの溝の手前)はどちらも進行方向がスタート時の向きと同じ。
        m_tpsCamera->SetYaw(m_initialTpsCameraYaw);
        m_tpsCamera->SnapToTarget();
        if (m_deathFeedbackEnabled) {
            // キャラへ寄った状態から始め、約1秒で元の距離へ引く(ここから再開、と分かるように)。
            m_tpsCamera->StartArmFocus(kRespawnFocusArmFraction);
        }
    }
    // 無敵・点滅も B3 の After のみ。Before(Death Feedback OFF)は従来どおり何も無し。
    m_respawnInvincibleRemaining = m_deathFeedbackEnabled ? kRespawnInvincibleSeconds : 0.0f;
#if GAME_ENABLE_DEBUG_UI
    {
        std::ofstream log(DebugOutput::Path("death_history.txt"), std::ios::app);
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        log << "respawn at=" << p.x << ',' << p.y << ',' << p.z << '\n';
        m_debugRespawnTraceFrames = 30;   // 復活した後 30 フレームの位置も残す(どこへ動かされたか)
    }
#endif
}

Vector3 GameScene::GetStageSpawnPosition() const
{
    return m_hasEditorSpawnOverride ? m_editorSpawnOverride : m_stageSpawnPosition;
}

bool GameScene::UsesLives() const
{
    return DoesCurrentStageUseGoal();
}

bool GameScene::IsFreeBuildStage() const
{
    return m_currentStageId == StageId::FreeBuild;
}

bool GameScene::DoesCurrentStageUseGoal() const
{
    return !IsFreeBuildStage();
}

// -----------------------------
//  行動誘導の矢印が指す「次の目的地」を進める。角の中継地点を順に通過したら次へ、
//  全て通過したらゴールを指す。Cの溝に落ちたら溝の手前へ戻す(すぐやり直せる)。
// -----------------------------
void GameScene::UpdateTutorialGuide()
{
    if (m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesPrototypeScript || !m_playerObject) {
        return;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    // 中継地点は幅3マスの通路の中央にあるため、1.5マス = 角のマスの半分の幅。
    const float reach = gridSize * 1.5f;
    // 先の中継地点へ直接着いた場合も、そこまでまとめて進める。
    for (std::size_t index = m_guideWaypointIndex; index < std::size(kPrototypeGuideWaypoints); ++index) {
        const Vector3& waypoint = kPrototypeGuideWaypoints[index];
        Vector3 offset = playerPosition - waypoint;
        const float offsetY = offset.y;
        offset.y = 0.0f;
        if (std::abs(offsetY) > gridSize) {
            continue;   // 高台の下など、別の高さにいる間は通過扱いにしない
        }

        // 手前の区間の進行方向。角の内側を斜めに曲がると中継地点の円に入らないため、
        // 「進行方向で角のマスの手前の縁を越えた」ことでも通過とみなす。
        const Vector3& previous = (index == 0) ? kPrototypeSpawnPosition : kPrototypeGuideWaypoints[index - 1];
        Vector3 incoming = waypoint - previous;
        incoming.y = 0.0f;
        const float incomingLength = incoming.Length();
        const float along = (incomingLength > 0.0001f) ? offset.Dot(incoming) / incomingLength : -reach * 2.0f;

        if (offset.LengthSquared() <= reach * reach || along >= -reach) {
            m_guideWaypointIndex = index + 1;
        }
    }

    const bool insideTrench =
        playerPosition.x > kPrototypeTrenchMin.x && playerPosition.x < kPrototypeTrenchMax.x
        && playerPosition.z > kPrototypeTrenchMin.z && playerPosition.z < kPrototypeTrenchMax.z;
    if (insideTrench && playerPosition.y < kPrototypePlatformTopY - gridSize) {
        // 溝の底(とげ)まで落ちたら、とげにやられた扱いにして溝の手前から復活させる。
        KillPlayer(DeathCause::Spike, kPrototypeTrenchRetryPosition);
    }
}

// -----------------------------
//  リスポーンゾーン(isRespawnZoneなピース)= チェックポイント。Playerの位置がいずれかの範囲
//  (position±size/2)に入っていたら、その respawnPoint を以後の復活地点として登録する。
//  範囲に入っても死なない(9/14 依頼者と合意。以前は範囲=即死ゾーンだった)。
//  ゾーンを追加するだけで済むよう、ここにゾーン固有のコードは書かない。
// -----------------------------
void GameScene::UpdateRespawnZones()
{
    // UpdateTutorialGuide と違い、ここにチュートリアル固有のハードコード値は無い
    // (isRespawnZone なピースがあるかどうかだけを見る)ため、m_useLegacyTestStage
    // (EditorScript/DebugScript が既定で使う旧レイアウト)でも動く必要がある。
    if (IsFreeBuildStage() || !m_playerObject || m_isDying) {
        return;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    // 迫る壁の中では更新しない。ゾーンが迫る壁の出口に重なっていると、挟まれて死ぬだけで先へ進めてしまう。
    if (IsInsideKillCrusherLane(playerPosition)) {
        return;
    }
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.placement.isRespawnZone) {
            continue;
        }
        const Vector3& c = record.placement.position;
        Vector3 half = record.placement.size * 0.5f;
        // Yaw が 90°/270° の時は横幅と奥行きが入れ替わる(エディタの赤い選択枠 PieceHalfExtent と同じ扱い)。
        if ((std::abs(record.placement.yawQuarterTurns) % 2) != 0) {
            std::swap(half.x, half.z);
        }
        if (playerPosition.x < c.x - half.x || playerPosition.x > c.x + half.x) continue;
        if (playerPosition.y < c.y - half.y || playerPosition.y > c.y + half.y) continue;
        if (playerPosition.z < c.z - half.z || playerPosition.z > c.z + half.z) continue;

        // 重なったゾーンは先に見つかった方を使う(毎フレーム上書きするので、今いる範囲が常に反映される)。
        m_hasCheckpoint = true;
        m_checkpointRespawnPosition = record.placement.respawnPoint;
        return;
    }
}

bool GameScene::TryGetFloorTopBelow(const Vector3& point, float& outTopY) const
{
    constexpr float kEpsilon = 1.0f;   // ちょうど床の上面にある点も「真下」に含める
    bool found = false;
    float bestTopY = 0.0f;
    const auto consider = [&](float topY) {
        if (topY > point.y + kEpsilon) {
            return;   // 点より上にある床は対象外
        }
        if (!found || topY > bestTopY) {
            bestTopY = topY;
            found = true;
        }
    };

    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        const BuildingPiecePlacement& p = record.placement;
        if (!record.component || p.isMarker) {
            continue;
        }
        if (p.type != BuildingType::Floor && p.type != BuildingType::Stairs) {
            continue;
        }
        Vector3 half = p.size * 0.5f;
        if ((std::abs(p.yawQuarterTurns) % 2) != 0) {
            std::swap(half.x, half.z);
        }
        if (p.type == BuildingType::Stairs) {
            // 階段は斜面だが、ここでは 1 マス分の外接箱の上端で近似する(真下に置く用途では十分)。
            half.y = std::max({ half.x, half.z, p.gridSize * 0.5f });
        }
        if (point.x < p.position.x - half.x || point.x > p.position.x + half.x
            || point.z < p.position.z - half.z || point.z > p.position.z + half.z) {
            continue;
        }
        consider(p.position.y + half.y);
    }

    // 地面(ステージ全体を覆う装飾用の板)も候補にする。
    if (m_groundObject && m_groundRenderComponent) {
        const Vector3 groundPosition = m_groundObject->GetTransform().GetPosition();
        const Vector3& groundSize = m_groundRenderComponent->GetSize();
        if (std::abs(point.x - groundPosition.x) <= groundSize.x * 0.5f
            && std::abs(point.z - groundPosition.z) <= groundSize.z * 0.5f) {
            consider(groundPosition.y + groundSize.y * 0.5f);
        }
    }

    if (found) {
        outTopY = bestTopY;
    }
    return found;
}

// -----------------------------
//  とげゾーン(ゾーンC)に来た時に1回だけ、カメラを溝のとげへ向けて元へ戻す演出。
//  「向ける → 止める → 戻す」の3段階。トリガー範囲・向ける先・時間は DebugUI で調整できる。
// -----------------------------
void GameScene::UpdateTutorialCameraCue(float deltaSeconds)
{
    if (!m_tpsCamera || !m_playerObject) {
        return;
    }

    if (!m_cameraCueActive) {
        if (!m_cameraCueEnabled || !IsHintEnabled(HintKind::CameraCue) || m_cameraCuePlayed || m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesPrototypeScript
            || m_gameState != GameState::Playing) {
            return;
        }
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        const Vector3& lo = m_cameraCueTriggerMin;
        const Vector3& hi = m_cameraCueTriggerMax;
        if (p.x < lo.x || p.x > hi.x || p.y < lo.y || p.y > hi.y || p.z < lo.z || p.z > hi.z) {
            return;
        }
        StartTutorialCameraCue();
    }

    m_cameraCueElapsed += std::max(0.0f, deltaSeconds);
    const float turnSeconds = std::max(0.01f, m_cameraCueTurnSeconds);
    const float holdSeconds = std::max(0.0f, m_cameraCueHoldSeconds);
    const float returnSeconds = std::max(0.01f, m_cameraCueReturnSeconds);
    const float t = m_cameraCueElapsed;
    if (t >= turnSeconds + holdSeconds + returnSeconds) {
        StopTutorialCameraCue();   // 元の向きへ戻して終了
        return;
    }

    const auto smoothStep = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    float blend = 1.0f;   // 0 = 元の向き / 1 = とげの方向
    if (t < turnSeconds) {
        blend = smoothStep(t / turnSeconds);
    }
    else if (t >= turnSeconds + holdSeconds) {
        blend = 1.0f - smoothStep((t - turnSeconds - holdSeconds) / returnSeconds);
    }

    // ヨーの差は -π〜π に丸め、近い回り方向で補間する。
    const float yawDelta = std::atan2(
        std::sin(m_cameraCueTargetYaw - m_cameraCueStartYaw),
        std::cos(m_cameraCueTargetYaw - m_cameraCueStartYaw));
    m_tpsCamera->SetYaw(m_cameraCueStartYaw + yawDelta * blend);
    m_tpsCamera->SetPitch(m_cameraCueStartPitch + (m_cameraCueTargetPitch - m_cameraCueStartPitch) * blend);
    m_tpsCamera->SetMouseLookEnabled(false);
    if (m_cameraCueLockInput) {
        GameSettings::GetInstance().SetInputSuppressed(true);
        m_cameraCueSuppressingInput = true;
    }
}

void GameScene::StartTutorialCameraCue()
{
    if (!m_tpsCamera) {
        return;
    }

    m_cameraCuePlayed = true;
    m_cameraCueActive = true;
    m_cameraCueElapsed = 0.0f;
    m_cameraCueStartYaw = m_tpsCamera->GetYaw();
    m_cameraCueStartPitch = m_tpsCamera->GetPitch();

    // 注視点から向ける先への方向を、TPSCamera のヨー/ピッチ(前方 = (sinY·cosP, sinP, cosY·cosP))へ直す。
    const Vector3 toTarget = m_cameraCueLookTarget - m_tpsCamera->GetPivotPosition();
    const float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    m_cameraCueTargetYaw = (horizontal > 0.001f) ? std::atan2(toTarget.x, toTarget.z) : m_cameraCueStartYaw;
    // TPSCamera のピッチ上限(約±80°)より内側に収める。
    m_cameraCueTargetPitch = std::clamp(std::atan2(toTarget.y, std::max(horizontal, 0.001f)), -1.3f, 1.3f);
}

void GameScene::StopTutorialCameraCue()
{
    if (m_cameraCueActive && m_tpsCamera) {
        m_tpsCamera->SetYaw(m_cameraCueStartYaw);
        m_tpsCamera->SetPitch(m_cameraCueStartPitch);
    }
    m_cameraCueActive = false;
    m_cameraCueElapsed = 0.0f;
    if (m_cameraCueSuppressingInput) {
        GameSettings::GetInstance().SetInputSuppressed(false);
        m_cameraCueSuppressingInput = false;
    }
}

Vector3 GameScene::GetGuideTargetPosition() const
{
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript
        && m_guideWaypointIndex < std::size(kPrototypeGuideWaypoints)) {
        return kPrototypeGuideWaypoints[m_guideWaypointIndex];
    }
    if (m_stageObjectsActive && m_guideWaypointIndex < m_stageObjects.guides.size()) {
        return m_stageObjects.guides[m_guideWaypointIndex].pos;
    }
    return m_goalPosition;
}

bool GameScene::IsGuideTargetGoal() const
{
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript
        && m_guideWaypointIndex < std::size(kPrototypeGuideWaypoints)) {
        return false;
    }
    return !(m_stageObjectsActive && m_guideWaypointIndex < m_stageObjects.guides.size());
}


// -----------------------------
//  ステージ進捗バーの道のりを作る。スタート → 中継地点(順番) → ゴール。
//  中継地点は、行動誘導の矢印が使っているものをそのまま使う(別の道を持たない)。
// -----------------------------
bool GameScene::BuildStageProgressRoute(std::vector<Vector3>& outRoute) const
{
    outRoute.clear();
    if (!DoesCurrentStageUseGoal()) {
        return false;
    }

    outRoute.push_back(GetStageSpawnPosition());
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript) {
        for (const Vector3& waypoint : kPrototypeGuideWaypoints) {
            outRoute.push_back(waypoint);
        }
    }
    else if (m_stageObjectsActive) {
        for (const GuideDef& guide : m_stageObjects.guides) {
            outRoute.push_back(guide.pos);
        }
    }
    outRoute.push_back(m_goalPosition);
    return outRoute.size() >= 2;
}

// -----------------------------
//  今の位置が道のりのどこかを 0〜1 で返す。
//  高さは見ない(段差や階段で進み具合が飛ばないように)。
//  今どの区間にいるかは、行動誘導と同じ「通過済みの中継地点の数」で決める。
// -----------------------------
float GameScene::ComputeStageProgressTarget() const
{
    std::vector<Vector3> route;
    if (!m_playerObject || !BuildStageProgressRoute(route)) {
        return 0.0f;
    }

    const std::size_t segmentCount = route.size() - 1;
    std::vector<float> lengths(segmentCount, 0.0f);
    float total = 0.0f;
    for (std::size_t index = 0; index < segmentCount; ++index) {
        Vector3 delta = route[index + 1] - route[index];
        delta.y = 0.0f;
        lengths[index] = delta.Length();
        total += lengths[index];
    }
    if (total <= 0.0001f) {
        return 0.0f;
    }

    const std::size_t segment = std::min(m_guideWaypointIndex, segmentCount - 1);
    float passed = 0.0f;
    for (std::size_t index = 0; index < segment; ++index) {
        passed += lengths[index];
    }

    Vector3 toPlayer = m_playerObject->GetTransform().GetPosition() - route[segment];
    toPlayer.y = 0.0f;
    Vector3 direction = route[segment + 1] - route[segment];
    direction.y = 0.0f;

    const float segmentLength = lengths[segment];
    const float ratioInSegment = (segmentLength > 0.0001f)
        ? std::clamp(toPlayer.Dot(direction) / (segmentLength * segmentLength), 0.0f, 1.0f)
        : 0.0f;

    return std::clamp((passed + ratioInSegment * segmentLength) / total, 0.0f, 1.0f);
}

// -----------------------------
//  バーに打つ目盛り(中継地点)の位置を 0〜1 で返す。スタートとゴールは含めない。
// -----------------------------
void GameScene::GetStageProgressTickRatios(std::vector<float>& outRatios) const
{
    outRatios.clear();
    std::vector<Vector3> route;
    if (!BuildStageProgressRoute(route) || route.size() < 3) {
        return;
    }

    const std::size_t segmentCount = route.size() - 1;
    std::vector<float> lengths(segmentCount, 0.0f);
    float total = 0.0f;
    for (std::size_t index = 0; index < segmentCount; ++index) {
        Vector3 delta = route[index + 1] - route[index];
        delta.y = 0.0f;
        lengths[index] = delta.Length();
        total += lengths[index];
    }
    if (total <= 0.0001f) {
        return;
    }

    float passed = 0.0f;
    for (std::size_t index = 0; index + 1 < segmentCount; ++index) {
        passed += lengths[index];
        outRatios.push_back(std::clamp(passed / total, 0.0f, 1.0f));
    }
}

// -----------------------------
//  進捗バーの値を更新する。表示がガタつかないよう、目標へ少しずつ寄せる。
// -----------------------------
void GameScene::UpdateStageProgress(float deltaSeconds)
{
    m_stageProgressTarget01 = (m_gameState == GameState::Clear)
        ? 1.0f : ComputeStageProgressTarget();

    const float rate = std::clamp(deltaSeconds * 6.0f, 0.0f, 1.0f);
    m_stageProgress01 += (m_stageProgressTarget01 - m_stageProgress01) * rate;
    m_stageProgress01 = std::clamp(m_stageProgress01, 0.0f, 1.0f);
}


// -----------------------------
//  ゲームモード(難易度)ごとに、どのヒントを出すかの表。
//  ここ1か所を直せば出し分けが変わる。仕様: docs/ゲームモード_仕様.md
//
//                     初心者  中級者  上級者
//   行動誘導の矢印      ○      ×      ×
//   操作の札            ○      ×      ×
//   ステージのテキスト  ○      ○      ×
//   カメラ演出          ○      ○      ×
// -----------------------------
bool GameScene::IsHintEnabled(HintKind kind) const
{
    const GameDifficulty difficulty = GameSettings::GetInstance().GetDifficulty();
    if (difficulty == GameDifficulty::Beginner) {
        return true;
    }
    if (difficulty == GameDifficulty::Expert) {
        return false;
    }
    // 中級者: 矢印と操作の札だけ消す(ステージの説明と見せ場は残す)。
    return (kind == HintKind::StageText) || (kind == HintKind::CameraCue);
}


bool GameScene::DoesCurrentStageUseTimeLimit() const
{
    return m_stageTimerEnabled && !IsFreeBuildStage();
}

const char* GameScene::GetCurrentStageDebugName() const
{
    return GetStageDebugName(m_currentStageId);
}
