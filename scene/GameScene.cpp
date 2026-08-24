// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameScene.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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
#include "system/Sound/SoundManager.h"
#include "system/utility.h"
#include "scene/LoadingScene.h"
#include "scene/StageClearScene.h"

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

// Y=-5(上面-3)は、Plain Floor(y=-1、厚み2→上面0/下面-2)の下面より低く保ち、
// 装飾用地面とPlain Floorの上面が同じ高さになって起きていたZファイティング
// (カメラを動かすと地面がチカチカする不具合)を避けるための値。
const Vector3 kGroundInitialPosition(0.0f, -5.0f, 0.0f);
const Vector3 kGroundInitialSize(1200.0f, 4.0f, 1200.0f);
const Color kGroundInitialColor(0.22f, 0.30f, 0.24f, 1.0f);

constexpr float kPlayerFootOffset = 0.0f;
// スタート部屋(5x5Grid, X/Z=0..4)の中央セル(2,2)。仕様書のGrid座標系(1マス=1Grid=
// m_buildGridSpacing)に合わせ、ワールド座標は(gridX+0.5)*GridSizeで計算する。
const Vector3 kPlayerInitialPosition(225.0f, kPlayerFootOffset, 225.0f);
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

const Color kWallPlacedColor(0.55f, 0.30f, 0.12f, 1.0f);
const Color kWallPreviewValidColor(0.10f, 0.80f, 0.45f, 0.55f);
const Color kWallPreviewInvalidColor(0.90f, 0.18f, 0.12f, 0.55f);

// Plain Wall/Floor/Stairs(編集不可のステージ用ピース)は、Playerが建築する
// 編集可能な壁(茶色)と見分けが付くよう、種類ごとに別の色で表示する。
const Color kPlainWallColor(0.55f, 0.55f, 0.58f, 1.0f);
const Color kPlainFloorColor(0.45f, 0.40f, 0.32f, 1.0f);
const Color kPlainStairsColor(0.70f, 0.55f, 0.20f, 1.0f);

// Plain Floor/Stairsの厚みの調整範囲。実際の値はm_plainThickness(CreateStageウィンドウ)。
constexpr float kMinimumPlainThickness = 2.0f;
constexpr float kMaximumPlainThickness = 80.0f;

// ステージ上のスタート/ゴール目印は薄い板として表示する。
constexpr float kStageMarkerSize = 48.0f;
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

#if GAME_ENABLE_GAME_UI
    // 画面中央の建築カーソル(照準)用テクスチャ。Debug/Releaseどちらでも読み込む。
    m_cursorTextureReady = m_cursorTexture.Load(std::string("assets/texture/cursor_01.png"));
#endif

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
    m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        DrawPlayerInformationWindow();
        DrawBuildingDebugWindow();
        DrawCreateStageDebugWindow();
        DrawWallEditDebugWindow();
        DrawSoundDebugWindow();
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
        else if (key == "PlainThickness") {
            m_plainThickness = std::clamp(value, kMinimumPlainThickness, kMaximumPlainThickness);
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
    file << "PlayerYawFollowDeadzoneDegrees " << m_playerYawFollowDeadzoneDegrees << '\n';
    file << "PlayerYawFollowTurnSpeedDegrees " << m_playerYawFollowTurnSpeedDegrees << '\n';
    file << "PlayerCollisionRadius " << m_playerCollisionRadius << '\n';
    file << "PlayerCollisionHeight " << m_playerCollisionHeight << '\n';
    file << "PlayerCollisionVisible " << (m_showPlayerCollision ? 1 : 0) << '\n';
    file << "BuildGridVisible " << (m_isBuildGridVisible ? 1 : 0) << '\n';
    file << "GridSize " << m_buildGridSpacing << '\n';
    file << "WallThickness " << m_wallThickness << '\n';
    file << "PlainThickness " << m_plainThickness << '\n';
    file << "BuildDistance " << m_buildDistance << '\n';
    file << "BuildMaxDistance " << m_buildMaxDistance << '\n';
    file << "EditDistance " << m_editDistance << '\n';
    file << "TimeLimit " << m_stageTimeLimitSeconds << '\n';
    return true;
}

void GameScene::ApplyDebugSettings()
{
    NormalizeBuildingGridSettings();

    if (m_tpsCamera) {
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

    // 仕様書指定の編集壁4枚(直線通路2枚+曲がり角2枚)。isEditable=trueのため
    // StageLayout.txt(Plain Wall/Floor/Stairs専用)の保存/読込対象外であり、
    // ここで直接組み立てる。
    CreateDesignedEditableWalls();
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
//  指定したグリッド座標・向きへ、編集可能(isEditable=true)かつ固定ジオメトリ
//  (isFixedGeometry=true、ライブGrid設定変更の影響を受けない)の壁を1枚配置する。
//  TryPlacePreviewWallと同じ「GameObject作成→Component追加→BuildingManagerへ登録」
//  という既存の建築ピース生成経路をそのまま再利用する。
// -----------------------------
void GameScene::PlaceDesignedEditableWall(int gridX, int gridZ, int yawQuarterTurns)
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.gridCoord = BuildingGridCoord{ gridX, 0, gridZ };
    placement.yawQuarterTurns = yawQuarterTurns;
    placement.size = m_wallSize;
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
    UpdateGameStateSystem(deltatime);

    // プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする(Alt押下中/壁編集中は解放)。
    UpdateCursorCaptureState();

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
        // 通常のBuild ModeとCreateStage Modeを同時に有効化しない。
        ResetToEditableWallIfLeavingCreateStageMode();
    }

    if (input.CheckKeyBufferTrigger(DIK_C)) {
        SetCreateStageMode(!m_isCreateStageMode);
    }

    RefreshWallPreview();

    if (m_isCreateStageMode) {
        // CreateStage Mode中は1/2/3キーでPlain Wall/Floor/Stairsを即座に配置する。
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

    if (m_isBuildingMode
        && (input.GetMouseLButtonTrigger() || input.CheckKeyBufferTrigger(DIK_RETURN))) {
        TryPlacePreviewWall();
    }

    if (input.CheckKeyBufferTrigger(DIK_BACK)) {
        DeleteLastWall();
    }

    if (input.CheckKeyBufferTrigger(DIK_X)) {
        TryDestroyPieceUnderCursor();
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
//  プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする。
//  壁編集中(マウスでセルを狙う必要がある)は表示に戻すが、ウィンドウ外へ
//  出て操作不能にならないようウィンドウ内固定(ClipCursor)はそのまま維持する。
//  Altキーを押している間は非表示/固定の両方を解放する(デバッグ用の逃げ道)。
// -----------------------------
void GameScene::UpdateCursorCaptureState()
{
    auto& input = CDirectInput::GetInstance();

    const bool altHeld = input.CheckKeyBuffer(DIK_LMENU) || input.CheckKeyBuffer(DIK_RMENU);
    const bool isPlaying = (m_gameState == GameState::Playing);
    const bool shouldHide = isPlaying && !m_isWallEditMode && !altHeld;
    const bool shouldConfine = isPlaying && !altHeld;

    input.UpdateCursorCapture(shouldHide, shouldConfine);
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
    const float thickness = m_plainThickness;
    placement.size = Vector3(gridSize, thickness, gridSize);
    placement.gridSize = gridSize;
    placement.wallThickness = thickness;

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

    const int gridX = static_cast<int>(std::floor(targetPosition.x / gridSize));
    const int gridZ = static_cast<int>(std::floor(targetPosition.z / gridSize));

    // Floor/Stairsは壁と同じグリッド層(gridSize単位)の境界にスナップする。
    // これにより、1つの壁ピースの一番下・一番上のどちらにもぴったり接続できる。
    // カーソルを見上げている間は、Playerが今いる層ではなく1段上(頭上の床/天井)を
    // 候補にする(動画20〜23秒付近の「見上げると頭上の床候補に変わる」挙動)。
    // Stairsは連続設置(登りながら次々に置く)の安定性を優先し、見上げ動作による
    // 層オフセットの対象からは除外する(見上げただけで1段飛ばしになり、
    // 登れない隙間ができてしまうため)。
    const int verticalLayerOffset = (type == BuildingType::Floor) ? CalculateCursorVerticalLayerOffset() : 0;
    const float layerY = std::round(standingY / gridSize) * gridSize
        + static_cast<float>(verticalLayerOffset) * gridSize;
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

    // カーソル(カメラ)が向いている水平方向を建築候補の方向として使う
    // (CreateFloorOrStairsPlacementと同じ理由。Playerの体の向きには追従の遊びがある)。
    const Vector3 forward = CalculateCameraForward();
    // Fortnite同様、置ける場所は常にPlayerの正面&一番近いグリッド1マスにする。
    // (Build Distanceのような固定距離ではなく、現在いるセルから見て必ず1マス先に
    // スナップさせることで、距離設定や立ち位置に関わらず狙った位置へ安定して置ける)
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    Vector3 targetPosition = basePosition + forward * gridSize;

    // Playerが今いるグリッド層を基準にし、カーソルを見上げている間は1段上を候補にする
    // (以前は常に層0固定だったため、高い場所に立っている時に壁が置けなかった)。
    const int baseLayerY = static_cast<int>(std::floor((basePosition.y - kBuildingGroundY) / gridSize));
    const int gridY = baseLayerY + CalculateCursorVerticalLayerOffset();

    placement.gridCoord = WorldPositionToGridCoord(targetPosition, gridY, placement.yawQuarterTurns);
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    return placement;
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

    return IsWallPlacementAllowed(CreatePreviewPlacement());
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

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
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
    SoundManager::PlaySE(SeId::Build);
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

    if (!m_buildingManager.CanPlace(placement)) {
        return false;
    }

    // 根本(Root/Support)判定: 空中への単独建築を禁止する。Create Stage Mode中
    // (レベルデザイン用にステージ固定ジオメトリを手動配置している間)だけこの
    // 判定を免除する。Plain Wall/Floor/Stairs(isFixedGeometry)であっても、
    // 通常プレイ中に置く場合は他のピースと同様に根本判定の対象にする
    // (isFixedGeometryだけで免除すると、通常プレイ中でもStairs/Floorが
    // 常に空中配置できてしまっていたため)。
    if (!m_isCreateStageMode && !m_buildingManager.IsGroundOrSupportReachable(placement)) {
        return false;
    }

    return true;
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
    m_plainThickness = std::clamp(m_plainThickness, kMinimumPlainThickness, kMaximumPlainThickness);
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
        m_playerControllerComponent->SetYawFollowDeadzoneDegrees(m_playerYawFollowDeadzoneDegrees);
        m_playerControllerComponent->SetYawFollowTurnSpeedDegrees(m_playerYawFollowTurnSpeedDegrees);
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
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
    }

    UpdateCameraDistanceAndCollision();
}

// -----------------------------
//  壁を貫通させないためのCamera Collisionと、Groundに潜り込ませないための
//  制限を計算し、TPSCameraへ反映する。Build/ステージ作成モード中の距離
//  ズームアウトは不要のため廃止し、Camera距離は常にm_tpsCameraDistanceを使う。
// -----------------------------
void GameScene::UpdateCameraDistanceAndCollision()
{
    if (!m_tpsCamera || !m_playerObject) {
        return;
    }

    m_tpsCamera->SetDistance(m_tpsCameraDistance);

    const Vector3 pivot = m_tpsCamera->GetPivotPosition();
    const Vector3 pivotToCamera = m_tpsCamera->GetPivotToCameraDirection();

    constexpr float kCollisionMargin = 15.0f;
    float hitDistance = m_tpsCameraDistance;
    bool isLimited = m_buildingManager.FindNearestWallHitDistance(pivot, pivotToCamera, m_tpsCameraDistance, hitDistance);

    // マウスを大きく上に振ってPitchが上がると、Pivotから見てカメラがGround
    // より下へ回り込み、Groundメッシュの内側に入って画面が暗転することが
    // あった。Pivotからカメラ方向へ飛ばしたRayがGround面(kBuildingGroundY)を
    // 割り込む手前で距離を制限し、これを防ぐ。
    constexpr float kGroundClearance = 20.0f;
    if (pivotToCamera.y < -0.0001f && pivot.y > kBuildingGroundY + kGroundClearance) {
        const float groundHitDistance = (pivot.y - (kBuildingGroundY + kGroundClearance)) / -pivotToCamera.y;
        if (!isLimited || groundHitDistance < hitDistance) {
            hitDistance = groundHitDistance;
        }
        isLimited = true;
    }

    if (isLimited) {
        m_tpsCamera->SetCollisionLimitedDistance(std::max(10.0f, hitDistance - kCollisionMargin));
    }
    else {
        // 制限なし(何にも当たらないので目標距離まで自由に離れられる)。
        m_tpsCamera->SetCollisionLimitedDistance(m_tpsCameraDistance);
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
//  Clear/GameOverの入力待ちと、ゴール到達/落下判定を行う。
// -----------------------------
void GameScene::UpdateGameStateSystem(uint64_t deltatime)
{
    auto& input = CDirectInput::GetInstance();
    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);

    switch (m_gameState) {
    case GameState::Playing:
        if (IsPlayerNearGoal()) {
            // Goalとタイマーの競合防止: Goal到達を落下判定・タイマー更新より先に
            // 判定し、必ず先にタイマーを止めてからClearへ入る。これにより、
            // 同じフレームでタイマーが0になっていてもGameOverへは飛ばない。
            m_isStageTimerRunning = false;
            EnterGameState(GameState::Clear);
        }
        else if (HasPlayerFallen()) {
            m_isStageTimerRunning = false;
            EnterGameState(GameState::GameOver);
        }
        else {
            UpdateStageTimer(deltatime);
        }
        break;
    case GameState::Clear:
    case GameState::GameOver:
        if (confirmPressed) {
            SoundManager::PlaySE(SeId::UiSelect);
            RestartStage();
        }
        break;
    }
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
    auto& input = CDirectInput::GetInstance();
    return input.CheckKeyBuffer(DIK_W) || input.CheckKeyBuffer(DIK_A)
        || input.CheckKeyBuffer(DIK_S) || input.CheckKeyBuffer(DIK_D);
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

    if (newState == GameState::GameOver && !m_gameOverSceneRequested) {
        // 0秒到達/落下によるGame Over。既存SceneManager(LoadingScene経由)を
        // 使ってGameOverSceneへ遷移する。多重遷移禁止のため印を立てて1回だけ発行する。
        m_gameOverSceneRequested = true;
        LoadingScene::RequestSceneChangeWithLoading("GameOverScene");
    }
    else if (newState == GameState::Clear && !m_gameClearSceneRequested) {
        // Goal到達によるステージクリア。クリアタイム(WASD入力開始からの経過秒数=
        // タイマーが実際に減っていた秒数)をStageClearSceneへ引き継いでから遷移する。
        m_gameClearSceneRequested = true;
        StageClearScene::SetClearTimeSeconds(m_stageTimeLimitSeconds - m_stageTimeRemaining);
        LoadingScene::RequestSceneChangeWithLoading("StageClearScene");
    }
}

// -----------------------------
//  Playerをスタート位置へ戻し、Playing状態(タイマー15秒)を開始する。
// -----------------------------
void GameScene::RestartStage()
{
    ResetPlayerPosition();
    CancelWallEdit();
    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }

    // タイマーは表示上15.0(m_stageTimeLimitSeconds)にリセットするが、
    // 実際に減り始めるのはPlayerが最初にWASDで動き出した瞬間から
    // (UpdateStageTimer側でIsPlayerProvidingMovementInput()を見て制御する)。
    m_stageTimeRemaining = m_stageTimeLimitSeconds;
    m_isStageTimerRunning = true;
    m_hasPlayerStartedMoving = false;
    m_gameOverSceneRequested = false;
    m_gameClearSceneRequested = false;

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

// -----------------------------
//  画面中央カーソル(カメラの向き)が指している編集可能な壁を探す。
//  「Fキーで実際に編集を開始できる対象」と「Fキー案内を表示する対象」を
//  必ず一致させるため、TryBeginWallEditと編集プロンプト表示の両方から使う。
// -----------------------------
BuildingPieceRecord* GameScene::FindEditableWallUnderCursor()
{
    if (!m_playerObject) {
        return nullptr;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.6f);
    const float editReach = m_editDistance + m_buildGridSpacing * 0.5f;
    return m_buildingManager.FindEditableWallInFront(
        playerPosition,
        forward,
        editReach,
        lateralRange);
}

// -----------------------------
//  画面中央カーソル(ピッチ込みの3D方向)が指している破壊可能なピースを探す。
//  カメラ位置からの3D Rayを使うため、上下(頭上/足元)のFloor・Stairsも
//  Wallと同様に対象になる。
// -----------------------------
const BuildingPieceRecord* GameScene::FindDestructiblePieceUnderCursor() const
{
    const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.5f);

    return m_buildingManager.FindDestructiblePieceAlongRay(
        cameraPosition,
        aimDirection,
        m_buildMaxDistance,
        lateralRange);
}

// -----------------------------
//  カーソルが指す破壊可能ピースを1つ破壊する(Xキーから呼ぶ)。
// -----------------------------
bool GameScene::TryDestroyPieceUnderCursor()
{
    const BuildingPieceRecord* target = FindDestructiblePieceUnderCursor();
    if (!target) {
        return false;
    }

    const BuildingType type = target->placement.type;
    const BuildingGridCoord gridCoord = target->placement.gridCoord;

    if (!m_buildingManager.DestroyPieceAtGrid(type, gridCoord)) {
        return false;
    }

    RefreshWallPreview();
    SoundManager::PlaySE(SeId::Destroy);
    return true;
}

bool GameScene::TryBeginWallEdit()
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPieceRecord* targetRecord = FindEditableWallUnderCursor();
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
    m_lastEditMessage.clear();
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(false);
    }
    ResetEditSelection();

    // 編集開始時のカーソルは、どの壁を編集する場合も必ず3x3マスの真ん中
    // (index 4)になるようにする。実際のマウスカーソルを対象壁の中心の
    // 画面座標へ動かし、次フレーム以降のTryGetEditCellFromAimも自然に
    // 真ん中を指すようにする(Fortnite等の編集開始時の挙動に合わせる)。
    constexpr int kCenterEditCellIndex = 4;
    m_hoveredEditCell = kCenterEditCellIndex;
    CenterMouseCursorOnWall(targetRecord->component->GetPlacement());

    RefreshEditOverlay();
    return true;
}

// -----------------------------
//  対象壁の中心(ワールド座標)を現在のCameraで画面座標へ投影し、
//  実際のマウスカーソルをそこへ移動させる。壁が画面外にある場合は何もしない。
// -----------------------------
void GameScene::CenterMouseCursorOnWall(const BuildingPiecePlacement& placement) const
{
    const int screenWidth = std::max(1, static_cast<int>(Application::GetWidth()));
    const int screenHeight = std::max(1, static_cast<int>(Application::GetHeight()));

    const Matrix4x4 view = CameraManager::GetViewMatrix();
    const Matrix4x4 projection = CameraManager::GetProjectionMatrix();

    const DirectX::XMVECTOR worldCenter = DirectX::XMVectorSet(
        placement.position.x, placement.position.y, placement.position.z, 1.0f);
    const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
        worldCenter,
        0.0f, 0.0f,
        static_cast<float>(screenWidth), static_cast<float>(screenHeight),
        0.0f, 1.0f,
        projection, view, DirectX::XMMatrixIdentity());

    Vector3 screenPos{};
    DirectX::XMStoreFloat3(&screenPos, projected);

    if (screenPos.x < 0.0f || screenPos.x > static_cast<float>(screenWidth)
        || screenPos.y < 0.0f || screenPos.y > static_cast<float>(screenHeight)) {
        // 壁の中心が画面外(カメラの裏側等)の場合は、無理にカーソルを動かさない。
        return;
    }

    POINT clientPoint{ static_cast<LONG>(screenPos.x), static_cast<LONG>(screenPos.y) };
    ClientToScreen(Application::GetWindow(), &clientPoint);
    SetCursorPos(clientPoint.x, clientPoint.y);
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
    SoundManager::PlaySE(SeId::Edit);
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
//    CAMERA_YAW degrees         TPSCameraのYawを度数で直接設定する(マウス不要)
//    CAMERA_PITCH degrees       TPSCameraのPitchを度数で直接設定する(カーソルの
//                               縦向き=頭上グリッド候補への切り替えを検証する用)
//    START_PLAYING               Playing状態を開始する(移動・重力もこれで有効化)
//    SET_BUILD_MODE mode        EditableWall/PlainWall/PlainFloor/PlainStairs
//    PLACE                      現在のプレビュー位置へ配置する
//    UNDO                       最後に置いたピースを削除する
//    DESTROY_AT type x y z      指定した種類(Wall/Floor/Stairs)・グリッド座標の
//                               ピースを1つ破壊する(根本(Root/Support)の崩壊を
//                               Undoの順序に関係なく検証するための経路)
//    CREATE_STAGE_MODE on|off   CreateStage Mode(Cキー相当)を切り替える
//    QUICK_PLACE mode           CreateStage Mode中に、指定ピースを即座に配置する
//                               (PlainWall/PlainFloor/PlainStairs)
//    CLIMB                      Eキー相当。空中でよじ登り条件を満たす時だけ実際に登る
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
// DebugScript.txtが存在するだけで実行されないよう、環境変数による明示的な
// 有効化を必須にする(通常のダブルクリック/Visual StudioのF5起動では絶対に
// 有効にならない)。AIが自動検証でexeを起動する時だけこの環境変数を立てて
// 使う。DebugScript.txtの中身を消し忘れても、依頼者の通常起動には一切影響しない。
constexpr const char* kDebugScriptEnableEnvVar = "TPS_ENABLE_DEBUG_SCRIPT";

bool IsDebugScriptEnabledByEnvironment()
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    // MSVCではgetenvがC4996(非推奨)のため、_dupenv_sを使う。
    const errno_t err = _dupenv_s(&value, &valueLength, kDebugScriptEnableEnvVar);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}
}

void GameScene::LoadDebugScriptIfPresent()
{
    if (!IsDebugScriptEnabledByEnvironment()) {
        return;
    }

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
    else if (command == "CAMERA_YAW") {
        ExecuteDebugScriptCameraYaw(stream);
    }
    else if (command == "CAMERA_PITCH") {
        ExecuteDebugScriptCameraPitch(stream);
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
    else if (command == "DESTROY_AT") {
        ExecuteDebugScriptDestroyAt(stream);
    }
    else if (command == "CREATE_STAGE_MODE") {
        ExecuteDebugScriptCreateStageMode(stream);
    }
    else if (command == "QUICK_PLACE") {
        ExecuteDebugScriptQuickPlace(stream);
    }
    else if (command == "CLIMB") {
        ExecuteDebugScriptClimb();
    }
    else if (command == "TOGGLE_BUILD_MODE") {
        // Bキーと同じ経路(m_isBuildingMode反転 + CreateStage Mode終了時のPiece種別リセット)を検証する。
        m_isBuildingMode = !m_isBuildingMode;
        ResetToEditableWallIfLeavingCreateStageMode();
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

    // playerYaw = rotation.y - PIの逆算に合わせて設定する(見た目正面の180度補正込み)。
    Vector3 rotation = m_playerObject->GetTransform().GetRotation();
    rotation.y = static_cast<float>(quarterTurns) * PI * 0.5f + PI;
    m_playerObject->GetTransform().SetRotation(rotation);
}

// -----------------------------
//  マウスを動かさずCamera Yawを直接設定する(度単位)。Yaw Follow(カメラ追従)の
//  検証用。WASD相当の移動と組み合わせたい場合はDebugUIのPlayer情報ウィンドウの
//  「Camera Yaw (Debug)」スライダーを使う(こちらはキー入力を伴わないため、
//  移動なしでのカメラ回転のみを単体で確認する用途)。
// -----------------------------
void GameScene::ExecuteDebugScriptCameraYaw(std::istringstream& args)
{
    float degrees = 0.0f;
    if (!(args >> degrees)) {
        m_debugScriptStatus = "CAMERA_YAW: bad args";
        return;
    }

    if (!m_tpsCamera) {
        return;
    }

    m_tpsCamera->SetYaw(DegreesToRadians(degrees));
}

// -----------------------------
//  マウスを動かさずCamera Pitchを直接設定する(度単位)。カーソルを見上げた時に
//  建築候補グリッドが頭上へ切り替わる挙動(CalculateCursorVerticalLayerOffset)を
//  検証する用。
// -----------------------------
void GameScene::ExecuteDebugScriptCameraPitch(std::istringstream& args)
{
    float degrees = 0.0f;
    if (!(args >> degrees)) {
        m_debugScriptStatus = "CAMERA_PITCH: bad args";
        return;
    }

    if (!m_tpsCamera) {
        return;
    }

    m_tpsCamera->SetPitch(DegreesToRadians(degrees));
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

void GameScene::ExecuteDebugScriptCreateStageMode(std::istringstream& args)
{
    std::string stateName;
    if (!(args >> stateName)) {
        m_debugScriptStatus = "CREATE_STAGE_MODE: bad args";
        return;
    }

    if (stateName == "on") {
        SetCreateStageMode(true);
    }
    else if (stateName == "off") {
        SetCreateStageMode(false);
    }
    else {
        m_debugScriptStatus = "CREATE_STAGE_MODE: unknown state " + stateName;
    }
}

void GameScene::ExecuteDebugScriptQuickPlace(std::istringstream& args)
{
    std::string modeName;
    if (!(args >> modeName)) {
        m_debugScriptStatus = "QUICK_PLACE: bad args";
        return;
    }

    BuildPieceMode mode;
    if (modeName == "PlainWall") {
        mode = BuildPieceMode::PlainWall;
    }
    else if (modeName == "PlainFloor") {
        mode = BuildPieceMode::PlainFloor;
    }
    else if (modeName == "PlainStairs") {
        mode = BuildPieceMode::PlainStairs;
    }
    else {
        m_debugScriptStatus = "QUICK_PLACE: unknown mode " + modeName;
        return;
    }

    if (!QuickPlaceStagePiece(mode)) {
        m_debugScriptStatus = "QUICK_PLACE: failed (" + modeName + ")";
    }
}

void GameScene::ExecuteDebugScriptClimb()
{
    if (!m_playerGroundCollisionComponent || !m_playerGroundCollisionComponent->RequestClimb()) {
        m_debugScriptStatus = "CLIMB: failed (condition not met)";
    }
}

// -----------------------------
//  指定した種類・グリッド座標のピースを1つ破壊する。UNDOと違い配置順序に
//  関係なく任意のピースを狙えるため、根本(Root/Support)を失ったピースが
//  実際に崩壊・削除されるかをAIが自動検証するために追加した。
// -----------------------------
void GameScene::ExecuteDebugScriptDestroyAt(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z)) {
        m_debugScriptStatus = "DESTROY_AT: bad args";
        return;
    }

    BuildingType type;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
    }
    else if (typeName == "Stairs") {
        type = BuildingType::Stairs;
    }
    else {
        m_debugScriptStatus = "DESTROY_AT: unknown type " + typeName;
        return;
    }

    if (!m_buildingManager.DestroyPieceAtGrid(type, gridCoord)) {
        m_debugScriptStatus = "DESTROY_AT: not found";
        return;
    }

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
        ImGui::Text("B Build / LClick or Enter Place / F Edit / X Destroy / Backspace Undo");
        if (m_isWallEditMode) {
            ImGui::Text("EDIT MODE: ON");
        }
        else if (m_isBuildingMode) {
            ImGui::Text("BUILD MODE: ON");
        }
        ImGui::End();

        DrawTimerUI();
        DrawBuildCursor();
        DrawEditPrompt();
        DrawDestroyPrompt();
        return;
    }

    const char* headline = nullptr;
    const char* subline = nullptr;
    switch (m_gameState) {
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

// -----------------------------
//  残り時間タイマーUI(画面上部中央、横約50%・縦約13%)を描画する。ゲーム本編の
//  正式UIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
// -----------------------------
void GameScene::DrawTimerUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    ImGui::SetNextWindowPos(
        ImVec2(screenWidth * 0.5f, screenHeight * 0.13f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("##StageTimer", nullptr, kOverlayFlags);

    ImFont* font = ImGui::GetFont();
    constexpr float kLabelFontSize = 18.0f;
    constexpr float kValueFontSize = 34.0f;

    const char* label = "TIME";
    const ImVec2 labelSize = font->CalcTextSizeA(kLabelFontSize, 10000.0f, 0.0f, label);

    char valueText[16]{};
    std::snprintf(valueText, sizeof(valueText), "%.1f", m_stageTimeRemaining);
    const ImVec2 valueSize = font->CalcTextSizeA(kValueFontSize, 10000.0f, 0.0f, valueText);

    const float blockWidth = std::max(labelSize.x, valueSize.x);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    // 残り5秒以下は赤みを強くし、一目で残り時間が少ないと分かるようにする。
    const bool isUrgent = m_stageTimeRemaining <= 5.0f;
    const ImU32 valueColor = isUrgent ? IM_COL32(255, 90, 90, 255) : IM_COL32(255, 255, 255, 255);

    drawList->AddText(font, kLabelFontSize,
        ImVec2(origin.x + (blockWidth - labelSize.x) * 0.5f, origin.y),
        IM_COL32(200, 205, 220, 255), label);
    drawList->AddText(font, kValueFontSize,
        ImVec2(origin.x + (blockWidth - valueSize.x) * 0.5f, origin.y + labelSize.y + 2.0f),
        valueColor, valueText);

    ImGui::Dummy(ImVec2(blockWidth, labelSize.y + valueSize.y + 4.0f));
    ImGui::End();
}

// -----------------------------
//  画面中央固定の建築カーソル(照準)を描画する。デバッグ表示ではなく正式な
//  ゲームUIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
//  cursor_01.pngは横に白(左半分)/赤(右半分)を並べたテクスチャで、UVだけを
//  切り替えて表示する(建築可能=白、不可能=赤)。色の判定は最終的な
//  IsWallPlacementAllowed()の結果をそのまま使う(Rayが何かに当たっただけでは
//  白にしない)。
// -----------------------------
void GameScene::DrawBuildCursor()
{
    if (!m_cursorTextureReady) {
        return;
    }

    const bool placeable = IsCurrentCursorPlacementValid();

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const ImVec2 center(screenWidth * 0.5f, screenHeight * 0.5f);

    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(center.x - kCursorHalfSize, center.y - kCursorHalfSize);
    const ImVec2 bottomRight(center.x + kCursorHalfSize, center.y + kCursorHalfSize);

    // 左半分(U:0.0-0.5)が建築可能(白)、右半分(U:0.5-1.0)が建築不可(赤)。
    const ImVec2 uvMin = placeable ? ImVec2(0.0f, 0.0f) : ImVec2(0.5f, 0.0f);
    const ImVec2 uvMax = placeable ? ImVec2(0.5f, 1.0f) : ImVec2(1.0f, 1.0f);

    ImGui::GetForegroundDrawList()->AddImage(
        static_cast<ImTextureID>(m_cursorTexture.GetSRV()),
        topLeft,
        bottomRight,
        uvMin,
        uvMax);
}

// -----------------------------
//  カーソルが編集可能な壁を指している間、Fキー案内(□にF)を画面中央に表示する。
//  デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
//  対象の探索はTryBeginWallEditと同じFindEditableWallUnderCursor()を使うため、
//  この案内が出ている時は必ずFキーで実際に編集を開始できる。
// -----------------------------
void GameScene::DrawEditPrompt()
{
    if (m_isWallEditMode) {
        // 編集中は編集オーバーレイ自体が表示されるため、開始案内は出さない。
        return;
    }

    if (!FindEditableWallUnderCursor()) {
        return;
    }

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    // カーソル本体と重ならないよう、画面中央より少し上へ表示する。
    const ImVec2 center(screenWidth * 0.5f, screenHeight * 0.5f - 46.0f);

    constexpr float kBoxHalfSize = 14.0f;
    const ImVec2 boxMin(center.x - kBoxHalfSize, center.y - kBoxHalfSize);
    const ImVec2 boxMax(center.x + kBoxHalfSize, center.y + kBoxHalfSize);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(boxMin, boxMax, IM_COL32(15, 15, 15, 210), 4.0f);
    drawList->AddRect(boxMin, boxMax, IM_COL32(255, 255, 255, 255), 4.0f, 0, 2.0f);

    const char* label = "F";
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    drawList->AddText(
        ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
        IM_COL32(255, 255, 255, 255),
        label);
}

// -----------------------------
//  カーソルが破壊可能なピースを指している間、Xキー案内(□にX)を画面中央に
//  表示する。デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの
//  両方で呼び出す。対象の探索はTryDestroyPieceUnderCursorと同じ
//  FindDestructiblePieceUnderCursor()を使うため、この案内が出ている時は
//  必ずXキーで実際に破壊できる。
// -----------------------------
void GameScene::DrawDestroyPrompt()
{
    if (m_isWallEditMode) {
        // 編集中はXキーを受け付けないため、案内も出さない。
        return;
    }

    if (!FindDestructiblePieceUnderCursor()) {
        return;
    }

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    // Fキー案内(編集)と重ならないよう、画面中央より少し下へ表示する。
    const ImVec2 center(screenWidth * 0.5f, screenHeight * 0.5f + 24.0f);

    constexpr float kBoxHalfSize = 14.0f;
    const ImVec2 boxMin(center.x - kBoxHalfSize, center.y - kBoxHalfSize);
    const ImVec2 boxMax(center.x + kBoxHalfSize, center.y + kBoxHalfSize);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(boxMin, boxMax, IM_COL32(15, 15, 15, 210), 4.0f);
    drawList->AddRect(boxMin, boxMax, IM_COL32(255, 120, 120, 255), 4.0f, 0, 2.0f);

    const char* label = "X";
    const ImVec2 textSize = ImGui::CalcTextSize(label);
    drawList->AddText(
        ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
        IM_COL32(255, 160, 160, 255),
        label);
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
    if (ImGui::Button("Test Loading -> GameScene")) {
        // LoadingSceneを経由したGameScene再生成を検証する。
        LoadingScene::RequestSceneChangeWithLoading("GameScene");
    }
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
        changed |= ImGui::SliderFloat("Yaw Follow Deadzone", &m_playerYawFollowDeadzoneDegrees, 0.0f, 180.0f, "%.1f deg");
        changed |= ImGui::SliderFloat("Yaw Follow Turn Speed", &m_playerYawFollowTurnSpeedDegrees, 30.0f, 1440.0f, "%.1f deg/s");
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Mouse Sensitivity", &m_tpsMouseSensitivity, 0.0001f, 0.02f, "%.4f");
        changed |= ImGui::SliderFloat("Camera Distance", &m_tpsCameraDistance, 60.0f, 500.0f);
        changed |= ImGui::SliderFloat("Camera Height", &m_tpsCameraTargetHeight, 10.0f, 160.0f);

        // マウスを動かさずにCamera Yawだけを直接操作できるデバッグ用スライダー。
        // 値は保存しない(その場でCameraへ書き込むだけの、いじり用のライブ値)。
        // Yaw Follow(Movement欄)の遊び/追従の検証に、WASD入力と組み合わせて使う想定。
        if (m_tpsCamera) {
            float cameraYawDegrees = RadiansToDegrees(m_tpsCamera->GetYaw());
            if (ImGui::SliderFloat("Camera Yaw (Debug)", &cameraYawDegrees, -180.0f, 180.0f, "%.1f deg")) {
                m_tpsCamera->SetYaw(DegreesToRadians(cameraYawDegrees));
            }
        }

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

    ImGui::Separator();
    // このウィンドウで調整した値は自動保存しない。誤操作で戻せなくなるのを防ぐため、
    // 明示的にボタンを押した時だけファイル(GameSceneDebugSettings.txt)へ反映する。
    if (ImGui::Button("Save Player Settings")) {
        SaveDebugSettings();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Player Settings")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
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
        ResetToEditableWallIfLeavingCreateStageMode();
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
    ImGui::Text("Cursor Vertical Layer Offset: %d", CalculateCursorVerticalLayerOffset());
    ImGui::Text("Cursor Placement Valid (UI color): %s", IsCurrentCursorPlacementValid() ? "White (OK)" : "Red (NG)");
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
    ImGui::Text("Keys: C CreateStage Mode / 1 Wall / 2 Floor / 3 Stairs");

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

// -----------------------------
//  ステージ作成(Plain Wall/Floor/Stairs)専用DebugUIを描画する。
//  建築ウィンドウから独立させ、Cキー+1/2/3キーでのステージ組み立てに
//  必要な操作をこのウィンドウ1つにまとめる。
// -----------------------------
void GameScene::DrawCreateStageDebugWindow()
{
    ImGui::Begin("CreateStage");

    bool createStageModeValue = m_isCreateStageMode;
    if (ImGui::Checkbox(
        "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE4\xBD\x9C\xE6\x88\x90\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89" " (C)",
        &createStageModeValue)) {
        SetCreateStageMode(createStageModeValue);
    }

    ImGui::Text(
        "\xE9\x85\x8D\xE7\xBD\xAE\xE3\x82\xAD\xE3\x83\xBC" ": 1=" "\xE5\xA3\x81" " / 2=" "\xE5\xBA\x8A" " / 3=" "\xE9\x9A\x8E\xE6\xAE\xB5");

    ImGui::BeginDisabled(!m_isCreateStageMode);
    if (ImGui::Button("\xE5\xA3\x81\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (1)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainWall);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\xBA\x8A\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (2)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainFloor);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (3)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainStairs);
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    // 制限時間の調整。+/-ボタンで1秒単位、ReStartボタンで即座に反映して
    // Playing状態を最初から(タイマー含め)やり直す。
    ImGui::Text("Time Limit: %.0f s", m_stageTimeLimitSeconds);
    if (ImGui::Button("-##TimeLimit")) {
        m_stageTimeLimitSeconds = std::max(1.0f, m_stageTimeLimitSeconds - 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##TimeLimit")) {
        m_stageTimeLimitSeconds = std::min(300.0f, m_stageTimeLimitSeconds + 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("ReStart")) {
        RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save##TimeLimit")) {
        // GameSceneDebugSettings.txtのTimeLimitキーへ保存し、再起動後も
        // -/+で調整した秒数を引き継げるようにする。
        SaveDebugSettings();
    }

    ImGui::Separator();

    // 厚み調整: 壁はm_wallThickness、床/階段はm_plainThicknessを共有する
    // (建築ウィンドウのWall Thicknessスライダーと同じ値を指す)。
    bool thicknessChanged = false;
    bool thicknessCommitted = false;

    thicknessChanged |= ImGui::SliderFloat("\xE5\xA3\x81\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\xBF", &m_wallThickness, 1.0f, 80.0f);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    thicknessChanged |= ImGui::SliderFloat(
        "\xE5\xBA\x8A\xE3\x83\xBB\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\xBF",
        &m_plainThickness, kMinimumPlainThickness, kMaximumPlainThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    if (thicknessChanged) {
        NormalizeBuildingGridSettings();
    }
    if (thicknessCommitted) {
        // スライダー操作が終わった時点(ドラッグ終了/Enter確定)でファイルへ保存し、
        // 建築ウィンドウの他の値まで含めて再起動後も同じ厚みで再開できるようにする。
        SaveDebugSettings();
    }

    ImGui::Text("Piece Count: %d / %d", static_cast<int>(m_buildingManager.GetPlacedCount()), static_cast<int>(kMaxWallCount));

    const char* currentModeName = "PlainWall";
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
        currentModeName = "EditableWall";
        break;
    case BuildPieceMode::PlainFloor:
        currentModeName = "PlainFloor";
        break;
    case BuildPieceMode::PlainStairs:
        currentModeName = "PlainStairs";
        break;
    case BuildPieceMode::PlainWall:
    default:
        currentModeName = "PlainWall";
        break;
    }
    ImGui::Text("Selected: %s", currentModeName);

    ImGui::Separator();

    if (ImGui::Button("\xE7\x9B\xB4\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE3\x82\x92\xE5\x89\x8A\xE9\x99\xA4")) {
        DeleteLastWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\x85\xA8\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE5\x89\x8A\xE9\x99\xA4")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE8\xAA\xAD\xE8\xBE\xBC")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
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
    if (m_editTargetWallComponent) {
        const std::array<bool, 9>& wallCells = m_editTargetWallComponent->GetWallCells();
        std::string wallCellsText;
        for (bool cell : wallCells) {
            wallCellsText += cell ? '1' : '0';
        }
        ImGui::Text("Wall Cells: %s", wallCellsText.c_str());
        ImGui::Text("IsSelecting: %s", m_isSelectingEditCells ? "true" : "false");
    }
    if (!m_lastEditMessage.empty()) {
        ImGui::Text("%s", m_lastEditMessage.c_str());
    }
    if (ImGui::Button("Cancel Edit (F)")) {
        CancelWallEdit();
    }
    ImGui::End();
}

// -----------------------------
//  Sound(BGM/SE)の動作確認用DebugUI。Debug/Develop限定(Releaseでは
//  GAME_ENABLE_DEBUG_UIごとコンパイル対象から外れる)。
// -----------------------------
void GameScene::DrawSoundDebugWindow()
{
    ImGui::Begin("Sound Debug");

    ImGui::Text("Initialized: %s", SoundManager::IsInitialized() ? "OK" : "NG");
    ImGui::Text("Current BGM: %s", SoundManager::HasCurrentBgm()
        ? SoundManager::GetBgmDisplayName(SoundManager::GetCurrentBgmId())
        : "None");
    ImGui::Text("BGM State: %s", !SoundManager::HasCurrentBgm() ? "Stopped"
        : (SoundManager::IsBgmPaused() ? "Paused" : "Playing"));

    float masterVolume = SoundManager::GetMasterVolume();
    if (ImGui::SliderFloat("Master Volume", &masterVolume, 0.0f, 1.0f)) {
        SoundManager::SetMasterVolume(masterVolume);
    }

    float bgmVolume = SoundManager::GetBGMVolume();
    if (ImGui::SliderFloat("BGM Volume", &bgmVolume, 0.0f, 1.0f)) {
        SoundManager::SetBGMVolume(bgmVolume);
    }

    float seVolume = SoundManager::GetSEVolume();
    if (ImGui::SliderFloat("SE Volume", &seVolume, 0.0f, 1.0f)) {
        SoundManager::SetSEVolume(seVolume);
    }

    if (ImGui::Button("Play BGM")) {
        SoundManager::PlayBGM(BgmId::Game, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop BGM")) {
        SoundManager::StopBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Pause BGM")) {
        SoundManager::PauseBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Resume BGM")) {
        SoundManager::ResumeBGM();
    }

    if (ImGui::Button("Play SE")) {
        SoundManager::PlaySE(SeId::UiSelect);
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

