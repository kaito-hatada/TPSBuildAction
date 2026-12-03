// -----------------------------
//  キャラの操作。入力から移動(歩く・ダッシュ・横と後ろの倍率・離した時の減速)・ジャンプ・向きを決める。
//  値は GameSceneDebugSettings.txt から変えられる。
// -----------------------------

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
// コントローラーの左スティックを少しだけ倒した時の、歩く速さの下限(倍率)。
constexpr float kPadMinMoveScale = 0.3f;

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
//  横・後ろへ動く時に、歩きとダッシュの速さへ掛ける倍率を設定する。
// -----------------------------
void PlayerControllerComponent::SetDirectionSpeedScale(float side, float back)
{
    m_sideSpeedScale = std::clamp(side, 0.1f, 1.0f);
    m_backSpeedScale = std::clamp(back, 0.1f, 1.0f);
}

// -----------------------------
//  移動キーを離してから止まるまでの秒数を設定する。
// -----------------------------
void PlayerControllerComponent::SetStopSeconds(float walk, float dash)
{
    m_walkStopSeconds = std::max(0.0f, walk);
    m_dashStopSeconds = std::max(0.0f, dash);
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
void PlayerControllerComponent::CancelDash()
{
    m_dashLatched = false;
    m_dashHoldBlocked = true;
    m_isDashing = false;
    m_dashActive = false;
#if GAME_ENABLE_DEBUG_UI
    m_debugMoveDash = false;   // 自走検証の WALK のダッシュも、建築を持ったらやめる(歩きは続ける)
#endif
}

float PlayerControllerComponent::GetCurrentMoveSpeed() const
{
    // ダッシュの走り出しは、歩きの速さから m_dashRampSeconds 秒でダッシュの速さへ上がる(2026-12-04)。
    return m_isDashing ? m_moveSpeed * (1.0f + (m_dashSpeedMultiplier - 1.0f) * m_dashRamp) : m_moveSpeed;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerControllerComponent::OnUpdate(uint64_t deltatime)
{
    ResetFrameInputState();
    m_hasFrameStartPosition = false;

    // DebugFreeCamera使用中は同じWASD入力でPlayerが動かないようにする。
    if (!m_controlCameraName.empty() && !CameraManager::IsActiveCamera(m_controlCameraName)) {
        StopMoveCoast();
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
    // 壁の当たり判定が「このフレームに歩いた動き」を細かく分けて調べるために、動かす前の位置を控える。
    m_frameStartPosition = transform.GetPosition();
    m_hasFrameStartPosition = true;

#if GAME_ENABLE_DEBUG_UI
    if (m_debugMoveSeconds > 0.0f) {
        m_debugMoveSeconds -= deltaSeconds;
    }
#endif

    const Vector3 moveDirection = CalculateCameraRelativeMove();
    const bool isMoving = moveDirection.LengthSquared() > 0.000001f;

    // コントローラーの左スティックで歩く時は、倒した量で速さが変わる(キーボードで動いている時は 1)。
    float padMoveScale = 1.0f;
    bool dashInput = false;
    {
        auto& pad = GamepadInput::GetInstance();
        auto& padSettings = GameSettings::GetInstance();
        const float stickAmount = std::min(1.0f, std::sqrt(pad.GetLeftX() * pad.GetLeftX() + pad.GetLeftY() * pad.GetLeftY()));
        if (isMoving && !IsKeyboardMoveInput() && stickAmount > 0.0f) {
            padMoveScale = std::clamp(stickAmount, kPadMinMoveScale, 1.0f);
        }

        // ダッシュの入力(2026-11-17 依頼者確定。キーボードとコントローラーで同じ。設定の「ゲーム」タブで選ぶ)。
        //  切り替え(初め): 1回押すと走り続ける。もう一度押す・建築を持つ(CancelDash)・動いていて止まった時に終わる。
        //  押している間: ボタンを押している間だけ。建築を持ってやめた時は、離して押し直すまで走らない。
        const bool sprintTriggered = padSettings.IsActionTriggered(InputAction::Sprint)
            || padSettings.IsPadActionTriggered(InputAction::Sprint);
        const bool sprintHeld = padSettings.IsActionPressed(InputAction::Sprint)
            || padSettings.IsPadActionPressed(InputAction::Sprint);
        if (!sprintHeld) {
            m_dashHoldBlocked = false;
        }
        // 「止まった」は、動く入力が kDashStopGraceSeconds 続けて無い時だけ(A→D の持ち替えで、両方を押した・両方を離した
        // 一瞬に止まったと見て切れていた。2026-11-19 依頼者指摘)。その一瞬もダッシュは続いている(m_dashActive)。
        constexpr float kDashStopGraceSeconds = 0.15f;
        if (isMoving) {
            m_dashIdleSeconds = 0.0f;
        }
        else if (m_wasMovingForDash || m_dashIdleSeconds > 0.0f) {
            m_dashIdleSeconds += deltaSeconds;
        }
        const bool movingOrGrace = isMoving || (m_dashIdleSeconds > 0.0f && m_dashIdleSeconds < kDashStopGraceSeconds);
        if (padSettings.IsDashToggle()) {
            if (sprintTriggered) {
                m_dashLatched = !m_dashLatched;
            }
            if (m_dashIdleSeconds >= kDashStopGraceSeconds) {
                m_dashLatched = false;
                m_dashIdleSeconds = 0.0f;
            }
            dashInput = m_dashLatched;
        }
        else {
            m_dashLatched = false;
            dashInput = sprintHeld && !m_dashHoldBlocked;
            if (m_dashIdleSeconds >= kDashStopGraceSeconds) {
                m_dashIdleSeconds = 0.0f;
            }
        }
        if (isMoving) {
            m_wasMovingForDash = true;
        }
        else if (m_dashIdleSeconds <= 0.0f) {
            m_wasMovingForDash = false;
        }
        m_dashActive = dashInput && movingOrGrace;
    }

    // カメラ方向への追従は移動入力の有無に関わらず毎フレーム判定する(立ち止まって
    // カメラだけ回した場合でも追従する)。移動中は"遊び"を挟まずカメラ方向へ即座に
    // 向ける(歩いている向きと見た目の正面がズレて見える問題を防ぐ)。
    UpdateFacingTowardCamera(transform, deltaSeconds, isMoving);

    if (!isMoving) {
        // このフレームは移動入力なし。キーを離した直後は少しだけ滑ってから止まる。
        m_dashRamp = 0.0f;
        UpdateMoveCoast(transform, deltaSeconds);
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
    // 後ろ(斜め後ろも)へ動いている間は走らず、歩きの速さ(後ろ向きのダッシュはおかしい。2026-11-19 依頼者指摘)。
    // ダッシュの状態(m_dashActive)は残すので、前・横へ動けばまた走る。真横(90°)は走る。
    constexpr float kDashBackwardAngle = 112.5f * kDegreesToRadians;   // 真横(90°)と斜め後ろ(135°)の間
    const bool movingBackward = std::abs(m_localMoveAngle) > kDashBackwardAngle;
    m_isDashing = dashInput && !movingBackward;
#if GAME_ENABLE_DEBUG_UI
    if (m_debugMoveSeconds > 0.0f && m_debugMoveDash) {
        m_isDashing = true;   // 自走検証用: WALK の dash 指定
    }
    // 走り出しの立ち上がり。ダッシュの初めのフレームから少しずつ上げる。
    m_dashRamp = !m_isDashing ? 0.0f
        : (m_dashRampSeconds <= 0.0f ? 1.0f : std::min(1.0f, m_dashRamp + deltaSeconds / m_dashRampSeconds));
    // 自走検証の WALK は決めた位置へ動かすためのものなので、倍率も減速も掛けない。
    if (m_debugMoveSeconds > 0.0f && !m_debugMoveCameraRelative) {
        StopMoveCoast();
        m_dashRamp = 1.0f;   // 位置を決めて動かすので、走り出しの立ち上がりも掛けない
        transform.SetPosition(transform.GetPosition() + moveDirection * (GetCurrentMoveSpeed() * deltaSeconds));
        return;
    }
#endif

    const float speed = GetCurrentMoveSpeed() * CalculateDirectionSpeedScale(moveDirection) * padMoveScale;
    transform.SetPosition(transform.GetPosition() + moveDirection * (speed * deltaSeconds));

    // キーを離した時に備えて、今の向きと速さを控えておく。
    const float stopSeconds = m_isDashing ? m_dashStopSeconds : m_walkStopSeconds;
    m_coastDirection = moveDirection;
    m_coastSpeed = (stopSeconds > 0.0f) ? speed : 0.0f;
    m_coastDeceleration = (stopSeconds > 0.0f) ? speed / stopSeconds : 0.0f;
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
    // 自走検証用の移動入力の上書き。WALK はワールド座標の向き、WALK_CAM はカメラ基準(x=右, z=前)。
    if (m_debugMoveSeconds > 0.0f) {
        if (m_debugMoveCameraRelative) {
            const Vector3 forward = CalculateCameraFlatForward();
            const Vector3 toRight(forward.z, 0.0f, -forward.x);
            return NormalizeOrZero(toRight * m_debugMoveDirection.x + forward * m_debugMoveDirection.z);
        }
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

    // キーボードで動いていない時は、コントローラーの左スティック(上 = 前)。
    if (move.LengthSquared() <= 0.000001f && !settings.IsInputSuppressed() && !settings.IsActionBlocked(InputAction::MoveForward)) {
        const auto& pad = GamepadInput::GetInstance();
        move = right * pad.GetLeftX() + flatForward * pad.GetLeftY();
    }

    // 斜め移動が直進より速くならないよう正規化して返す。
    return NormalizeOrZero(move);
}

// -----------------------------
//  キーボード(WASD)で動いているか(コントローラーの倒した量の速さを掛けるかの判定)。
// -----------------------------
bool PlayerControllerComponent::IsKeyboardMoveInput() const
{
    auto& settings = GameSettings::GetInstance();
    return settings.IsActionPressed(InputAction::MoveForward) || settings.IsActionPressed(InputAction::MoveBackward)
        || settings.IsActionPressed(InputAction::MoveRight) || settings.IsActionPressed(InputAction::MoveLeft);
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
//  動く向きに応じた速さの倍率を求める。前 = 1、真横 = 横の倍率、真後ろ = 後ろの倍率。
//  斜めは前後と横の割合に応じてなめらかに変わる(動く向き自体は変えない)。
// -----------------------------
float PlayerControllerComponent::CalculateDirectionSpeedScale(const Vector3& moveDirection) const
{
    const Vector3 forward = CalculateCameraFlatForward();
    const Vector3 toRight(forward.z, 0.0f, -forward.x);
    const float forwardAmount = moveDirection.Dot(forward);
    const float sideAmount = moveDirection.Dot(toRight);
    const float forwardPart = forwardAmount * (forwardAmount < 0.0f ? m_backSpeedScale : 1.0f);
    const float sidePart = sideAmount * m_sideSpeedScale;
    return std::sqrt(forwardPart * forwardPart + sidePart * sidePart);
}

// -----------------------------
//  移動キーを離した後、一定の割合で減速して止まる。
// -----------------------------
void PlayerControllerComponent::UpdateMoveCoast(TransformComponent& transform, float deltaSeconds)
{
    if (m_coastSpeed <= 0.0f) {
        return;
    }
    const float nextSpeed = std::max(0.0f, m_coastSpeed - m_coastDeceleration * deltaSeconds);
    const float averageSpeed = (m_coastSpeed + nextSpeed) * 0.5f;
    transform.SetPosition(transform.GetPosition() + m_coastDirection * (averageSpeed * deltaSeconds));
    m_coastSpeed = nextSpeed;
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

    // 【一時的に無効】E キーでよじ登りアニメーションが出るため、よじ登りの入力を止めている(2026-11-10 依頼者指示)。
    // 元に戻す時は、下の4行のコメントを外して、その下の m_climbRequested = false; を消す。
    // m_climbRequested = settings.IsActionTriggered(InputAction::Climb);
    // if (m_climbRequested && m_groundCollisionComponent) {
    //     // 空中でよじ登り条件(直近の接地面と届き先の中間より高い位置)を満たす時だけ、
    //     // Componentの内部判定で実際に登らせる。条件を満たさない時は何もしない。
    //     m_groundCollisionComponent->RequestClimb();
    // }
    m_climbRequested = false;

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
void PlayerControllerComponent::SetDebugMoveOverride(const Vector3& direction, float seconds, bool dash, bool cameraRelative)
{
    m_debugMoveDirection = direction;
    m_debugMoveSeconds = std::max(0.0f, seconds);
    m_debugMoveDash = dash;
    m_debugMoveCameraRelative = cameraRelative;
}
#endif
