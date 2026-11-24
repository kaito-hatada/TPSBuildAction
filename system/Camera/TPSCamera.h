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

    // -----------------------------
    //  注視点(Pivot)の縦追従を「今の Player 位置」へ即座に合わせる。
    //  ワープ / スポーン地点へのリセット時に呼び、減衰追従の残差でカメラが
    //  ぬるっと動くのを防ぐ。
    // -----------------------------
    void SnapToTarget();

    // -----------------------------
    //  遮蔽が無い時のアーム長(= 最大距離)。docs/カメラ_仕様書.md の「最大距離」。
    // -----------------------------
    void SetDistance(float distance);

    // -----------------------------
    //  肩越し視点の横オフセット L。カメラを yaw で回した右方向へずらすことで
    //  Player が画面左に寄る。仕様書 §2.1 のとおり pivot ではなくカメラ側に付けるため、
    //  掃査の始点は常に Player 真上のまま = 壁際でも始点が地形内部に入らない。
    // -----------------------------
    void SetLateralOffset(float lateral);

    // -----------------------------
    //  GameScene の遮蔽掃査(pivot → GetDesiredCameraPosition() を1本スイープ)の結果を、
    //  線分上の「通れる割合」0..1 で渡す。1 = 何にも当たっていない。
    //  縮む側は即時・伸びる側だけ時定数付き、という非対称処理をここで行う。
    //  この非対称性が「グワングワン往復」を構造的に不可能にする(仕様書 §3)。
    // -----------------------------
    void SetArmClearFraction(float fraction01);
    // 今のアームの長さを fraction01 まで一気に縮める(リスポーン時のキャラへのフォーカス用)。
    // 戻りは SetArmClearFraction の「伸びる側は時定数付き」の処理にそのまま任せる。
    void StartArmFocus(float fraction01);

    void SetTargetOffset(const Vector3& offset);
    void SetMouseSensitivity(float sensitivity);
    void SetMouseSensitivity(float sensitivityX, float sensitivityY);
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

    // -----------------------------
    //  実際に描画へ使っているアーム長(= 最大距離 × 現在の伸び率)。
    // -----------------------------
    float GetDistance() const { return m_desiredDistance * m_armFraction; }
    float GetDesiredDistance() const { return m_desiredDistance; }
    float GetArmFraction() const { return m_armFraction; }
    float GetMouseSensitivity() const { return m_mouseSensitivityX; }
    float GetMouseSensitivityX() const { return m_mouseSensitivityX; }
    float GetMouseSensitivityY() const { return m_mouseSensitivityY; }
    const Vector3& GetTargetOffset() const { return m_targetOffset; }
    bool IsMouseLookEnabled() const { return m_mouseLookEnabled; }

    // -----------------------------
    //  Playerの位置に対するCamera注視点(Pivot)のワールド座標。
    //  カメラ衝突判定のRay起点として、Scene側から使う。
    // -----------------------------
    Vector3 GetPivotPosition() const { return ComputePivot(); }

    // -----------------------------
    //  遮蔽が無い場合にカメラが座る位置(= 掃査線の終点)。
    //  最大距離ぶん後ろへ下げ、さらに横オフセットぶん右へずらした点。
    //  GameScene は GetPivotPosition() → ここ を1本だけスイープする。
    // -----------------------------
    Vector3 GetDesiredCameraPosition() const;

    // カメラの前方 / 水平右方向(yaw・pitch から作る)。
    Vector3 GetForward() const;
    Vector3 GetRight() const;

    // -----------------------------
    //  建築の照準レイ始点。実カメラ位置(GetPosition)は肩越しオフセットぶん右へ
    //  ずれており、そこから forward を撃つと画面中央(クロスヘア)を通らない。
    //  照準は横オフセットを含まない「アームだけ縮めた」位置から撃つ。
    // -----------------------------
    Vector3 GetAimOrigin() const;

    // 見た目だけの縦の揺れ(ラジアン。+ で上を向く)。描く時のビュー行列にだけ入り、照準の向きには入らない(2026-11-17)。
    void SetViewPitchOffset(float radians);
    float GetViewPitchOffset() const { return m_viewPitchOffset; }

private:
    void UpdateRotationByMouse();
    void UpdateRotationByStick(float deltaSeconds);
    void UpdateArmFraction(float deltaSeconds);
    void UpdatePivotFollow(float deltaSeconds);
    void RefreshCameraTransform();

    // 注視点(横オフセットを含まない、Player 真上の点)。掃査の始点。
    Vector3 ComputePivot() const;

    const TransformComponent* m_targetTransform = nullptr;
    float m_yaw = 0.0f;
    float m_pitch = 0.25f;
    float m_viewPitchOffset = 0.0f;

    // 遮蔽が無い時のアーム長(最大距離)。GameScene が設定ファイル値で上書きする。
    float m_desiredDistance = 92.0f;

    // 肩越し視点の横オフセット L(= 最大距離 × 0.157)。カメラを右へずらす。
    float m_lateralOffset = 14.0f;

    // 掃査線 pivot→GetDesiredCameraPosition() 上の伸び率(0..1)。
    //  1 = 遮蔽なしでフルの位置。GameScene が毎フレーム目標値を渡す。
    float m_armFraction = 1.0f;
    float m_armFractionTarget = 1.0f;

    // 伸びる側だけの時定数[s]。縮む側は即時(補間しない)。
    //  縮む側を補間すると「壁へ食い込む→更に短い距離が返る→縮む→抜ける→伸びる」の
    //  フィードバックが成立して往復するため、即時適用は最適化ではなく必須条件。
    float m_armExtendSmoothTime = 0.35f;
    // 地面の高さ。カメラが地面より下へ行きそうな時は、アームを縮めて地面の少し上で止める(2026-11-25 依頼者「見上げると地面にめり込む」)。
    float m_groundY = 0.0f;
    float m_groundMargin = 8.0f;

    float m_mouseSensitivityX = 0.004f;
    float m_mouseSensitivityY = 0.004f;
    bool m_requiresRightMouseButton = true;
    bool m_mouseLookEnabled = true;
    Vector3 m_targetOffset = Vector3(0.0f, 45.0f, 0.0f);

    // 注視点の縦方向だけを減衰追従させる。階段の段差・ランプ上の微振動・
    // 段⇔床の切り替え段差でカメラが上下にカクつくのを吸収する
    // (横方向は Player にぴったり追従させたままにする)。
    float m_pivotFollowY = 0.0f;
    bool m_pivotFollowInitialized = false;
    float m_pivotFollowSmoothTimeUp = 0.12f;    // 上る側の時定数[s]
    float m_pivotFollowSmoothTimeDown = 0.14f;  // 下る側の時定数[s]
    // これ以上離れたら追従を切り詰める(落下等)。旧値 60 は身長 40 を超えており、
    // 注視点が足元の 23 下まで沈むことを許していた(登坂時にスラブへ潜る主因)。
    float m_pivotFollowMaxLag = 20.0f;          // 上側(下りで注視点が上に残る)の遅れの上限
    float m_pivotFollowMaxLagBelow = 4.0f;      // 下側(登りで注視点が下に残る)の遅れの上限
    // [修正1] 注視点が Player の足元から最低でもこれだけ上に居ることを保証する。
    // 沈み込みによる「掃査始点が地形内部」を構造的に不可能にする。
    float m_pivotMinHeightAboveFeet = 24.0f;
};
