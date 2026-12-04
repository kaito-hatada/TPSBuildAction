// -----------------------------
//  キャラと建築のピース(壁・床・階段)の当たり判定。毎フレーム、体の形(脚・胴・頭。PlayerBodyShape)で押し返したり止めたりする。
//  実際の計算は BuildingManager(ResolvePlayerCollision など)。
// -----------------------------

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerBuildingCollisionComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Player/PlayerControllerComponent.h"

#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"
#include "GameObject/Stage/StageBounds.h"

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void PlayerBuildingCollisionComponent::SetBuildingManager(const BuildingManager* buildingManager)
{
    m_buildingManager = buildingManager;
    m_resolvedLastFrame = false;
}

void PlayerBuildingCollisionComponent::SetBodyShape(const PlayerBodyShape& shape)
{
    m_bodyShape = shape;
    m_playerRadius = std::max(1.0f, shape.BodyRadius());
    m_playerHeight = std::max(1.0f, shape.torsoTop);
}

// -----------------------------
//  階段へ登れる高さの基準(直近の接地面)を参照するために設定する。
// -----------------------------
void PlayerBuildingCollisionComponent::SetGroundCollision(const PlayerGroundCollisionComponent* groundCollisionComponent)
{
    m_groundCollisionComponent = groundCollisionComponent;
}

#pragma endregion

// -----------------------------
//  壁の押し返し(11/09 当たり判定の見直し 段1。docs/当たり判定の見直し_分析.md §5.4)。
//  押し返しは「動いた後の位置」で重なりを見るだけなので、1フレームで体の半径＋壁の厚さの半分(約14)
//  より多く進むと、壁の向こう側へ押し出されていた(前へのダッシュで FPS が約 23 を下回ると、どの壁も抜けた)。
//  このフレームに歩いた動き(PlayerControllerComponent が動かす前の位置 → 今の位置)を、1回が体の半径の
//  半分以下になるよう細かく分け、分けた所ごとに押し返してから次へ進む。
//  角で押した先が別の壁の中にならないよう、押し返しは重ならなくなるまで数回くり返す。
//  壁の形・種類ごとの例外(ResolvePlayerCollision の中身)は変えない。
// -----------------------------
bool PlayerBuildingCollisionComponent::ResolveWallsAlongMove(GameObject& owner, Vector3& position, bool sweep) const
{
    constexpr int kMaxPasses = 3;
    const auto resolveAt = [this](Vector3& p) {
        bool any = false;
        for (int pass = 0; pass < kMaxPasses; ++pass) {
            if (!m_buildingManager->ResolvePlayerCollision(p, m_bodyShape)) {
                break;
            }
            any = true;
        }
        return any;
    };

    Vector3 start;
    const auto* controller = owner.GetComponent<PlayerControllerComponent>();
    // 操作が止まっている間(やられた演出など)は「このフレームに歩いた動き」の記録が古いまま残るので使わない。
    if (!sweep || !controller || !controller->IsEnabled() || !controller->TryGetFrameStartPosition(start)) {
        return resolveAt(position);
    }

    const float moveX = position.x - start.x;
    const float moveZ = position.z - start.z;
    const float moveLength = std::sqrt(moveX * moveX + moveZ * moveZ);
    const float maxStep = std::max(2.0f, m_bodyShape.BodyRadius() * 0.5f);
    // 1フレームで大きく動いた時は歩いた動きではない(復活・ワープ)ので、着いた所だけで見る。
    constexpr float kWarpDistance = 150.0f;
    if (moveLength <= maxStep || moveLength > kWarpDistance) {
        return resolveAt(position);
    }

    // 高さは足場の判定(PlayerGroundCollisionComponent)が先に決めているので、下がる時は途中の高さもなめらかにつなぐ。
    // 上がる時(段を登る・壁の上の階段へ乗る)は途中も上がった後の高さで見る。途中を低いまま見ると、
    // 登る先の下にある壁に足が引っかかって押し戻され、FPS が低い時だけ登れなかった(2026-11-11 依頼者指摘)。
    const bool rising = position.y > start.y;
    constexpr int kMaxSteps = 64;
    const int steps = std::clamp(static_cast<int>(std::ceil(moveLength / maxStep)), 2, kMaxSteps);
    const Vector3 target = position;
    Vector3 current = start;
    bool any = false;
    for (int i = 1; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        current.x += moveX / static_cast<float>(steps);
        current.z += moveZ / static_cast<float>(steps);
        current.y = rising ? target.y : start.y + (target.y - start.y) * t;
        any |= resolveAt(current);
    }
    if (!any) {
        return false;   // どこにも当たらなかった(position はそのまま。足し算の誤差を残さない)
    }
    position.x = current.x;
    position.z = current.z;
    position.y = target.y;
    return true;
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerBuildingCollisionComponent::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    m_resolvedLastFrame = false;

    if (!m_buildingManager) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    Vector3 position = owner->GetTransform().GetPosition();
    bool resolved = ResolveWallsAlongMove(*owner, position, !m_skipMoveSweep);
    m_skipMoveSweep = false;
    // 1フレームで大きく動いた時(復活・ワープ)は、1フレーム前の位置へ戻す判定(頭と床の板・ステージの範囲)に使わない。
    constexpr float kWarpDistance = 150.0f;
    if (m_hasPreviousPosition) {
        const Vector3 jump = position - m_previousPosition;
        if (jump.x * jump.x + jump.z * jump.z > kWarpDistance * kWarpDistance || std::abs(jump.y) > kWarpDistance) {
            m_hasPreviousPosition = false;
        }
    }

    // 頭の円が床の板に入る位置へは進めないようにする(9/17 依頼者確定: 階段の上に置いた床を
    // すり抜けない・頭がめり込まない)。めり込んでから押し出すとキャラとカメラが震えるため、
    // 進もうとした分のうち「板に入る向きの成分だけ」を打ち消す(斜めなら縁に沿って滑る)。
    const float lastGroundedY = m_groundCollisionComponent ? m_groundCollisionComponent->GetLastGroundedY() : position.y;
    // ジャンプせずに足場から外れて落ちている間は床の上へ引き上げてもらえないので、残った床の板の横に
    // 体が入らないよう、板の横も壁として止める(2026-11-11 依頼者指摘: 床の手前2マスを開けてダッシュで
    // 降りると、奥に残した床に体がめり込んだ)。
    const bool fallingFromLedge = m_groundCollisionComponent && m_groundCollisionComponent->IsFallingFromLedge();
    if (m_hasPreviousPosition && m_buildingManager->IsHeadInsideFloorSlab(position, lastGroundedY, fallingFromLedge)) {
        // 1フレーム前の位置へ戻す候補。落下は妨げないよう、下がる向きの高さはそのまま使う。
        Vector3 stay = m_previousPosition;
        if (position.y < stay.y) {
            stay.y = position.y;
        }
        else {
            // 上昇も、頭が当たらないなら止めない(階段の横へ跳んだ時に空中で貼り付かないように)。
            Vector3 rising = stay;
            rising.y = position.y;
            if (!m_buildingManager->IsHeadInsideFloorSlab(rising, lastGroundedY, fallingFromLedge)) {
                stay = rising;
            }
        }

        Vector3 keepX = position;
        keepX.y = stay.y;
        keepX.z = stay.z;
        Vector3 keepZ = position;
        keepZ.y = stay.y;
        keepZ.x = stay.x;

        // 残す成分は「そのXZに立った時の高さ」で頭を見る。1フレーム前の低い高さのまま
        // 見ると、階段を登る向きの成分でも「その高さなら頭は当たらない」と判定されてしまい、
        // 板の下へ潜りながら前進して階段の先へ抜けていた(X方向に登る階段でだけ起きていたのは
        // X成分を先に試すため。Z方向に登る階段では偶然Z成分が落とされていた)。
        // 9/18 依頼者指摘「階段の上に床があると、床に押し出されて階段の前に行く」。
        // 横へ滑る成分は階段の高さが変わらないので、これまでどおり縁に沿って滑れる。
        // ジャンプせずに足場から外れて落ちている間は持ち上げない(床へ引き上げない決まりと同じ)。
        // 持ち上げると、歩いて降りた床の板の横で毎フレーム床の上面へ戻され、落ちる速さだけたまって
        // 約1秒宙に止まってから一気に落ちていた(2026-12-04 依頼者「床端から降りると2秒ぐらい宙に浮く」)。
        const auto liftToSurface = [&](Vector3 candidate) {
            if (fallingFromLedge) {
                return candidate;
            }
            float topY = 0.0f;
            if (m_buildingManager->TryGetFloorSupportTopY(
                    candidate, m_playerRadius, lastGroundedY, false, topY)
                && topY > candidate.y) {
                candidate.y = topY;
            }
            return candidate;
        };
        keepX = liftToSurface(keepX);
        keepZ = liftToSurface(keepZ);

        if (!m_buildingManager->IsHeadInsideFloorSlab(keepX, lastGroundedY, fallingFromLedge)) {
            position = keepX;   // X方向の成分は残す(縁に沿って滑る)
            resolved = true;
        }
        else if (!m_buildingManager->IsHeadInsideFloorSlab(keepZ, lastGroundedY, fallingFromLedge)) {
            position = keepZ;   // Z方向の成分は残す
            resolved = true;
        }
        else if (!m_buildingManager->IsHeadInsideFloorSlab(stay, lastGroundedY, fallingFromLedge)) {
            position = stay;    // どちらも入る向き = その場で止まる
            resolved = true;
        }
        // 戻り先も板の中(頭上に床を建てられた等)の時は、閉じ込めないようそのまま通す。
    }

    // ステージの範囲の外へは出さない(見えない壁)。範囲の中から外へ出る動きだけを止める。
    // 頭の判定と同じく押し出さずに「外へ向かう成分だけ打ち消す」ので、キャラとカメラが震えない
    // (斜めなら外周に沿って滑る)。範囲の外にいる時(TELEPORT 等)は閉じ込めないよう何もしない。
    m_blockedByStageBounds = false;
    // 体が半分はみ出さないよう、外周の少し手前(体の半径の半分)で止める。
    // 外周の近くから始まった時(復活地点が端等)は閉じ込めないよう、中心だけで判定する。
    const auto insideWithMargin = [this](float x, float z, float margin) {
        return m_stageBounds->ContainsPoint(x, z)
            && m_stageBounds->ContainsPoint(x - margin, z) && m_stageBounds->ContainsPoint(x + margin, z)
            && m_stageBounds->ContainsPoint(x, z - margin) && m_stageBounds->ContainsPoint(x, z + margin);
    };
    if (m_stageBounds && !m_stageBounds->IsEmpty() && m_hasPreviousPosition
        && m_stageBounds->ContainsPoint(m_previousPosition.x, m_previousPosition.z)) {
        const float margin = insideWithMargin(m_previousPosition.x, m_previousPosition.z, m_playerRadius * 0.5f)
            ? m_playerRadius * 0.5f : 0.0f;
        // 1フレームで大きく動いた時は歩いた動きではない(復活・TELEPORT)ので止めない。
        constexpr float kWarpDistance = 150.0f;
        const float moveX = position.x - m_previousPosition.x;
        const float moveZ = position.z - m_previousPosition.z;
        if (!insideWithMargin(position.x, position.z, margin)
            && moveX * moveX + moveZ * moveZ <= kWarpDistance * kWarpDistance) {
            if (insideWithMargin(position.x, m_previousPosition.z, margin)) {
                position.z = m_previousPosition.z;   // X方向の成分は残す
            }
            else if (insideWithMargin(m_previousPosition.x, position.z, margin)) {
                position.x = m_previousPosition.x;   // Z方向の成分は残す
            }
            else {
                position.x = m_previousPosition.x;   // どちらも外へ向かう = その場で止まる
                position.z = m_previousPosition.z;
            }
            resolved = true;
            m_blockedByStageBounds = true;
        }
    }

    if (resolved) {
        owner->GetTransform().SetPosition(position);
        m_resolvedLastFrame = true;
    }

    m_previousPosition = position;
    m_hasPreviousPosition = true;
}

