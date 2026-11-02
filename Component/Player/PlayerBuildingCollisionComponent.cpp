// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerBuildingCollisionComponent.h"

#include <algorithm>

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
    bool resolved = m_buildingManager->ResolvePlayerCollision(position, m_bodyShape);

    // 頭の円が床の板に入る位置へは進めないようにする(9/17 依頼者確定: 階段の上に置いた床を
    // すり抜けない・頭がめり込まない)。めり込んでから押し出すとキャラとカメラが震えるため、
    // 進もうとした分のうち「板に入る向きの成分だけ」を打ち消す(斜めなら縁に沿って滑る)。
    const float lastGroundedY = m_groundCollisionComponent ? m_groundCollisionComponent->GetLastGroundedY() : position.y;
    if (m_hasPreviousPosition && m_buildingManager->IsHeadInsideFloorSlab(position, lastGroundedY)) {
        // 1フレーム前の位置へ戻す候補。落下は妨げないよう、下がる向きの高さはそのまま使う。
        Vector3 stay = m_previousPosition;
        if (position.y < stay.y) {
            stay.y = position.y;
        }
        else {
            // 上昇も、頭が当たらないなら止めない(階段の横へ跳んだ時に空中で貼り付かないように)。
            Vector3 rising = stay;
            rising.y = position.y;
            if (!m_buildingManager->IsHeadInsideFloorSlab(rising, lastGroundedY)) {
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
        const auto liftToSurface = [&](Vector3 candidate) {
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

        if (!m_buildingManager->IsHeadInsideFloorSlab(keepX, lastGroundedY)) {
            position = keepX;   // X方向の成分は残す(縁に沿って滑る)
            resolved = true;
        }
        else if (!m_buildingManager->IsHeadInsideFloorSlab(keepZ, lastGroundedY)) {
            position = keepZ;   // Z方向の成分は残す
            resolved = true;
        }
        else if (!m_buildingManager->IsHeadInsideFloorSlab(stay, lastGroundedY)) {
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

