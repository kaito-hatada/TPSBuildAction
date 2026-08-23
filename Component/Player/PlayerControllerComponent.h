#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class PlayerGroundCollisionComponent;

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
    //  このフレームにダッシュ入力があるか確認する。
    // -----------------------------
    bool IsDashing() const { return m_isDashing; }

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

    // ジャンプ開始時に地面判定Componentへ渡す上方向速度。
    float m_jumpVelocity = 420.0f;

    // DebugFreeCamera操作と干渉しないよう、このCameraがActiveの時だけPlayer入力を受ける。
    std::string m_controlCameraName = "TPSCamera";

    // 接地状態と縦方向速度を扱うComponent。所有権はGameObject側に残す。
    PlayerGroundCollisionComponent* m_groundCollisionComponent = nullptr;

    // このフレームに移動入力があるか。
    bool m_isMoving = false;

    // このフレームにダッシュ入力があるか。
    bool m_isDashing = false;

    // このフレームにジャンプが開始されたか。
    bool m_jumpRequested = false;

    // このフレームによじ登り入力が押されたか。
    bool m_climbRequested = false;

#pragma endregion
};
