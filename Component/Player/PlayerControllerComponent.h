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
    //  操作を受け付けるCamera名を設定する。
    // -----------------------------
    void SetControlCameraName(std::string cameraName);

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在の移動速度を取得する。
    // -----------------------------
    float GetMoveSpeed() const { return m_moveSpeed; }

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
    //  WASD入力をCamera基準の移動ベクトルへ変換する。
    // -----------------------------
    Vector3 CalculateCameraRelativeMove() const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 1秒あたりの移動距離。OnUpdate内でdelta timeを掛ける。
    float m_moveSpeed = 180.0f;

    // DebugFreeCamera操作と干渉しないよう、このCameraがActiveの時だけPlayer入力を受ける。
    std::string m_controlCameraName = "TPSCamera";

#pragma endregion
};
