// -----------------------------
//  GameScene の中心部分。Scene の初期化・毎フレームの更新・後片付けと、
//  デバッグ設定の読み書き、ステージを構成する GameObject の生成をまとめる。
//  他の部分は GameScene*.cpp に分けてある(分け方は docs/GameScene_ファイル分け.md)。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/FrameProfiler.h"

using namespace GameSceneInternal;


// -----------------------------
//  デストラクタ。m_editor(StageEditorController)の完全型がここで見える。
// -----------------------------
GameScene::~GameScene() = default;

// -----------------------------
//  本編用Sceneの初期化入口。
// -----------------------------
void GameScene::OnInit()
{
    m_currentStageId = StageSelection::GetSelectedStageId();
    m_isStageEditerRuntime = StageSelection::IsStageEditerRuntime();
    m_isStageEditorEditor = StageSelection::IsStageEditorEditor();
    // ロードが終わってステージに入る時は、真っ黒からフェードインする(エディタで開いた時も)。
    m_screenFadeAlpha = 1.0f;
    m_screenFadingOut = false;
    m_clearActionPending = false;
    const bool continuedFromClear = StageSelection::ConsumeContinuedFromClear();
#if GAME_ENABLE_DEBUG_UI
    // DebugStage.txt でのステージ上書き(自走検証)。読むレイアウトファイルも変わるので最初に決める。
    // クリア画面の「次のステージへ」で始まった時は上書きしない(続けて進む流れを確かめるため)。
    // エディタの Play から「次のステージへ」で開き直した時も同じ。
    if (!continuedFromClear && !StageSelection::IsEditorChainPlayPending()) {
        ApplyDebugStageOverrideIfPresent();
    }
#else
    (void)continuedFromClear;
#endif
    RequestClearScreenGlyphs();
    m_stageLayoutFileName = m_isStageEditerRuntime && !StageSelection::GetRuntimeStageLayoutFileName().empty()
        ? StageSelection::GetRuntimeStageLayoutFileName()
        : GetStageProfile(m_currentStageId).layoutFile;
    m_applyToStageConfirmOpen = false;
    m_applyStageLayoutSelected = true;
    m_stageEditerRuntimeMessage.clear();
    m_pendingStageEditerAutoStopForDebug = m_isStageEditerRuntime && IsEnvironmentFlagEnabled(kStageEditerAutoStopEnvVar);
    m_stageEditerAutoStopFrameCount = 0;
    m_pendingStageEditerAutoApplyDialogForDebug = m_isStageEditerRuntime && IsEnvironmentFlagEnabled(kStageEditerAutoApplyDialogEnvVar);
    m_stageEditerAutoApplyDialogFrameCount = 0;

    // 本番ステージか、自動テスト用の旧レイアウトかを決める(スポーン/ゴールもそれに合わせる)。
    m_useLegacyTestStage = false;
#if GAME_ENABLE_DEBUG_UI
    if (!m_isStageEditerRuntime
        && (IsEnvironmentFlagEnabled("TPS_ENABLE_DEBUG_SCRIPT") || IsEnvironmentFlagEnabled("TPS_ENABLE_EDITOR_SCRIPT"))
        && !IsEnvironmentFlagEnabled(kScriptUseStageLayoutEnvVar)) {
        m_useLegacyTestStage = true;
        m_stageLayoutFileName = PrepareTestStageLayoutFile();
    }
    // 実レイアウトを使う自走検証で TPS_SCRIPT_LAYOUT_FILE=<パス> があれば、そのファイル(と同じ名前の .objects.txt)を読む。
    // 依頼者が調整中の TutorialStageLayout*.txt ではなく、テスト用に固定した写し(tests/)で回帰テストするため。
    if (!m_isStageEditerRuntime && !m_useLegacyTestStage
        && (IsEnvironmentFlagEnabled("TPS_ENABLE_DEBUG_SCRIPT") || IsEnvironmentFlagEnabled("TPS_ENABLE_EDITOR_SCRIPT"))) {
        char layoutOverride[260]{};
        const DWORD length = GetEnvironmentVariableA("TPS_SCRIPT_LAYOUT_FILE", layoutOverride, sizeof(layoutOverride));
        if (length > 0 && length < sizeof(layoutOverride) && GetStageProfile(m_currentStageId).usesObjectsFile) {
            m_stageLayoutFileName = ExpandStageNameInPath(layoutOverride);
        }
    }
#endif
    {
        const bool prototype = GetStageProfile(m_currentStageId).usesPrototypeScript;
        m_stageSpawnPosition = m_useLegacyTestStage ? kLegacyTestSpawnPosition
            : (prototype ? kPrototypeSpawnPosition : kTutorialSpawnPosition);
        m_stageGoalPosition = m_useLegacyTestStage ? kLegacyTestGoalPosition
            : (prototype ? kPrototypeGoalPosition : kTutorialGoalPosition);
    }
    m_goalPosition = m_stageGoalPosition;
    m_goalReachRadius = m_defaultGoalReachRadius;
    m_guideWaypointIndex = 0;
    m_stageProgress01 = 0.0f;
    m_stageProgressTarget01 = 0.0f;

    GameSettings::GetInstance().Load();
    // 審査会モードは、いつも初心者(ヒントが全部出る)で始める。ふだんに遊んで保存した難易度(上級者など)を持ち込まない
    // (2026-11-10 依頼者指摘)。ファイルには書かない(設定画面で保存した時だけ書かれる)。
    if (PresentationMode::IsActive()) {
        GameSettings::GetInstance().SetDifficulty(GameDifficulty::Beginner);
    }
    LoadDebugSettings();
    NormalizeBuildingGridSettings();
    // Fortnite 寄せ(試し)の大きさは、ステージを置く前に決める(ステージの倍率がグリッドで決まるため。2026-11-22)。
    // ここではグリッドと速さの数だけ変え、キャラなどへの反映は OnInit の最後の ApplyFortniteTrial で行う。
    ApplyFortniteTrial(false);
    // 編集の形の決まり(EditPatterns.txt。docs/編集の見直し_仕様書.md §3)。
    LoadEditPatterns();

    // 根元判定のルート定義。StageEditer は有限の足場(編集不可ピース)だけを地面扱いにし、
    // 編集可能ピースが宙に浮かないようにする。通常プレイは従来どおり(グリッド層0 / isFixedGeometry)。
    // フリービルドは支えになるステージの床が無い(地面だけ)ので、エディタでも地面を支えにする
    // (エディタの Play で何も建てられなかった。2026-11-16)。自走検証の旧レイアウトは今までどおり。
    m_buildingManager.SetRootMode((m_isStageEditorEditor && !IsFreeBuildStage())
        ? BuildingManager::RootMode::StageGeometryOnly
        : BuildingManager::RootMode::GroundPlaneAndFixed);
    // 根元判定はフリービルドだけ新しい判定(線の表)。docs/第3回審査会/根元判定_設計.md §7
    ApplySupportRuleForStage();
    // 一部の塊だけ崩れる時の「見た目だけの写し」(BuildingManager には登録しない = 当たり判定・支えに入らない。2026-11-22)。
    m_buildingManager.SetCollapseGhostSpawner([this](const BuildingPiecePlacement& placement, const BuildingPieceComponent* source) -> GameObject* {
        GameObject* obj = CreateGameObject("CollapseGhost");
        if (!obj) {
            return nullptr;
        }
        auto* comp = obj->AddComponent<BuildingPieceComponent>();
        if (!comp) {
            obj->Destroy();
            return nullptr;
        }
        comp->SetPreview(false);
        comp->SetPlacement(placement);
        comp->SetColor(source ? source->GetColor() : kWallPlacedColor);
        return obj;
    });

    // 本番用Sceneに必要な最小リソースを準備する。
    CreateGroundObject();
    CreatePlayerObject();
    CreateBuildingObjects();
    CreateStageObjects();
    CreateTPSCamera();
    // objects ファイルの SPAWN の向き(度)を、スタート時のカメラの向きにする。
    if (m_stageObjectsActive && m_stageObjects.hasSpawn) {
        m_initialTpsCameraYaw = DegreesToRadians(m_stageObjects.spawnYaw);
    }

    // 画面中央の建築カーソル(照準)は、絵を読まずに線と図形で描く(DrawBuildCursor。2026-11-06)。

    // GameSceneはStageSelectSceneからのみ生成されるため、常にPlaying状態から始める。
    RestartStage();

    // BGMはSoundManager(Application直下)が管理するため、GameSceneが再生成
    // されても同じBGM_Gameが指定されていれば0秒から再生し直されない
    // (LoadingScene経由のTitle->Game遷移でBGMが途切れないことの確認になる)。
    SoundManager::PlayBGM(BgmId::Game, true);

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1でTPSCameraと切り替えられるようにする。
    CameraManager::RegisterCamera("GameDebugFreeCamera", std::make_unique<DebugFreeCamera>());
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

#if GAME_ENABLE_DEBUG_UI
    // 本番Sceneの状態確認だけを行うDebugUIを登録する。
    // StageEditerエディタモードでは、これらの大量のDebugウィンドウがエディタUIと
    // 重なって邪魔になるため登録しない(必要な情報はエディタのConsole/Inspectorで見る)。
    if (!m_isStageEditorEditor) {
        m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
            DrawDebugWindow();
            DrawPlayerInformationWindow();
            DrawBuildingDebugWindow();
            DrawCreateStageDebugWindow();
            DrawWallEditDebugWindow();
            DrawSoundDebugWindow();
            if (m_playerAnimationComponent) {
                m_playerAnimationComponent->DrawAnimationEditorWindow();
            }
            });
    }

    // AIが手動操作なしで検証できるよう、DebugScript.txtがあれば読み込んでおく。
    LoadDebugScriptIfPresent();

#if GAME_ENABLE_DEBUG_TOOLS
    // 遠隔検証サーバ(TCP)。環境変数 TPS_ENABLE_REMOTE=1 の時だけ窓口を開く。
    if (RemoteControlServer::IsEnabled()) {
        RemoteControlServer::GetInstance().Start();
        RemoteControlServer::GetInstance().SetSceneReady(true);
    }
#endif
#endif

    // StageEditer(SceneView/GameView 同時表示エディタ)モードでは、
    //  - SceneBaseの一括描画(バックバッファへのフルスクリーン描画)を止め、
    //    m_editor が SceneView / GameView の2つのRenderTargetへ描き分ける。
    //  - 起動直後は Play していない状態(GameObject更新を凍結)から始める。
    // 審査会パネル(F2)の道具は、エディタでも使う(2026-12-01 依頼者「エディタにも全部の機能を」)。
    PresentationMode::SetEditorTools(m_isStageEditorEditor);
    if (m_isStageEditorEditor) {
        m_editor = std::make_unique<StageEditorController>(*this);
        SetGameObjectDrawEnabled(false);
        SetGameObjectUpdateEnabled(false);
        // ライブ建築用の縦グリッド表示はエディタのSceneViewでは邪魔なので隠す。
        m_isBuildGridVisible = false;
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetVisible(false);
        }
    }

#if GAME_ENABLE_DEBUG_UI
    // 審査会モード: ゲーム中はデバッグ用の窓を出さない(審査会パネルだけ)。
    // パネルの「エディタで開く」でエディタに入った時は、ふだんのエディタと同じに出す。
    if (PresentationMode::IsActive()) {
        DebugUI::SetAllVisible(m_isStageEditorEditor);
    }
#endif

#if GAME_ENABLE_DEBUG_UI
    // F13: エディタ自走検証スクリプト(TPS_ENABLE_EDITOR_SCRIPT=1 の時だけ)。
    LoadEditorScriptIfPresent();
#endif

    // Fortnite 寄せ(試し)がオンなら、このステージにも当てる(フリービルド・チュートリアル・ステージ1。起動の間だけ覚えている)。
    ApplyFortniteTrial();

    // 未保存の判定の基準。エディタ用の初期設定(グリッドを隠す等)が済んだ後の値を控える。
    CaptureSavedDebugSettings();
}

// -----------------------------
//  Debug調整値の保存・読込処理をまとめる。
// -----------------------------
#pragma region DebugSettings

// -----------------------------
//  ImGuiで調整した値をファイルから読み込む。
// -----------------------------
bool GameScene::LoadDebugSettings()
{
    std::ifstream file(kDebugSettingsFileName);
    if (!file) {
        return false;
    }

    std::string key;
    float value = 0.0f;
    while (file >> key >> value) {
        // Fortnite 寄せ(試し)と歩き・走りのアニメの見た目(2026-11-18。GameSceneFortniteTrial.cpp)。
        if (LoadFortniteTrialSetting(key, value)) {
            continue;
        }
        if (key == "TPSCameraDistance") {
            m_tpsCameraDistance = std::clamp(value, 60.0f, 500.0f);
        }
        else if (key == "TPSCameraTargetHeight") {
            m_tpsCameraTargetHeight = std::clamp(value, 10.0f, 160.0f);
        }
        else if (key == "TPSMouseSensitivity") {
            m_tpsMouseSensitivity = std::clamp(value, 0.0001f, 0.02f);
        }
        else if (key == "PlayerMoveSpeed") {
            m_playerMoveSpeed = std::clamp(value, 1.0f, 600.0f);
        }
        else if (key == "PlayerSprintSpeed") {
            m_playerSprintSpeed = std::clamp(value, 1.0f, 900.0f);
        }
        else if (key == "PlayerSideSpeedScale") {
            m_playerSideSpeedScale = std::clamp(value, 0.1f, 1.0f);
        }
        else if (key == "PlayerBackSpeedScale") {
            m_playerBackSpeedScale = std::clamp(value, 0.1f, 1.0f);
        }
        else if (key == "PlayerWalkStopSeconds") {
            m_playerWalkStopSeconds = std::clamp(value, 0.0f, 0.3f);
        }
        else if (key == "PlayerDashStopSeconds") {
            m_playerDashStopSeconds = std::clamp(value, 0.0f, 0.3f);
        }
        else if (key == "PlayerDashRampSeconds") {
            m_playerDashRampSeconds = std::clamp(value, 0.0f, 1.0f);
        }
        else if (key == "PlayerJumpPower") {
            m_playerJumpPower = std::clamp(value, 0.0f, 1200.0f);
        }
        else if (key == "PlayerGravity") {
            m_playerGravity = std::clamp(value, 0.0f, 2400.0f);
        }
        else if (key == "DashBobDegrees") {
            m_dashBobDegrees = std::clamp(value, 0.0f, 3.0f);
        }
        else if (key == "DashBobBlendSeconds") {
            m_dashBobBlendSeconds = std::clamp(value, 0.01f, 1.0f);
        }
        else if (key == "DashFovScale") {
            m_dashFovScale = std::clamp(value, 1.0f, 1.5f);
        }
        else if (key == "DashFovSeconds") {
            m_dashFovSeconds = std::clamp(value, 0.01f, 1.5f);
        }
        else if (key == "BuildHoldPlaceSeconds") {
            m_buildHoldPlaceSeconds = std::clamp(value, 0.05f, 0.5f);
        }
        else if (key == "FlipPresent") {
            m_flipPresent = value != 0.0f;   // 画面の出し方(起動した時に FramePacing が読む。ここは Inspector の表示と保存用)
        }
        else if (key == "UiScale") {
            m_uiScale = std::clamp(value, ImGuiSystem::kUiScaleMin, ImGuiSystem::kUiScaleMax);
            ImGuiSystem::SetUiScale(m_uiScale);
        }
        else if (key == "PlayerYawFollowDeadzoneDegrees") {
            m_playerYawFollowDeadzoneDegrees = std::clamp(value, 0.0f, 180.0f);
        }
        else if (key == "PlayerYawFollowTurnSpeedDegrees") {
            m_playerYawFollowTurnSpeedDegrees = std::clamp(value, 1.0f, 3600.0f);
        }
        else if (key == "PlayerCollisionRadius") {
            m_playerCollisionRadius = std::clamp(value, 1.0f, 120.0f);
        }
        else if (key == "PlayerCollisionHeight") {
            m_playerCollisionHeight = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "PlayerLegRadius") {
            m_playerLegRadius = std::clamp(value, 1.0f, 120.0f);
        }
        else if (key == "PlayerLegHeight") {
            m_playerLegHeight = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "PlayerHeadRadius") {
            m_playerHeadRadius = std::clamp(value, 1.0f, 60.0f);
        }
        else if (key == "PlayerHeadTopHeight") {
            m_playerHeadTopHeight = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "PlayerCollisionVisible") {
            m_showPlayerCollision = value != 0.0f;
        }
        else if (key == "PlayerFootSupportMargin") {
            m_playerFootSupportMargin = std::clamp(value, 0.0f, 120.0f);
        }
        else if (key == "PlayerStairsStepUpHeight") {
            m_playerStairsStepUpHeight = std::clamp(value, 0.0f, 90.0f);
        }
        else if (key == "PlayerSupportCircleVisible") {
            m_showPlayerSupportCircle = value != 0.0f;
        }
        else if (key == "PlayerHeadCircleVisible") {
            m_showPlayerHeadCircle = value != 0.0f;
        }
        else if (key == "PlayerVisualHeightLineVisible") {
            m_showPlayerVisualHeightLine = value != 0.0f;
        }
        else if (key == "PlayerStepLineVisible") {
            m_showPlayerStepLine = value != 0.0f;
        }
        else if (key == "BuildGridVisible") {
            m_isBuildGridVisible = value != 0.0f;
        }
        else if (key == "GridSize") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "BuildGridSpacing") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallThickness") {
            m_wallThickness = std::clamp(value, kMinimumPieceThickness, kMaximumPieceThickness);
        }
        else if (key == "FloorThickness") {
            m_floorThickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
        }
        else if (key == "StairsThickness") {
            m_stairsThickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
        }
        else if (key == "PlainThickness") {
            // 旧設定との互換。個別キーが後ろにあればそちらで上書きされる。
            const float thickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
            m_floorThickness = thickness;
            m_stairsThickness = thickness;
        }
        else if (key == "BuildDistance") {
            m_buildDistance = std::clamp(value, 40.0f, 900.0f);
        }
        else if (key == "BuildMaxDistance") {
            m_buildMaxDistance = std::clamp(value, 80.0f, 1200.0f);
        }
        else if (key == "EditDistance") {
            m_editDistance = std::clamp(value, 1.0f, 900.0f);
        }
        else if (key == "TimeLimit") {
            m_stageTimeLimitSeconds = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "TimerEnabled") {
            m_stageTimerEnabled = value != 0.0f;
        }
        else if (key == "ShadowEnabled") {
            ShadowMap::GetSettings().enabled = value != 0.0f;
        }
        else if (key == "ShadowMapSize") {
            int size = static_cast<int>(std::lround(value));
            if (size >= 3072) size = 4096;
            else if (size >= 1536) size = 2048;
            else size = 1024;
            ShadowMap::GetSettings().mapSize = size;
        }
        else if (key == "ShadowHalfExtent") {
            ShadowMap::GetSettings().halfExtent = std::clamp(value, 100.0f, 5000.0f);
        }
        else if (key == "ShadowDepthBias") {
            ShadowMap::GetSettings().depthBias = std::clamp(value, 0.0f, 0.05f);
        }
        else if (key == "ShadowSlopeBias") {
            ShadowMap::GetSettings().slopeBias = std::clamp(value, 0.0f, 20.0f);
        }
        else if (key == "ShadowNormalOffset") {
            ShadowMap::GetSettings().normalOffset = std::clamp(value, 0.0f, 20.0f);
        }
        else if (key == "ShadowStrength") {
            ShadowMap::GetSettings().strength = std::clamp(value, 0.0f, 1.0f);
        }
        else if (key == "ShadowEdgeFade") {
            ShadowMap::GetSettings().edgeFade = std::clamp(value, 0.0f, 1.0f);
        }
        else if (key == "LifeStock") {
            m_lifeStock = std::clamp(static_cast<int>(std::lround(value)), 1, kMaxLifeStock);
            m_livesRemaining = m_lifeStock;
        }
        else if (key == "DeathHopStyle") {
            m_deathHopStyle = std::clamp(static_cast<int>(std::lround(value)), 0, 2);
        }
        else if (key == "EditorAutoPauseOnEdit") {
            m_editorAutoPauseOnEdit = value != 0.0f;
        }
        else if (key == "CameraCueEnabled") { m_cameraCueEnabled = value != 0.0f; }
        else if (key == "CameraCueLockInput") { m_cameraCueLockInput = value != 0.0f; }
        else if (key == "CameraCueTriggerMinX") { m_cameraCueTriggerMin.x = value; }
        else if (key == "CameraCueTriggerMinY") { m_cameraCueTriggerMin.y = value; }
        else if (key == "CameraCueTriggerMinZ") { m_cameraCueTriggerMin.z = value; }
        else if (key == "CameraCueTriggerMaxX") { m_cameraCueTriggerMax.x = value; }
        else if (key == "CameraCueTriggerMaxY") { m_cameraCueTriggerMax.y = value; }
        else if (key == "CameraCueTriggerMaxZ") { m_cameraCueTriggerMax.z = value; }
        else if (key == "CameraCueLookX") { m_cameraCueLookTarget.x = value; }
        else if (key == "CameraCueLookY") { m_cameraCueLookTarget.y = value; }
        else if (key == "CameraCueLookZ") { m_cameraCueLookTarget.z = value; }
        else if (key == "CameraCueTurnSeconds") { m_cameraCueTurnSeconds = std::clamp(value, 0.05f, 5.0f); }
        else if (key == "CameraCueHoldSeconds") { m_cameraCueHoldSeconds = std::clamp(value, 0.0f, 10.0f); }
        else if (key == "CameraCueReturnSeconds") { m_cameraCueReturnSeconds = std::clamp(value, 0.05f, 5.0f); }
        else if (key == "WallSizeX") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeY") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeZ") {
            m_wallThickness = std::clamp(value, kMinimumPieceThickness, kMaximumPieceThickness);
        }
    }

    NormalizeBuildingGridSettings();
    NormalizePlayerBodyShape();
    return true;
}

// -----------------------------
//  ImGuiで調整した値をファイルへ保存する。
// -----------------------------
bool GameScene::SaveDebugSettings() const
{
    const std::string text = BuildDebugSettingsText();
    // テストごとに書き出し先を分けている時(TPS_OUTPUT_DIR)は、そこへ書く(同時に流している別のテストの設定を変えないように)。
    std::ofstream file(DebugOutput::IsRedirected() ? DebugOutput::Path(kDebugSettingsFileName) : std::string(kDebugSettingsFileName));
    if (!file) {
        return false;
    }
    file << text;
    m_savedDebugSettingsText = text;
    m_hasSavedDebugSettingsText = true;
    return true;
}

// -----------------------------
//  保存した時の値を控える(未保存の判定の基準)。
// -----------------------------
void GameScene::CaptureSavedDebugSettings() const
{
    m_savedDebugSettingsText = BuildDebugSettingsText();
    m_hasSavedDebugSettingsText = true;
}

bool GameScene::HasUnsavedDebugSettings() const
{
    return m_hasSavedDebugSettingsText && BuildDebugSettingsText() != m_savedDebugSettingsText;
}

// -----------------------------
//  保存した時から変わった設定値を「名前: 前 -> 今」の形で返す。
// -----------------------------
std::vector<std::string> GameScene::GetUnsavedDebugSettingLines() const
{
    std::vector<std::string> lines;
    if (!m_hasSavedDebugSettingsText) {
        return lines;
    }
    const auto toMap = [](const std::string& text) {
        std::vector<std::pair<std::string, std::string>> entries;
        std::istringstream stream(text);
        std::string line;
        while (std::getline(stream, line)) {
            const std::size_t space = line.find(' ');
            if (space != std::string::npos) {
                entries.emplace_back(line.substr(0, space), line.substr(space + 1));
            }
        }
        return entries;
    };
    // ファイルのキー → 変える欄の場所と名前(Inspector と同じ名前。2026-11-16 依頼者「Inspector の名前を出す」)。
    // エディタの Inspector に無い物は、ゲームの窓の名前で出す。空の名前は同じ値の別名なので出さない。
    struct SettingLabel { const char* key; const char8_t* label; };
    static constexpr SettingLabel kLabels[] = {
        { "TPSCameraDistance", u8"Player > Camera > Camera Distance" },
        { "TPSCameraTargetHeight", u8"Player > Camera > Camera Height" },
        { "TPSMouseSensitivity", u8"Player > Camera > Mouse Sensitivity" },
        { "DashBobDegrees", u8"Player > Camera > Dash Bob (deg)" },
        { "DashBobBlendSeconds", u8"Player > Camera > Dash Bob Blend (s)" },
        { "DashFovScale", u8"Player > Camera > Dash FOV Scale" },
        { "DashFovSeconds", u8"Player > Camera > Dash FOV Seconds" },
        { "BuildHoldPlaceSeconds", u8"Player > Build > Hold Place (s)" },
        { "FlipPresent", u8"Player > Display > 新しい画面の出し方(フリップ。起動し直しで効く)" },
        { "UiScale", u8"Player > Display > UIの大きさ" },
        { "FortniteTrialSizeAndSpeed", u8"Player > Fortnite 寄せ(試し) > 大きさと速さ(フリービルド・チュートリアル・ステージ1)" },
        { "FortniteTrialGrid", u8"Player > Fortnite 寄せ(試し) > グリッド" },
        { "FortniteTrialWalkCells", u8"Player > Fortnite 寄せ(試し) > 歩き(マス/秒)" },
        { "FortniteTrialDashCells", u8"Player > Fortnite 寄せ(試し) > ダッシュ(マス/秒)" },
        { "FortniteTrialWallHeight", u8"Player > Fortnite 寄せ(試し) > 壁の高さ(幅に対する割合)" },
        { "FortniteTrialFloorAhead", u8"Player > Fortnite 寄せ(試し) > 床を1マス先に出す" },
        { "FortniteTrialPadPlace", u8"Player > Fortnite 寄せ(試し) > コントローラー: 建築中に別の種類を押したら、すぐ置く" },
        { "AnimMatchSpeed", u8"Player > Fortnite 寄せ(試し) > 足の運びを動く速さに合わせる" },
        { "AnimMoveClipSet", u8"Player > Fortnite 寄せ(試し) > 移動のアニメ(0 Mixamo 小走り / 1 Mixamo 歩き / 2 UE)" },
        { "AnimWalkLean", u8"Player > Fortnite 寄せ(試し) > 前のめり ふだん(度)" },
        { "AnimDashLean", u8"Player > Fortnite 寄せ(試し) > 前のめり 走り(度)" },
        { "AnimWalkSwing", u8"Player > Fortnite 寄せ(試し) > 肩の振り ふだん" },
        { "AnimDashSwing", u8"Player > Fortnite 寄せ(試し) > 肩の振り 走り" },
        { "AnimBackLean", u8"Player > Fortnite 寄せ(試し) > 前のめり 後ろ(度)" },
        { "AnimBackSwing", u8"Player > Fortnite 寄せ(試し) > 肩の振り 後ろ" },
        { "AnimWalkElbowSwing", u8"Player > Fortnite 寄せ(試し) > 肘の振り ふだん" },
        { "AnimDashElbowSwing", u8"Player > Fortnite 寄せ(試し) > 肘の振り 走り" },
        { "AnimBackElbowSwing", u8"Player > Fortnite 寄せ(試し) > 肘の振り 後ろ" },
        { "PlayerMoveSpeed", u8"Player > Movement > Move Speed" },
        { "PlayerSprintSpeed", u8"Player > Movement > Sprint Speed" },
        { "PlayerSideSpeedScale", u8"Player > Movement > Side Speed Scale" },
        { "PlayerBackSpeedScale", u8"Player > Movement > Back Speed Scale" },
        { "PlayerWalkStopSeconds", u8"Player > Movement > Walk Stop Seconds" },
        { "PlayerDashStopSeconds", u8"Player > Movement > Dash Stop Seconds" },
        { "PlayerDashRampSeconds", u8"Player > Movement > Dash Ramp Seconds" },
        { "PlayerYawFollowDeadzoneDegrees", u8"Player > Movement > Yaw Follow Deadzone" },
        { "PlayerYawFollowTurnSpeedDegrees", u8"Player > Movement > Yaw Follow Turn Speed" },
        { "PlayerJumpPower", u8"Player > Jump > Jump Power" },
        { "PlayerGravity", u8"Player > Jump > Gravity" },
        { "PlayerLegRadius", u8"Player > Collision > Leg Radius" },
        { "PlayerLegHeight", u8"Player > Collision > Leg Top" },
        { "PlayerCollisionRadius", u8"Player > Collision > Torso Radius" },
        { "PlayerCollisionHeight", u8"Player > Collision > Torso Top" },
        { "PlayerHeadRadius", u8"Player > Collision > Head Radius" },
        { "PlayerHeadTopHeight", u8"Player > Collision > Head Top" },
        { "PlayerFootSupportMargin", u8"Player > Collision > Foot Support Margin" },
        { "PlayerStairsStepUpHeight", u8"Player > Collision > Stairs Step Up Height" },
        { "PlayerCollisionVisible", u8"Player > Collision > Collision Visible" },
        { "PlayerSupportCircleVisible", u8"Player > Collision > Foot Support Circle Visible" },
        { "PlayerHeadCircleVisible", u8"Player > Collision > Head Circle Visible" },
        { "PlayerVisualHeightLineVisible", u8"Player > Collision > Visual Height Line Visible" },
        { "PlayerStepLineVisible", u8"Player > Collision > Ground / Step Line Visible" },
        { "TimerEnabled", u8"StageManager > Timer > タイマーを使う" },
        { "TimeLimit", u8"StageManager > Timer > Time Limit (s)" },
        { "CameraCueEnabled", u8"StageManager > カメラ演出 > ギミックフォーカスカメラを使う" },
        { "LifeStock", u8"StageManager > Lives > Life Stock" },
        { "DeathHopStyle", u8"StageManager > Lives > やられた時の形" },
        { "EditorAutoPauseOnEdit", u8"Pause の確認の窓 > 今後、編集操作をしたら自動で Pause する" },
        { "BuildGridVisible", u8"ゲームの「建築」の窓 > グリッド表示" },
        { "GridSize", u8"ゲームの「建築」の窓 > グリッドサイズ" },
        { "WallThickness", u8"ゲームの「建築」の窓 > 壁の厚さ" },
        { "FloorThickness", u8"ゲームの「建築」の窓 > 床の厚さ" },
        { "PlainThickness", u8"" },
        { "StairsThickness", u8"ゲームの「建築」の窓 > 階段の厚さ" },
        { "BuildDistance", u8"ゲームの「建築」の窓 > 建築距離" },
        { "BuildMaxDistance", u8"ゲームの「建築」の窓 > 最大距離" },
        { "EditDistance", u8"ゲームの「建築」の窓 > 編集距離" },
        { "ShadowEnabled", u8"ゲームの「ゲームシーン」の窓 > Shadow > Enabled" },
        { "ShadowMapSize", u8"ゲームの「ゲームシーン」の窓 > Shadow > Map Size" },
        { "ShadowHalfExtent", u8"ゲームの「ゲームシーン」の窓 > Shadow > Half Extent" },
        { "ShadowDepthBias", u8"ゲームの「ゲームシーン」の窓 > Shadow > Depth Bias" },
        { "ShadowSlopeBias", u8"ゲームの「ゲームシーン」の窓 > Shadow > Slope Bias" },
        { "ShadowNormalOffset", u8"ゲームの「ゲームシーン」の窓 > Shadow > Normal Offset" },
        { "ShadowStrength", u8"ゲームの「ゲームシーン」の窓 > Shadow > Strength" },
        { "ShadowEdgeFade", u8"ゲームの「ゲームシーン」の窓 > Shadow > Edge Fade" },
        { "CameraCueLockInput", u8"ゲームの「CreateStage」の窓 > Camera Cue > Lock Input" },
        { "CameraCueTriggerMinX", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Min (X)" },
        { "CameraCueTriggerMinY", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Min (Y)" },
        { "CameraCueTriggerMinZ", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Min (Z)" },
        { "CameraCueTriggerMaxX", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Max (X)" },
        { "CameraCueTriggerMaxY", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Max (Y)" },
        { "CameraCueTriggerMaxZ", u8"ゲームの「CreateStage」の窓 > Camera Cue > Trigger Max (Z)" },
        { "CameraCueLookX", u8"ゲームの「CreateStage」の窓 > Camera Cue > Look Target (X)" },
        { "CameraCueLookY", u8"ゲームの「CreateStage」の窓 > Camera Cue > Look Target (Y)" },
        { "CameraCueLookZ", u8"ゲームの「CreateStage」の窓 > Camera Cue > Look Target (Z)" },
        { "CameraCueTurnSeconds", u8"ゲームの「CreateStage」の窓 > Camera Cue > Turn (s)" },
        { "CameraCueHoldSeconds", u8"ゲームの「CreateStage」の窓 > Camera Cue > Hold (s)" },
        { "CameraCueReturnSeconds", u8"ゲームの「CreateStage」の窓 > Camera Cue > Return (s)" },
    };

    const auto saved = toMap(m_savedDebugSettingsText);
    const auto now = toMap(BuildDebugSettingsText());
    for (const auto& entry : now) {
        const auto it = std::find_if(saved.begin(), saved.end(),
            [&](const std::pair<std::string, std::string>& s) { return s.first == entry.first; });
        const std::string before = (it != saved.end()) ? it->second : "-";
        if (before == entry.second) {
            continue;
        }
        // 名前の無いキー(表に足し忘れた物)はキーのまま出す。
        std::string label = entry.first;
        bool skip = false;
        for (const SettingLabel& l : kLabels) {
            if (entry.first == l.key) {
                label = reinterpret_cast<const char*>(l.label);
                skip = label.empty();
                break;
            }
        }
        if (!skip) {
            lines.push_back(label + ": " + before + " -> " + entry.second);
        }
    }
    return lines;
}

// -----------------------------
//  保存する設定値をファイルと同じ形の文字列にする。
// -----------------------------
std::string GameScene::BuildDebugSettingsText() const
{
    std::ostringstream file;
    file << "TPSCameraDistance " << m_tpsCameraDistance << '\n';
    file << "TPSCameraTargetHeight " << m_tpsCameraTargetHeight << '\n';
    file << "TPSMouseSensitivity " << m_tpsMouseSensitivity << '\n';
    file << "DashBobDegrees " << m_dashBobDegrees << '\n';
    file << "DashBobBlendSeconds " << m_dashBobBlendSeconds << '\n';
    file << "BuildHoldPlaceSeconds " << m_buildHoldPlaceSeconds << '\n';
    file << "DashFovScale " << m_dashFovScale << '\n';
    file << "DashFovSeconds " << m_dashFovSeconds << '\n';
    file << "FlipPresent " << (m_flipPresent ? 1 : 0) << '\n';
    file << "UiScale " << m_uiScale << '\n';
    AppendFortniteTrialSettingsText(file);
    // Fortnite 寄せ(試し)を当てている間は、元の値を書く(試しの値を保存しない)。
    file << "PlayerMoveSpeed " << (m_fortniteTrialApplied ? m_trialBaseMoveSpeed : m_playerMoveSpeed) << '\n';
    file << "PlayerSprintSpeed " << (m_fortniteTrialApplied ? m_trialBaseSprintSpeed : m_playerSprintSpeed) << '\n';
    file << "PlayerSideSpeedScale " << m_playerSideSpeedScale << '\n';
    file << "PlayerBackSpeedScale " << m_playerBackSpeedScale << '\n';
    file << "PlayerWalkStopSeconds " << m_playerWalkStopSeconds << '\n';
    file << "PlayerDashStopSeconds " << m_playerDashStopSeconds << '\n';
    file << "PlayerDashRampSeconds " << m_playerDashRampSeconds << '\n';
    file << "PlayerJumpPower " << m_playerJumpPower << '\n';
    file << "PlayerGravity " << m_playerGravity << '\n';
    file << "PlayerYawFollowDeadzoneDegrees " << m_playerYawFollowDeadzoneDegrees << '\n';
    file << "PlayerYawFollowTurnSpeedDegrees " << m_playerYawFollowTurnSpeedDegrees << '\n';
    file << "PlayerCollisionRadius " << m_playerCollisionRadius << '\n';
    file << "PlayerCollisionHeight " << m_playerCollisionHeight << '\n';
    file << "PlayerLegRadius " << m_playerLegRadius << '\n';
    file << "PlayerLegHeight " << m_playerLegHeight << '\n';
    file << "PlayerHeadRadius " << m_playerHeadRadius << '\n';
    file << "PlayerHeadTopHeight " << m_playerHeadTopHeight << '\n';
    file << "PlayerCollisionVisible " << (m_showPlayerCollision ? 1 : 0) << '\n';
    file << "PlayerFootSupportMargin " << m_playerFootSupportMargin << '\n';
    file << "PlayerStairsStepUpHeight " << m_playerStairsStepUpHeight << '\n';
    file << "PlayerSupportCircleVisible " << (m_showPlayerSupportCircle ? 1 : 0) << '\n';
    file << "PlayerHeadCircleVisible " << (m_showPlayerHeadCircle ? 1 : 0) << '\n';
    file << "PlayerVisualHeightLineVisible " << (m_showPlayerVisualHeightLine ? 1 : 0) << '\n';
    file << "PlayerStepLineVisible " << (m_showPlayerStepLine ? 1 : 0) << '\n';
    file << "BuildGridVisible " << (m_isBuildGridVisible ? 1 : 0) << '\n';
    file << "GridSize " << (m_fortniteTrialApplied ? m_trialBaseGridSize : m_buildGridSpacing) << '\n';
    file << "WallThickness " << m_wallThickness << '\n';
    file << "PlainThickness " << m_floorThickness << '\n';
    file << "FloorThickness " << m_floorThickness << '\n';
    file << "StairsThickness " << m_stairsThickness << '\n';
    file << "BuildDistance " << m_buildDistance << '\n';
    file << "BuildMaxDistance " << m_buildMaxDistance << '\n';
    file << "EditDistance " << m_editDistance << '\n';
    file << "TimeLimit " << m_stageTimeLimitSeconds << '\n';
    file << "TimerEnabled " << (m_stageTimerEnabled ? 1 : 0) << '\n';
    {
        const auto& shadow = ShadowMap::GetSettings();
        file << "ShadowEnabled " << (shadow.enabled ? 1 : 0) << '\n';
        file << "ShadowMapSize " << shadow.mapSize << '\n';
        file << "ShadowHalfExtent " << shadow.halfExtent << '\n';
        file << "ShadowDepthBias " << shadow.depthBias << '\n';
        file << "ShadowSlopeBias " << shadow.slopeBias << '\n';
        file << "ShadowNormalOffset " << shadow.normalOffset << '\n';
        file << "ShadowStrength " << shadow.strength << '\n';
        file << "ShadowEdgeFade " << shadow.edgeFade << '\n';
    }
    file << "LifeStock " << m_lifeStock << '\n';
    // やられた時の ② の形(0 跳ねて落ちる / 1 その場で点滅 / 2 低く短く)。11/09 から Apply To Stage で保存する。
    file << "DeathHopStyle " << m_deathHopStyle << '\n';
    file << "EditorAutoPauseOnEdit " << (m_editorAutoPauseOnEdit ? 1 : 0) << '\n';
    file << "CameraCueEnabled " << (m_cameraCueEnabled ? 1 : 0) << '\n';
    file << "CameraCueLockInput " << (m_cameraCueLockInput ? 1 : 0) << '\n';
    file << "CameraCueTriggerMinX " << m_cameraCueTriggerMin.x << '\n';
    file << "CameraCueTriggerMinY " << m_cameraCueTriggerMin.y << '\n';
    file << "CameraCueTriggerMinZ " << m_cameraCueTriggerMin.z << '\n';
    file << "CameraCueTriggerMaxX " << m_cameraCueTriggerMax.x << '\n';
    file << "CameraCueTriggerMaxY " << m_cameraCueTriggerMax.y << '\n';
    file << "CameraCueTriggerMaxZ " << m_cameraCueTriggerMax.z << '\n';
    file << "CameraCueLookX " << m_cameraCueLookTarget.x << '\n';
    file << "CameraCueLookY " << m_cameraCueLookTarget.y << '\n';
    file << "CameraCueLookZ " << m_cameraCueLookTarget.z << '\n';
    file << "CameraCueTurnSeconds " << m_cameraCueTurnSeconds << '\n';
    file << "CameraCueHoldSeconds " << m_cameraCueHoldSeconds << '\n';
    file << "CameraCueReturnSeconds " << m_cameraCueReturnSeconds << '\n';
    return file.str();
}

void GameScene::ApplyDebugSettings()
{
    NormalizeBuildingGridSettings();
    // グリッド・壁の高さが変わって倍率が変わったら、ステージもその場で合わせる(2026-11-22)。
    RebuildStageForScale();

    if (m_tpsCamera) {
        auto& settings = GameSettings::GetInstance();
        m_tpsMouseSensitivity = (settings.GetMouseSensitivityXScale() + settings.GetMouseSensitivityYScale()) * 0.5f;
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(settings.GetMouseSensitivityXScale(), settings.GetMouseSensitivityYScale());
    }
    ApplyPlayerDebugParameters();
    if (m_buildGridRenderComponent) {
        m_buildGridRenderComponent->SetSpacing(m_buildGridSpacing);
        m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        m_buildGridRenderComponent->SetVerticalCellCount(kBuildGridVerticalCellCount);
    }
    if (m_wallPreviewComponent) {
        m_wallPreviewComponent->SetSize(m_wallSize);
    }
    RefreshPlacedWallsForGridSettings();
    RefreshWallPreview();
}

#pragma endregion

// -----------------------------
//  Init処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

// -----------------------------
//  地面用GameObjectを作成する。
// -----------------------------
void GameScene::CreateGroundObject()
{
    // Playerが乗る地面をGameObjectとして生成する。
    m_groundObject = CreateGameObject("Ground");
    if (!m_groundObject) {
        return;
    }

    // 本番ステージは広いので、地面(接地判定の範囲も兼ねる)をステージ全体へ広げる。
    const bool useStageGround = !IsFreeBuildStage() && !m_useLegacyTestStage;
    const bool prototypeGround = GetStageProfile(m_currentStageId).usesPrototypeScript;
    m_groundObject->GetTransform().SetPosition(!useStageGround ? kGroundInitialPosition
        : (prototypeGround ? kPrototypeGroundPosition : kTutorialGroundPosition));

    m_groundRenderComponent = m_groundObject->AddComponent<GroundRenderComponent>();
    if (!m_groundRenderComponent) {
        return;
    }

    m_groundRenderComponent->SetSize(IsFreeBuildStage() ? kFreeBuildGroundSize
        : (!useStageGround ? kGroundInitialSize : (prototypeGround ? kPrototypeGroundSize : kTutorialGroundSize)));
    m_groundRenderComponent->SetColor(kGroundInitialColor);

    // チュートリアルとステージ1 は雲の上に浮かぶステージなので、地面を描かず雲海を見せる
    // (地面は当たり判定の範囲として残す。フリービルドなどは今までどおり)。
    const bool floatingStage = GetStageProfile(m_currentStageId).usesObjectsFile;
    m_groundRenderComponent->SetVisible(!floatingStage);
    SkyRenderer::SetCloudsEnabled(floatingStage);
}

// -----------------------------
//  Player用GameObjectを作成する。
// -----------------------------
void GameScene::CreatePlayerObject()
{
    // Playerに必要なComponent構成はPlayerFactoryへ任せ、Sceneは配置情報だけを渡す。
    PlayerCreateDesc desc;
    desc.position = m_stageSpawnPosition;
    desc.rotationDegrees = kPlayerInitialRotationDegrees;
    desc.scale = kPlayerInitialScale;
    desc.moveSpeed = m_playerMoveSpeed;
    desc.dashSpeedMultiplier = std::max(1.0f, m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
    desc.jumpVelocity = GetScaledJumpPower();
    desc.controlCameraName = "TPSCamera";
    desc.groundObject = m_groundObject;
    desc.footOffset = kPlayerFootOffset;
    desc.gravity = GetScaledGravity();
    desc.debugWindowName = "Player Information";

    const PlayerCreateResult result = PlayerFactory::Create(*this, desc);
    m_playerObject = result.gameObject;
    m_playerAnimationComponent = result.animationComponent;
    m_playerControllerComponent = result.controllerComponent;
    m_playerGroundCollisionComponent = result.groundCollisionComponent;
    m_playerTransformDebugComponent = result.transformDebugComponent;

    if (m_playerTransformDebugComponent) {
        m_playerTransformDebugComponent->SetDebugWindowEnabled(false);
        m_playerTransformDebugComponent->SetSaveFileName(kPlayerPrsSettingsFileName);
        m_playerTransformDebugComponent->LoadTransformFromFileIfExists();
    }

    // Player の姿勢は Yaw だけで表現する。Pitch/Roll は常に 0。
    // 旧 PlayerPRSSettings.txt には軸補正時代の RotationX≒90° が残っていることがあり、
    // それを読み込むとモデルが倒れるため、ここで X/Z 回転を落とす。
    if (m_playerObject) {
        Vector3 rotation = m_playerObject->GetTransform().GetRotation();
        rotation.x = 0.0f;
        rotation.z = 0.0f;
        m_playerObject->GetTransform().SetRotation(rotation);
    }
}

// -----------------------------
//  TPSCameraを作成する。
// -----------------------------
void GameScene::CreateTPSCamera()
{
    // カメラ演出(flyover / overhead)の間だけ使う演出カメラ。普段は使わない。
    auto cueCamera = std::make_unique<CueCamera>();
    m_cueCamera = cueCamera.get();
    if (!CameraManager::RegisterCamera("CueCamera", std::move(cueCamera))) {
        m_cueCamera = nullptr;
    }

    auto tpsCamera = std::make_unique<TPSCamera>();
    m_tpsCamera = tpsCamera.get();

    if (CameraManager::RegisterCamera("TPSCamera", std::move(tpsCamera)) && m_playerObject) {
        // Playerの少し上を注視し、TPSとして操作しやすい距離で追従する。
        m_tpsCamera->SetTarget(&m_playerObject->GetTransform());
        m_tpsCamera->SetDistance(m_tpsCameraDistance);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
        m_tpsCamera->SetRequiresRightMouseButton(false);
        CameraManager::SetActiveCamera("TPSCamera");
        // 初期視点向きを控える。Stop / Clear・GameOver リトライ時にここへ戻す。
        m_initialTpsCameraYaw = m_tpsCamera->GetYaw();
        m_initialTpsCameraPitch = m_tpsCamera->GetPitch();
    }
}

// -----------------------------
//  建築システム用GameObjectを作成する。
// -----------------------------
void GameScene::CreateBuildingObjects()
{
    // 建築位置を読みやすくするため、床上にグリッド線を表示する。
    m_buildGridObject = CreateGameObject("BuildGrid");
    if (m_buildGridObject) {
        m_buildGridRenderComponent = m_buildGridObject->AddComponent<BuildingGridRenderComponent>();
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetSpacing(m_buildGridSpacing);
            m_buildGridRenderComponent->SetHalfLineCount(kBuildGridHalfLineCount);
            m_buildGridRenderComponent->SetVerticalCellCount(kBuildGridVerticalCellCount);
            m_buildGridRenderComponent->SetGroundY(kBuildingGroundY);
            m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        }
    }

    // 壁配置前に置き場所を確認できるよう、配置用プレビューを常時1つだけ持つ。
    m_wallPreviewObject = CreateGameObject("WallPreview");
    if (m_wallPreviewObject) {
        m_wallPreviewComponent = m_wallPreviewObject->AddComponent<BuildingPieceComponent>();
        if (m_wallPreviewComponent) {
            m_wallPreviewComponent->SetPreview(true);
            m_wallPreviewComponent->SetType(BuildingType::Wall);
            m_wallPreviewComponent->SetSize(m_wallSize);
            m_wallPreviewComponent->SetColor(kWallPreviewInvalidColor);
        }
        m_wallPreviewObject->SetActive(false);
    }

    // 床を持って地面を狙った時、地面のマス1つ分だけを赤く見せるための薄い板。
    // 地面は1枚の大きな板なので、そのまま赤くすると画面いっぱいが赤くなってしまう。
    m_groundAimHighlightObject = CreateGameObject("GroundAimHighlight");
    if (m_groundAimHighlightObject) {
        m_groundAimHighlightComponent = m_groundAimHighlightObject->AddComponent<BuildingPieceComponent>();
        if (m_groundAimHighlightComponent) {
            m_groundAimHighlightComponent->SetPreview(true);
            m_groundAimHighlightComponent->SetPreviewStyle(BuildingPreviewStyle::Blocked);
            m_groundAimHighlightComponent->SetType(BuildingType::Floor);
            m_groundAimHighlightComponent->SetColor(kAimedGroundColor);
        }
        m_groundAimHighlightObject->SetActive(false);
    }

    if (m_playerObject) {
        // Controller移動後に壁から押し戻し、配置した壁をゲーム上の障害物として使えるようにする。
        m_playerBuildingCollisionComponent = m_playerObject->AddComponent<PlayerBuildingCollisionComponent>();
        if (m_playerBuildingCollisionComponent) {
            m_playerBuildingCollisionComponent->SetBuildingManager(&m_buildingManager);
            NormalizePlayerBodyShape();
            m_playerBuildingCollisionComponent->SetBodyShape(MakePlayerBodyShape());
            m_playerBuildingCollisionComponent->SetGroundCollision(m_playerGroundCollisionComponent);
            // ステージの範囲の外へは出さない(範囲が空の間=チュートリアル以外は何もしない)。
            m_playerBuildingCollisionComponent->SetStageBounds(&m_stageBounds);
        }

        // ゴールの方向を指す足元の矢印(docs/できない理由とゴール矢印_仕様書.md §3.2)。出す/出さないは UpdateGuideIndicators。
        m_guideGroundArrowObject = CreateGameObject("GuideGroundArrow");
        if (m_guideGroundArrowObject) {
            m_guideGroundArrow = m_guideGroundArrowObject->AddComponent<GuideGroundArrowRenderComponent>();
        }
        m_guideSoundCooldown = 1.5f;   // 始めてすぐは鳴らさない

        // 見えない壁にぶつかった時だけ、近くの外周を赤い格子で見せる。
        m_stageBoundaryObject = CreateGameObject("StageBoundary");
        if (m_stageBoundaryObject) {
            m_stageBoundaryRender = m_stageBoundaryObject->AddComponent<StageBoundaryRenderComponent>();
            if (m_stageBoundaryRender) {
                m_stageBoundaryRender->SetBounds(&m_stageBounds);
                m_stageBoundaryRender->SetTarget(m_playerObject);
            }
        }
#if GAME_ENABLE_GAME_UI
        // 警告文の字を HUD フォントへ焼いておく。
        ImGuiSystem::RequestHudGlyphs(kStageWarningOutsideMove);
        ImGuiSystem::RequestHudGlyphs(kStageWarningOutsideBuild);
        ImGuiSystem::RequestHudGlyphs(kStageWarningNoBuild);
        ImGuiSystem::RequestHudGlyphs(kEditWarningPatternDenied);
        ImGuiSystem::RequestHudGlyphs(kEditWarningNotPassable);
        ImGuiSystem::RequestHudGlyphs(kEditWarningFloating);
        for (const char* text : { kEditWarningNeighborFloatingFormat, kEditWarningDirUp, kEditWarningDirDown, kEditWarningDirLeft,
                                  kEditWarningDirRight, kEditWarningDirNear, kEditWarningDirFar, kEditWarningAnd,
                                  kEditWarningOfWall, kEditWarningOfFloor, kEditWarningOfStairs }) {
            ImGuiSystem::RequestHudGlyphs(text);
        }
        for (const char* text : { kPlaceDenyTooFar, kPlaceDenyLimitGlyphs, kPlaceDenyStageLimit, kHudTextBuildRemainingGlyphs, kPlaceDenyOutOfArea, kPlaceDenyOccupied, kPlaceDenyCrusher, kPlaceDenyCrusherTop,
                                  kPlaceDenyNoSupport, kEditBeginDenyWall, kEditBeginDenyFloor, kEditBeginDenyStairs,
                                  kDestroyDenyStageEditable, kDestroyDenyStage, kDestroyCollapseWarning, kGuideLabelWaypoint, kGuideDistanceFormat }) {
            ImGuiSystem::RequestHudGlyphs(text);
        }
#endif

        // Floor/Stairsの上に乗れるよう、地面判定Componentにも建築物管理を渡す。
        if (m_playerGroundCollisionComponent) {
            m_playerGroundCollisionComponent->SetBuildingManager(&m_buildingManager);
            // 動く壁の板の上面も足場にする(docs/動く壁に乗る_仕様書.md §2.1)。
            m_playerGroundCollisionComponent->SetExtraSupport(
                [this](const Vector3& previous, const Vector3& position, float margin, float& outTopY) {
                    return TryGetCrusherSupportTopY(previous, position, margin, outTopY);
                });
            m_playerGroundCollisionComponent->SetPlayerRadius(GetPlayerBodyRadius());
            m_playerGroundCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
            m_playerGroundCollisionComponent->SetFootSupportMargin(m_playerFootSupportMargin);
        }
        m_buildingManager.SetStairsStepUpHeight(GetScaledStairsStepUpHeight());
        m_buildingManager.SetPlayerBodyShape(MakePlayerBodyShape());
    }
}

// -----------------------------
//  スタート/ゴールの目印を作成する。
// -----------------------------
void GameScene::CreateStageObjects()
{
    if (IsFreeBuildStage()) {
        // 建築・編集検証用ステージは「地面だけ」にするため、
        // Start/Goal目印、StageLayout、仕様確認用の固定編集壁を生成しない。
        return;
    }

    // Startの目印。
    m_startMarkerObject = CreateGameObject("StartMarker");
    if (m_startMarkerObject) {
        m_startMarkerObject->GetTransform().SetPosition(
            Vector3(m_stageSpawnPosition.x, m_stageSpawnPosition.y + kStageMarkerHeight * 0.5f, m_stageSpawnPosition.z));
        auto* markerRender = m_startMarkerObject->AddComponent<GroundRenderComponent>();
        if (markerRender) {
            markerRender->SetSize(Vector3(kStageMarkerSize, kStageMarkerHeight, kStageMarkerSize));
            markerRender->SetColor(kStartMarkerColor);
        }
    }

    // Goalの目印。到達判定はm_goalPositionとm_goalReachRadiusで行う。
    m_goalMarkerObject = CreateGameObject("GoalMarker");
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(m_goalPosition.x, m_goalPosition.y + kStageMarkerHeight * 0.5f, m_goalPosition.z));
        // ゴールは旗で見せる(台座の板 + 竿 + 布)。台座は以前の目印の板と同じ大きさ・色。
        auto* flagRender = m_goalMarkerObject->AddComponent<GoalFlagRenderComponent>();
        if (flagRender) {
            flagRender->SetBaseSize(kStageMarkerSize, kStageMarkerHeight);
            flagRender->SetBaseColor(kGoalMarkerColor);
            // プロトタイプ: 布をZ方向へ伸ばし、ゾーンDの進行方向(-X)から布の面が正面に見えるようにする。
            // 新チュートリアルは objects ファイルの GOAL(clothYaw / pole)で上書きする。
            if (GetStageProfile(m_currentStageId).usesPrototypeScript || m_useLegacyTestStage) {
                flagRender->SetFacingYaw(DirectX::XM_PIDIV2);
            }
        }
    }

    // ステージの倍率(グリッド 90・1段 90 で書いたファイルを、今のグリッドと1段の高さに合わせる。2026-11-22)。
    m_stageScale = ComputeStageScale();

    // ステージ本体はPlain Wall/Floor/Stairsを使って手動で組み立てるため、
    // ここでは障害物を自動生成しない。保存済みレイアウトがあれば読み込む。
    LoadStageLayout();

    // 編集可能ピースは StageLayout.txt に保存されないため、ゾーンDの編集壁はコードで置く。
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript) {
        CreatePrototypeEditableWalls();
        CreatePrototypeEdgeStripes();
        CreatePrototypeTrenchSpikes();
    }

    // 新チュートリアル: ピース以外(スタート/ゴール・ギミック・UI・案内)を objects ファイルから読む。
    m_stageObjectsActive = !m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesObjectsFile;
    m_stageObjects = StageObjectSet();
    if (m_stageObjectsActive) {
        LoadStageObjects();
        ApplyStageObjectSpawnGoal();
    }
    RebuildStageObjectRuntime();

    // 仕様確認用の編集壁4枚(直線通路2枚+曲がり角2枚)は、新ステージ制作のため撤去。
    // 必要になったら kSpawnDesignedEditableWalls を true に戻す。
    if constexpr (kSpawnDesignedEditableWalls) {
        CreateDesignedEditableWalls();
    }
    m_stageBuilt = true;
}

// -----------------------------
//  仕様書12〜26項で指定された編集壁4枚を固定ジオメトリとして配置する。
// -----------------------------
void GameScene::CreateDesignedEditableWalls()
{
    // 編集壁①: 直線通路(2,6)と(2,7)の間を塞ぐ(z=7のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 7, 0);
    // 編集壁②: 直線通路(2,8)と(2,9)の間を塞ぐ(z=9のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 9, 0);
    // 編集壁③: 曲がり角区間への進入(2,9)と(2,10)の間を塞ぐ(z=10のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 10, 0);
    // 編集壁④: 曲がり角の出口(3,11)と(4,11)の間を塞ぐ(x=4のグリッド線、yaw1)。
    PlaceDesignedEditableWall(4, 11, 1);
}

// -----------------------------
//  ゾーンD: 高台(上面180 = グリッド層2)の通路を横切る編集壁3枚(x=7のグリッド線、yaw1)。
// -----------------------------
void GameScene::CreatePrototypeEditableWalls()
{
    for (int gridZ = 17; gridZ <= 19; ++gridZ) {
        PlaceDesignedEditableWall(7, gridZ, 1, 2);
    }
}

// -----------------------------
//  Cの溝の手前と奥の縁に注意色の線を引く。落ち込みは遠くから見えにくいため、
//  角2を曲がった時に溝の位置が分かるようにする。見た目だけの板で、当たり判定・建築判定には関わらない。
// -----------------------------
void GameScene::CreatePrototypeEdgeStripes()
{
    constexpr float kStripeDepth = 12.0f;
    constexpr float kStripeHeight = 1.0f;
    const float centerX = (kPrototypeTrenchMin.x + kPrototypeTrenchMax.x) * 0.5f;
    const float width = kPrototypeTrenchMax.x - kPrototypeTrenchMin.x;
    // 手前の縁は溝の手前側の床、奥の縁は溝の奥側の床の上に置く。
    const float stripeZs[] = {
        kPrototypeTrenchMin.z - kStripeDepth * 0.5f,
        kPrototypeTrenchMax.z + kStripeDepth * 0.5f,
    };
    for (const float stripeZ : stripeZs) {
        GameObject* stripe = CreateGameObject("TrenchEdgeStripe");
        if (!stripe) {
            continue;
        }
        stripe->GetTransform().SetPosition(Vector3(centerX, kPrototypePlatformTopY + kStripeHeight * 0.5f + 0.1f, stripeZ));
        auto* render = stripe->AddComponent<GroundRenderComponent>();
        if (render) {
            render->SetSize(Vector3(width, kStripeHeight, kStripeDepth));
            render->SetColor(kPrototypeEdgeStripeColor);
        }
    }
}

// -----------------------------
//  Cの溝の底に、とげのトラップを敷く。
//  溝の底が周りの地面と同じ見た目のままだと「降りて進む道」に見えてしまうため、
//  底だけ素材を変えて(暗い鉄板+上向きのとげ)「落ちてはいけない」と伝える。
//  見た目だけのオブジェクトで、当たり判定・建築判定・落下時の戻し処理には一切関わらない
//  (落下の検知は従来どおり UpdateTutorialGuide の kPrototypeTrenchRetryPosition で行う)。
// -----------------------------
void GameScene::CreatePrototypeTrenchSpikes()
{
    const float centerX = (kPrototypeTrenchMin.x + kPrototypeTrenchMax.x) * 0.5f;
    const float centerZ = (kPrototypeTrenchMin.z + kPrototypeTrenchMax.z) * 0.5f;
    const float width = kPrototypeTrenchMax.x - kPrototypeTrenchMin.x;
    const float depth = kPrototypeTrenchMax.z - kPrototypeTrenchMin.z;

    // とげの土台。地面の上に薄く重ねて置き、溝の底だけ色を変える。
    // 地面とのZ-fightingを避けるため、地面の上面より上に来るように積む。
    const float floorTopY = kPrototypeGroundTopY + kPrototypeTrenchFloorThickness;
    GameObject* trenchFloor = CreateGameObject("TrenchSpikeFloor");
    if (trenchFloor) {
        trenchFloor->GetTransform().SetPosition(
            Vector3(centerX, floorTopY - kPrototypeTrenchFloorThickness * 0.5f, centerZ));
        auto* render = trenchFloor->AddComponent<GroundRenderComponent>();
        if (render) {
            render->SetSize(Vector3(width, kPrototypeTrenchFloorThickness, depth));
            render->SetColor(kPrototypeTrenchFloorColor);
        }
    }

    // 土台の上に上向きのとげを敷き詰める。Transform位置がとげの根元になる。
    GameObject* spikes = CreateGameObject("TrenchSpikes");
    if (spikes) {
        spikes->GetTransform().SetPosition(Vector3(centerX, floorTopY, centerZ));
        auto* render = spikes->AddComponent<SpikeFieldRenderComponent>();
        if (render) {
            render->SetAreaSize(width, depth);
            render->SetSpikeSize(kPrototypeSpikeRadius, kPrototypeSpikeHeight);
            render->SetSpacing(kPrototypeSpikeSpacing);
            render->SetColor(kPrototypeSpikeColor);
        }
    }
}

// -----------------------------
//  指定したグリッド座標・向きへ、編集可能(isEditable=true)かつ固定ジオメトリ
//  (isFixedGeometry=true、ライブGrid設定変更の影響を受けない)の壁を1枚配置する。
//  TryPlacePreviewWallと同じ「GameObject作成→Component追加→BuildingManagerへ登録」
//  という既存の建築ピース生成経路をそのまま再利用する。
// -----------------------------
void GameScene::PlaceDesignedEditableWall(int gridX, int gridZ, int yawQuarterTurns, int gridY)
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.gridCoord = BuildingGridCoord{ gridX, gridY, gridZ };
    placement.yawQuarterTurns = yawQuarterTurns;
    placement.size = m_wallSize;
    placement.levelHeight = GetPlacementLevelHeight();
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    placement.isEditable = true;
    placement.isFixedGeometry = true;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, yawQuarterTurns);

    GameObject* wallObject = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
    if (!wallObject) {
        return;
    }

    auto* wallComponent = wallObject->AddComponent<BuildingPieceComponent>();
    if (!wallComponent) {
        wallObject->Destroy();
        return;
    }

    wallComponent->SetPreview(false);
    wallComponent->SetPlacement(placement);
    wallComponent->ResetWallCells();
    wallComponent->SetColor(kWallPlacedColor);

    placement.wallCells = wallComponent->GetWallCells();
    m_buildingManager.RegisterPlacedPiece(wallObject, wallComponent, placement);
}

void GameScene::SpawnEditablePiece(const BuildingPiecePlacement& placement)
{
    GameObject* obj = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
    if (!obj) {
        return;
    }
    auto* comp = obj->AddComponent<BuildingPieceComponent>();
    if (!comp) {
        obj->Destroy();
        return;
    }
    comp->SetPreview(false);
    comp->SetPlacement(placement);   // wallCells/floorCells・isEditable 込み
    comp->SetColor(kWallPlacedColor);
    m_buildingManager.RegisterPlacedPiece(obj, comp, placement);
}

std::vector<BuildingPiecePlacement> GameScene::CaptureEditablePieces() const
{
    std::vector<BuildingPiecePlacement> out;
    for (const BuildingPieceRecord& r : m_buildingManager.GetPieces()) {
        if (r.placement.isEditable && r.component) {
            out.push_back(r.placement);
        }
    }
    return out;
}

void GameScene::RestoreEditablePiecesTo(const std::vector<BuildingPiecePlacement>& snapshot)
{
    // ID を持たない編集壁は「type + gridCoord + yaw(90度単位)」で照合する。
    auto sameSlot = [](const BuildingPiecePlacement& a, const BuildingPiecePlacement& b) {
        return a.type == b.type
            && a.gridCoord.x == b.gridCoord.x
            && a.gridCoord.y == b.gridCoord.y
            && a.gridCoord.z == b.gridCoord.z
            && (((a.yawQuarterTurns % 4) + 4) % 4) == (((b.yawQuarterTurns % 4) + 4) % 4);
    };

    std::vector<bool> matched(snapshot.size(), false);
    std::vector<BuildingPieceComponent*> toRemove;

    for (const BuildingPieceRecord& r : m_buildingManager.GetPieces()) {
        if (!r.placement.isEditable || !r.component) {
            continue;
        }
        int found = -1;
        for (std::size_t i = 0; i < snapshot.size(); ++i) {
            if (!matched[i] && sameSlot(r.placement, snapshot[i])) {
                found = static_cast<int>(i);
                break;
            }
        }
        if (found < 0) {
            toRemove.push_back(r.component);   // Play 中に建てた壁 → 消す
        }
        else {
            matched[found] = true;
            m_buildingManager.UpdatePiecePlacement(r.component, snapshot[found]);
        }
    }

    if (m_editTargetWallComponent) {
        for (BuildingPieceComponent* c : toRemove) {
            if (c == m_editTargetWallComponent) {
                m_editTargetWallComponent = nullptr;
                m_isWallEditMode = false;
                m_isSelectingEditCells = false;
                break;
            }
        }
    }
    // 崩れる途中(見た目だけ残っている)物は、やり直しの前に消しておく。
    m_buildingManager.UpdatePendingCollapse(1.0e6f);
    for (BuildingPieceComponent* c : toRemove) {
        m_buildingManager.RemovePiece(c);
    }

    // snapshot にあり現存しない = Play 中に壊された壁 → 再生成
    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        if (!matched[i]) {
            SpawnEditablePiece(snapshot[i]);
        }
    }

    m_buildingManager.CollapseUnsupportedPieces();
}

#pragma endregion

// -----------------------------
//  本編用Sceneの更新入口。
// -----------------------------
void GameScene::OnUpdate(uint64_t deltatime)
{
    // カメラ距離制限の時間平滑用に、今フレームの秒数を控える(マイクロ秒→秒、上限0.1s)。
    m_cameraFrameSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    // 画面の黒いフェード(ステージに入った時・クリア画面で決めた後)。ポーズ中も進める。
    UpdateScreenFade(static_cast<float>(deltatime) / 1000000.0f);

    // 復活直後の無敵中はキャラを点滅させる。エディタの Stop・Clear・GameOver 等で
    // 消えたまま残らないよう、どの経路でも毎フレームここで決め直す。
    if (m_playerAnimationComponent) {
        const bool editorPlaying = !m_isStageEditorEditor || !m_editor || m_editor->IsPlaying();
        const bool blinking = editorPlaying && m_gameState == GameState::Playing && !m_isDying
            && IsRespawnInvincible();
        // やられた時の演出で跳ねて落ちた後は、復活する(またはやり直す)まで消しておく。
        m_playerAnimationComponent->SetModelHidden(m_playerDownHidden || (blinking
            && std::fmod(m_respawnInvincibleRemaining, kRespawnBlinkPeriodSeconds) < kRespawnBlinkPeriodSeconds * 0.5f));
    }

    // StageEditer(SceneView/GameView 同時表示エディタ)モードの分岐。
    //  - 常に m_editor->Update() を回す(Play中でも SceneView 編集・カメラ操作を止めない)。
    //  - Play していない間は GameObject 更新を凍結し、ゲーム進行(タイマー/ゴール判定/建築入力)へ
    //    落とさずここで抜ける。Play 中は通常の更新経路へそのまま進む。
    if (m_isStageEditorEditor && m_editor) {
#if GAME_ENABLE_DEBUG_UI
        // エディタUIの自走スクリーンショット確認用。前フレームの描画結果(ImGui込み)を
        // Renderer::Begin()のクリア前に撮るため、ここで処理する。
        CaptureDebugScreenshotIfPending();
#endif
        m_editor->Update(deltatime);
#if GAME_ENABLE_DEBUG_UI
        // F13: EditorScript.txt を 1 フレーム進める(Play 中でも Edit 中でも)。
        UpdateDebugScript(deltatime);
        // 遠隔検証サーバからのコマンドを1フレーム分進める。
        UpdateRemoteCommands(deltatime);
#endif
        GameSettings::GetInstance().SetInputSuppressed(m_editor->IsGameInputSuppressed());
        if (!m_editor->IsPlaying()) {
            SetGameObjectUpdateEnabled(false);
            // Edit(frozen)中はゲーム内 TPS カメラのマウス操作を必ず切る。
            //  これをしないと SceneView の右ドラッグ(オービット)で GameView のカメラも一緒に回る。
            if (m_tpsCamera) {
                m_tpsCamera->SetMouseLookEnabled(false);
            }
            CameraManager::Update(deltatime);
            UpdateCursorCaptureState();
            // 止まっている間は、練習の目印を全部見せる(置いた場所を確かめられるように)。
            UpdateLessonGhostVisibility(true);
            return;
        }
        // F3: Play 中 Pause / 1 Step。フリーズ中はゲーム進行を止め、SceneView 編集だけ生かす。
        if (m_editor->IsEditorFrozenByPause()) {
            SetGameObjectUpdateEnabled(false);
            CameraManager::Update(deltatime);
            UpdateCursorCaptureState();
            return;
        }
        m_editor->ConsumeStepFrameIfAny();
    }

    UpdatePauseUiInput();
    // 設定のテストのクイックホイールを開いている間もゲームを止める(2026-11-21)。
    SetGameObjectUpdateEnabled(m_pauseUiState == PauseUiState::Gameplay && !m_settingWheelOpen);

#if GAME_ENABLE_DEBUG_UI
    // 直前フレームでSCREENSHOTが予約されていれば、今フレームのRenderer::Begin()が
    // バックバッファをクリアする前(=前フレームの描画結果がまだ残っている状態)で撮影する。
    // GameScene::OnDraw()はSceneBase::draw()内でDrawGameObjects()より先に呼ばれるため、
    // OnDraw側で撮影すると3Dオブジェクトが描かれる前のクリア直後を撮ってしまう。
    CaptureDebugScreenshotIfPending();
#endif

#if GAME_ENABLE_DEBUG_CAMERA
    // F1で本番用TPSCameraとDebugFreeCameraを切り替える。
    // 審査会モードでは自由カメラに入らない(遊んでいる人が押しても困らないように)。
    if (!PresentationMode::IsActive() && CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "TPSCamera" : "GameDebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

    // 審査会パネル(F2)と観察カメラ(F4)。パネルを出していてもキャラのカメラは今までどおり動く
    // (パネルを押す時は Alt を押している間だけカーソルが出る)。観察カメラの間はカーソルを出し、キャラの視点は回さない。
    UpdatePresentationInput();
    const bool altCursorReleaseHeld = IsAltCursorReleaseHeld() || m_isStageEditerRuntime || IsPresentationObserving();
    if (m_tpsCamera) {
        // エディタモードでは Play 中 かつ GameView パネルにフォーカスがある時だけカメラ操作を許可する
        // (Edit 中は上の非 Play 分岐で false 済み。ここへ来るのは Play 中のみ)。
        const bool editorAllowsMouseLook = !m_isStageEditorEditor || (m_editor && m_editor->IsGameViewFocused());
        // クリア・ゲームオーバーの画面の間と、やられた演出の間はカメラを動かさない(2026-11-06 依頼者指摘)。
        const bool playingAndAlive = m_gameState == GameState::Playing && !m_isDying;
        // 編集中にカメラを止めるのは、編集の視点「カーソル」の時だけ(「Fortnite」は編集中も回る。2026-11-19)。
        const bool editStopsCamera = m_isWallEditMode && !GameSettings::GetInstance().IsFortniteEditView();
        m_tpsCamera->SetMouseLookEnabled(
            m_pauseUiState == PauseUiState::Gameplay && !m_settingWheelOpen && !editStopsCamera && !altCursorReleaseHeld && editorAllowsMouseLook
            && playingAndAlive && !m_lessonCardOpen);
    }

    if (m_pauseUiState != PauseUiState::Gameplay || m_settingWheelOpen) {
        // ポーズから戻るクリックを押したままでも、続けて置かない。
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        UpdateCursorCaptureState();
#if GAME_ENABLE_DEBUG_UI
        // ポーズ画面の検証(撮影・Esc で閉じる)ができるよう、遠隔コマンドはポーズ中も進める。
        // 台本も同じく進める(コントローラーのメニュー・B で閉じるの確かめ。docs/コントローラー対応_仕様書.md §6.1)。
        if (!m_isStageEditorEditor) {
            UpdateDebugScript(deltatime);
            UpdateRemoteCommands(deltatime);
        }
#endif
        return;
    }

    // 審査会パネルの一時停止。ゲームの時間(キャラ・動く壁・とげ・砲台・演出・文)を止め、描画とカメラだけ続ける。
    // ポーズメニューは出さない(話しながら今の画面をそのまま見せるため)。
    if (IsPresentationFrozen()) {
        SetGameObjectUpdateEnabled(false);
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        CameraManager::Update(deltatime);
        UpdateCursorCaptureState();
#if GAME_ENABLE_DEBUG_UI
        UpdateDebugScript(deltatime);
        UpdateRemoteCommands(deltatime);
#endif
        return;
    }

    // 練習の説明の札が出ている間はゲームを止め、決定(Enter・Space・左クリック・A)で閉じる。
    // Backspace・ビューで今のやることリストを飛ばす(2026-11-26。第2回審査会の指摘「決定を押して次へ。その間は入力を絞る」)。
    if (m_lessonCardOpen) {
        SetGameObjectUpdateEnabled(false);
        m_buildHoldArmed = false;
        m_buildPressAction = InputAction::Count;
        UpdateLessonCardInput(m_cameraFrameSeconds);
        CameraManager::Update(deltatime);
        UpdateCursorCaptureState();
#if GAME_ENABLE_DEBUG_UI
        UpdateDebugScript(deltatime);
        UpdateRemoteCommands(deltatime);
#endif
        return;
    }

    // とげゾーンのカメラ演出。再生中は上で許可したマウス視点操作と移動入力を止め、カメラの向きを上書きする。
    UpdateTutorialCameraCue(m_cameraFrameSeconds);
    // 新チュートリアルのカメラ演出(開始時のゴールへのドアップ・見本へ向ける等)。
    UpdateStageCamCues(m_cameraFrameSeconds);
    // 目印(MARKER)の出し入れ・強調は、演出の進み具合を見て決める。
    UpdateStageMarkers();
    // 練習のやることリスト(✓ を付ける・目印の出し入れ・札の点滅)。
    UpdateLessons(m_cameraFrameSeconds);
#if GAME_ENABLE_GAME_UI
    // ゴールの方向の知らせ(端の矢印が出た時の音・足元の矢印)。
    UpdateGuideIndicators(m_cameraFrameSeconds);
#endif

    if (m_pendingStageEditerAutoStopForDebug) {
        ++m_stageEditerAutoStopFrameCount;
        if (m_stageEditerAutoStopFrameCount >= 90) {
            m_pendingStageEditerAutoStopForDebug = false;
            StopStageEditerRuntime();
            return;
        }
    }

    if (m_pendingStageEditerAutoApplyDialogForDebug) {
        ++m_stageEditerAutoApplyDialogFrameCount;
        if (m_stageEditerAutoApplyDialogFrameCount >= 90) {
            m_pendingStageEditerAutoApplyDialogForDebug = false;
            m_applyToStageConfirmOpen = true;
        }
    }

    // Active Cameraだけを更新する。TPSCameraはPlayerのTransformを追従する。
    FrameProfiler::BeginCpu(FrameProfiler::Cpu::UpdateCamera);
    CameraManager::Update(deltatime);
    FrameProfiler::EndCpu(FrameProfiler::Cpu::UpdateCamera);

    // ステージの範囲(見えない壁・範囲外の建築)を、ピースが変わっていれば作り直す。
    RebuildStageBoundsIfNeeded();

    // 根元判定: 判定の選び直し・崩れる途中の物を消す・つながりの表示(GameSceneRootView.cpp)。
    FrameProfiler::BeginCpu(FrameProfiler::Cpu::UpdateRoot);
    UpdateRootView(m_cameraFrameSeconds);
    FrameProfiler::EndCpu(FrameProfiler::Cpu::UpdateRoot);

    // Camera方向を使って、壁建築のプレビューと入力を更新する。
    // 審査会パネルの上でクリックした時と、観察カメラの間(マウスはカメラの操作に使う)は、建築・編集を動かさない。
    if (!IsPresentationPanelCapturingMouse() && !IsPresentationObserving()) {
        FrameProfiler::CpuScope buildScope(FrameProfiler::Cpu::UpdateBuild);
        UpdateBuildingSystem();
    }

    // ダッシュ中のカメラの揺れ(見た目だけ。足が着くたびにうなずく)。
    UpdateDashCameraBob(m_cameraFrameSeconds);

    // Title/Clear/GameOverの入力待ちと、ゴール到達/落下判定を更新する。
    FrameProfiler::BeginCpu(FrameProfiler::Cpu::UpdateGameState);
    UpdateGameStateSystem(deltatime);
    FrameProfiler::EndCpu(FrameProfiler::Cpu::UpdateGameState);

    // プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする(Alt押下中/壁編集中は解放)。
    UpdateCursorCaptureState();

#if GAME_ENABLE_DEBUG_UI
    // AIが手動操作なしで検証するためのデバッグスクリプトを1フレーム分進める。
    // エディタモードでは上の分岐で既に進めているため、ここでは二重に進めない。
    if (!m_isStageEditorEditor) {
        UpdateDebugScript(deltatime);
        UpdateRemoteCommands(deltatime);
    }
#endif

    // 建築モード・編集中はキャラに設計図と鉛筆を持たせて構えさせる（参考: Fortnite）。
    //  キャラのアニメーションはこの後の GameObject の更新で進むので、同じフレームで反映される。
    if (m_playerAnimationComponent) {
        PlayerBuildPose pose = PlayerBuildPose::None;
        if (m_gameState == GameState::Playing && !m_isDying) {
            if (m_isWallEditMode) {
                pose = PlayerBuildPose::Edit;
            }
            else if (m_isBuildingMode) {
                pose = PlayerBuildPose::Build;
            }
        }
        m_playerAnimationComponent->SetBuildPose(pose);
    }
}

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------


// -----------------------------
//  本編用Sceneの終了入口。
// -----------------------------
void GameScene::OnDispose()
{
    // 影を使わない他のSceneへ影響しないよう、GameSceneを抜ける時は必ず無効化する。
    ShadowMap::DisableSampling();
    // 設定のテスト中に抜けたら、テストの前の値に戻す(保存していない値をほかの場面へ持ち越さない。2026-11-21)。
    CancelSettingTest();
    ClosePreview();
    // 練習で絞った操作を、ほかの場面(タイトル・ステージセレクト)へ持ち越さない(2026-11-26)。
    GameSettings::GetInstance().SetBlockedActions(0);
    // カメラ演出のズーム中に抜けても、次の Scene の視野角を元に戻す。
    CameraFov::Reset();
#if GAME_ENABLE_IMGUI
    // 遊んでいる間に止めていた ImGui へのマウスの知らせを戻す(タイトルなどの画面でクリックできるように。UpdateCursorCaptureState)。
    ImGuiSystem::SetMouseInputBlocked(false);
#endif

    // Scene破棄後にカーソル非表示/固定が残らないよう、Playing中に離脱しても解放する。
    CDirectInput::GetInstance().ReleaseCursorCaptureForFocusLoss();

#if GAME_ENABLE_DEBUG_UI
    // Scene破棄後にDebugUIが古いthisを呼ばないよう、登録したコールバックを解除する。
    if (m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }
#endif

#if GAME_ENABLE_DEBUG_CAMERA
    CameraManager::RemoveCamera("GameDebugFreeCamera");
#endif

    m_buildingManager.DestroyAllPlacedPieces();

    // Sceneで登録したCameraを解除し、次のSceneへ参照を残さない。
    CameraManager::RemoveCamera("TPSCamera");
    m_tpsCamera = nullptr;
    CameraManager::RemoveCamera("CueCamera");
    m_cueCamera = nullptr;
#if GAME_ENABLE_DEBUG_UI
    if (m_observeCamera) {
        CameraManager::RemoveCamera("ObserveCamera");
        m_observeCamera = nullptr;
    }
#endif
    // 観察カメラの間に止めていたキャラの入力を戻す(次の Scene に残さない)。
    if (m_presentationObserving) {
        m_presentationObserving = false;
        GameSettings::GetInstance().SetInputSuppressed(false);
    }

#if GAME_ENABLE_DEBUG_TOOLS
    // GameScene を出たら遠隔コマンドを受け付けない(サーバ自体は起動したまま残す)。
    RemoteControlServer::GetInstance().SetSceneReady(false);
    CDirectInput::GetInstance().ClearRemoteInput();
#endif

    // GameObjectの所有権はSceneBaseにあるため、ここでは非所有ポインタを無効化する。
    m_groundObject = nullptr;
    m_playerObject = nullptr;
    m_buildGridObject = nullptr;
    m_wallPreviewObject = nullptr;
    m_startMarkerObject = nullptr;
    m_goalMarkerObject = nullptr;
    m_buildGridRenderComponent = nullptr;
    m_wallPreviewComponent = nullptr;
    m_groundRenderComponent = nullptr;
    m_playerAnimationComponent = nullptr;
    m_playerBuildingCollisionComponent = nullptr;
    m_stageBoundaryObject = nullptr;
    m_stageBoundaryRender = nullptr;
    m_playerControllerComponent = nullptr;
    m_playerGroundCollisionComponent = nullptr;
    m_playerTransformDebugComponent = nullptr;
}

