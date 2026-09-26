// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerControllerComponent.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/CameraManager.h"
#include "system/GameSettings.h"
#include "system/Sound/SoundManager.h"

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
constexpr float kPlayerVisualYawOffset = 3.14159265358979323846f;
constexpr float kDegreesToRadians = PI / 180.0f;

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

// -----------------------------
//  角度差を(-PI, PI]の範囲へ丸める。
// -----------------------------
float WrapAngleToPi(float angle)
{
    while (angle > PI) {
        angle -= 2.0f * PI;
    }
    while (angle <= -PI) {
        angle += 2.0f * PI;
    }
    return angle;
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
//  ダッシュ時の移動速度倍率を設定する。
// -----------------------------
void PlayerControllerComponent::SetDashSpeedMultiplier(float multiplier)
{
    // 1未満だとDashの見た目と移動速度が逆転するため、最低でも通常速度と同じにする。
    m_dashSpeedMultiplier = std::max(1.0f, multiplier);
}

// -----------------------------
//  ジャンプ開始時の上方向速度を設定する。
// -----------------------------
void PlayerControllerComponent::SetJumpVelocity(float velocity)
{
    // 上方向へ跳ばすため、0以下の値はジャンプなしとして丸める。
    m_jumpVelocity = std::max(0.0f, velocity);
}

// -----------------------------
//  操作を受け付けるCamera名を設定する。
// -----------------------------
void PlayerControllerComponent::SetControlCameraName(std::string cameraName)
{
    // Cameraの所有権はCameraManagerに残し、ここでは検索用の名前だけを保持する。
    m_controlCameraName = std::move(cameraName);
}

// -----------------------------
//  ジャンプ処理に使う地面判定Componentを設定する。
// -----------------------------
void PlayerControllerComponent::SetGroundCollision(PlayerGroundCollisionComponent* groundCollisionComponent)
{
    // 所有権はGameObject側に残し、Controllerは接地状態の参照とジャンプ開始指示だけを行う。
    m_groundCollisionComponent = groundCollisionComponent;
}

// -----------------------------
//  Camera(移動入力)方向への追従を始めるまでの"遊び"角度(度)を設定する。
// -----------------------------
void PlayerControllerComponent::SetYawFollowDeadzoneDegrees(float degrees)
{
    // 負値は常時追従(遊びなし)と等価になり不正ではないため、0未満だけ丸める。
    m_yawFollowDeadzoneRadians = std::max(0.0f, degrees) * kDegreesToRadians;
}

// -----------------------------
//  遊びを超えた後、目標方向へ近づく回転速度(度/秒)を設定する。
// -----------------------------
void PlayerControllerComponent::SetYawFollowTurnSpeedDegrees(float degreesPerSecond)
{
    // 0以下だと遊びを超えても一切回転できなくなるため、最低速度を保証する。
    m_yawFollowTurnSpeedRadPerSec = std::max(1.0f, degreesPerSecond) * kDegreesToRadians;
}

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

// -----------------------------
//  現在の入力状態を反映した移動速度を取得する。
// -----------------------------
float PlayerControllerComponent::GetCurrentMoveSpeed() const
{
    return m_isDashing ? m_moveSpeed * m_dashSpeedMultiplier : m_moveSpeed;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerControllerComponent::OnUpdate(uint64_t deltatime)
{
    ResetFrameInputState();

    // DebugFreeCamera使用中は同じWASD入力でPlayerが動かないようにする。
    if (!m_controlCameraName.empty() && !CameraManager::IsActiveCamera(m_controlCameraName)) {
        return;
    }

    UpdateJumpInput();

    GameObject* owner = GetGameObject();
    if (!owner) {
        // 通常ComponentはGameObjectに所有されるが、単体テスト的な使い方でも落ちないようにする。
        return;
    }

    // fpscontrolのdelta timeはマイクロ秒なので、秒へ変換して大きすぎるフレーム差を丸める。
    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    TransformComponent& transform = owner->GetTransform();

#if GAME_ENABLE_DEBUG_UI
    if (m_debugMoveSeconds > 0.0f) {
        m_debugMoveSeconds -= deltaSeconds;
    }
#endif

    const Vector3 moveDirection = CalculateCameraRelativeMove();
    const bool isMoving = moveDirection.LengthSquared() > 0.000001f;

    // カメラ方向への追従は移動入力の有無に関わらず毎フレーム判定する(立ち止まって
    // カメラだけ回した場合でも追従する)。移動中は"遊び"を挟まずカメラ方向へ即座に
    // 向ける(歩いている向きと見た目の正面がズレて見える問題を防ぐ)。
    UpdateFacingTowardCamera(transform, deltaSeconds, isMoving);

    if (!isMoving) {
        // このフレームは移動入力なし。
        return;
    }

    // 動く向きをカメラの正面から見た角度にしておく（横・後ろのアニメーション用）
    {
        const Vector3 flatForward = CalculateCameraFlatForward();
        const Vector3 flatRight(flatForward.z, 0.0f, -flatForward.x);
        m_localMoveAngle = std::atan2(moveDirection.Dot(flatRight), moveDirection.Dot(flatForward));
    }

    auto& settings = GameSettings::GetInstance();
    m_isMoving = true;
    m_isDashing = settings.IsActionPressed(InputAction::Sprint);
#if GAME_ENABLE_DEBUG_UI
    if (m_debugMoveSeconds > 0.0f && m_debugMoveDash) {
        m_isDashing = true;   // 自走検証用: WALK の dash 指定
    }
#endif

    transform.SetPosition(transform.GetPosition() + moveDirection * (GetCurrentMoveSpeed() * deltaSeconds));
}

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  1フレーム分の入力状態を初期化する。
// -----------------------------
void PlayerControllerComponent::ResetFrameInputState()
{
    // AnimationComponentが直近フレームの状態だけを見るため、毎Update先頭で作り直す。
    m_isMoving = false;
    m_isDashing = false;
    m_jumpRequested = false;
    m_climbRequested = false;
}

// -----------------------------
//  WASD入力をCamera基準の移動ベクトルへ変換する。
// -----------------------------
Vector3 PlayerControllerComponent::CalculateCameraRelativeMove() const
{
#if GAME_ENABLE_DEBUG_UI
    // 自走検証用の移動入力の上書き(DebugScript の WALK)。向きはワールド座標でそのまま使う。
    if (m_debugMoveSeconds > 0.0f) {
        return NormalizeOrZero(m_debugMoveDirection);
    }
#endif

    auto& settings = GameSettings::GetInstance();

    const Vector3 flatForward = CalculateCameraFlatForward();
    const Vector3 right = NormalizeOrZero(Vector3(flatForward.z, 0.0f, -flatForward.x));
    Vector3 move(0.0f, 0.0f, 0.0f);

    if (settings.IsActionPressed(InputAction::MoveForward)) {
        move += flatForward;
    }
    if (settings.IsActionPressed(InputAction::MoveBackward)) {
        move -= flatForward;
    }
    if (settings.IsActionPressed(InputAction::MoveRight)) {
        move += right;
    }
    if (settings.IsActionPressed(InputAction::MoveLeft)) {
        move -= right;
    }

    // 斜め移動が直進より速くならないよう正規化して返す。
    return NormalizeOrZero(move);
}

// -----------------------------
//  Active Cameraの水平な向き(Y=0に正規化した前方向)を求める。
//  WASD移動とカメラ追従Yawの両方から共通で使う。
// -----------------------------
Vector3 PlayerControllerComponent::CalculateCameraFlatForward() const
{
    const Vector3 cameraPosition = CameraManager::GetActiveCameraPosition();
    const Vector3 cameraLookat = CameraManager::GetActiveCameraLookat();
    Vector3 flatForward = cameraLookat - cameraPosition;
    flatForward.y = 0.0f;
    flatForward = NormalizeOrZero(flatForward);

    if (flatForward.LengthSquared() <= 0.000001f) {
        // Camera方向が未初期化などで不正な場合の保険。
        flatForward = Vector3(0.0f, 0.0f, 1.0f);
    }

    return flatForward;
}

// -----------------------------
//  カメラ方向への追従を判定する。
//  ・移動入力がある間: WASDでの移動方向は毎フレームcameraFlatForward基準で瞬時に
//    決まるため、見た目の正面が移動方向とズレて見えないよう"遊び"を挟まず
//    カメラ方向へ即座に向ける。
//  ・移動入力がない間: カメラが少し動いただけでは向きを変えないよう、遊び
//    (m_yawFollowDeadzoneRadians)を超えた時だけ一定角速度で滑らかに追従させる
//    (立ち止まっていても判定する)。
// -----------------------------
void PlayerControllerComponent::UpdateFacingTowardCamera(TransformComponent& transform, float deltaSeconds, bool isMoving)
{
    const Vector3 cameraFlatForward = CalculateCameraFlatForward();

    // 仮Playerモデルの見た目の正面が操作上の正面と逆なので、Yawへ180度補正を足す。
    const float targetYaw = std::atan2(cameraFlatForward.x, cameraFlatForward.z) + kPlayerVisualYawOffset;

    Vector3 rotation = transform.GetRotation();
    const float angleDiff = WrapAngleToPi(targetYaw - rotation.y);

    if (isMoving) {
        // 移動中は遊び(デッドゾーン)を設けず常にCamera方向を追うが、
        // 瞬時のスナップではなく高速な補間で向ける
        // (Fortnite風TPSカメラ仕様書の「補間なしの即時切り替えを避ける」指定に合わせる)。
        const float maxStep = m_movingYawTurnSpeedRadPerSec * deltaSeconds;
        const float step = std::clamp(angleDiff, -maxStep, maxStep);
        rotation.y = WrapAngleToPi(rotation.y + step);
        transform.SetRotation(rotation);
        return;
    }

    if (std::abs(angleDiff) > m_yawFollowDeadzoneRadians) {
        const float maxStep = m_yawFollowTurnSpeedRadPerSec * deltaSeconds;
        const float step = std::clamp(angleDiff, -maxStep, maxStep);
        rotation.y = WrapAngleToPi(rotation.y + step);
        transform.SetRotation(rotation);
    }
}

// -----------------------------
//  ジャンプ入力を見て、接地中なら上方向速度を渡す。
// -----------------------------
void PlayerControllerComponent::UpdateJumpInput()
{
    auto& settings = GameSettings::GetInstance();

    m_climbRequested = settings.IsActionTriggered(InputAction::Climb);
    if (m_climbRequested && m_groundCollisionComponent) {
        // 空中でよじ登り条件(直近の接地面と届き先の中間より高い位置)を満たす時だけ、
        // Componentの内部判定で実際に登らせる。条件を満たさない時は何もしない。
        m_groundCollisionComponent->RequestClimb();
    }

    if (!settings.IsActionTriggered(InputAction::Jump)) {
        return;
    }

    if (!m_groundCollisionComponent || !m_groundCollisionComponent->IsGrounded()) {
        return;
    }

    if (m_groundCollisionComponent->RequestJump(m_jumpVelocity)) {
        // AnimationComponentがJumpへ入るための1フレームだけの印。
        m_jumpRequested = true;
        SoundManager::PlaySE(SeId::PlayerJump);
    }
}

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  自走検証用: 指定した向きへ、指定秒数のあいだ移動入力が入っているものとして扱う。
// -----------------------------
void PlayerControllerComponent::SetDebugMoveOverride(const Vector3& direction, float seconds, bool dash)
{
    m_debugMoveDirection = direction;
    m_debugMoveSeconds = std::max(0.0f, seconds);
    m_debugMoveDash = dash;
}
#endif
