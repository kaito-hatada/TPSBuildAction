#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "Component/Core/Component.h"
#include "GameObject/Building/BuildingManager.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class BuildingManager;
class PlayerGroundCollisionComponent;
class StageBounds;

#pragma endregion

class PlayerBuildingCollisionComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerBuildingCollisionComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~PlayerBuildingCollisionComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetBuildingManager(const BuildingManager* buildingManager);
    // 体の当たり判定の形(高さ3段: 脚・胴・頭)。
    void SetBodyShape(const PlayerBodyShape& shape);
    // 階段へ登れる高さの基準(直近の接地面)を参照するために設定する。
    void SetGroundCollision(const PlayerGroundCollisionComponent* groundCollisionComponent);
    // ステージの範囲(見えない壁)。nullptr か範囲が空の時は判定しない。
    void SetStageBounds(const StageBounds* stageBounds) { m_stageBounds = stageBounds; }
    // 復活・ワープなどで位置を飛ばした時に呼ぶ。1フレーム前の位置を忘れ、飛んだ分を「歩いた動き」として
    // 押し返したり戻したりしないようにする(2026-11-12)。
    void ForgetPreviousPosition() { m_hasPreviousPosition = false; m_skipMoveSweep = true; }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    float GetPlayerRadius() const { return m_playerRadius; }
    float GetPlayerHeight() const { return m_playerHeight; }
    bool WasResolvedLastFrame() const { return m_resolvedLastFrame; }
    // このフレーム、ステージの範囲の外へ出ようとして止めたか(警告の表示に使う)。
    bool WasBlockedByStageBounds() const { return m_blockedByStageBounds; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnUpdate(uint64_t deltatime) override;

#pragma endregion

private:

    // このフレームに歩いた動きを細かく分けて壁で押し返す(1フレームで大きく進んでも壁を抜けない)。
    bool ResolveWallsAlongMove(GameObject& owner, Vector3& position, bool sweep) const;

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    const BuildingManager* m_buildingManager = nullptr;
    const PlayerGroundCollisionComponent* m_groundCollisionComponent = nullptr;
    PlayerBodyShape m_bodyShape;
    // 体のいちばん太い段の半径と、胴の上端(高さを分けない判定に使う)。
    float m_playerRadius = 18.0f;
    float m_playerHeight = 40.0f;
    bool m_resolvedLastFrame = false;
    const StageBounds* m_stageBounds = nullptr;
    bool m_blockedByStageBounds = false;
    // 1フレーム前に実際に反映した位置(頭の円が床の板に入る動きを打ち消す時に使う)。
    Vector3 m_previousPosition = Vector3(0.0f, 0.0f, 0.0f);
    bool m_hasPreviousPosition = false;
    // 次の1回は、歩いた動きを分けて調べずに今の位置だけで押し返す(ForgetPreviousPosition の後)。
    bool m_skipMoveSweep = false;

#pragma endregion
};

