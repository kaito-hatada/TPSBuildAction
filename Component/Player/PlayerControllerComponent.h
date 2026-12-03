#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>

#include "Component/Core/Component.h"
#include "system/BuildConfig.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class PlayerGroundCollisionComponent;
class TransformComponent;

#pragma endregion

class PlayerControllerComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerControllerComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~PlayerControllerComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // -----------------------------
    //  プレイヤーの移動速度を設定する。
    // -----------------------------
    void SetMoveSpeed(float speed);

    // -----------------------------
    //  ダッシュ時の移動速度倍率を設定する。
    // -----------------------------
    void SetDashSpeedMultiplier(float multiplier);

    // -----------------------------
    //  横・後ろへ動く時に、歩きとダッシュの速さへ掛ける倍率を設定する。
    // -----------------------------
    void SetDirectionSpeedScale(float side, float back);

    // -----------------------------
    //  移動キーを離してから止まるまでの秒数を設定する。
    // -----------------------------
    void SetStopSeconds(float walk, float dash);
    // ダッシュの走り出しで全速になるまでの秒数(2026-12-04 依頼者。Fortnite は約 0.35 秒)。歩きの速さから上がる。0 ですぐ全速。
    void SetDashRampSeconds(float seconds) { m_dashRampSeconds = (seconds > 0.0f) ? seconds : 0.0f; }

    // -----------------------------
    //  離した後の減速をやめる(復活の後などに滑らないように)。
    // -----------------------------
    void StopMoveCoast() { m_coastSpeed = 0.0f; }

    // -----------------------------
    //  ジャンプ開始時の上方向速度を設定する。
    // -----------------------------
    void SetJumpVelocity(float velocity);

    // -----------------------------
    //  操作を受け付けるCamera名を設定する。
    // -----------------------------
    void SetControlCameraName(std::string cameraName);

    // -----------------------------
    //  ジャンプ処理に使う地面判定Componentを設定する。
    // -----------------------------
    void SetGroundCollision(PlayerGroundCollisionComponent* groundCollisionComponent);

    // -----------------------------
    //  このフレームで動かし始める前の位置(11/09 当たり判定の段1)。
    //  壁の当たり判定は、ここから今の位置までの「歩いた動き」だけを細かく分けて調べる。
    //  TELEPORT・復活など外から位置を変えた分は含まない(壁の向こうへのワープを止めないため)。
    // -----------------------------
    bool TryGetFrameStartPosition(Vector3& outPosition) const
    {
        outPosition = m_frameStartPosition;
        return m_hasFrameStartPosition;
    }

    // -----------------------------
    //  Camera(移動入力)方向への追従を始めるまでの"遊び"角度(度)を設定する。
    //  この範囲内は現在の向きを維持し、超えた時だけ目標方向へ回転を始める。
    // -----------------------------
    void SetYawFollowDeadzoneDegrees(float degrees);

    // -----------------------------
    //  遊びを超えた後、目標方向へ近づく回転速度(度/秒)を設定する。
    // -----------------------------
    void SetYawFollowTurnSpeedDegrees(float degreesPerSecond);

#if GAME_ENABLE_DEBUG_UI
    // 自走検証用: 指定した向きへ、指定秒数のあいだ移動入力が入っているものとして扱う
    // (DebugScript の WALK。キー入力を再現せず、通常の移動処理をそのまま通す)。
    // cameraRelative: direction を カメラ基準(x=右, z=前)で見て、向きの倍率と減速も掛ける(WALK_CAM)。
    // false の WALK はワールド座標の向きへ、倍率も減速も無く動く(位置を決めて確かめるテスト用)。
    void SetDebugMoveOverride(const Vector3& direction, float seconds, bool dash = false, bool cameraRelative = false);
#endif

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在の移動速度を取得する。
    // -----------------------------
    float GetMoveSpeed() const { return m_moveSpeed; }
    float GetDashSpeedMultiplier() const { return m_dashSpeedMultiplier; }
    float GetJumpVelocity() const { return m_jumpVelocity; }

    // -----------------------------
    //  現在の入力状態を反映した移動速度を取得する。
    // -----------------------------
    float GetCurrentMoveSpeed() const;

    // -----------------------------
    //  このフレームに移動入力があるか確認する。
    // -----------------------------
    bool IsMoving() const { return m_isMoving; }

    // -----------------------------
    //  操作を止める時に、直近フレームの入力の印を消す(止めた後も走り続ける見た目にならないように)。
    // -----------------------------
    void ClearInputState() { ResetFrameInputState(); }

    // -----------------------------
    //  このフレームにダッシュ入力があるか確認する。
    // -----------------------------
    bool IsDashing() const { return m_isDashing; }
    // ダッシュが続いているか(このフレームに走っていなくても: 後ろへ動いている間・左右の持ち替えの一瞬。2026-11-19)。
    bool IsDashActive() const { return m_dashActive; }

    // ダッシュをやめる(建築を持った時。2026-11-17)。切り替えのダッシュは切り、押している間のダッシュは
    // ボタンを離して押し直すまで走らない。
    void CancelDash();

    // 直近の移動の向き（カメラの正面から見た角度・ラジアン）。0=前 / +π/2=右 / -π/2=左 / ±π=後ろ。
    // 横・後ろのアニメーションの選び分けに使う。止まっている間は最後に動いた向きのまま。
    float GetLocalMoveAngle() const { return m_localMoveAngle; }

    // -----------------------------
    //  このフレームにジャンプが開始されたか確認する。
    // -----------------------------
    bool IsJumpRequested() const { return m_jumpRequested; }

    // -----------------------------
    //  このフレームによじ登り入力が押されたか確認する。
    // -----------------------------
    bool IsClimbRequested() const { return m_climbRequested; }

    // -----------------------------
    //  操作を受け付けるCamera名を取得する。
    // -----------------------------
    const std::string& GetControlCameraName() const { return m_controlCameraName; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // -----------------------------
    //  Componentの更新入口。
    // -----------------------------
    void OnUpdate(uint64_t deltatime) override;

#pragma endregion

private:

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

    // -----------------------------
    //  1フレーム分の入力状態を初期化する。
    // -----------------------------
    void ResetFrameInputState();

    // -----------------------------
    //  WASD入力をCamera基準の移動ベクトルへ変換する。
    // -----------------------------
    Vector3 CalculateCameraRelativeMove() const;
    // キーボード(WASD)で動いているか(コントローラーの倒した量の速さを掛けるかの判定)。
    bool IsKeyboardMoveInput() const;

    // -----------------------------
    //  Active Cameraの水平な向き(Y=0に正規化した前方向)を求める。
    // -----------------------------
    Vector3 CalculateCameraFlatForward() const;

    // -----------------------------
    //  カメラ方向への追従を判定する。移動入力がない間は"遊び"付きで緩やかに、
    //  移動入力がある間はカメラ方向へ即座に向く(歩いている向きと見た目の正面が
    //  ズレないようにするため)。
    // -----------------------------
    void UpdateFacingTowardCamera(TransformComponent& transform, float deltaSeconds, bool isMoving);

    // -----------------------------
    //  動く向き(カメラから見た前・横・後ろ)に応じた速さの倍率を求める。
    // -----------------------------
    float CalculateDirectionSpeedScale(const Vector3& moveDirection) const;

    // -----------------------------
    //  移動キーを離した後、止まるまで少しだけ滑らせる。
    // -----------------------------
    void UpdateMoveCoast(TransformComponent& transform, float deltaSeconds);

    // -----------------------------
    //  ジャンプ入力を見て、接地中なら上方向速度を渡す。
    // -----------------------------
    void UpdateJumpInput();

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 1秒あたりの移動距離。OnUpdate内でdelta timeを掛ける。
    float m_moveSpeed = 180.0f;

    // ダッシュ時に通常移動速度へ掛ける倍率。
    float m_dashSpeedMultiplier = 1.8f;

    // 横・後ろへ動く時の速さの倍率(前は 1)。
    float m_sideSpeedScale = 1.0f;
    float m_backSpeedScale = 1.0f;

    // 移動キーを離してから止まるまでの秒数と、今の減速の状態。
    float m_walkStopSeconds = 0.0f;
    float m_dashStopSeconds = 0.0f;
    // ダッシュの走り出し: 0 = 歩きの速さ → 1 = ダッシュの速さ。ダッシュしていないフレームで 0 に戻る。
    float m_dashRampSeconds = 0.0f;
    float m_dashRamp = 0.0f;
    Vector3 m_coastDirection = Vector3(0.0f, 0.0f, 0.0f);
    float m_coastSpeed = 0.0f;
    float m_coastDeceleration = 0.0f;

    // ジャンプ開始時に地面判定Componentへ渡す上方向速度。
    float m_jumpVelocity = 327.0f;

    // DebugFreeCamera操作と干渉しないよう、このCameraがActiveの時だけPlayer入力を受ける。
    std::string m_controlCameraName = "TPSCamera";

    // 接地状態と縦方向速度を扱うComponent。所有権はGameObject側に残す。
    PlayerGroundCollisionComponent* m_groundCollisionComponent = nullptr;

    // このフレームで動かし始める前の位置(TryGetFrameStartPosition)。
    Vector3 m_frameStartPosition = Vector3(0.0f, 0.0f, 0.0f);
    bool m_hasFrameStartPosition = false;

    // このフレームに移動入力があるか。
    bool m_isMoving = false;

    // このフレームにダッシュ入力があるか。
    bool m_isDashing = false;
    // 切り替えのダッシュ(1回押すと、もう一度押す・建築を持つ・止まるまで走る。キーボードとコントローラーで同じ。2026-11-17)。
    bool m_dashLatched = false;
    // 押している間のダッシュで、建築を持ってやめた後、ボタンを離すまで走らない。
    bool m_dashHoldBlocked = false;
    // 前のフレームで動いていたか(動いていて止まった時に、切り替えのダッシュを切る)。
    bool m_wasMovingForDash = false;
    // 動く入力が無くなってからの秒数(A→D の持ち替えなどの一瞬では、切り替えのダッシュを切らない。2026-11-19)。
    float m_dashIdleSeconds = 0.0f;
    // ダッシュが続いているか(後ろへ動いている間・持ち替えの一瞬も含む。素手にするか・建築で止めるかに使う)。
    bool m_dashActive = false;
    float m_localMoveAngle = 0.0f;

    // このフレームにジャンプが開始されたか。
    bool m_jumpRequested = false;

    // このフレームによじ登り入力が押されたか。
    bool m_climbRequested = false;

#if GAME_ENABLE_DEBUG_UI
    // 自走検証用の移動入力の上書き(残り秒数が 0 より大きい間だけ有効)。
    Vector3 m_debugMoveDirection = Vector3(0.0f, 0.0f, 0.0f);
    float m_debugMoveSeconds = 0.0f;
    bool m_debugMoveDash = false;
    bool m_debugMoveCameraRelative = false;
#endif

    // Camera(移動入力)方向との角度差がこの値(ラジアン)以下の間は、現在の向きを維持する。
    float m_yawFollowDeadzoneRadians = 0.785398163f; // 45度

    // 遊びを超えた時に目標方向へ近づく回転速度(ラジアン/秒)。
    float m_yawFollowTurnSpeedRadPerSec = 8.37758041f; // 480度/秒

    // 移動中にCamera方向へ向く回転速度(ラジアン/秒)。移動中は遊び(デッドゾーン)を
    // 設けないが、瞬時のスナップではなくこの速度で滑らかに補間する
    // (Fortnite風TPSカメラ仕様書: 補間なしの即時切り替えを避けるための指定)。
    float m_movingYawTurnSpeedRadPerSec = 18.84955592f; // 1080度/秒

#pragma endregion
};
