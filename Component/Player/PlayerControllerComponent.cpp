// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerControllerComponent.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
constexpr float kPlayerVisualYawOffset = 3.14159265358979323846f;

// -----------------------------
//  長さがあるVectorだけ正規化する。
// -----------------------------
Vector3 NormalizeOrZero(const Vector3& value)
{
    // 0ベクトルをNormalizeすると不正値になりやすいため、長さがない場合は0のまま返す。
    const float lengthSquared = value.x * value.x + value.y * value.y + value.z * value.z;
    if (lengthSquared <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 0.0f);
    }

    const float invLength = 1.0f / std::sqrt(lengthSquared);
    return Vector3(value.x * invLength, value.y * invLength, value.z * invLength);
}
}

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  プレイヤーの移動速度を設定する。
// -----------------------------
void PlayerControllerComponent::SetMoveSpeed(float speed)
{
    // DebugUIやScene設定から不正な値が来ても操作不能にならないよう、最低速度を保証する。
    m_moveSpeed = std::max(1.0f, speed);
}

// -----------------------------
//  操作を受け付けるCamera名を設定する。
// -----------------------------
void PlayerControllerComponent::SetControlCameraName(std::string cameraName)
{
    // Cameraの所有権はCameraManagerに残し、ここでは検索用の名前だけを保持する。
    m_controlCameraName = std::move(cameraName);
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerControllerComponent::OnUpdate(uint64_t deltatime)
{
    // DebugFreeCamera使用中は同じWASD入力でPlayerが動かないようにする。
    if (!m_controlCameraName.empty() && !CameraManager::IsActiveCamera(m_controlCameraName)) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        // 通常ComponentはGameObjectに所有されるが、単体テスト的な使い方でも落ちないようにする。
        return;
    }

    const Vector3 moveDirection = CalculateCameraRelativeMove();
    if (moveDirection.LengthSquared() <= 0.000001f) {
        // このフレームは移動入力なし。
        return;
    }

    // fpscontrolのdelta timeはマイクロ秒なので、秒へ変換して大きすぎるフレーム差を丸める。
    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    TransformComponent& transform = owner->GetTransform();
    transform.SetPosition(transform.GetPosition() + moveDirection * (m_moveSpeed * deltaSeconds));

    // 地面上の実際の移動方向へPlayerを向ける。
    // 仮Playerモデルの見た目の正面が操作上の正面と逆なので、Yawへ180度補正を足す。
    Vector3 rotation = transform.GetRotation();
    rotation.y = std::atan2(moveDirection.x, moveDirection.z) + kPlayerVisualYawOffset;
    transform.SetRotation(rotation);
}

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  WASD入力をCamera基準の移動ベクトルへ変換する。
// -----------------------------
Vector3 PlayerControllerComponent::CalculateCameraRelativeMove() const
{
    auto& input = CDirectInput::GetInstance();

    // WASDを地面上のカメラ基準移動にするため、Active Cameraの前方向を水平化する。
    const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
    const Vector3 cameraLookat = CameraManager::GetActiveCameraLookat();
    Vector3 flatForward = cameraLookat - cameraPosition;
    flatForward.y = 0.0f;
    flatForward = NormalizeOrZero(flatForward);

    if (flatForward.LengthSquared() <= 0.000001f) {
        // Camera方向が未初期化などで不正な場合の保険。
        flatForward = Vector3(0.0f, 0.0f, 1.0f);
    }

    // 移動方向はCamera基準をそのまま使い、モデルの見た目補正はRotation側だけで行う。
    const Vector3 right = NormalizeOrZero(Vector3(flatForward.z, 0.0f, -flatForward.x));
    Vector3 move(0.0f, 0.0f, 0.0f);

    if (input.CheckKeyBuffer(DIK_W)) {
        move += flatForward;
    }
    if (input.CheckKeyBuffer(DIK_S)) {
        move -= flatForward;
    }
    if (input.CheckKeyBuffer(DIK_D)) {
        move += right;
    }
    if (input.CheckKeyBuffer(DIK_A)) {
        move -= right;
    }

    // 斜め移動が直進より速くならないよう正規化して返す。
    return NormalizeOrZero(move);
}

#pragma endregion
