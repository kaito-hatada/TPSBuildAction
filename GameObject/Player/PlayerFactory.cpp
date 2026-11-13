// -----------------------------
//  プレイヤーの GameObject を作り、必要な Component(操作・地面との当たり・アニメなど)をまとめて付ける。
//  建築のピースとの当たり(PlayerBuildingCollisionComponent)は GameScene が後から付ける。
// -----------------------------

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Player/PlayerFactory.h"


#include "Component/Debug/TransformDebugControlComponent.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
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
        && controllerComponent != nullptr
        && animationComponent != nullptr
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

    // Playerの生成責務をここへ集め、Scene側には配置と生成結果だけを見せる。
    result.gameObject = scene.CreateGameObject(desc.objectName);
    if (!result.gameObject) {
        return result;
    }

    TransformComponent& transform = result.gameObject->GetTransform();
    transform.SetPosition(desc.position);
    transform.SetRotation(RotationDegreesToRadians(desc.rotationDegrees));
    transform.SetScale(desc.scale);

    result.controllerComponent = result.gameObject->AddComponent<PlayerControllerComponent>();
    if (result.controllerComponent) {
        result.controllerComponent->SetMoveSpeed(desc.moveSpeed);
        result.controllerComponent->SetDashSpeedMultiplier(desc.dashSpeedMultiplier);
        result.controllerComponent->SetJumpVelocity(desc.jumpVelocity);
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

    if (result.controllerComponent) {
        result.controllerComponent->SetGroundCollision(result.groundCollisionComponent);
    }

    // Animationは設定を持った状態で追加し、初期化時のFBX読み込みを1回だけにする。
    result.animationComponent = result.gameObject->AddComponent<PlayerAnimationComponent>(desc.animationSetup);
    if (result.animationComponent) {
        result.animationComponent->SetController(result.controllerComponent);
        result.animationComponent->SetGroundCollision(result.groundCollisionComponent);
    }

    result.transformDebugComponent = result.gameObject->AddComponent<TransformDebugControlComponent>(
        desc.debugWindowName,
        desc.position,
        RotationDegreesToRadians(desc.rotationDegrees),
        desc.scale);

    return result;
}

#pragma endregion
