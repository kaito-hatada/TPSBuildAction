// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameScene.h"

#include <string>

#include "system/C3DShape.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "GameObject/Player/PlayerFactory.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"

#if GAME_ENABLE_DEBUG_CAMERA
#include "system/DebugFreeCamera.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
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
constexpr float kPlayerMoveSpeed = 180.0f;
constexpr float kPlayerGravity = 980.0f;

}

#pragma endregion

// -----------------------------
//  本編用Sceneの初期化入口。
// -----------------------------
void GameScene::OnInit()
{
    // 本番用Sceneに必要な最小リソースを準備する。
    CreateGroundObject();
    CreatePlayerObject();
    CreateTPSCamera();

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1でTPSCameraと切り替えられるようにする。
    CameraManager::RegisterCamera("GameDebugFreeCamera", std::make_unique<DebugFreeCamera>());
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

#if GAME_ENABLE_DEBUG_UI
    // 本番Sceneの状態確認だけを行うDebugUIを登録する。
    m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        });
#endif
}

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
    desc.moveSpeed = kPlayerMoveSpeed;
    desc.controlCameraName = "TPSCamera";
    desc.groundObject = m_groundObject;
    desc.footOffset = kPlayerFootOffset;
    desc.gravity = kPlayerGravity;

    const PlayerCreateResult result = PlayerFactory::Create(*this, desc);
    m_playerObject = result.gameObject;
    m_playerAnimationComponent = result.animationComponent;
    m_playerControllerComponent = result.controllerComponent;
    m_playerGroundCollisionComponent = result.groundCollisionComponent;
    m_playerTransformDebugComponent = result.transformDebugComponent;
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
        m_tpsCamera->SetDistance(150.0f);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, 45.0f, 0.0f));
        CameraManager::SetActiveCamera("TPSCamera");
    }
}

#pragma endregion

// -----------------------------
//  本編用Sceneの更新入口。
// -----------------------------
void GameScene::OnUpdate(uint64_t deltatime)
{
#if GAME_ENABLE_DEBUG_CAMERA
    // F1で本番用TPSCameraとDebugFreeCameraを切り替える。
    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "TPSCamera" : "GameDebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

    // Active Cameraだけを更新する。TPSCameraはPlayerのTransformを追従する。
    CameraManager::Update(deltatime);
}

// -----------------------------
//  本編用Sceneの描画入口。
// -----------------------------
void GameScene::OnDraw(uint64_t deltatime)
{
    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();
    (void)deltatime;
}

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
    ImGui::Text("Animation State: %s",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentStateName() : "None");
    ImGui::Text("Animation Ready: %s",
        (m_playerAnimationComponent && m_playerAnimationComponent->IsAnimationReady()) ? "ON" : "OFF");
    ImGui::Text("Animation Clips: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetLoadedClipCount() : 0);
    ImGui::Text("Skin Vertices: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetSkinnedVertexCount() : 0);
    ImGui::Text("\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD" "Camera: %s", CameraManager::GetActiveCameraName().c_str());
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("DebugFreeCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif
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

    // Sceneで登録したCameraを解除し、次のSceneへ参照を残さない。
    CameraManager::RemoveCamera("TPSCamera");
    m_tpsCamera = nullptr;

    // GameObjectの所有権はSceneBaseにあるため、ここでは非所有ポインタを無効化する。
    m_groundObject = nullptr;
    m_playerObject = nullptr;
    m_groundRenderComponent = nullptr;
    m_playerAnimationComponent = nullptr;
    m_playerControllerComponent = nullptr;
    m_playerGroundCollisionComponent = nullptr;
    m_playerTransformDebugComponent = nullptr;
}

