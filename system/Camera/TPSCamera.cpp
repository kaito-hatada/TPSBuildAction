// -----------------------------
//  キャラを肩越しに追う TPS カメラ。
//  注視点からカメラへ小さな球を飛ばし(スイープ)、壁に当たったらその手前まで腕を縮める。仕様は docs/カメラ_仕様書.md。
// -----------------------------

#include "system/Camera/TPSCamera.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "system/CDirectInput.h"
#include "system/GameSettings.h"
#include "system/GamepadInput.h"

namespace {
constexpr float kPi = 3.14159265358979323846f;
// 右スティックを一番奥まで倒した時に、1秒で回る角度(rad。感度 100% の時)。
constexpr float kStickYawSpeed = 3.2f;
constexpr float kStickPitchSpeed = 2.0f;
// 見下ろし / 見上げを ±80 度で対称にする(docs/カメラ_仕様書.md §2)。
//  旧値は見下ろし -0.15rad(=8.6度)しか無く、45度の斜面を下る時にカメラを
//  背後の斜面より上へ逃がすことが幾何的に不可能だった。これが
//  「ランプ面へ張り付く / 真っ黒 / 距離が往復する」の主因。
constexpr float kPitchLimit = 1.40f;   // rad(= 80.2 度)
constexpr float kPitchMin = -kPitchLimit;
// 見上げは 60 度まで(2026-11-25 依頼者「視点を上に上げるのに上限を付ける」。上を見すぎて足元しか映らない・
//  カメラが地面へ回り込むのを防ぐ。見下ろしは今までどおり 80 度)。
constexpr float kPitchMax = 1.0472f;   // rad(= 60 度)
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
    UpdateRotationByStick(deltaSeconds);
    UpdateArmFraction(deltaSeconds);
    UpdatePivotFollow(deltaSeconds);
    RefreshCameraTransform();
}

void TPSCamera::Draw()
{
    RefreshCameraTransform();
    // 見た目だけの縦の揺れ(ダッシュ中のうなずき。2026-11-17)。描く間だけ注視点を上下に回し、描いた後に戻す。
    // 照準(建築を置く向き)は GetActiveCameraLookat を描く時以外に読むので、揺れは入らない。
    if (std::abs(m_viewPitchOffset) > 0.000001f) {
        const Vector3 savedLookat = m_lookat;
        Vector3 forward = m_lookat - m_position;
        const float length = forward.Length();
        if (length > 0.0001f) {
            forward /= length;
            Vector3 cameraUp = Vector3(0.0f, 1.0f, 0.0f) - forward * forward.y;
            if (cameraUp.LengthSquared() > 0.000001f) {
                cameraUp.Normalize();
                // + で上を向く
                const Vector3 bobbed = forward * std::cos(m_viewPitchOffset) + cameraUp * std::sin(m_viewPitchOffset);
                m_lookat = m_position + bobbed * length;
            }
        }
        Camera::Draw();
        m_lookat = savedLookat;
        return;
    }
    Camera::Draw();
}

void TPSCamera::SetViewPitchOffset(float radians)
{
    m_viewPitchOffset = std::clamp(radians, -0.2f, 0.2f);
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
    // スポーン / ワープ直後はアームの残差も消し、フルの3人称から始める。
    m_armFraction = 1.0f;
    m_armFractionTarget = 1.0f;
    RefreshCameraTransform();
}

void TPSCamera::SetDistance(float distance)
{
    m_desiredDistance = std::max(10.0f, distance);
}

void TPSCamera::SetLateralOffset(float lateral)
{
    m_lateralOffset = lateral;
}

void TPSCamera::SetArmClearFraction(float fraction01)
{
    m_armFractionTarget = std::clamp(fraction01, 0.0f, 1.0f);
}

void TPSCamera::StartArmFocus(float fraction01)
{
    // 今の長さだけを縮める。目標(遮蔽掃査の結果)はそのままなので、UpdateArmFraction の
    // 「伸びる側は時定数付き」でなめらかに元の距離へ戻る(時定数 0.35 秒で約1秒)。
    m_armFraction = std::min(m_armFraction, std::clamp(fraction01, 0.0f, 1.0f));
    RefreshCameraTransform();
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

// -----------------------------
//  コントローラーの右スティックでカメラを回す(docs/コントローラー対応_仕様書.md §2.1)。
//  マウスと同じく、操作できる時(m_mouseLookEnabled)だけ。倒した量の2乗で回す(少し倒すと細かく狙える)。
// -----------------------------
void TPSCamera::UpdateRotationByStick(float deltaSeconds)
{
    if (!m_mouseLookEnabled || m_requiresRightMouseButton) {
        return;
    }
    const auto& settings = GameSettings::GetInstance();
    if (settings.IsInputSuppressed()) {
        return;
    }
    const auto& pad = GamepadInput::GetInstance();
    const float x = pad.GetRightX();
    const float y = pad.GetRightY();
    if (x == 0.0f && y == 0.0f) {
        return;
    }
    // 横(yaw)と縦(pitch)で別の感度(11/09)。
    const float scaleX = static_cast<float>(settings.GetStickSensitivityXPercent()) / 100.0f;
    const float scaleY = static_cast<float>(settings.GetStickSensitivityYPercent()) / 100.0f;
    // 倒した量だけを2乗する(向きはそのまま)。横と縦を別々に2乗すると、斜めに倒した時に遅く、向きも縦横に寄った
    // (2026-11-11 依頼者確定。編集中のカーソルと同じ直し)。
    const float amount = std::min(1.0f, std::sqrt(x * x + y * y));
    const float curvedX = x * amount;
    const float curvedY = y * amount;
    m_yaw += curvedX * kStickYawSpeed * scaleX * deltaSeconds;
    m_pitch += (settings.IsStickInvertY() ? -curvedY : curvedY) * kStickPitchSpeed * scaleY * deltaSeconds;
    m_pitch = std::clamp(m_pitch, kPitchMin, kPitchMax);
    if (m_yaw > kPi * 2.0f || m_yaw < -kPi * 2.0f) {
        m_yaw = std::fmod(m_yaw, kPi * 2.0f);
    }
}

Vector3 TPSCamera::GetForward() const
{
    return Vector3(
        std::sin(m_yaw) * std::cos(m_pitch),
        std::sin(m_pitch),
        std::cos(m_yaw) * std::cos(m_pitch));
}

Vector3 TPSCamera::GetRight() const
{
    // yaw だけで回した水平右ベクトル(pitch では傾けない)。
    return Vector3(std::cos(m_yaw), 0.0f, -std::sin(m_yaw));
}

Vector3 TPSCamera::ComputePivot() const
{
    Vector3 targetPosition(0.0f, 0.0f, 0.0f);
    if (m_targetTransform) {
        targetPosition = m_targetTransform->GetPosition();
    }
    Vector3 pivot = targetPosition + m_targetOffset;
    // 縦だけ減衰追従した値で上書きする(横は Player にぴったり追従)。
    if (m_pivotFollowInitialized) {
        pivot.y = m_pivotFollowY;
    }
    return pivot;
}

Vector3 TPSCamera::GetDesiredCameraPosition() const
{
    // 遮蔽が無い時にカメラが座る点。横オフセットは pivot ではなくカメラ側に付ける
    // (仕様書 §2.1)。掃査の始点を Player 真上に保てるので、壁際でも始点が地形へ
    // 入り込まず、かつ横ずれ量ごと衝突判定に含められる。
    return ComputePivot() - GetForward() * m_desiredDistance + GetRight() * m_lateralOffset;
}

Vector3 TPSCamera::GetAimOrigin() const
{
    // 横オフセットを除いた、アームだけ縮めたカメラ位置。
    const Vector3 pivot = ComputePivot();
    const Vector3 straightBack = pivot - GetForward() * m_desiredDistance;
    return pivot + (straightBack - pivot) * m_armFraction;
}

void TPSCamera::UpdateArmFraction(float deltaSeconds)
{
    // 縮む側は即時。掃査は常に pivot から「フルの位置」へ飛ばしており、
    // 現在のカメラ位置もアーム長も入力に使わないため、出力が入力へ戻る経路が無い。
    // ここで縮む側まで補間するとその経路が生まれ、往復(グワングワン)が発生する。
    if (m_armFractionTarget <= m_armFraction) {
        m_armFraction = m_armFractionTarget;
        return;
    }
    // 伸びる側だけ時定数付きで戻す(動画実測 0.3〜0.6 秒)。
    const float k = 1.0f - std::exp(-deltaSeconds / std::max(0.01f, m_armExtendSmoothTime));
    m_armFraction += (m_armFractionTarget - m_armFraction) * k;
    m_armFraction = std::clamp(m_armFraction, 0.0f, 1.0f);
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
    const bool goingUp = (targetY > m_pivotFollowY);
    const float smoothTime = goingUp ? m_pivotFollowSmoothTimeUp : m_pivotFollowSmoothTimeDown;
    const float k = 1.0f - std::exp(-deltaSeconds / std::max(0.005f, smoothTime));
    m_pivotFollowY += (targetY - m_pivotFollowY) * k;
    // 遅れの上限を向きで分ける(lag 正 = 注視点が目標より下)。
    //  上側(下りで注視点が上に残る): 地形の外なので、滑らかさ優先で大きめに許す。
    //  下側(登りで注視点が下に残る): 注視点が低い = カメラも低い。S キーで後ろ向きに登ると
    //   カメラが上り側の斜面へ向かってアームも短くなり、頭が画面上端から出て下半身しか写らなかった
    //   (依頼者ログ: 98 フレーム、注視点は通常より 12〜14 低かった)。歩行面は継ぎ目の段差修正で
    //   連続になったので、下側の遅れはごく小さく抑える。目標高さは天井判定の調整込みなので天井も尊重される。
    const float lag = targetY - m_pivotFollowY;
    if (lag > m_pivotFollowMaxLagBelow) {
        m_pivotFollowY = targetY - m_pivotFollowMaxLagBelow;
    }
    else if (lag < -m_pivotFollowMaxLag) {
        m_pivotFollowY = targetY + m_pivotFollowMaxLag;
    }

    // -----------------------------
    //  [修正1] 注視点を Player の足元より下へ沈ませない(下側だけの片側クランプ)。
    //  遅れの向きで危険度がまったく違う:
    //   ・下り = 注視点は上側へ遅れる → 地形の外なので無害。滑らかさのため許容する。
    //   ・登り = 注視点は下側へ遅れる → 階段スラブの内部へ潜り込む。
    //  潜り込むと掃査の始点が地形内部になり、当たり距離ほぼ0 → アームが即0へ潰れ
    //  (カメラがキャラに貼り付く)、同時にその階段が遮蔽物から外れてカメラが裏側へ
    //  すり抜ける。実測で登坂中 53% のフレームが足元より下に沈んでいた。
    //  上側の遅れは触らないので、下り時のなめらかさは失わない。
    const float feetY = m_targetTransform->GetPosition().y;
    m_pivotFollowY = std::max(m_pivotFollowY, feetY + m_pivotMinHeightAboveFeet);
}

void TPSCamera::RefreshCameraTransform()
{
    // 横オフセットを入れたのでカメラは pivot を注視しない。よって
    // 「注視点から位置を逆算」ではなく「位置を先に決めてから前方を見る」順序にする。
    const Vector3 pivot = ComputePivot();
    const Vector3 desired = GetDesiredCameraPosition();

    // 地面にめり込まない: 見上げてカメラが地面より下へ行く時は、地面の少し上でアームを縮める
    //  (建築にぶつかった時と同じ縮め方。伸びる側は UpdateArmFraction のなめらかさのまま戻る)。
    //  注視点が地面より下の時(落ちている途中など)はしない。
    const float floorY = m_groundY + m_groundMargin;
    if (pivot.y > floorY && desired.y < floorY) {
        const float groundFraction = (pivot.y - floorY) / std::max(0.001f, pivot.y - desired.y);
        m_armFraction = std::min(m_armFraction, std::clamp(groundFraction, 0.0f, 1.0f));
    }

    // 掃査線上を伸び率で進む。横ずれ量も同じ割合で縮むため、寄っても画面上の
    // Player の位置が破綻しない。
    m_position = pivot + (desired - pivot) * m_armFraction;

    const Vector3 forward = GetForward();
    m_lookat = m_position + forward * std::max(1.0f, m_desiredDistance);
    m_up = Vector3(0.0f, 1.0f, 0.0f);
}
