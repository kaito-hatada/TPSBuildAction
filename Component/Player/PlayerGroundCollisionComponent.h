#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <functional>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class BuildingManager;
class GameObject;

#pragma endregion

class PlayerGroundCollisionComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerGroundCollisionComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~PlayerGroundCollisionComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // -----------------------------
    //  当たり判定に使う地面Objectを設定する。
    // -----------------------------
    void SetGroundObject(GameObject* groundObject);

    // -----------------------------
    //  Playerの基準位置から足元までの高さを設定する。
    // -----------------------------
    void SetFootOffset(float footOffset);

    // -----------------------------
    //  Playerへ毎秒加える下向き速度を設定する。
    // -----------------------------
    void SetGravity(float gravity);

    // -----------------------------
    //  Floor/Stairsの上に乗れるようにするため、建築物管理を設定する。
    // -----------------------------
    void SetBuildingManager(const BuildingManager* buildingManager);

    // -----------------------------
    //  建築のピース以外の足場(動く壁の板の上面。docs/動く壁に乗る_仕様書.md §2.1)。
    //  前の位置と今の位置(足元)・足元の円の半径から、乗れる上面の高さを返す。
    // -----------------------------
    using ExtraSupportFunc = std::function<bool(const Vector3& previousPosition, const Vector3& position, float footMargin, float& outTopY)>;
    void SetExtraSupport(ExtraSupportFunc func) { m_extraSupport = std::move(func); }

    // -----------------------------
    //  Floor/Stairsとの当たり判定に使うPlayerの半径を設定する。
    // -----------------------------
    void SetPlayerRadius(float radius);

    // -----------------------------
    //  足場判定(Floor/Stairsの上面を掴む判定)だけに使う余裕を設定する。
    //  従来は体の半径(18)をそのまま流用していたため、床の縁から18はみ出しても
    //  立てていた。天井・体の当たり判定は体の半径のままで、この値だけを
    //  Inspectorから別に調整できるようにする(9/17 依頼者指定)。
    // -----------------------------
    void SetFootSupportMargin(float margin);

    // -----------------------------
    //  Floor/Stairsの下面判定に使うPlayerの高さを設定する。
    // -----------------------------
    void SetPlayerHeight(float height);

    // -----------------------------
    //  接地中ならジャンプ用の上方向速度を設定する。
    // -----------------------------
    bool RequestJump(float jumpVelocity);

    // -----------------------------
    //  空中にいて、直近の接地面と届き先の中間より高い位置にいる時だけ、
    //  正面のPlain Floor/Stairsへよじ登る(ジャンプ単体では届かない高さの
    //  床に、明示的なよじ登り操作でだけ届けるようにする)。
    // -----------------------------
    bool RequestClimb();

    // -----------------------------
    //  Debug移動後に縦方向速度を止める。
    // -----------------------------
    void ResetVerticalVelocity();

    // -----------------------------
    //  足場から外れて落ちている途中で床を置いた時に呼ぶ。置いた床へ乗れるようにする。
    // -----------------------------
    void ForgetLedgeFall() { m_fellFromLedge = false; }

    // -----------------------------
    //  ジャンプせずに足場から外れて落ちている途中か(床の上へ引き上げてもらえない間)。
    // -----------------------------
    bool IsFallingFromLedge() const { return m_fellFromLedge && !m_isGrounded; }

    // -----------------------------
    //  テレポート/スポーン直後の「直近の接地面」を設定する。高台の上へ移した時、
    //  前の接地面(地面)基準の段差制限で足元の床を無視して落ちないようにする。
    // -----------------------------
    void SetLastGroundedY(float y) { m_lastGroundedY = y; }
    // 直近で接地していた面の高さ(階段へ登れる高さの基準に使う)。
    float GetLastGroundedY() const { return m_lastGroundedY; }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在Playerが地面に接しているか確認する。
    // -----------------------------
    bool IsGrounded() const { return m_isGrounded; }
    float GetGravity() const { return m_gravity; }
    // 今の上下の速さ(上向きが +)。ジャンプのアニメーションで、上昇中か下降中かを見るのに使う。
    float GetVerticalVelocity() const { return m_verticalVelocity; }
    float GetFootOffset() const { return m_footOffset; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // -----------------------------
    //  PlayerControllerComponentの移動後に、地面へめり込んだY座標を補正する。
    // -----------------------------
    void OnUpdate(uint64_t deltatime) override;

#pragma endregion

private:

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

    // -----------------------------
    //  Playerが地面のXZ範囲内にいるか確認する。
    // -----------------------------
    bool IsInsideGroundXZ(const GameObject& groundObject) const;

    // -----------------------------
    //  地面の上面Y座標を計算する。
    // -----------------------------
    float CalculateGroundTopY(const GameObject& groundObject) const;

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 判定対象の地面。Sceneが破棄される時はPlayerも一緒に破棄されるため非所有で保持する。
    GameObject* m_groundObject = nullptr;

    // Floor/Stairsの上に乗れるようにするための建築物管理。非所有。
    const BuildingManager* m_buildingManager = nullptr;

    // 建築のピース以外の足場(動く壁の板の上面)。
    ExtraSupportFunc m_extraSupport;

    // Floor/StairsのXZ判定に使うPlayerの半径。
    float m_playerRadius = 18.0f;

    // 足場判定だけに使う余裕(床の縁からどれだけはみ出して立てるか)。
    float m_footSupportMargin = 18.0f;

    // Floor/Stairsの下面判定に使うPlayerの高さ。
    float m_playerHeight = 40.0f;

    // PlayerのTransform位置を足元として扱う場合は0。モデル中心を使う時はここを調整する。
    float m_footOffset = 0.0f;

    // 重力による縦方向速度。接地したら0へ戻す。
    float m_verticalVelocity = 0.0f;

    // 1秒あたりに加算する下向き速度。
    float m_gravity = 980.0f;

    // DebugUIや後続のアニメーション分岐で使える接地状態。
    bool m_isGrounded = false;

    // ジャンプせずに足場から外れて落ちている間 true(接地中も、次に外れた時に備えて true)。
    // ジャンプ・テレポートで false。足元より上の床へ引き上げるかどうかの判定に使う。
    bool m_fellFromLedge = false;

    // 直近で接地していたY座標。ジャンプ中もここは更新されないため、
    // 「ジャンプ単体でどれだけ登れたか」をこの値との差分で判定できる。
    float m_lastGroundedY = 0.0f;

#pragma endregion
};
