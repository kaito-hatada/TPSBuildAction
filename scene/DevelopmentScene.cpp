#include "DevelopmentScene.h"
#include <array>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

#include "Component/Core/Component.h"
#include "GameObject/Core/GameObject.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Renderer/StaticMeshRenderComponent.h"
#include "Component/Debug/TransformDebugControlComponent.h"
#include "Component/Transform/TransformComponent.h"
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

namespace {
constexpr float kPi = 3.14159265358979323846f;

float DegreesToRadians(float degrees)
{
    // ImGuiでは度数法で操作し、TransformComponentへ渡す時だけラジアンへ変換する。
    return degrees * kPi / 180.0f;
}

struct DevelopmentModelInfo {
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

const Vector3 kModelInitialPosition(0.0f, 50.0f, -10.0f);
const Vector3 kModelInitialRotationDegrees(90.0f, 0.0f, 0.0f);
const Vector3 kModelInitialScale(30.0f, 30.0f, 30.0f);

Vector3 RotationDegreesToRadians(const Vector3& degrees)
{
    // TransformComponentはラジアン保持なので、初期値やReset用の度数指定をまとめて変換する。
    return Vector3(
        DegreesToRadians(degrees.x),
        DegreesToRadians(degrees.y),
        DegreesToRadians(degrees.z));
}

std::string GetFileName(std::string_view filePath)
{
    // MeshManagerのキーはCarSceneと同じくファイル名だけにする。
    const auto u8name = std::filesystem::path(filePath).filename().u8string();
    return { reinterpret_cast<const char*>(u8name.data()), u8name.size() };
}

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

class DevelopmentCounterComponent final : public Component {
public:
    DevelopmentCounterComponent() = default;
    ~DevelopmentCounterComponent() override = default;

    // Updateが何回呼ばれたかをDebugUIで確認する。
    std::size_t GetUpdateCount() const { return m_updateCount; }

    // Drawが何回呼ばれたかをDebugUIで確認する。
    std::size_t GetDrawCount() const { return m_drawCount; }

protected:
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

private:
    std::size_t m_updateCount = 0;
    std::size_t m_drawCount = 0;
    bool m_wasInitialized = false;
    bool m_wasShutdown = false;
};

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

    // 指定モデルと地面をGameObject/Component経由で生成する。
    InitializeVisualObjects();

    // 指定FBXモデルを見やすい位置から見るため、少し高めの通常カメラを登録する。
    if (Camera* developmentCamera = CameraManager::CreateCamera("DevelopmentCamera")) {
        developmentCamera->SetPosition(Vector3(0.0f, 120.0f, -350.0f));
        developmentCamera->SetLookat(Vector3(0.0f, 70.0f, 0.0f));
        developmentCamera->SetUP(Vector3(0.0f, 1.0f, 0.0f));
        CameraManager::SetActiveCamera("DevelopmentCamera");
    }

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1で通常カメラと切り替えられるようにする。
    CameraManager::RegisterCamera("DebugFreeCamera", std::make_unique<DebugFreeCamera>());
    CameraManager::SetActiveCamera("DevelopmentCamera");
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
#endif

    m_hasActiveCamera = (CameraManager::GetActiveCamera() != nullptr);
    m_canFindDevelopmentCamera = CameraManager::ContainsCamera("DevelopmentCamera");

#if GAME_ENABLE_DEBUG_UI
    // Debug/DevelopではGameObject基盤の状態をImGuiで確認できるようにする。
    m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
        DrawDebugWindow();
        });

#endif
}

void DevelopmentScene::OnUpdate(uint64_t deltatime)
{
#if GAME_ENABLE_DEBUG_CAMERA
    // F1で通常カメラとDebugFreeCameraを切り替える。
    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "DevelopmentCamera" : "DebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("DebugFreeCamera");
#endif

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

void DevelopmentScene::OnDraw(uint64_t deltatime)
{
    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();

    // モデルと地面はSceneBaseのGameObject描画で呼ばれるため、ここでは軸だけを直接描画する。
    DrawWorldAxis();

    (void)deltatime;
}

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
    CameraManager::RemoveCamera("DevelopmentCamera");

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
    m_modelObject = nullptr;
    m_groundRenderComponent = nullptr;
    m_modelRenderComponent = nullptr;
    m_modelTransformDebugComponent = nullptr;
    m_canRenderStaticMeshComponent = false;
    m_canRenderGroundComponent = false;
}

void DevelopmentScene::InitializeVisualObjects()
{
    // 画面に必要なShaderと指定FBXモデルを準備してから、表示用GameObjectを生成する。
    EnsureShader3D();
    LoadDevelopmentModelIfNeeded(kDevelopmentModelInfo, m_modelMeshId);
    CreateDevelopmentGroundObject();
    CreateDevelopmentModelObject();

    // RGB軸を作る。原点に置いておくとカメラ移動と向きが分かりやすい。
    m_axisSegments[0] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(150.0f, 0.0f, 0.0f));
    m_axisSegments[1] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 150.0f, 0.0f));
    m_axisSegments[2] = std::make_unique<Segment>(Vector3(0.0f, 0.0f, 0.0f), Vector3(0.0f, 0.0f, 150.0f));

    m_visualObjectsReady = m_canRenderStaticMeshComponent && m_canRenderGroundComponent;
}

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

void DevelopmentScene::CreateDevelopmentModelObject()
{
    // 指定FBXモデルをGameObjectとして生成し、StaticMeshRenderComponentで描画できる状態にする。
    m_modelObject = CreateGameObject("SilverSentinelModel");
    if (!m_modelObject || m_modelMeshId.empty()) {
        return;
    }

    ResetModelTransformToInitialValue();

    m_modelRenderComponent = m_modelObject->AddComponent<StaticMeshRenderComponent>(m_modelMeshId);
    m_canRenderStaticMeshComponent = (m_modelRenderComponent != nullptr)
        && m_modelRenderComponent->HasRenderer();

    m_modelTransformDebugComponent = m_modelObject->AddComponent<TransformDebugControlComponent>(
        "Model Transform",
        kModelInitialPosition,
        RotationDegreesToRadians(kModelInitialRotationDegrees),
        kModelInitialScale);
}

void DevelopmentScene::ResetModelTransformToInitialValue()
{
    // モデルの初期Transformを一箇所から反映し、生成時とImGuiのReset結果を一致させる。
    if (!m_modelObject) {
        return;
    }

    TransformComponent& transform = m_modelObject->GetTransform();
    transform.SetPosition(kModelInitialPosition);
    transform.SetRotation(RotationDegreesToRadians(kModelInitialRotationDegrees));
    transform.SetScale(kModelInitialScale);
}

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
void DevelopmentScene::DrawDebugWindow()
{
    // 最小構成のGameObject/Component状態を画面上で確認できるようにする。
    ImGui::Begin("Development Scene");
    ImGui::Text("Minimal GameObject / Component scene");
    ImGui::Separator();
    ImGui::Text("GameObject Count: %d", static_cast<int>(GetGameObjectCount()));
    ImGui::Text("Elapsed Time: %llu", static_cast<unsigned long long>(m_elapsedTime));
    ImGui::Text("Transform exists: %s", m_hasTransform ? "OK" : "NG");
    ImGui::Text("Add/Get Component: %s", m_canAddAndGetComponent ? "OK" : "NG");
    ImGui::Text("Destroy deferred remove: %s", m_destroyRemoved ? "OK" : "WAIT");
    ImGui::Text("Inactive blocks Update/Draw: %s", m_inactiveStayedStopped ? "OK" : "NG");

    ImGui::Separator();
    ImGui::Text("Visual Objects: %s", m_visualObjectsReady ? "OK" : "NG");
    ImGui::Text("Model Component: %s", m_canRenderStaticMeshComponent ? "OK" : "NG");
    ImGui::Text("Ground Component: %s", m_canRenderGroundComponent ? "OK" : "NG");
    ImGui::Text("Model Mesh: %s", m_modelMeshId.c_str());

    ImGui::Separator();
    ImGui::Text("Camera Count: %d", static_cast<int>(CameraManager::GetCameraCount()));
    ImGui::Text("Active Camera: %s", CameraManager::GetActiveCameraName().c_str());
    ImGui::Text("Has Active Camera: %s", m_hasActiveCamera ? "OK" : "NG");
    ImGui::Text("Find DevelopmentCamera: %s", m_canFindDevelopmentCamera ? "OK" : "NG");
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("Debug Free Camera Active: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif

    const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
    const Vector3 cameraLookat = CameraManager::GetActiveCameraLookat();
    ImGui::Text("Camera Position: %.1f, %.1f, %.1f", cameraPosition.x, cameraPosition.y, cameraPosition.z);
    ImGui::Text("Camera Lookat: %.1f, %.1f, %.1f", cameraLookat.x, cameraLookat.y, cameraLookat.z);

    if (m_sampleCounter) {
        ImGui::Separator();
        ImGui::Text("Sample Update Count: %d", static_cast<int>(m_sampleCounter->GetUpdateCount()));
        ImGui::Text("Sample Draw Count: %d", static_cast<int>(m_sampleCounter->GetDrawCount()));
    }

    ImGui::End();
}

#endif






