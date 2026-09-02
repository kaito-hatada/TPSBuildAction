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
    // Approach the target distance at a fixed speed.
    const float maxStep = m_distanceLerpSpeed * deltaSeconds;
    if (m_distance < m_desiredDistance) {
        m_distance = std::min(m_desiredDistance, m_distance + maxStep);
    }
    else if (m_distance > m_desiredDistance) {
        m_distance = std::max(m_desiredDistance, m_distance - maxStep);
    }

    // Apply closer collision limits immediately; let the distance lerp recover smoothly.
    m_distance = std::min(m_distance, m_collisionLimitedDistance);
}

void TPSCamera::RefreshCameraTransform()
{
    Vector3 targetPosition(0.0f, 0.0f, 0.0f);
    if (m_targetTransform) {
        targetPosition = m_targetTransform->GetPosition();
    }

    m_lookat = targetPosition + m_targetOffset;

    const Vector3 forward(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));

    m_position = m_lookat - forward * m_distance;
    m_up = Vector3(0.0f, 1.0f, 0.0f);
}
