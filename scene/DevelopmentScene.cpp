// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "DevelopmentScene.h"
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "Component/Core/Component.h"
#include "GameObject/Player/PlayerFactory.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"
#include "system/CShader.h"
#include "system/CStaticMesh.h"
#include "system/CStaticMeshRenderer.h"
#include "system/MeshManager.h"

#if GAME_ENABLE_DEBUG_CAMERA
#include "../system/DebugFreeCamera.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include "../system/DebugUI.h"
#endif

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
    constexpr float kPi = 3.14159265358979323846f;

    // -----------------------------
    //  度数をラジアンへ変換する。
    // -----------------------------
    float DegreesToRadians(float degrees)
    {
        // ImGuiでは度数法で操作し、TransformComponentへ渡す時だけラジアンへ変換する。
        return degrees * kPi / 180.0f;
    }

    // -----------------------------
    //  ラジアンを度数へ変換する。
    // -----------------------------
    float RadiansToDegrees(float radians)
    {
        // TransformComponentの内部値はラジアンなので、ImGui表示用に度数へ変換する。
        return radians * 180.0f / kPi;
    }

    struct DevelopmentModelInfo
    {
        std::string filename;
        std::string textureDirectory;
    };

    const DevelopmentModelInfo kDevelopmentModelInfo{
        "assets/model/testModel/Meshy_AI_Silver_Sentinel_0609045726_texture.fbx",
        "assets/model/testModel/"
    };

    const Vector3 kGroundInitialPosition(0.0f, -2.0f, 0.0f);
    const Vector3 kGroundInitialSize(700.0f, 4.0f, 700.0f);
    const Color kGroundInitialColor(0.22f, 0.30f, 0.24f, 1.0f);

    constexpr float kPlayerFootOffset = 0.0f;
    const Vector3 kPlayerInitialPosition(0.0f, kPlayerFootOffset, 80.0f);
    // モデルは Y-up でそのまま直立するため X/Z 回転は 0。Y=180 は見た目の正面補正。
    const Vector3 kPlayerInitialRotationDegrees(0.0f, 180.0f, 0.0f);
    const Vector3 kPlayerInitialScale(12.0f, 12.0f, 12.0f);
    constexpr float kPlayerMoveSpeed = 180.0f;
    constexpr float kPlayerGravity = 980.0f;

    // -----------------------------
    //  ファイルパスからファイル名だけを取得する。
    // -----------------------------
    std::string GetFileName(std::string_view filePath)
    {
        // MeshManagerのキーはCarSceneと同じくファイル名だけにする。
        const auto u8name = std::filesystem::path(filePath).filename().u8string();
        return { reinterpret_cast<const char*>(u8name.data()), u8name.size() };
    }

    // -----------------------------
    //  3D描画用Shaderを準備する。
    // -----------------------------
    void EnsureShader3D()
    {
        // 既存の静的モデル描画と同じShader3Dを使う。登録済みなら共有する。
        if (ShaderManager::Contains("Shader3D")) {
            return;
        }

        auto shader = std::make_unique<CShader>();
        shader->Create(
            "shader/vertexLightingVS.hlsl",
            "shader/vertexLightingPS.hlsl"
        );
        ShaderManager::Register<CShader>("Shader3D", std::move(shader));
    }

    // -----------------------------
    //  開発確認用モデルを必要な時だけ読み込む。
    // -----------------------------
    void LoadDevelopmentModelIfNeeded(const DevelopmentModelInfo& modelInfo, std::string& outMeshId)
    {
        // 指定モデルをMeshManagerへ登録する。登録済みならIDだけ返して共有する。
        outMeshId = GetFileName(modelInfo.filename);

        if (MeshManager::ContainsRenderer(outMeshId)) {
            return;
        }

        auto mesh = std::make_unique<CStaticMesh>();
        mesh->Load(modelInfo.filename, modelInfo.textureDirectory);

        auto meshRenderer = std::make_unique<CStaticMeshRenderer>();
        meshRenderer->Init(*mesh);

        MeshManager::RegisterMesh<CStaticMesh>(outMeshId, std::move(mesh));
        MeshManager::RegisterMeshRenderer<CStaticMeshRenderer>(outMeshId, std::move(meshRenderer));
    }
}

#pragma endregion

// -----------------------------
//  DevelopmentScene内で使う検証用Componentをまとめる。
// -----------------------------
#pragma region 検証用Component

class DevelopmentCounterComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    DevelopmentCounterComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~DevelopmentCounterComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  Updateが何回呼ばれたかを取得する。
    // -----------------------------
    std::size_t GetUpdateCount() const { return m_updateCount; }

    // -----------------------------
    //  Drawが何回呼ばれたかを取得する。
    // -----------------------------
    std::size_t GetDrawCount() const { return m_drawCount; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInitialize() override
    {
        // ComponentのInitializeがGameObject生成時に呼ばれるか確認するための印を付ける。
        m_wasInitialized = true;
        m_wasShutdown = false;
    }

    void OnUpdate(uint64_t deltatime) override
    {
        // ActiveなGameObjectだけUpdateされるか確認するため、呼ばれた回数を数える。
        (void)deltatime;
        ++m_updateCount;
    }

    void OnDraw(uint64_t deltatime) override
    {
        // ActiveなGameObjectだけDrawされるか確認するため、呼ばれた回数を数える。
        (void)deltatime;
        ++m_drawCount;
    }

    void OnShutdown() override
    {
        // DestroyやScene終了でShutdownが通るか確認するための印を付ける。
        m_wasShutdown = true;
    }

#pragma endregion

private:

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    std::size_t m_updateCount = 0;
    std::size_t m_drawCount = 0;
    bool m_wasInitialized = false;
    bool m_wasShutdown = false;

#pragma endregion
};

#pragma endregion

// -----------------------------
//  DevelopmentSceneの初期化入口。
// -----------------------------
void DevelopmentScene::OnInit()
{
    // SceneBaseのCreateGameObject経由で、最小のGameObjectを生成する。
    m_sampleObject = CreateGameObject("DevelopmentSample");

    if (m_sampleObject) {
        // GameObjectは必ずTransformComponentを持つ設計なので、ここで存在確認する。
        m_hasTransform = m_sampleObject->HasComponent<TransformComponent>();

        // Component追加と取得が同じインスタンスを返すか確認する。
        m_sampleCounter = m_sampleObject->AddComponent<DevelopmentCounterComponent>();
        m_canAddAndGetComponent = (m_sampleCounter != nullptr)
            && (m_sampleObject->GetComponent<DevelopmentCounterComponent>() == m_sampleCounter);
    }

    // Active=falseのGameObjectがUpdate/Drawされないことを確認するための検証用Object。
    m_inactiveObject = CreateGameObject("InactiveCheck");
    if (m_inactiveObject) {
        m_inactiveCounter = m_inactiveObject->AddComponent<DevelopmentCounterComponent>();
        m_inactiveObject->SetActive(false);
    }

    // Destroy予約がUpdate後に安全に削除されることを確認するための検証用Object。
    m_destroyObject = CreateGameObject("DestroyCheck");
    if (m_destroyObject) {
        m_destroyObject->Destroy();
    }

    // Playerと地面をGameObject/Component経由で生成する。
    InitializeVisualObjects();

    // 指定FBXモデルを見やすい位置から見るため、少し高めの通常カメラを登録する。
    if (Camera* developmentCamera = CameraManager::CreateCamera("DevelopmentCamera")) {
        developmentCamera->SetPosition(Vector3(0.0f, 120.0f, -350.0f));
        developmentCamera->SetLookat(Vector3(0.0f, 70.0f, 0.0f));
        developmentCamera->SetUP(Vector3(0.0f, 1.0f, 0.0f));
    }

    auto tpsCamera = std::make_unique<TPSCamera>();
    m_tpsCamera = tpsCamera.get();
    if (CameraManager::RegisterCamera("TPSCamera", std::move(tpsCamera)) && m_playerObject) {
        m_tpsCamera->SetTarget(&m_playerObject->GetTransform());
        m_tpsCamera->SetDistance(150.0f);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, 45.0f, 0.0f));
        CameraManager::SetActiveCamera("TPSCamera");
    }

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1でTPSカメラと切り替えられるようにする。
    CameraManager::RegisterCamera("DebugFreeCamera", std::make_unique<DebugFreeCamera>());
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
#endif

    m_hasActiveCamera = (CameraManager::GetActiveCamera() != nullptr);
    m_canFindDevelopmentCamera = CameraManager::ContainsCamera("DevelopmentCamera");
    m_canFindTPSCamera = CameraManager::ContainsCamera("TPSCamera");
    m_isTPSCameraActive = CameraManager::IsActiveCamera("TPSCamera");

#if GAME_ENABLE_DEBUG_UI
    // Debug/DevelopではGameObject基盤の状態をImGuiで確認できるようにする。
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
//  表示確認用のObjectを初期化する。
// -----------------------------
void DevelopmentScene::InitializeVisualObjects()
{
    // 画面に必要なShaderと指定FBXモデルを準備してから、表示用GameObjectを生成する。
    EnsureShader3D();
    LoadDevelopmentModelIfNeeded(kDevelopmentModelInfo, m_modelMeshId);
    CreateDevelopmentGroundObject();
    CreatePlayerObject();

    // RGB軸を作る。原点に置いておくとカメラ移動と向きが分かりやすい。
    m_axisSegments[0] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(150.0f, 0.0f, 0.0f));
    m_axisSegments[1] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 150.0f, 0.0f));
    m_axisSegments[2] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 0.0f, 150.0f));

    m_visualObjectsReady = m_canCreatePlayer && m_canRenderGroundComponent;
}

// -----------------------------
//  開発用の地面Objectを作成する。
// -----------------------------
void DevelopmentScene::CreateDevelopmentGroundObject()
{
    // 地面をGameObjectとして生成し、GroundRenderComponentへ描画に必要な初期値を渡す。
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
    m_canRenderGroundComponent = true;
}

// -----------------------------
//  Player用GameObjectを作成する。
// -----------------------------
void DevelopmentScene::CreatePlayerObject()
{
    // Sceneは配置情報だけを決め、Playerに必要なComponent構成はPlayerFactoryへ任せる。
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
    m_canCreatePlayer = result.IsValid();
}

#pragma endregion

// -----------------------------
//  DevelopmentSceneの更新入口。
// -----------------------------
void DevelopmentScene::OnUpdate(uint64_t deltatime)
{
#if GAME_ENABLE_DEBUG_CAMERA
    // F1でTPSカメラとDebugFreeCameraを切り替える。
    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "TPSCamera" : "DebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
#endif
    m_isTPSCameraActive = CameraManager::IsActiveCamera("TPSCamera");

    // Active CameraだけをCameraManager経由で更新する。
    CameraManager::Update(deltatime);

    // 経過時間を保持し、DebugUIでSceneが更新されていることを確認できるようにする。
    m_elapsedTime += deltatime;

    // DestroyCheckは前フレームのUpdate後に消えるため、見つからなくなった時点で成功扱いにする。
    if (!m_destroyRemoved && FindGameObject("DestroyCheck") == nullptr) {
        m_destroyRemoved = true;
        m_destroyObject = nullptr;
    }

    // Active=falseの検証用Componentが更新されていないか確認する。
    if (m_inactiveCounter) {
        m_inactiveStayedStopped = (m_inactiveCounter->GetUpdateCount() == 0)
            && (m_inactiveCounter->GetDrawCount() == 0);
    }
}

// -----------------------------
//  DevelopmentSceneの描画入口。
// -----------------------------
void DevelopmentScene::OnDraw(uint64_t deltatime)
{
    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();

    // モデルと地面はSceneBaseのGameObject描画で呼ばれるため、ここでは軸だけを直接描画する。
    DrawWorldAxis();

    (void)deltatime;
}

// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

// -----------------------------
//  ワールド軸を描画する。
// -----------------------------
void DevelopmentScene::DrawWorldAxis()
{
    // 原点から伸びるRGB軸を描画し、カメラの向きと移動量を見やすくする。
    static const std::array<Color, 3> axisColors{
        Color(1.0f, 0.0f, 0.0f, 1.0f),
        Color(0.0f, 1.0f, 0.0f, 1.0f),
        Color(0.0f, 0.5f, 1.0f, 1.0f)
    };

    const Matrix4x4 worldMatrix = Matrix4x4::Identity;

    for (std::size_t i = 0; i < m_axisSegments.size(); ++i) {
        if (!m_axisSegments[i]) {
            continue;
        }

        m_axisSegments[i]->SetWidth(4.0f);
        m_axisSegments[i]->Draw(worldMatrix, axisColors[i]);
    }
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  DevelopmentScene用DebugUIを描画する。
// -----------------------------
void DevelopmentScene::DrawDebugWindow()
{
    // 最小構成のGameObject/Component状態を画面上で確認できるようにする。
    ImGui::Begin("\xE9\x96\x8B\xE7\x99\xBA\xE3\x82\xB7\xE3\x83\xBC\xE3\x83\xB3");
    ImGui::Text("GameObject / Component \xE6\xA4\x9C\xE8\xA8\xBC");
    ImGui::Separator();
    ImGui::Text("GameObject\xE6\x95\xB0: %d", static_cast<int>(GetGameObjectCount()));
    ImGui::Text("\xE7\xB5\x8C\xE9\x81\x8E\xE6\x99\x82\xE9\x96\x93: %llu", static_cast<unsigned long long>(m_elapsedTime));
    ImGui::Text("Transform\xE7\xA2\xBA\xE8\xAA\x8D: %s", m_hasTransform ? "OK" : "NG");
    ImGui::Text("Component\xE8\xBF\xBD\xE5\x8A\xA0/\xE5\x8F\x96\xE5\xBE\x97: %s", m_canAddAndGetComponent ? "OK" : "NG");
    ImGui::Text("Destroy\xE9\x81\x85\xE5\xBB\xB6\xE5\x89\x8A\xE9\x99\xA4: %s", m_destroyRemoved ? "OK" : "\xE5\xBE\x85\xE6\xA9\x9F\xE4\xB8\xAD");
    ImGui::Text("Inactive\xE6\x9B\xB4\xE6\x96\xB0\xE5\x81\x9C\xE6\xAD\xA2: %s", m_inactiveStayedStopped ? "OK" : "NG");

    ImGui::Separator();
    ImGui::Text("\xE8\xA1\xA8\xE7\xA4\xBA\xE3\x82\xAA\xE3\x83\x96\xE3\x82\xB8\xE3\x82\xA7\xE3\x82\xAF\xE3\x83\x88: %s", m_visualObjectsReady ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2" "Component: %s", m_canRenderGroundComponent ? "OK" : "NG");
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC: %s", m_canCreatePlayer ? "OK" : "NG");
    ImGui::Text("\xE3\x83\xA2\xE3\x83\x87\xE3\x83\xAB: %s", m_modelMeshId.c_str());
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

    ImGui::Separator();
    ImGui::Text("Camera\xE6\x95\xB0: %d", static_cast<int>(CameraManager::GetCameraCount()));
    ImGui::Text("\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD" "Camera: %s", CameraManager::GetActiveCameraName().c_str());
    ImGui::Text("Active Camera\xE7\xA2\xBA\xE8\xAA\x8D: %s", m_hasActiveCamera ? "OK" : "NG");
    ImGui::Text("DevelopmentCamera\xE7\xA2\xBA\xE8\xAA\x8D: %s", m_canFindDevelopmentCamera ? "OK" : "NG");
    ImGui::Text("TPSCamera\xE7\xA2\xBA\xE8\xAA\x8D: %s", m_canFindTPSCamera ? "OK" : "NG");
    ImGui::Text("TPSCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isTPSCameraActive ? "ON" : "OFF");
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("DebugFreeCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif

    const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
    const Vector3 cameraLookat = CameraManager::GetActiveCameraLookat();
    ImGui::Text("Camera\xE4\xBD\x8D\xE7\xBD\xAE: %.1f, %.1f, %.1f", cameraPosition.x, cameraPosition.y, cameraPosition.z);
    ImGui::Text("Camera\xE6\xB3\xA8\xE8\xA6\x96\xE7\x82\xB9: %.1f, %.1f, %.1f", cameraLookat.x, cameraLookat.y, cameraLookat.z);

    DrawPlayerTransformControls();

    if (m_sampleCounter) {
        ImGui::Separator();
        ImGui::Text("Sample Update\xE5\x9B\x9E\xE6\x95\xB0: %d", static_cast<int>(m_sampleCounter->GetUpdateCount()));
        ImGui::Text("Sample Draw\xE5\x9B\x9E\xE6\x95\xB0: %d", static_cast<int>(m_sampleCounter->GetDrawCount()));
    }

    ImGui::End();
}

// -----------------------------
//  PlayerのTransform操作UIを描画する。
// -----------------------------
void DevelopmentScene::DrawPlayerTransformControls()
{
    // DevelopmentSceneのメインDebugUIから、PlayerのPRSを直接編集できるようにする。
    if (!m_playerObject) {
        return;
    }

    TransformComponent& transform = m_playerObject->GetTransform();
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

    ImGui::Separator();
    ImGui::Text("Player PRS");

    if (ImGui::DragFloat3("Pos##PlayerPRS", positionValues, 1.0f, -1000.0f, 1000.0f)) {
        // 画面上で変更された位置を、そのままPlayerのTransformへ反映する。
        transform.SetPosition(Vector3(positionValues[0], positionValues[1], positionValues[2]));
    }

    if (ImGui::DragFloat3("Rot##PlayerPRS", rotationValues, 1.0f, -360.0f, 360.0f)) {
        // 表示は度数、内部保存はラジアンに統一する。
        transform.SetRotation(Vector3(
            DegreesToRadians(rotationValues[0]),
            DegreesToRadians(rotationValues[1]),
            DegreesToRadians(rotationValues[2])));
    }

    if (ImGui::DragFloat3("Sca##PlayerPRS", scaleValues, 0.1f, 0.01f, 100.0f)) {
        // 0にするとモデルが見えなくなるため、ImGui側で下限を付ける。
        transform.SetScale(Vector3(scaleValues[0], scaleValues[1], scaleValues[2]));
    }

    if (ImGui::Button("Reset##PlayerPRS")) {
        // Playerを見失った時に、フェーズ1の初期PRSへ戻せるようにする。
        transform.SetPosition(kPlayerInitialPosition);
        transform.SetRotation(Vector3(
            DegreesToRadians(kPlayerInitialRotationDegrees.x),
            DegreesToRadians(kPlayerInitialRotationDegrees.y),
            DegreesToRadians(kPlayerInitialRotationDegrees.z)));
        transform.SetScale(kPlayerInitialScale);
    }
}
#endif

#pragma endregion

// -----------------------------
//  DevelopmentSceneの終了入口。
// -----------------------------
void DevelopmentScene::OnDispose()
{
#if GAME_ENABLE_DEBUG_UI
    // Scene破棄後にDebugUIが古いthisを呼ばないよう、登録したコールバックを解除する。
    if (m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }

#endif

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Develop専用CameraもScene終了時に解除する。
    CameraManager::RemoveCamera("DebugFreeCamera");
#endif

    // Sceneで登録したCameraを解除し、次のSceneへ検証用Cameraを残さない。
    CameraManager::RemoveCamera("TPSCamera");
    CameraManager::RemoveCamera("DevelopmentCamera");
    m_tpsCamera = nullptr;

    // MeshManagerのリソースはプロジェクト共通管理なので、Scene終了時は参照IDだけを消す。
    m_modelMeshId.clear();
    m_axisSegments = {};
    m_visualObjectsReady = false;

    // GameObjectの所有権はSceneBaseにあるため、ここでは非所有ポインタを無効化するだけにする。
    m_sampleObject = nullptr;
    m_inactiveObject = nullptr;
    m_destroyObject = nullptr;
    m_sampleCounter = nullptr;
    m_inactiveCounter = nullptr;
    m_groundObject = nullptr;
    m_playerObject = nullptr;
    m_groundRenderComponent = nullptr;
    m_playerAnimationComponent = nullptr;
    m_playerControllerComponent = nullptr;
    m_playerGroundCollisionComponent = nullptr;
    m_playerTransformDebugComponent = nullptr;
    m_canRenderGroundComponent = false;
    m_canCreatePlayer = false;
}

