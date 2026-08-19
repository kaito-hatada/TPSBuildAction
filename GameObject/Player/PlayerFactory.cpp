// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Player/PlayerFactory.h"

#include <filesystem>
#include <memory>
#include <string_view>

#include "system/CShader.h"
#include "system/CStaticMesh.h"
#include "system/CStaticMeshRenderer.h"
#include "system/MeshManager.h"


#include "Component/Debug/TransformDebugControlComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/StaticMeshRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/Scene/SceneBase.h"

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
constexpr float kPi = 3.14159265358979323846f;

struct PlayerModelInfo
{
    std::string filename;
    std::string textureDirectory;
};

const PlayerModelInfo kDefaultPlayerModelInfo{
    "assets/model/testModel/Player_FootOrigin.fbx",
    "assets/model/testModel/"
};

// -----------------------------
//  ファイルパスからファイル名だけを取得する。
// -----------------------------
std::string GetFileName(std::string_view filePath)
{
    // MeshManagerのキーは既存Sceneと同じくファイル名だけにする。
    const auto u8name = std::filesystem::path(filePath).filename().u8string();
    return { reinterpret_cast<const char*>(u8name.data()), u8name.size() };
}

// -----------------------------
//  3D描画用Shaderを準備する。
// -----------------------------
void EnsureShader3D()
{
    // 静的モデルと地面は共通のShader3Dを使う。登録済みなら再利用する。
    if (ShaderManager::Contains("Shader3D")) {
        return;
    }

    auto shader = std::make_unique<CShader>();
    shader->Create(
        "shader/vertexLightingVS.hlsl",
        "shader/vertexLightingPS.hlsl");
    ShaderManager::Register<CShader>("Shader3D", std::move(shader));
}

// -----------------------------
//  Playerモデルを必要な時だけ読み込む。
// -----------------------------
void LoadPlayerModelIfNeeded(const PlayerModelInfo& modelInfo, std::string& outMeshId)
{
    // PlayerFactoryへ渡すメッシュをMeshManagerへ登録する。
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

// -----------------------------
//  度数をラジアンへ変換する。
// -----------------------------
float DegreesToRadians(float degrees)
{
    // Playerの初期回転はSceneから度数で受け取り、TransformComponent用にラジアンへ変換する。
    return degrees * kPi / 180.0f;
}

// -----------------------------
//  Vector3の回転値を度数からラジアンへ変換する。
// -----------------------------
Vector3 RotationDegreesToRadians(const Vector3& degrees)
{
    // XYZそれぞれを同じ規則で変換し、Scene側にラジアン仕様を漏らさないようにする。
    return Vector3(
        DegreesToRadians(degrees.x),
        DegreesToRadians(degrees.y),
        DegreesToRadians(degrees.z));
}
}

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

// -----------------------------
//  生成結果が有効か確認する。
// -----------------------------
bool PlayerCreateResult::IsValid() const
{
    // フェーズ1のPlayerとして最低限必要なGameObjectとComponentが揃っているか確認する。
    return gameObject != nullptr
        && renderComponent != nullptr
        && controllerComponent != nullptr
        && transformDebugComponent != nullptr;
}

#pragma endregion

// -----------------------------
//  Player生成に使用する関数をまとめる。
// -----------------------------
#pragma region 生成処理

// -----------------------------
//  Player GameObjectと必要なComponentをまとめて作成する。
// -----------------------------
PlayerCreateResult PlayerFactory::Create(SceneBase& scene, const PlayerCreateDesc& desc)
{
    PlayerCreateResult result;

    std::string meshId = desc.meshId;

    EnsureShader3D();

    if (meshId.empty()) {
        LoadPlayerModelIfNeeded(kDefaultPlayerModelInfo, meshId);
    }

    if (meshId.empty()) {
        return result;
    }
    // Playerの生成責務をここへ集め、Scene側には配置と生成結果だけを見せる。
    result.gameObject = scene.CreateGameObject(desc.objectName);
    if (!result.gameObject) {
        return result;
    }

    TransformComponent& transform = result.gameObject->GetTransform();
    transform.SetPosition(desc.position);
    transform.SetRotation(RotationDegreesToRadians(desc.rotationDegrees));
    transform.SetScale(desc.scale);

    result.renderComponent = result.gameObject->AddComponent<StaticMeshRenderComponent>(meshId);
    result.controllerComponent = result.gameObject->AddComponent<PlayerControllerComponent>();
    if (result.controllerComponent) {
        result.controllerComponent->SetMoveSpeed(desc.moveSpeed);
        result.controllerComponent->SetControlCameraName(desc.controlCameraName);
    }

    if (desc.groundObject) {
        // PlayerControllerComponentの後に追加し、移動後の位置を地面判定で補正する。
        result.groundCollisionComponent = result.gameObject->AddComponent<PlayerGroundCollisionComponent>();
        if (result.groundCollisionComponent) {
            result.groundCollisionComponent->SetGroundObject(desc.groundObject);
            result.groundCollisionComponent->SetFootOffset(desc.footOffset);
            result.groundCollisionComponent->SetGravity(desc.gravity);
        }
    }

    result.transformDebugComponent = result.gameObject->AddComponent<TransformDebugControlComponent>(
        desc.debugWindowName,
        desc.position,
        RotationDegreesToRadians(desc.rotationDegrees),
        desc.scale);

    return result;
}

#pragma endregion
