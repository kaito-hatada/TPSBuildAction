#pragma once

#include <cstdint>

#include "system/camera.h"

class TransformComponent;

class TPSCamera final : public Camera {
public:
    TPSCamera() = default;
    ~TPSCamera() override = default;

    void Init() override;
    void Update(uint64_t deltatime) override;
    void Draw() override;
    void Dispose() override;

    void SetTarget(const TransformComponent* targetTransform);
    void SetDistance(float distance);
    void SetTargetOffset(const Vector3& offset);
    void SetMouseSensitivity(float sensitivity);
    void SetRequiresRightMouseButton(bool required);
    void SetMouseLookEnabled(bool enabled);

    // -----------------------------
    //  DebugUI/DebugScriptからカメラYaw/Pitchを直接操作するための設定。
    //  マウス操作を介さずに任意の角度へ即座に切り替える(通常のマウス追従と併用可能)。
    // -----------------------------
    void SetYaw(float yaw);
    void SetPitch(float pitch);

    const TransformComponent* GetTarget() const { return m_targetTransform; }
    float GetYaw() const { return m_yaw; }
    float GetPitch() const { return m_pitch; }
    float GetDistance() const { return m_distance; }
    float GetMouseSensitivity() const { return m_mouseSensitivity; }
    const Vector3& GetTargetOffset() const { return m_targetOffset; }
    bool IsMouseLookEnabled() const { return m_mouseLookEnabled; }

private:
    void UpdateRotationByMouse();
    void RefreshCameraTransform();

    const TransformComponent* m_targetTransform = nullptr;
    float m_yaw = 0.0f;
    float m_pitch = 0.25f;
    float m_distance = 150.0f;
    float m_mouseSensitivity = 0.004f;
    bool m_requiresRightMouseButton = true;
    bool m_mouseLookEnabled = true;
    Vector3 m_targetOffset = Vector3(0.0f, 45.0f, 0.0f);
};
