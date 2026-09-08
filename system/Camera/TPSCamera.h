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
    //  目標(欲しい)距離を設定する。実際の距離(GetDistance)はここへ
    //  SetDistanceLerpSpeedで指定した速度で滑らかに近づく
    //  (Normal/Build Modeの距離切り替えを瞬間的にしないため)。
    // -----------------------------
    void SetDistance(float distance);
    void SetDistanceLerpSpeed(float unitsPerSecond);

    // -----------------------------
    //  壁等との衝突判定側(GameScene)が毎フレーム計算する、
    //  「これ以上Playerから離れるとカメラが壁の向こうに出てしまう」距離。
    //  実際の距離は 目標距離への補間結果 と この値 の小さい方になるため、
    //  壁へ近づく時は瞬時に、壁から離れる時は滑らかに戻る。
    // -----------------------------
    void SetCollisionLimitedDistance(float maxDistance);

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
    //  実際に描画へ使っている距離(目標距離への補間 + 衝突制限の反映後)。
    // -----------------------------
    float GetDistance() const { return m_distance; }
    float GetDesiredDistance() const { return m_desiredDistance; }
    float GetMouseSensitivity() const { return m_mouseSensitivityX; }
    float GetMouseSensitivityX() const { return m_mouseSensitivityX; }
    float GetMouseSensitivityY() const { return m_mouseSensitivityY; }
    const Vector3& GetTargetOffset() const { return m_targetOffset; }
    bool IsMouseLookEnabled() const { return m_mouseLookEnabled; }

    // -----------------------------
    //  Playerの位置に対するCamera注視点(Pivot)のワールド座標。
    //  カメラ衝突判定のRay起点として、Scene側から使う。
    // -----------------------------
    Vector3 GetPivotPosition() const { return m_lookat; }

    // -----------------------------
    //  Pivotから現在のCamera位置へ向かう単位ベクトル
    //  (=カメラ衝突RayでPivotから飛ばす方向)。
    // -----------------------------
    Vector3 GetPivotToCameraDirection() const;

private:
    void UpdateRotationByMouse();
    void UpdateDistanceLerp(float deltaSeconds);
    void UpdatePivotFollow(float deltaSeconds);
    void RefreshCameraTransform();

    const TransformComponent* m_targetTransform = nullptr;
    float m_yaw = 0.0f;
    float m_pitch = 0.25f;

    // 実際に描画へ使う距離(毎フレームUpdateDistanceLerpで更新)。
    float m_distance = 150.0f;

    // Normal/Build Modeなどが指定する目標距離。m_distanceはここへ
    // m_distanceLerpSpeedの速度で近づく。
    float m_desiredDistance = 150.0f;
    float m_distanceLerpSpeed = 320.0f;        // 壁から離れる(距離が伸びる)側
    float m_collisionPullInSpeed = 900.0f;     // 壁に寄る(距離が縮む)側。手前は速めに寄せる

    // Scene側(BuildingManager等)が毎フレーム更新する、壁に埋まらないための
    // 上限距離。既定値は実質無制限。
    float m_collisionLimitedDistance = 100000.0f;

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
    float m_pivotFollowSmoothTimeUp = 0.02f;    // 上る側の時定数[s](ほぼ即)
    float m_pivotFollowSmoothTimeDown = 0.12f;  // 下る側の時定数[s](ゆっくり)
    float m_pivotFollowMaxLag = 70.0f;          // これ以上離れたら追従を切り詰める(落下等)
};
