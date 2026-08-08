#include "CDirectInput.h"
#include "DebugFreeCamera.h"

#if GAME_ENABLE_DEBUG_CAMERA

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPi = 3.14159265358979323846f;
constexpr float kPitchLimit = 1.5f;

Vector3 NormalizeOrZero(const Vector3& value)
{
    // 長さ0のベクトルをNormalizeすると不正値になりやすいため、0ならそのまま返す。
    const float lengthSquared = value.x * value.x + value.y * value.y + value.z * value.z;
    if (lengthSquared <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 0.0f);
    }

    const float invLength = 1.0f / std::sqrt(lengthSquared);
    return Vector3(value.x * invLength, value.y * invLength, value.z * invLength);
}
}

void DebugFreeCamera::Init()
{
    // DebugFreeCameraの初期位置を、開発確認で見やすい少し高い位置へ置く。
    Camera::Init();
    m_position = Vector3(0.0f, 80.0f, -300.0f);
    m_yaw = 0.0f;
    m_pitch = 0.0f;
    RefreshLookatFromAngles();
}

void DebugFreeCamera::Update(uint64_t deltatime)
{
    // fpscontrolのdelta timeはマイクロ秒なので、移動計算用に秒へ変換する。
    m_deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);

    // 右クリック中だけ視点回転し、通常のUI操作時にカメラが動かないようにする。
    UpdateRotationByMouse();

    // 右クリック中だけWASD/QE移動する。移動方向は現在のyawに合わせる。
    UpdatePositionByKeyboard();

    // 位置や角度が変わった後の注視点を更新する。
    RefreshLookatFromAngles();
}

void DebugFreeCamera::Draw()
{
    // View/Projectionの計算とRenderer反映は既存Camera::Drawをそのまま使う。
    Camera::Draw();
}

void DebugFreeCamera::Dispose()
{
    // 現時点でDebugFreeCamera固有の外部リソースは持たないが、基底の終了処理を通しておく。
    Camera::Dispose();
}

void DebugFreeCamera::SetMoveSpeed(float speed)
{
    // 0以下の速度を避け、DebugUIなどから設定されても操作不能にならないようにする。
    m_moveSpeed = std::max(1.0f, speed);
}

void DebugFreeCamera::SetMouseSensitivity(float sensitivity)
{
    // 0以下の感度を避け、DebugUIなどから設定されても視点回転不能にならないようにする。
    m_mouseSensitivity = std::max(0.0001f, sensitivity);
}

void DebugFreeCamera::UpdateRotationByMouse()
{
    auto& input = CDirectInput::GetInstance();

    if (!input.GetMouseRButtonCheck()) {
        // 右クリックしていない間は視点回転しない。
        return;
    }

    m_yaw += static_cast<float>(input.GetMouseMoveX()) * m_mouseSensitivity;
    // マウス上下移動は画面座標のY増加方向と視点上方向が逆なので、符号を反転して直感的に動かす。
    m_pitch -= static_cast<float>(input.GetMouseMoveY()) * m_mouseSensitivity;
    m_pitch = std::clamp(m_pitch, -kPitchLimit, kPitchLimit);

    if (m_yaw > kPi * 2.0f || m_yaw < -kPi * 2.0f) {
        // 値が大きくなり続けないよう、1周したら扱いやすい範囲へ戻す。
        m_yaw = std::fmod(m_yaw, kPi * 2.0f);
    }
}

void DebugFreeCamera::UpdatePositionByKeyboard()
{
    auto& input = CDirectInput::GetInstance();

    if (!input.GetMouseRButtonCheck()) {
        // 右クリックしていない間はキーボード移動もしない。
        // DebugFreeCameraを有効にしたままでも、通常操作中にカメラがずれないようにする。
        return;
    }

    const float moveDistance = m_moveSpeed * m_deltaSeconds;

    const Vector3 forward(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));

    const Vector3 flatForward = NormalizeOrZero(Vector3(forward.x, 0.0f, forward.z));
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
    if (input.CheckKeyBuffer(DIK_E)) {
        move += Vector3(0.0f, 1.0f, 0.0f);
    }
    if (input.CheckKeyBuffer(DIK_Q)) {
        move -= Vector3(0.0f, 1.0f, 0.0f);
    }

    move = NormalizeOrZero(move);
    m_position += move * moveDistance;
}

void DebugFreeCamera::RefreshLookatFromAngles()
{
    // yaw/pitchから前方向ベクトルを作り、Camera::Drawが使うlookatを更新する。
    const Vector3 forward(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));

    m_lookat = m_position + forward;
    m_up = Vector3(0.0f, 1.0f, 0.0f);
}

#endif








