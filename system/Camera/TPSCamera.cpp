#include "system/Camera/TPSCamera.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "system/CDirectInput.h"

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kPitchMin = -0.15f;
constexpr float kPitchMax = 1.15f;
}

void TPSCamera::Init()
{
    Camera::Init();
    RefreshCameraTransform();
}

void TPSCamera::Update(uint64_t deltatime)
{
    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    UpdateRotationByMouse();
    UpdateDistanceLerp(deltaSeconds);
    UpdatePivotFollow(deltaSeconds);
    RefreshCameraTransform();
}

void TPSCamera::Draw()
{
    RefreshCameraTransform();
    Camera::Draw();
}

void TPSCamera::Dispose()
{
    m_targetTransform = nullptr;
    Camera::Dispose();
}

void TPSCamera::SetTarget(const TransformComponent* targetTransform)
{
    m_targetTransform = targetTransform;
    m_pivotFollowInitialized = false;   // 次フレームで新ターゲットへスナップ
    RefreshCameraTransform();
}

void TPSCamera::SnapToTarget()
{
    if (m_targetTransform) {
        m_pivotFollowY = m_targetTransform->GetPosition().y + m_targetOffset.y;
        m_pivotFollowInitialized = true;
    }
    else {
        m_pivotFollowInitialized = false;
    }
    RefreshCameraTransform();
}

void TPSCamera::SetDistance(float distance)
{
    // Smoothly approach distance changes through UpdateDistanceLerp.
    m_desiredDistance = std::max(10.0f, distance);
}

void TPSCamera::SetDistanceLerpSpeed(float unitsPerSecond)
{
    m_distanceLerpSpeed = std::max(0.1f, unitsPerSecond);
}

void TPSCamera::SetCollisionLimitedDistance(float maxDistance)
{
    // SetDistance owns the normal minimum. Collision can push the camera closer
    // in narrow corridors or under low ceilings.
    m_collisionLimitedDistance = std::max(3.0f, maxDistance);
}

void TPSCamera::SetTargetOffset(const Vector3& offset)
{
    m_targetOffset = offset;
    RefreshCameraTransform();
}

void TPSCamera::SetMouseSensitivity(float sensitivity)
{
    SetMouseSensitivity(sensitivity, sensitivity);
}

void TPSCamera::SetMouseSensitivity(float sensitivityX, float sensitivityY)
{
    m_mouseSensitivityX = std::max(0.0f, sensitivityX);
    m_mouseSensitivityY = std::max(0.0f, sensitivityY);
}

void TPSCamera::SetRequiresRightMouseButton(bool required)
{
    m_requiresRightMouseButton = required;
}

void TPSCamera::SetMouseLookEnabled(bool enabled)
{
    m_mouseLookEnabled = enabled;
}

void TPSCamera::SetYaw(float yaw)
{
    m_yaw = yaw;
    if (m_yaw > kPi * 2.0f || m_yaw < -kPi * 2.0f) {
        m_yaw = std::fmod(m_yaw, kPi * 2.0f);
    }
    RefreshCameraTransform();
}

void TPSCamera::SetPitch(float pitch)
{
    m_pitch = std::clamp(pitch, kPitchMin, kPitchMax);
    RefreshCameraTransform();
}

void TPSCamera::UpdateRotationByMouse()
{
    auto& input = CDirectInput::GetInstance();

    if (!m_mouseLookEnabled) {
        return;
    }

    if (input.CheckKeyBuffer(DIK_LMENU) || input.CheckKeyBuffer(DIK_RMENU)) {
        // Keep ImGui usable while Alt is held.
        return;
    }

    if (m_requiresRightMouseButton && !input.GetMouseRButtonCheck()) {
        return;
    }

    m_yaw += static_cast<float>(input.GetMouseMoveX()) * m_mouseSensitivityX;
    m_pitch -= static_cast<float>(input.GetMouseMoveY()) * m_mouseSensitivityY;
    m_pitch = std::clamp(m_pitch, kPitchMin, kPitchMax);

    if (m_yaw > kPi * 2.0f || m_yaw < -kPi * 2.0f) {
        m_yaw = std::fmod(m_yaw, kPi * 2.0f);
    }
}

Vector3 TPSCamera::GetPivotToCameraDirection() const
{
    // Match RefreshCameraTransform's forward calculation for scene-side camera rays.
    const Vector3 forward(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));
    return forward * -1.0f;
}

void TPSCamera::UpdateDistanceLerp(float deltaSeconds)
{
    // 目標距離 = 希望距離と、衝突で許される上限距離の小さいほう。
    const float target = std::min(m_desiredDistance, m_collisionLimitedDistance);

    // 以前は衝突上限を「即座に」適用していたため、階段の登坂中など衝突距離が
    // フレームごとに細かく揺れる状況でカメラがガタついた(グワングワン)。
    // 近づく側は速め・離れる側はゆっくり、どちらも補間して寄せることで揺れを吸収する。
    const float speed = (target < m_distance) ? m_collisionPullInSpeed : m_distanceLerpSpeed;
    const float maxStep = speed * deltaSeconds;
    if (m_distance < target) {
        m_distance = std::min(target, m_distance + maxStep);
    }
    else if (m_distance > target) {
        m_distance = std::max(target, m_distance - maxStep);
    }
}

void TPSCamera::UpdatePivotFollow(float deltaSeconds)
{
    if (!m_targetTransform) {
        m_pivotFollowInitialized = false;
        return;
    }
    const float targetY = m_targetTransform->GetPosition().y + m_targetOffset.y;
    if (!m_pivotFollowInitialized) {
        m_pivotFollowY = targetY;
        m_pivotFollowInitialized = true;
        return;
    }
    // 指数補間で注視点の縦だけをなめらかに追う。階段の 1 段ごとの段差・
    //  ランプ上の微振動・段⇔床の切替段差を吸収する(横は Player に密着のまま)。
    //  階段はカメラ遮蔽に含めないので、多少縦が遅れてもカメラがランプへ
    //  めり込まない。よって時定数はしっかり大きめに取ってなめらかさを優先する。
    const bool goingUp = (targetY > m_pivotFollowY);
    const float smoothTime = goingUp ? m_pivotFollowSmoothTimeUp : m_pivotFollowSmoothTimeDown;
    const float k = 1.0f - std::exp(-deltaSeconds / std::max(0.005f, smoothTime));
    m_pivotFollowY += (targetY - m_pivotFollowY) * k;
    // 落下やワープで大きく離れた時は無理に追わず、一定の遅れに切り詰める。
    const float lag = targetY - m_pivotFollowY;
    if (std::abs(lag) > m_pivotFollowMaxLag) {
        m_pivotFollowY = targetY - std::copysign(m_pivotFollowMaxLag, lag);
    }
}

void TPSCamera::RefreshCameraTransform()
{
    Vector3 targetPosition(0.0f, 0.0f, 0.0f);
    if (m_targetTransform) {
        targetPosition = m_targetTransform->GetPosition();
    }

    m_lookat = targetPosition + m_targetOffset;
    // 縦方向だけ減衰追従した値で上書き(横は Player にぴったり合わせる)。
    if (m_pivotFollowInitialized) {
        m_lookat.y = m_pivotFollowY;
    }

    const Vector3 forward(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));

    m_position = m_lookat - forward * m_distance;
    m_up = Vector3(0.0f, 1.0f, 0.0f);
}
