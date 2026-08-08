#pragma once

#include "BuildConfig.h"

#if GAME_ENABLE_DEBUG_CAMERA

#include "Camera.h"

class DebugFreeCamera final : public Camera {
public:
    DebugFreeCamera() = default;
    ~DebugFreeCamera() override = default;

    void Init() override;
    void Update(uint64_t deltatime) override;
    void Draw() override;
    void Dispose() override;

    void SetMoveSpeed(float speed);
    void SetMouseSensitivity(float sensitivity);

    float GetMoveSpeed() const { return m_moveSpeed; }
    float GetMouseSensitivity() const { return m_mouseSensitivity; }
    float GetYaw() const { return m_yaw; }
    float GetPitch() const { return m_pitch; }

private:
    void UpdateRotationByMouse();
    void UpdatePositionByKeyboard();
    void RefreshLookatFromAngles();

    // マウス左右移動から作る水平角度。ラジアンで保持する。
    float m_yaw = 0.0f;

    // マウス上下移動から作る垂直角度。ラジアンで保持する。
    float m_pitch = 0.0f;

    // 1秒あたりの移動距離。delta timeを掛けてフレーム差を吸収する。
    float m_moveSpeed = 250.0f;

    // マウス移動量を回転角へ変換する係数。
    float m_mouseSensitivity = 0.004f;

    // 最後に受け取ったdelta timeを秒へ変換した値。
    float m_deltaSeconds = 0.0f;
};

#endif

