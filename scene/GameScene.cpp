// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameScene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>

#include "Application.h"
#include "system/C3DShape.h"
#include "Component/Building/BuildingGridRenderComponent.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Debug/TransformDebugControlComponent.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerBuildingCollisionComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Core/GameObject.h"
#include "GameObject/Player/PlayerFactory.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"
#include "system/utility.h"

#if GAME_ENABLE_DEBUG_CAMERA
#include "system/DebugFreeCamera.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include <filesystem>
#include <wincodec.h>
#include <ScreenGrab.h>
#include "system/DebugUI.h"
#include "system/renderer.h"
#endif

#if GAME_ENABLE_GAME_UI
#include "system/imgui/imgui.h"
#endif

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{

const Vector3 kGroundInitialPosition(0.0f, -2.0f, 0.0f);
const Vector3 kGroundInitialSize(1200.0f, 4.0f, 1200.0f);
const Color kGroundInitialColor(0.22f, 0.30f, 0.24f, 1.0f);

constexpr float kPlayerFootOffset = 0.0f;
const Vector3 kPlayerInitialPosition(0.0f, kPlayerFootOffset, 80.0f);
const Vector3 kPlayerInitialRotationDegrees(90.0f, 180.0f, 0.0f);
const Vector3 kPlayerInitialScale(12.0f, 12.0f, 12.0f);

constexpr float kBuildingGroundY = 0.0f;
constexpr int kBuildGridHalfLineCount = 4;
constexpr int kBuildGridVerticalCellCount = 4;
constexpr float kMinimumGridSize = 90.0f;
constexpr float kMaximumGridSize = 600.0f;
constexpr std::size_t kMaxWallCount = 64;
constexpr const char* kDebugSettingsFileName = "GameSceneDebugSettings.txt";
constexpr const char* kPlayerPrsSettingsFileName = "PlayerPRSSettings.txt";

const Color kWallPlacedColor(0.42f, 0.58f, 0.82f, 1.0f);
const Color kWallPreviewValidColor(0.10f, 0.80f, 0.45f, 0.55f);
const Color kWallPreviewInvalidColor(0.90f, 0.18f, 0.12f, 0.55f);

// Plain Wall/Floor/Stairs(編集不可のステージ用ピース)は、Playerが建築する
// 編集可能な壁(青)と見分けが付くよう、種類ごとに別の色で表示する。
const Color kPlainWallColor(0.55f, 0.55f, 0.58f, 1.0f);
const Color kPlainFloorColor(0.45f, 0.40f, 0.32f, 1.0f);
const Color kPlainStairsColor(0.70f, 0.55f, 0.20f, 1.0f);

// Plain Floor/Stairsの厚み(縦方向のサイズ)。
constexpr float kPlainFloorThickness = 20.0f;

// ステージ上のスタート/ゴール目印は薄い板として表示する。
constexpr float kStageMarkerSize = 160.0f;
constexpr float kStageMarkerHeight = 6.0f;
const Color kStartMarkerColor(0.25f, 0.55f, 0.95f, 1.0f);
const Color kGoalMarkerColor(0.95f, 0.80f, 0.15f, 1.0f);

// ステージ配置(Plain Wall/Floor/Stairs)の保存先ファイル。
constexpr const char* kStageLayoutFileName = "StageLayout.txt";

float SnapGridSizeToMultipleOfThree(float value)
{
    const float clamped = std::clamp(value, kMinimumGridSize, kMaximumGridSize);
    return std::max(3.0f, std::round(clamped / 3.0f) * 3.0f);
}

Vector3 DirectionFromYawQuarterTurns(int yawQuarterTurns)
{
    switch ((yawQuarterTurns % 4 + 4) % 4) {
    case 1:
        return Vector3(1.0f, 0.0f, 0.0f);
    case 2:
        return Vector3(0.0f, 0.0f, -1.0f);
    case 3:
        return Vector3(-1.0f, 0.0f, 0.0f);
    default:
        return Vector3(0.0f, 0.0f, 1.0f);
    }
}

Vector3 RightFromForward(const Vector3& forward)
{
    return Vector3(forward.z, 0.0f, -forward.x);
}

float DegreesToRadians(float degrees)
{
    return degrees * PI / 180.0f;
}

float RadiansToDegrees(float radians)
{
    return radians * 180.0f / PI;
}

}

#pragma endregion

// -----------------------------
//  本編用Sceneの初期化入口。
// -----------------------------
void GameScene::OnInit()
{
    LoadDebugSettings();
    NormalizeBuildingGridSettings();

    // 本番用Sceneに必要な最小リソースを準備する。
    CreateGroundObject();
    CreatePlayerObject();
    CreateBuildingObjects();
    CreateStageObjects();
    CreateTPSCamera();

    // タイトル画面から開始し、Enter/Spaceが押されるまでPlayerを動かせないようにする。
    EnterGameState(GameState::Title);

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1でTPSCameraと切り替えられるようにする。
    CameraManager::RegisterCamera("GameDebugFreeCamera", std::make_unique<DebugFreeCamera>());
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

#if GAME_ENABLE_DEBUG_UI
    // 本番Sceneの状態確認だけを行うDebugUIを登録する。
    m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        DrawPlayerInformationWindow();
        DrawBuildingDebugWindow();
        DrawWallEditDebugWindow();
        });

    // AIが手動操作なしで検証できるよう、DebugScript.txtがあれば読み込んでおく。
    LoadDebugScriptIfPresent();
#endif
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
        else if (key == "PlayerJumpPower") {
            m_playerJumpPower = std::clamp(value, 0.0f, 1200.0f);
        }
        else if (key == "PlayerGravity") {
            m_playerGravity = std::clamp(value, 0.0f, 2400.0f);
        }
        else if (key == "PlayerCollisionRadius") {
            m_playerCollisionRadius = std::clamp(value, 1.0f, 120.0f);
        }
        else if (key == "PlayerCollisionHeight") {
            m_playerCollisionHeight = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "PlayerCollisionVisible") {
            m_showPlayerCollision = value != 0.0f;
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
            m_wallThickness = std::clamp(value, 1.0f, 80.0f);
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
        else if (key == "WallSizeX") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeY") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeZ") {
            m_wallThickness = std::clamp(value, 1.0f, 80.0f);
        }
    }

    NormalizeBuildingGridSettings();
    return true;
}

// -----------------------------
//  ImGuiで調整した値をファイルへ保存する。
// -----------------------------
bool GameScene::SaveDebugSettings() const
{
    std::ofstream file(kDebugSettingsFileName);
    if (!file) {
        return false;
    }

    file << "TPSCameraDistance " << m_tpsCameraDistance << '\n';
    file << "TPSCameraTargetHeight " << m_tpsCameraTargetHeight << '\n';
    file << "TPSMouseSensitivity " << m_tpsMouseSensitivity << '\n';
    file << "PlayerMoveSpeed " << m_playerMoveSpeed << '\n';
    file << "PlayerSprintSpeed " << m_playerSprintSpeed << '\n';
    file << "PlayerJumpPower " << m_playerJumpPower << '\n';
    file << "PlayerGravity " << m_playerGravity << '\n';
    file << "PlayerCollisionRadius " << m_playerCollisionRadius << '\n';
    file << "PlayerCollisionHeight " << m_playerCollisionHeight << '\n';
    file << "PlayerCollisionVisible " << (m_showPlayerCollision ? 1 : 0) << '\n';
    file << "BuildGridVisible " << (m_isBuildGridVisible ? 1 : 0) << '\n';
    file << "GridSize " << m_buildGridSpacing << '\n';
    file << "WallThickness " << m_wallThickness << '\n';
    file << "BuildDistance " << m_buildDistance << '\n';
    file << "BuildMaxDistance " << m_buildMaxDistance << '\n';
    file << "EditDistance " << m_editDistance << '\n';
    return true;
}

void GameScene::ApplyDebugSettings()
{
    NormalizeBuildingGridSettings();

    if (m_tpsCamera) {
        m_tpsCamera->SetDistance(m_tpsCameraDistance);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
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

    m_groundObject->GetTransform().SetPosition(kGroundInitialPosition);

    m_groundRenderComponent = m_groundObject->AddComponent<GroundRenderComponent>();
    if (!m_groundRenderComponent) {
        return;
    }

    m_groundRenderComponent->SetSize(kGroundInitialSize);
    m_groundRenderComponent->SetColor(kGroundInitialColor);
}

// -----------------------------
//  Player用GameObjectを作成する。
// -----------------------------
void GameScene::CreatePlayerObject()
{
    // Playerに必要なComponent構成はPlayerFactoryへ任せ、Sceneは配置情報だけを渡す。
    PlayerCreateDesc desc;
    desc.position = kPlayerInitialPosition;
    desc.rotationDegrees = kPlayerInitialRotationDegrees;
    desc.scale = kPlayerInitialScale;
    desc.moveSpeed = m_playerMoveSpeed;
    desc.dashSpeedMultiplier = std::max(1.0f, m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
    desc.jumpVelocity = m_playerJumpPower;
    desc.controlCameraName = "TPSCamera";
    desc.groundObject = m_groundObject;
    desc.footOffset = kPlayerFootOffset;
    desc.gravity = m_playerGravity;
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
}

// -----------------------------
//  TPSCameraを作成する。
// -----------------------------
void GameScene::CreateTPSCamera()
{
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

    if (m_playerObject) {
        // Controller移動後に壁から押し戻し、配置した壁をゲーム上の障害物として使えるようにする。
        m_playerBuildingCollisionComponent = m_playerObject->AddComponent<PlayerBuildingCollisionComponent>();
        if (m_playerBuildingCollisionComponent) {
            m_playerBuildingCollisionComponent->SetBuildingManager(&m_buildingManager);
            m_playerBuildingCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
            m_playerBuildingCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
        }

        // Floor/Stairsの上に乗れるよう、地面判定Componentにも建築物管理を渡す。
        if (m_playerGroundCollisionComponent) {
            m_playerGroundCollisionComponent->SetBuildingManager(&m_buildingManager);
            m_playerGroundCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
        }
    }
}

// -----------------------------
//  スタート/ゴールの目印を作成する。
// -----------------------------
void GameScene::CreateStageObjects()
{
    // Startの目印。
    m_startMarkerObject = CreateGameObject("StartMarker");
    if (m_startMarkerObject) {
        m_startMarkerObject->GetTransform().SetPosition(
            Vector3(kPlayerInitialPosition.x, kStageMarkerHeight * 0.5f, kPlayerInitialPosition.z));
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
            Vector3(m_goalPosition.x, kStageMarkerHeight * 0.5f, m_goalPosition.z));
        auto* markerRender = m_goalMarkerObject->AddComponent<GroundRenderComponent>();
        if (markerRender) {
            markerRender->SetSize(Vector3(kStageMarkerSize, kStageMarkerHeight, kStageMarkerSize));
            markerRender->SetColor(kGoalMarkerColor);
        }
    }

    // ステージ本体はPlain Wall/Floor/Stairsを使って手動で組み立てるため、
    // ここでは障害物を自動生成しない。保存済みレイアウトがあれば読み込む。
    LoadStageLayout();
}

#pragma endregion

// -----------------------------
//  本編用Sceneの更新入口。
// -----------------------------
void GameScene::OnUpdate(uint64_t deltatime)
{
#if GAME_ENABLE_DEBUG_UI
    // 直前フレームでSCREENSHOTが予約されていれば、今フレームのRenderer::Begin()が
    // バックバッファをクリアする前(=前フレームの描画結果がまだ残っている状態)で撮影する。
    // GameScene::OnDraw()はSceneBase::draw()内でDrawGameObjects()より先に呼ばれるため、
    // OnDraw側で撮影すると3Dオブジェクトが描かれる前のクリア直後を撮ってしまう。
    CaptureDebugScreenshotIfPending();
#endif

#if GAME_ENABLE_DEBUG_CAMERA
    // F1で本番用TPSCameraとDebugFreeCameraを切り替える。
    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "TPSCamera" : "GameDebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(!m_isWallEditMode);
    }

    // Active Cameraだけを更新する。TPSCameraはPlayerのTransformを追従する。
    CameraManager::Update(deltatime);

    // Camera方向を使って、壁建築のプレビューと入力を更新する。
    UpdateBuildingSystem();

    // Title/Clear/GameOverの入力待ちと、ゴール到達/落下判定を更新する。
    UpdateGameStateSystem();

#if GAME_ENABLE_DEBUG_UI
    // AIが手動操作なしで検証するためのデバッグスクリプトを1フレーム分進める。
    UpdateDebugScript(deltatime);
#endif
}

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  壁建築の入力・プレビュー・配置を更新する。
// -----------------------------
void GameScene::UpdateBuildingSystem()
{
    auto& input = CDirectInput::GetInstance();

    ApplyDebugSettings();

    if (m_gameState != GameState::Playing) {
        // Title/Clear/GameOver中は建築・編集入力を受け付けない。
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        return;
    }

    if (input.CheckKeyBufferTrigger(DIK_F)) {
        if (m_isWallEditMode) {
            CancelWallEdit();
        }
        else {
            TryBeginWallEdit();
        }
    }

    if (m_isWallEditMode) {
        UpdateWallEditSystem();
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        return;
    }

    if (input.CheckKeyBufferTrigger(DIK_B)) {
        m_isBuildingMode = !m_isBuildingMode;
    }

    RefreshWallPreview();

    if (m_isBuildingMode
        && (input.GetMouseLButtonTrigger() || input.CheckKeyBufferTrigger(DIK_RETURN))) {
        TryPlacePreviewWall();
    }

    if (input.CheckKeyBufferTrigger(DIK_BACK)) {
        DeleteLastWall();
    }
}

void GameScene::UpdateWallEditSystem()
{
    auto& input = CDirectInput::GetInstance();

    if (input.GetMouseLButtonCheck()) {
        m_isSelectingEditCells = true;
        SelectCurrentEditCell();
        RefreshEditOverlay();
        return;
    }

    if (m_isSelectingEditCells) {
        m_isSelectingEditCells = false;
        if (ApplySelectedEditPattern()) {
            CancelWallEdit();
        }
        else {
            ResetEditSelection();
            m_lastEditMessage = "Invalid Edit Pattern";
            RefreshEditOverlay();
        }
    }
    else {
        TryGetEditCellFromAim(m_hoveredEditCell);
    }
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

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateBuildForward());
    m_wallPreviewPlacement = CreatePreviewPlacement();
    m_isWallPreviewPlaceable = IsWallPlacementAllowed(m_wallPreviewPlacement);

    m_wallPreviewComponent->SetPlacement(m_wallPreviewPlacement);
    m_wallPreviewComponent->SetColor(m_isWallPreviewPlaceable ? kWallPreviewValidColor : kWallPreviewInvalidColor);
}

// -----------------------------
//  現在のBuildPieceModeに応じてプレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreatePreviewPlacement() const
{
    switch (m_buildPieceMode) {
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

// -----------------------------
//  現在の入力状態から壁プレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreateWallPreviewPlacement() const
{
    BuildingPiecePlacement placement;
    if (!TryCreateStackedWallPlacement(placement)) {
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
    BuildingPiecePlacement placement;
    placement.type = type;
    placement.yawQuarterTurns = 0;
    placement.isEditable = false;
    placement.isFixedGeometry = true;

    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float thickness = kPlainFloorThickness;
    placement.size = Vector3(gridSize, thickness, gridSize);
    placement.gridSize = gridSize;
    placement.wallThickness = thickness;

    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    float standingY = 0.0f;
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
        standingY = basePosition.y;
    }

    const Vector3 forward = CalculateBuildForward();
    const Vector3 targetPosition = basePosition + forward * m_buildDistance;

    const int gridX = static_cast<int>(std::floor(targetPosition.x / gridSize));
    const int gridZ = static_cast<int>(std::floor(targetPosition.z / gridSize));

    // Floor/Stairsは壁と同じグリッド層(gridSize単位)の境界にスナップする。
    // これにより、1つの壁ピースの一番下・一番上のどちらにもぴったり接続できる。
    const float layerY = std::round(standingY / gridSize) * gridSize;
    const int gridY = static_cast<int>(std::round(layerY / gridSize));
    placement.gridCoord = BuildingGridCoord{ gridX, gridY, gridZ };

    const float worldX = (static_cast<float>(gridX) + 0.5f) * gridSize;
    const float worldZ = (static_cast<float>(gridZ) + 0.5f) * gridSize;

    if (type == BuildingType::Stairs) {
        // Stairsはlayer境界(低い端)から1グリッド分上へ連続的に立ち上がる斜面として扱う。
        // 見た目の傾斜はBuildingPieceComponent側、当たり判定の斜面計算はBuildingManager側で行う。
        placement.yawQuarterTurns = CalculateYawQuarterTurnsFromForward(forward);
        placement.position = Vector3(worldX, layerY + gridSize * 0.5f, worldZ);
    }
    else {
        placement.position = Vector3(worldX, layerY - thickness * 0.5f, worldZ);
    }

    return placement;
}

BuildingPiecePlacement GameScene::CreateGroundWallPlacement() const
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.size = m_wallSize;
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    placement.yawQuarterTurns = m_wallYawQuarterTurns;

    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
    }

    const Vector3 forward = CalculateBuildForward();
    Vector3 targetPosition = basePosition + forward * m_buildDistance;

    placement.gridCoord = WorldPositionToGridCoord(targetPosition, 0, placement.yawQuarterTurns);
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    return placement;
}

bool GameScene::TryCreateStackedWallPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject || !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded()) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateBuildForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.55f);
    const BuildingPieceRecord* frontWall = m_buildingManager.FindWallInFront(
        playerPosition,
        forward,
        m_buildMaxDistance,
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
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    return true;
}

// -----------------------------
//  Active Cameraから水平な建築方向を作る。
// -----------------------------
Vector3 GameScene::CalculateBuildForward() const
{
    if (m_playerObject) {
        const float playerYaw = m_playerObject->GetTransform().GetRotation().y - PI;
        Vector3 forward(std::sin(playerYaw), 0.0f, std::cos(playerYaw));
        if (forward.LengthSquared() > 0.000001f) {
            forward.Normalize();
            return forward;
        }
    }

    return CalculateCameraForward();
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

Vector3 GameScene::CalculateViewRightForWall(const BuildingPiecePlacement& placement) const
{
    Vector3 viewForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
    if (m_playerObject) {
        viewForward = placement.position - m_playerObject->GetTransform().GetPosition();
        viewForward.y = 0.0f;
        if (viewForward.LengthSquared() > 0.000001f) {
            viewForward.Normalize();
            const int quarterTurns = CalculateYawQuarterTurnsFromForward(viewForward);
            viewForward = DirectionFromYawQuarterTurns(quarterTurns);
        }
        else {
            viewForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
        }
    }

    return RightFromForward(viewForward);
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
bool GameScene::TryPlacePreviewWall()
{
    if (!m_isBuildingMode || m_isWallEditMode) {
        return false;
    }

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateBuildForward());
    m_wallPreviewPlacement = CreatePreviewPlacement();
    m_isWallPreviewPlaceable = IsWallPlacementAllowed(m_wallPreviewPlacement);
    if (!m_isWallPreviewPlaceable) {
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
    wallComponent->SetColor(pieceColor);

    m_wallPreviewPlacement.wallCells = wallComponent->GetWallCells();
    m_buildingManager.RegisterPlacedPiece(wallObject, wallComponent, m_wallPreviewPlacement);
    RefreshWallPreview();
    return true;
}

// -----------------------------
//  配置済みの最後の壁を削除する。
// -----------------------------
bool GameScene::DeleteLastWall()
{
    const bool deleted = m_buildingManager.DestroyLastPlacedPiece();
    if (deleted) {
        RefreshWallPreview();
    }
    return deleted;
}

// -----------------------------
//  壁配置がゲーム用ルールを満たしているか確認する。
// -----------------------------
bool GameScene::IsWallPlacementAllowed(const BuildingPiecePlacement& placement) const
{
    if (m_buildingManager.GetPlacedCount() >= kMaxWallCount) {
        return false;
    }

    if (!m_playerObject) {
        return false;
    }

    Vector3 distance = placement.position - m_playerObject->GetTransform().GetPosition();
    distance.y = 0.0f;
    if (distance.LengthSquared() > m_buildMaxDistance * m_buildMaxDistance) {
        return false;
    }

    return m_buildingManager.CanPlace(placement);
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

    return Vector3(
        worldX,
        kBuildingGroundY + (static_cast<float>(gridCoord.y) + 0.5f) * gridSize,
        worldZ);
}

void GameScene::NormalizeBuildingGridSettings()
{
    m_buildGridSpacing = SnapGridSizeToMultipleOfThree(m_buildGridSpacing);
    m_wallThickness = std::clamp(m_wallThickness, 1.0f, 80.0f);
    m_wallSize = Vector3(m_buildGridSpacing, m_buildGridSpacing, m_wallThickness);
    m_buildDistance = std::clamp(m_buildDistance, 1.0f, 900.0f);
    m_buildMaxDistance = std::clamp(std::max(m_buildMaxDistance, m_buildDistance), 1.0f, 1200.0f);
    m_editDistance = std::clamp(m_editDistance, 1.0f, 900.0f);
}

void GameScene::RefreshPlacedWallsForGridSettings()
{
    for (BuildingPieceRecord& record : m_buildingManager.GetMutablePieces()) {
        if (record.placement.type != BuildingType::Wall || !record.component) {
            continue;
        }

        if (record.placement.isFixedGeometry) {
            // ステージ側で固定配置した障害物は、建築ツールのライブ設定変更で
            // サイズや位置がズレないようにここで除外する。
            continue;
        }

        record.placement.size = m_wallSize;
        record.placement.gridSize = m_buildGridSpacing;
        record.placement.wallThickness = m_wallThickness;
        record.placement.position = GridCoordToWallWorldPosition(record.placement.gridCoord, record.placement.yawQuarterTurns);
        record.component->SetPlacement(record.placement);
    }
}

void GameScene::ApplyPlayerDebugParameters()
{
    m_playerMoveSpeed = std::clamp(m_playerMoveSpeed, 1.0f, 600.0f);
    m_playerSprintSpeed = std::clamp(std::max(m_playerSprintSpeed, m_playerMoveSpeed), 1.0f, 900.0f);
    m_playerJumpPower = std::clamp(m_playerJumpPower, 0.0f, 1200.0f);
    m_playerGravity = std::clamp(m_playerGravity, 0.0f, 2400.0f);
    m_playerCollisionRadius = std::clamp(m_playerCollisionRadius, 1.0f, 120.0f);
    m_playerCollisionHeight = std::clamp(m_playerCollisionHeight, 1.0f, 300.0f);
    m_tpsMouseSensitivity = std::clamp(m_tpsMouseSensitivity, 0.0001f, 0.02f);

    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetMoveSpeed(m_playerMoveSpeed);
        m_playerControllerComponent->SetDashSpeedMultiplier(m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
        m_playerControllerComponent->SetJumpVelocity(m_playerJumpPower);
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->SetGravity(m_playerGravity);
        m_playerGroundCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
    }
    if (m_playerBuildingCollisionComponent) {
        m_playerBuildingCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
        m_playerBuildingCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetDistance(m_tpsCameraDistance);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
    }
}

void GameScene::ResetPlayerPosition()
{
    if (!m_playerObject) {
        return;
    }

    m_playerObject->GetTransform().SetPosition(kPlayerInitialPosition);
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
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
    }
}

// -----------------------------
//  Title/Clear/GameOverの入力待ちと、ゴール到達/落下判定を行う。
// -----------------------------
void GameScene::UpdateGameStateSystem()
{
    auto& input = CDirectInput::GetInstance();
    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);

    switch (m_gameState) {
    case GameState::Title:
        if (confirmPressed) {
            RestartStage();
        }
        break;
    case GameState::Playing:
        if (IsPlayerNearGoal()) {
            EnterGameState(GameState::Clear);
        }
        else if (HasPlayerFallen()) {
            EnterGameState(GameState::GameOver);
        }
        break;
    case GameState::Clear:
    case GameState::GameOver:
        if (confirmPressed) {
            RestartStage();
        }
        break;
    }
}

// -----------------------------
//  ゲーム進行状態を切り替え、Player操作の有効/無効を合わせる。
// -----------------------------
void GameScene::EnterGameState(GameState newState)
{
    m_gameState = newState;

    // Playing以外はPlayerの移動・重力更新を止め、その場に固定する。
    const bool playerControlEnabled = (newState == GameState::Playing);
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(playerControlEnabled);
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->SetEnabled(playerControlEnabled);
    }
}

// -----------------------------
//  Playerをスタート位置へ戻し、Playing状態を開始する。
// -----------------------------
void GameScene::RestartStage()
{
    ResetPlayerPosition();
    CancelWallEdit();
    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }
    EnterGameState(GameState::Playing);
}

// -----------------------------
//  PlayerがゴールのXZ範囲内に入っているか確認する。
// -----------------------------
bool GameScene::IsPlayerNearGoal() const
{
    if (!m_playerObject) {
        return false;
    }

    Vector3 distance = m_playerObject->GetTransform().GetPosition() - m_goalPosition;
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

bool GameScene::TryBeginWallEdit()
{
    if (!m_playerObject) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateBuildForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.6f);
    const float editReach = m_editDistance + m_buildGridSpacing * 0.5f;
    BuildingPieceRecord* targetRecord = m_buildingManager.FindEditableWallInFront(
        playerPosition,
        forward,
        editReach,
        lateralRange);
    if (!targetRecord || !targetRecord->component) {
        m_lastEditMessage = "No Editable Wall";
        return false;
    }

    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }
    m_isWallEditMode = true;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = targetRecord->component;
    m_hoveredEditCell = -1;
    m_lastEditMessage.clear();
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(false);
    }
    ResetEditSelection();
    RefreshEditOverlay();
    return true;
}

void GameScene::CancelWallEdit()
{
    if (m_editTargetWallComponent) {
        m_editTargetWallComponent->SetEditOverlayVisible(false);
    }

    m_isWallEditMode = false;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = nullptr;
    m_hoveredEditCell = -1;
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(true);
    }
    ResetEditSelection();
}

void GameScene::ResetEditSelection()
{
    m_selectedEditCells = {
        false, false, false,
        false, false, false,
        false, false, false
    };
}

void GameScene::RefreshEditOverlay()
{
    if (!m_editTargetWallComponent) {
        return;
    }

    m_editTargetWallComponent->SetEditOverlayVisible(m_isWallEditMode);
    m_editTargetWallComponent->SetSelectedEditCells(m_selectedEditCells);
}

void GameScene::SelectCurrentEditCell()
{
    int cellIndex = -1;
    if (!TryGetEditCellFromAim(cellIndex)) {
        m_hoveredEditCell = -1;
        return;
    }

    m_hoveredEditCell = cellIndex;
    if (cellIndex >= 0 && cellIndex < static_cast<int>(m_selectedEditCells.size())) {
        m_selectedEditCells[cellIndex] = true;
    }
}

bool GameScene::TryGetEditCellFromAim(int& cellIndex) const
{
    cellIndex = -1;
    if (!m_editTargetWallComponent) {
        return false;
    }

    const BuildingPiecePlacement& placement = m_editTargetWallComponent->GetPlacement();
    const int screenWidth = std::max(1, static_cast<int>(Application::GetWidth()));
    const int screenHeight = std::max(1, static_cast<int>(Application::GetHeight()));
    const float mouseX = static_cast<float>(CDirectInput::GetInstance().GetMousePosX());
    const float mouseY = static_cast<float>(CDirectInput::GetInstance().GetMousePosY());
    m_debugEditMouseX = mouseX;
    m_debugEditMouseY = mouseY;
    m_debugEditPlaneHit = false;
    m_debugEditInsideWall = false;

    if (mouseX < 0.0f || mouseX > static_cast<float>(screenWidth)
        || mouseY < 0.0f || mouseY > static_cast<float>(screenHeight)) {
        return false;
    }

    const Matrix4x4 view = CameraManager::GetViewMatrix();
    const Matrix4x4 projection = CameraManager::GetProjectionMatrix();
    const Matrix4x4 world = Matrix4x4::Identity;
    const Vector3 nearPoint = utility::UnprojectSimpleMath(
        Vector3(mouseX, mouseY, 0.0f),
        0.0f,
        0.0f,
        static_cast<float>(screenWidth),
        static_cast<float>(screenHeight),
        0.0f,
        1.0f,
        projection,
        view,
        world);
    const Vector3 farPoint = utility::UnprojectSimpleMath(
        Vector3(mouseX, mouseY, 1.0f),
        0.0f,
        0.0f,
        static_cast<float>(screenWidth),
        static_cast<float>(screenHeight),
        0.0f,
        1.0f,
        projection,
        view,
        world);

    Vector3 rayDirection = farPoint - nearPoint;
    if (rayDirection.LengthSquared() <= 0.000001f) {
        return false;
    }
    rayDirection.Normalize();

    const Vector3 wallForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
    const float denominator = rayDirection.Dot(wallForward);
    if (std::abs(denominator) <= 0.000001f) {
        return false;
    }

    const float t = (placement.position - nearPoint).Dot(wallForward) / denominator;
    if (t < 0.0f) {
        return false;
    }
    m_debugEditPlaneHit = true;

    const Vector3 hitPosition = nearPoint + rayDirection * t;
    const Vector3 wallRight = CalculateViewRightForWall(placement);
    const Vector3 toHit = hitPosition - placement.position;
    const float localX = toHit.Dot(wallRight);
    const float localY = toHit.y;
    m_debugEditLocalX = localX;
    m_debugEditLocalY = localY;
    const float halfSize = placement.gridSize * 0.5f;
    const float cellSize = placement.gridSize / 3.0f;

    constexpr float kCellHitPadding = 3.0f;
    if (localX < -halfSize - kCellHitPadding || localX > halfSize + kCellHitPadding
        || localY < -halfSize - kCellHitPadding || localY > halfSize + kCellHitPadding) {
        return false;
    }
    m_debugEditInsideWall = true;

    const float clampedLocalX = std::clamp(localX, -halfSize + 0.001f, halfSize - 0.001f);
    const float clampedLocalY = std::clamp(localY, -halfSize + 0.001f, halfSize - 0.001f);
    const int column = std::clamp(
        static_cast<int>((clampedLocalX + halfSize) / cellSize),
        0,
        2);
    const int row = std::clamp(
        static_cast<int>((halfSize - clampedLocalY) / cellSize),
        0,
        2);

    cellIndex = row * 3 + column;
    return true;
}

bool GameScene::ApplySelectedEditPattern()
{
    if (!m_editTargetWallComponent) {
        return false;
    }

    const std::array<bool, 9> centerPattern = {
        false, false, false,
        false, true, false,
        false, false, false
    };
    const std::array<bool, 9> leftLowerPattern = {
        false, false, false,
        true, true, false,
        true, true, false
    };
    const std::array<bool, 9> rightLowerPattern = {
        false, false, false,
        false, true, true,
        false, true, true
    };

    BuildingPiecePlacement editedPlacement = m_editTargetWallComponent->GetPlacement();
    if (IsSelectedPattern(centerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            true, false, true,
            true, true, true
        };
    }
    else if (IsSelectedPattern(leftLowerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            false, false, true,
            false, false, true
        };
    }
    else if (IsSelectedPattern(rightLowerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            true, false, false,
            true, false, false
        };
    }
    else {
        return false;
    }

    m_buildingManager.UpdatePiecePlacement(m_editTargetWallComponent, editedPlacement);
    m_lastEditMessage = "Edit Applied";
    return true;
}

bool GameScene::IsSelectedPattern(const std::array<bool, 9>& pattern) const
{
    for (std::size_t index = 0; index < m_selectedEditCells.size(); ++index) {
        if (m_selectedEditCells[index] != pattern[index]) {
            return false;
        }
    }
    return true;
}

std::string GameScene::BuildSelectedCellsText() const
{
    std::ostringstream stream;
    bool first = true;
    stream << "{";
    for (std::size_t index = 0; index < m_selectedEditCells.size(); ++index) {
        if (!m_selectedEditCells[index]) {
            continue;
        }

        if (!first) {
            stream << ",";
        }
        stream << (index + 1);
        first = false;
    }
    stream << "}";
    return stream.str();
}

// -----------------------------
//  ステージ配置(Plain Wall/Floor/Stairs)をファイルへ保存する。
//  Playerが自由に建築する編集可能な壁(isEditable=true)は保存対象外。
// -----------------------------
bool GameScene::SaveStageLayout() const
{
    std::ofstream file(kStageLayoutFileName);
    if (!file) {
        return false;
    }

    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.placement.isEditable) {
            continue;
        }

        const BuildingPiecePlacement& placement = record.placement;
        file << static_cast<int>(placement.type) << ' '
            << placement.position.x << ' ' << placement.position.y << ' ' << placement.position.z << ' '
            << placement.size.x << ' ' << placement.size.y << ' ' << placement.size.z << ' '
            << placement.yawQuarterTurns << '\n';
    }

    return true;
}

// -----------------------------
//  ステージ配置(Plain Wall/Floor/Stairs)をファイルから読み込む。
// -----------------------------
bool GameScene::LoadStageLayout()
{
    std::ifstream file(kStageLayoutFileName);
    if (!file) {
        return false;
    }

    int typeValue = 0;
    Vector3 position;
    Vector3 size;
    int yawQuarterTurns = 0;

    while (file >> typeValue >> position.x >> position.y >> position.z
        >> size.x >> size.y >> size.z >> yawQuarterTurns) {
        BuildingPiecePlacement placement;
        placement.type = static_cast<BuildingType>(std::clamp(typeValue, 0, 2));
        placement.position = position;
        placement.size = size;
        placement.yawQuarterTurns = yawQuarterTurns;
        placement.isEditable = false;
        placement.isFixedGeometry = true;

        if (placement.type == BuildingType::Wall) {
            placement.gridSize = std::max(size.x, size.y);
            placement.wallThickness = size.z;
            const bool wallRunsAlongZ = (std::abs(placement.yawQuarterTurns) % 2) != 0;
            if (wallRunsAlongZ) {
                placement.gridCoord.x = static_cast<int>(std::round(position.x / placement.gridSize));
                placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
            }
            else {
                placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
                placement.gridCoord.z = static_cast<int>(std::round(position.z / placement.gridSize));
            }
            placement.gridCoord.y = static_cast<int>(std::round((position.y - kBuildingGroundY) / placement.gridSize - 0.5f));
        }
        else {
            placement.gridSize = std::max(size.x, size.z);
            placement.wallThickness = size.y;
            placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
            placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
            const float topY = position.y + size.y * 0.5f;
            placement.gridCoord.y = static_cast<int>(std::round(topY / std::max(1.0f, placement.wallThickness)));
        }

        GameObject* pieceObject = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
        if (!pieceObject) {
            continue;
        }

        auto* pieceComponent = pieceObject->AddComponent<BuildingPieceComponent>();
        if (!pieceComponent) {
            pieceObject->Destroy();
            continue;
        }

        Color pieceColor = kPlainWallColor;
        if (placement.type == BuildingType::Floor) {
            pieceColor = kPlainFloorColor;
        }
        else if (placement.type == BuildingType::Stairs) {
            pieceColor = kPlainStairsColor;
        }

        pieceComponent->SetPreview(false);
        pieceComponent->SetPlacement(placement);
        pieceComponent->ResetWallCells();
        pieceComponent->SetColor(pieceColor);

        placement.wallCells = pieceComponent->GetWallCells();
        m_buildingManager.RegisterPlacedPiece(pieceObject, pieceComponent, placement);
    }

    return true;
}

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  AIが手動操作なしで建築・編集を検証するためのデバッグスクリプト。
//  1行1コマンドのテキストファイル(DebugScript.txt)を起動時に読み込み、
//  キー/マウス入力を介さず既存のprivate関数を直接呼び出して実行する。
//
//  対応コマンド:
//    TELEPORT x y z            Playerを指定座標へ瞬間移動する
//    FACE_YAW n                 Playerの向きを4方向(0-3)のいずれかにする
//    START_PLAYING               Playing状態を開始する(移動・重力もこれで有効化)
//    SET_BUILD_MODE mode        EditableWall/PlainWall/PlainFloor/PlainStairs
//    PLACE                      現在のプレビュー位置へ配置する
//    UNDO                       最後に置いたピースを削除する
//    BEGIN_EDIT                  正面のEditable Wallの編集を開始する
//    SELECT_PATTERN name        center/left_lower/right_lower のいずれかを選択する
//    APPLY_EDIT                 選択パターンを適用する
//    CANCEL_EDIT                  壁編集を終了する
//    WAIT ms                    指定ミリ秒待つ(次のPresentまで結果を反映させる用)
//    SCREENSHOT name             debug_output/name.png へ保存する
//    # から始まる行、空行は無視する
// -----------------------------
#pragma region AIデバッグスクリプト

namespace
{
constexpr const char* kDebugScriptFileName = "DebugScript.txt";
constexpr const char* kDebugScreenshotDirectory = "debug_output";
}

void GameScene::LoadDebugScriptIfPresent()
{
    std::ifstream file(kDebugScriptFileName);
    if (!file) {
        return;
    }

    m_debugScriptLines.clear();
    std::string line;
    while (std::getline(file, line)) {
        m_debugScriptLines.push_back(line);
    }

    m_debugScriptIndex = 0;
    m_debugScriptWaitRemainingMicroseconds = 0;
    m_pendingScreenshotName.clear();
    m_debugScriptActive = !m_debugScriptLines.empty();
    m_debugScriptStatus = m_debugScriptActive ? "Running" : "Empty Script";
}

void GameScene::UpdateDebugScript(uint64_t deltatime)
{
    if (!m_debugScriptActive) {
        return;
    }

    if (m_debugScriptWaitRemainingMicroseconds > 0) {
        m_debugScriptWaitRemainingMicroseconds =
            (deltatime < m_debugScriptWaitRemainingMicroseconds)
            ? (m_debugScriptWaitRemainingMicroseconds - deltatime)
            : 0;
        return;
    }

    // WAIT/SCREENSHOTに当たるまで、1フレームで複数コマンドをまとめて処理する。
    while (m_debugScriptIndex < m_debugScriptLines.size()) {
        const std::string line = m_debugScriptLines[m_debugScriptIndex];
        ++m_debugScriptIndex;
        ExecuteDebugScriptLine(line);
        if (m_debugScriptWaitRemainingMicroseconds > 0 || !m_pendingScreenshotName.empty()) {
            break;
        }
    }

    if (m_debugScriptIndex >= m_debugScriptLines.size()) {
        m_debugScriptActive = false;
        m_debugScriptStatus = "Finished";
    }
}

void GameScene::ExecuteDebugScriptLine(const std::string& line)
{
    std::istringstream stream(line);
    std::string command;
    stream >> command;

    if (command.empty() || command[0] == '#') {
        return;
    }

    if (command == "TELEPORT") {
        ExecuteDebugScriptTeleport(stream);
    }
    else if (command == "FACE_YAW") {
        ExecuteDebugScriptFaceYaw(stream);
    }
    else if (command == "START_PLAYING") {
        RestartStage();
    }
    else if (command == "SET_BUILD_MODE") {
        ExecuteDebugScriptSetBuildMode(stream);
    }
    else if (command == "PLACE") {
        TryPlacePreviewWall();
    }
    else if (command == "UNDO") {
        DeleteLastWall();
    }
    else if (command == "BEGIN_EDIT") {
        TryBeginWallEdit();
    }
    else if (command == "SELECT_PATTERN") {
        ExecuteDebugScriptSelectPattern(stream);
    }
    else if (command == "APPLY_EDIT") {
        ApplySelectedEditPattern();
    }
    else if (command == "CANCEL_EDIT") {
        CancelWallEdit();
    }
    else if (command == "WAIT") {
        ExecuteDebugScriptWait(stream);
    }
    else if (command == "SCREENSHOT") {
        ExecuteDebugScriptScreenshot(stream);
    }
    else {
        m_debugScriptStatus = "Unknown Command: " + command;
    }
}

void GameScene::ExecuteDebugScriptTeleport(std::istringstream& args)
{
    Vector3 position;
    if (!(args >> position.x >> position.y >> position.z)) {
        m_debugScriptStatus = "TELEPORT: bad args";
        return;
    }

    m_playerTeleportPosition = position;
    TeleportPlayerToDebugPosition();
}

void GameScene::ExecuteDebugScriptFaceYaw(std::istringstream& args)
{
    int quarterTurns = 0;
    if (!(args >> quarterTurns)) {
        m_debugScriptStatus = "FACE_YAW: bad args";
        return;
    }

    if (!m_playerObject) {
        return;
    }

    // CalculateBuildForward側の逆算(playerYaw = rotation.y - PI)に合わせて設定する。
    Vector3 rotation = m_playerObject->GetTransform().GetRotation();
    rotation.y = static_cast<float>(quarterTurns) * PI * 0.5f + PI;
    m_playerObject->GetTransform().SetRotation(rotation);
}

void GameScene::ExecuteDebugScriptSetBuildMode(std::istringstream& args)
{
    std::string modeName;
    if (!(args >> modeName)) {
        m_debugScriptStatus = "SET_BUILD_MODE: bad args";
        return;
    }

    if (modeName == "EditableWall") {
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }
    else if (modeName == "PlainWall") {
        m_buildPieceMode = BuildPieceMode::PlainWall;
    }
    else if (modeName == "PlainFloor") {
        m_buildPieceMode = BuildPieceMode::PlainFloor;
    }
    else if (modeName == "PlainStairs") {
        m_buildPieceMode = BuildPieceMode::PlainStairs;
    }
    else {
        m_debugScriptStatus = "SET_BUILD_MODE: unknown mode " + modeName;
        return;
    }

    m_isBuildingMode = true;
    RefreshWallPreview();
}

void GameScene::ExecuteDebugScriptSelectPattern(std::istringstream& args)
{
    std::string patternName;
    if (!(args >> patternName)) {
        m_debugScriptStatus = "SELECT_PATTERN: bad args";
        return;
    }

    // ApplySelectedEditPatternが認識する3パターンと同じ配列を直接設定する
    // (マウスレイを介さないことでDirectInputの自動操作の限界を回避する)。
    if (patternName == "center") {
        m_selectedEditCells = {
            false, false, false,
            false, true, false,
            false, false, false
        };
    }
    else if (patternName == "left_lower") {
        m_selectedEditCells = {
            false, false, false,
            true, true, false,
            true, true, false
        };
    }
    else if (patternName == "right_lower") {
        m_selectedEditCells = {
            false, false, false,
            false, true, true,
            false, true, true
        };
    }
    else {
        m_debugScriptStatus = "SELECT_PATTERN: unknown pattern " + patternName;
        return;
    }

    RefreshEditOverlay();
}

void GameScene::ExecuteDebugScriptWait(std::istringstream& args)
{
    float milliseconds = 0.0f;
    if (!(args >> milliseconds)) {
        m_debugScriptStatus = "WAIT: bad args";
        return;
    }

    m_debugScriptWaitRemainingMicroseconds = static_cast<uint64_t>(std::max(0.0f, milliseconds) * 1000.0f);
}

void GameScene::ExecuteDebugScriptScreenshot(std::istringstream& args)
{
    std::string name;
    if (!(args >> name)) {
        name = "screenshot";
    }

    m_pendingScreenshotName = name;
}

void GameScene::CaptureDebugScreenshotIfPending()
{
    if (m_pendingScreenshotName.empty()) {
        return;
    }

    const std::string name = m_pendingScreenshotName;
    m_pendingScreenshotName.clear();

    std::error_code ec;
    std::filesystem::create_directories(kDebugScreenshotDirectory, ec);

    IDXGISwapChain* swapChain = Renderer::GetSwapChain();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
        m_debugScriptStatus = "Screenshot Failed (GetBuffer)";
        return;
    }

    const std::string path = std::string(kDebugScreenshotDirectory) + "/" + name + ".png";
    const std::wstring widePath = std::filesystem::path(path).wstring();

    const HRESULT hr = DirectX::SaveWICTextureToFile(
        Renderer::GetDeviceContext(),
        backBuffer.Get(),
        GUID_ContainerFormatPng,
        widePath.c_str());

    m_debugScriptStatus = SUCCEEDED(hr) ? ("Screenshot: " + path) : "Screenshot Failed (Save)";
}

#pragma endregion
#endif

// -----------------------------
//  本編用Sceneの描画入口。
// -----------------------------
void GameScene::OnDraw(uint64_t deltatime)
{
    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();
    if (m_showPlayerCollision && m_playerObject) {
        Capsule capsule(m_playerCollisionRadius, m_playerCollisionHeight);
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        capsule.Draw(Matrix4x4::CreateTranslation(playerPosition), Color(1.0f, 0.9f, 0.1f, 0.35f));
    }
    (void)deltatime;

#if GAME_ENABLE_GAME_UI
    DrawGameUI();
#endif
}

#if GAME_ENABLE_GAME_UI
// -----------------------------
//  本編用ゲームUI(Title/HUD/Clear/GameOver)を描画する。
// -----------------------------
#pragma region GameUI

void GameScene::DrawGameUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    if (m_gameState == GameState::Playing) {
        ImGui::SetNextWindowPos(ImVec2(24.0f, 24.0f), ImGuiCond_Always);
        ImGui::Begin("##PlayHud", nullptr, kOverlayFlags);
        ImGui::SetWindowFontScale(1.15f);
        ImGui::Text("OBJECTIVE: Reach the GOAL ahead");
        ImGui::Text("WASD Move / Shift Dash / Space Jump");
        ImGui::Text("B Build / LClick or Enter Place / F Edit / Backspace Undo");
        if (m_isWallEditMode) {
            ImGui::Text("EDIT MODE: ON");
        }
        else if (m_isBuildingMode) {
            ImGui::Text("BUILD MODE: ON");
        }
        ImGui::End();
        return;
    }

    const char* headline = nullptr;
    const char* subline = nullptr;
    switch (m_gameState) {
    case GameState::Title:
        headline = "TPS BUILD ACTION";
        subline = "Press ENTER or SPACE to Start";
        break;
    case GameState::Clear:
        headline = "STAGE CLEAR!";
        subline = "Press ENTER or SPACE to Retry";
        break;
    case GameState::GameOver:
        headline = "GAME OVER";
        subline = "Press ENTER or SPACE to Retry";
        break;
    default:
        return;
    }

    ImGui::SetNextWindowPos(ImVec2(screenWidth * 0.5f, screenHeight * 0.4f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("##StateOverlay", nullptr, kOverlayFlags);
    ImGui::SetWindowFontScale(2.4f);
    ImGui::Text("%s", headline);
    ImGui::SetWindowFontScale(1.2f);
    ImGui::Text("%s", subline);
    ImGui::End();
}

#pragma endregion
#endif

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

// -----------------------------
//  GameScene用DebugUIを描画する。
// -----------------------------
void GameScene::DrawDebugWindow()
{
    // GameSceneの最小状態を確認するためのDebugUI。
    ImGui::Begin("\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE3\x82\xB7\xE3\x83\xBC\xE3\x83\xB3");
    ImGui::Text("GameObject\xE6\x95\xB0: %d", static_cast<int>(GetGameObjectCount()));
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC: %s", m_playerObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2: %s", m_groundObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2\xE6\x8E\xA5\xE5\x9C\xB0: %s",
        (m_playerGroundCollisionComponent && m_playerGroundCollisionComponent->IsGrounded()) ? "ON" : "OFF");
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        ImGui::Text("Player Pos: %.1f, %.1f, %.1f",
            playerPosition.x,
            playerPosition.y,
            playerPosition.z);
    }
    ImGui::Text("Building Collision: %s",
        (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
    const char* gameStateNames[] = { "Title", "Playing", "Clear", "GameOver" };
    ImGui::Text("Game State: %s", gameStateNames[static_cast<int>(m_gameState)]);
    ImGui::Text("Live Grid Size: %.1f / Wall Thickness: %.1f", m_buildGridSpacing, m_wallThickness);
    ImGui::Text("Player Collision Height: %.1f / Doorway(Live): %.1f",
        m_playerCollisionHeight,
        m_buildGridSpacing * 7.0f / 12.0f);
    if (ImGui::Checkbox("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE8\xA1\xA8\xE7\xA4\xBA", &m_isBuildGridVisible)) {
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        }
    }
    ImGui::Text("Animation State: %s",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentStateName() : "None");
    ImGui::Text("Animation Ready: %s",
        (m_playerAnimationComponent && m_playerAnimationComponent->IsAnimationReady()) ? "ON" : "OFF");
    ImGui::Text("Animation Clips: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetLoadedClipCount() : 0);
    ImGui::Text("Skin Vertices: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetSkinnedVertexCount() : 0);
    ImGui::Text("\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD" "Camera: %s", CameraManager::GetActiveCameraName().c_str());
    if (ImGui::Button("Save Debug Values")) {
        SaveDebugSettings();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Debug Values")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
        }
    }
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("DebugFreeCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif
    ImGui::End();
}

void GameScene::DrawPlayerInformationWindow()
{
    ImGui::Begin("Player Information");

    if (!m_playerObject) {
        ImGui::Text("Player: None");
        ImGui::End();
        return;
    }

    TransformComponent& transform = m_playerObject->GetTransform();

    if (ImGui::CollapsingHeader("PRS", ImGuiTreeNodeFlags_DefaultOpen)) {
        Vector3 position = transform.GetPosition();
        Vector3 rotation = transform.GetRotation();
        Vector3 scale = transform.GetScale();

        float positionValues[3] = { position.x, position.y, position.z };
        float rotationValues[3] = {
            RadiansToDegrees(rotation.x),
            RadiansToDegrees(rotation.y),
            RadiansToDegrees(rotation.z)
        };
        float scaleValues[3] = { scale.x, scale.y, scale.z };

        if (ImGui::DragFloat3("Position", positionValues, 1.0f, -1000.0f, 1000.0f)) {
            transform.SetPosition(Vector3(positionValues[0], positionValues[1], positionValues[2]));
        }
        if (ImGui::DragFloat3("Rotation", rotationValues, 1.0f, -360.0f, 360.0f)) {
            transform.SetRotation(Vector3(
                DegreesToRadians(rotationValues[0]),
                DegreesToRadians(rotationValues[1]),
                DegreesToRadians(rotationValues[2])));
        }
        if (ImGui::DragFloat3("Scale", scaleValues, 0.1f, 0.01f, 100.0f)) {
            transform.SetScale(Vector3(scaleValues[0], scaleValues[1], scaleValues[2]));
        }

        if (ImGui::Button("Save PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->SaveCurrentTransformToFile();
        }
        ImGui::SameLine();
        if (ImGui::Button("Load PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->LoadTransformFromFileIfExists();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->ResetTransformToInitialValue();
        }
    }

    if (ImGui::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Move Speed", &m_playerMoveSpeed, 1.0f, 600.0f);
        changed |= ImGui::SliderFloat("Sprint Speed", &m_playerSprintSpeed, 1.0f, 900.0f);
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Mouse Sensitivity", &m_tpsMouseSensitivity, 0.0001f, 0.02f, "%.4f");
        changed |= ImGui::SliderFloat("Camera Distance", &m_tpsCameraDistance, 60.0f, 500.0f);
        changed |= ImGui::SliderFloat("Camera Height", &m_tpsCameraTargetHeight, 10.0f, 160.0f);
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Jump", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Jump Power", &m_playerJumpPower, 0.0f, 1200.0f);
        changed |= ImGui::SliderFloat("Gravity", &m_playerGravity, 0.0f, 2400.0f);
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Collision", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Collision Radius", &m_playerCollisionRadius, 1.0f, 120.0f);
        changed |= ImGui::SliderFloat("Collision Height", &m_playerCollisionHeight, 1.0f, 300.0f);
        changed |= ImGui::Checkbox("Collision Visible", &m_showPlayerCollision);
        if (changed) {
            ApplyPlayerDebugParameters();
        }
        ImGui::Text("Building Collision: %s",
            (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
    }

    if (ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button("Reset Position")) {
            ResetPlayerPosition();
        }
        ImGui::InputFloat3("Teleport", &m_playerTeleportPosition.x);
        ImGui::SameLine();
        if (ImGui::Button("Apply Teleport")) {
            TeleportPlayerToDebugPosition();
        }
    }

    ImGui::End();
}

// -----------------------------
//  建築システム用DebugUIを描画する。
// -----------------------------
void GameScene::DrawBuildingDebugWindow()
{
    ImGui::Begin("\xE5\xBB\xBA\xE7\xAF\x89");

    if (ImGui::Checkbox("Build Mode (B)", &m_isBuildingMode)) {
        RefreshWallPreview();
    }

    ImGui::Text("Placing:");
    int pieceModeValue = static_cast<int>(m_buildPieceMode);
    bool pieceModeChanged = false;
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("Editable Wall", &pieceModeValue, static_cast<int>(BuildPieceMode::EditableWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("Plain Wall", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("Plain Floor", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainFloor));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("Plain Stairs", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainStairs));
    if (pieceModeChanged) {
        m_buildPieceMode = static_cast<BuildPieceMode>(pieceModeValue);
        RefreshWallPreview();
    }

    ImGui::Checkbox("Grid Visible", &m_isBuildGridVisible);

    bool settingsChanged = false;
    int gridSizeValue = static_cast<int>(m_buildGridSpacing);
    if (ImGui::SliderInt("Grid Size", &gridSizeValue, static_cast<int>(kMinimumGridSize), static_cast<int>(kMaximumGridSize))) {
        m_buildGridSpacing = static_cast<float>(gridSizeValue);
        settingsChanged = true;
    }
    settingsChanged |= ImGui::SliderFloat("Wall Thickness", &m_wallThickness, 1.0f, 80.0f);
    settingsChanged |= ImGui::SliderFloat("Build Distance", &m_buildDistance, 40.0f, 900.0f);
    settingsChanged |= ImGui::SliderFloat("Max Distance", &m_buildMaxDistance, 80.0f, 1200.0f);
    settingsChanged |= ImGui::SliderFloat("Edit Distance", &m_editDistance, 1.0f, 900.0f);

    if (settingsChanged) {
        ApplyDebugSettings();
    }

    ImGui::Text("Wall Count: %d / %d", static_cast<int>(m_buildingManager.GetPlacedCount()), static_cast<int>(kMaxWallCount));
    ImGui::Text("Placeable: %s", m_isWallPreviewPlaceable ? "OK" : "NG");
    ImGui::Text("Edit Mode: %s", m_isWallEditMode ? "ON" : "OFF");
    const auto& placedPieces = m_buildingManager.GetPieces();
    if (!placedPieces.empty()) {
        const auto& cells = placedPieces.back().placement.wallCells;
        ImGui::Text("Last Wall Collision Cells");
        ImGui::Text("Top: %s/%s/%s", cells[0] ? "ON" : "OFF", cells[1] ? "ON" : "OFF", cells[2] ? "ON" : "OFF");
        ImGui::Text("Mid: %s/%s/%s", cells[3] ? "ON" : "OFF", cells[4] ? "ON" : "OFF", cells[5] ? "ON" : "OFF");
        ImGui::Text("Bot: %s/%s/%s", cells[6] ? "ON" : "OFF", cells[7] ? "ON" : "OFF", cells[8] ? "ON" : "OFF");
    }
    ImGui::Text("Preview Pos: %.1f, %.1f, %.1f",
        m_wallPreviewPlacement.position.x,
        m_wallPreviewPlacement.position.y,
        m_wallPreviewPlacement.position.z);
    ImGui::Text("Preview Grid: %d, %d, %d",
        m_wallPreviewPlacement.gridCoord.x,
        m_wallPreviewPlacement.gridCoord.y,
        m_wallPreviewPlacement.gridCoord.z);
    ImGui::Text("Yaw Quarter: %d", m_wallYawQuarterTurns);

    if (ImGui::Button("Place Wall")) {
        TryPlacePreviewWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("Undo Last Wall")) {
        DeleteLastWall();
    }

    if (ImGui::Button("Clear Walls")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("Save Stage Layout")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload Stage Layout")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
    }

    if (!m_lastEditMessage.empty()) {
        ImGui::Text("Edit Message: %s", m_lastEditMessage.c_str());
    }
    ImGui::Text("Keys: B Build / LClick or Enter Place / F Edit / Backspace Undo");

    ImGui::Separator();
    ImGui::Text("AI Debug Script: %s", m_debugScriptActive ? "RUNNING" : "IDLE");
    ImGui::Text("Script Line: %d / %d",
        static_cast<int>(m_debugScriptIndex),
        static_cast<int>(m_debugScriptLines.size()));
    if (!m_debugScriptStatus.empty()) {
        ImGui::Text("Status: %s", m_debugScriptStatus.c_str());
    }
    if (ImGui::Button("Reload DebugScript.txt")) {
        LoadDebugScriptIfPresent();
    }

    ImGui::End();
}

void GameScene::DrawWallEditDebugWindow()
{
    if (!m_isWallEditMode) {
        return;
    }

    ImGui::Begin("\xE5\xA3\x81\xE7\xB7\xA8\xE9\x9B\x86");
    ImGui::Text("Edit Mode: ON");
    ImGui::Text("Target Wall: %s", m_editTargetWallComponent ? "OK" : "None");
    ImGui::Text("Edit Distance: %.1f", m_editDistance);
    ImGui::Text("Mouse: %.1f, %.1f", m_debugEditMouseX, m_debugEditMouseY);
    ImGui::Text("Hit: %s / Inside: %s", m_debugEditPlaneHit ? "ON" : "OFF", m_debugEditInsideWall ? "ON" : "OFF");
    ImGui::Text("Local: %.1f, %.1f", m_debugEditLocalX, m_debugEditLocalY);
    ImGui::Text("Hovered Cell: %d", m_hoveredEditCell >= 0 ? m_hoveredEditCell + 1 : 0);
    const std::string selectedCellsText = BuildSelectedCellsText();
    ImGui::Text("Selected Cells: %s", selectedCellsText.c_str());
    if (!m_lastEditMessage.empty()) {
        ImGui::Text("%s", m_lastEditMessage.c_str());
    }
    if (ImGui::Button("Cancel Edit (F)")) {
        CancelWallEdit();
    }
    ImGui::End();
}

#pragma endregion
#endif

// -----------------------------
//  本編用Sceneの終了入口。
// -----------------------------
void GameScene::OnDispose()
{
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
    m_playerControllerComponent = nullptr;
    m_playerGroundCollisionComponent = nullptr;
    m_playerTransformDebugComponent = nullptr;
}

