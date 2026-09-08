// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Building/BuildingManager.h"

#include <algorithm>
#include <cmath>

#include "Component/Building/BuildingPieceComponent.h"
#include "GameObject/Core/GameObject.h"

#pragma endregion

namespace
{

int NormalizeWallSlotAxis(int yawQuarterTurns)
{
    return (std::abs(yawQuarterTurns) % 2);
}

bool IsSamePlacementSlot(const BuildingPiecePlacement& left, const BuildingPiecePlacement& right)
{
    if (left.type != right.type || !(left.gridCoord == right.gridCoord)) {
        return false;
    }

    if (left.type != BuildingType::Wall) {
        return true;
    }

    // 壁はグリッド線上に置くため、同じ座標でも直交する壁は別スロットとして扱う。
    return NormalizeWallSlotAxis(left.yawQuarterTurns) == NormalizeWallSlotAxis(right.yawQuarterTurns);
}

}

// -----------------------------
//  建築物の登録・削除処理をまとめる。
// -----------------------------
#pragma region 管理

std::string BuildingManager::CreateObjectName(BuildingType type)
{
    const char* prefix = "Wall";
    switch (type) {
    case BuildingType::Floor:
        prefix = "Floor";
        break;
    case BuildingType::Stairs:
        prefix = "Stairs";
        break;
    case BuildingType::Wall:
    default:
        prefix = "Wall";
        break;
    }
    return std::string(prefix) + "_" + std::to_string(m_nextObjectNumber++);
}

void BuildingManager::RegisterPlacedPiece(
    GameObject* gameObject,
    BuildingPieceComponent* component,
    const BuildingPiecePlacement& placement)
{
    if (!gameObject || !component) {
        return;
    }

    m_pieces.push_back(BuildingPieceRecord{ gameObject, component, placement });
    InvalidateRootCache();
}

bool BuildingManager::DestroyLastPlacedPiece()
{
    if (m_pieces.empty()) {
        return false;
    }

    BuildingPieceRecord& record = m_pieces.back();
    if (record.gameObject) {
        record.gameObject->Destroy();
    }

    m_pieces.pop_back();
    InvalidateRootCache();

    // 破壊によって地面まで接続できなくなった建築があれば、まとめて崩壊させる。
    CollapseUnsupportedPieces();
    return true;
}

void BuildingManager::DestroyAllPlacedPieces()
{
    for (BuildingPieceRecord& record : m_pieces) {
        if (record.gameObject) {
            record.gameObject->Destroy();
        }
    }

    m_pieces.clear();
    InvalidateRootCache();
}

bool BuildingManager::RemovePiece(BuildingPieceComponent* component)
{
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (m_pieces[i].component != component) {
            continue;
        }
        if (m_pieces[i].gameObject) {
            m_pieces[i].gameObject->Destroy();
        }
        m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
        InvalidateRootCache();
        return true;
    }
    return false;
}

#pragma endregion

// -----------------------------
//  建築判定をまとめる。
// -----------------------------
#pragma region 判定

bool BuildingManager::CanPlace(const BuildingPiecePlacement& placement) const
{
    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (IsSamePlacementSlot(record.placement, placement)) {
            return false;
        }
    }

    return true;
}

bool BuildingManager::ResolvePlayerCollision(Vector3& position, float radius, float height) const
{
    if (radius <= 0.0f || height <= 0.0f) {
        return false;
    }

    bool resolvedAny = false;
    const float radiusSquared = radius * radius;
    const float playerBottomY = position.y;
    const float playerTopY = position.y + height;

    // 階段のすぐそばにWallを建てても登り口・道中で押し返されて登れなくなら
    // ないよう、近くのStairsが現在位置で提供している支持面の高さを先に求めて
    // おく。この高さ以下のWallセルは「階段の下に埋もれている」とみなし、
    // 押し返し対象から外す(階段の上まで届くWallセル自体は従来どおり有効)。
    constexpr float kNoStairsSupportY = -1000000.0f;
    float nearbyStairsSupportTopY = kNoStairsSupportY;
    for (const BuildingPieceRecord& stairsRecord : m_pieces) {
        if (stairsRecord.placement.type != BuildingType::Stairs || !stairsRecord.gameObject || stairsRecord.gameObject->IsDestroyRequested()) {
            continue;
        }

        float stairsTopY = 0.0f;
        if (TryGetStairsTopY(stairsRecord.placement, position, radius, stairsTopY)) {
            nearbyStairsSupportTopY = std::max(nearbyStairsSupportTopY, stairsTopY);
        }
    }

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const float gridSize = std::max(1.0f, record.placement.gridSize);
        const float halfSize = gridSize * 0.5f;
        const float cellSize = gridSize / 3.0f;
        const Vector3 toPlayer = position - record.placement.position;
        const float localX = toPlayer.Dot(GetWallRight(record.placement.yawQuarterTurns));

        const float clampedLocalX = std::clamp(localX, -halfSize + 0.001f, halfSize - 0.001f);
        const int column = std::clamp(
            static_cast<int>((clampedLocalX + halfSize) / cellSize),
            0,
            2);

        for (int row = 0; row < 3; ++row) {
            const int cellIndex = row * 3 + column;
            if (!record.placement.wallCells[cellIndex]) {
                continue;
            }

            const CollisionRect rect = MakeCollisionRect(record.placement, cellIndex);
            const float verticalPadding = cellSize * 0.25f;
            const float cellBottomY = rect.center.y - rect.halfY - verticalPadding;
            const float cellTopY = rect.center.y + rect.halfY + verticalPadding;

            if (cellBottomY <= nearbyStairsSupportTopY + verticalPadding) {
                // このWallセルの下端が、近くのStairsが今この位置で提供している
                // 支持面以下にある(=階段の下に埋もれている)ため、登る妨げに
                // ならないよう押し返しをスキップする。
                continue;
            }

            if (playerTopY < cellBottomY || playerBottomY > cellTopY) {
                continue;
            }

            const float minX = rect.center.x - rect.halfX;
            const float maxX = rect.center.x + rect.halfX;
            const float minZ = rect.center.z - rect.halfZ;
            const float maxZ = rect.center.z + rect.halfZ;

            const float closestX = std::clamp(position.x, minX, maxX);
            const float closestZ = std::clamp(position.z, minZ, maxZ);
            const float diffX = position.x - closestX;
            const float diffZ = position.z - closestZ;
            const float distanceSquared = diffX * diffX + diffZ * diffZ;

            if (distanceSquared > 0.000001f && distanceSquared < radiusSquared) {
                const float distance = std::sqrt(distanceSquared);
                const float push = radius - distance;
                position.x += (diffX / distance) * push;
                position.z += (diffZ / distance) * push;
                resolvedAny = true;
                break;
            }

            if (distanceSquared <= 0.000001f
                && position.x >= minX && position.x <= maxX
                && position.z >= minZ && position.z <= maxZ) {
                const float pushLeft = std::abs(position.x - minX);
                const float pushRight = std::abs(maxX - position.x);
                const float pushBack = std::abs(position.z - minZ);
                const float pushFront = std::abs(maxZ - position.z);

                const float minPushX = std::min(pushLeft, pushRight);
                const float minPushZ = std::min(pushBack, pushFront);

                if (minPushX < minPushZ) {
                    position.x = (pushLeft < pushRight) ? (minX - radius) : (maxX + radius);
                }
                else {
                    position.z = (pushBack < pushFront) ? (minZ - radius) : (maxZ + radius);
                }

                resolvedAny = true;
                break;
            }
        }
    }

    return resolvedAny;
}

// -----------------------------
//  Playerの頭がFloor/Stairsの下面へ入った時、上方向へのすり抜けを止める。
// -----------------------------
bool BuildingManager::ResolvePlayerCeilingCollision(Vector3& position, const Vector3& previousPosition, float radius, float height) const
{
    if (radius <= 0.0f || height <= 0.0f) {
        return false;
    }

    bool resolvedAny = false;
    constexpr float kCeilingSkin = 0.5f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            const float minX = rect.center.x - rect.halfX;
            const float maxX = rect.center.x + rect.halfX;
            const float minZ = rect.center.z - rect.halfZ;
            const float maxZ = rect.center.z + rect.halfZ;

            if (position.x < minX - radius
                || position.x > maxX + radius
                || position.z < minZ - radius
                || position.z > maxZ + radius) {
                continue;
            }

            const float ceilingBottomY = rect.center.y - rect.halfY;
            const float playerBottomY = position.y;
            const float previousPlayerTopY = previousPosition.y + height;
            const float playerTopY = position.y + height;

            if (playerBottomY >= ceilingBottomY
                || previousPlayerTopY > ceilingBottomY
                || playerTopY <= ceilingBottomY) {
                continue;
            }

            position.y = ceilingBottomY - height - kCeilingSkin;
            resolvedAny = true;
        }
    }

    return resolvedAny;
}

// -----------------------------
//  Playerの足元にあるFloor/Stairsの上面Yを探す。
// -----------------------------
bool BuildingManager::TryGetFloorSupportTopY(
    const Vector3& position,
    float radius,
    float lastGroundedY,
    bool ignoreUnassistedStepGate,
    float& outTopY) const
{
    // 横からぶつかった時に上へ引き上げないよう、現在位置よりかなり下の床は無視する。
    constexpr float kStepTolerance = 20.0f;

    // ジャンプだけでは壁1マス分(GridSize相当)の高さの平らな床に届かないよう、
    // 直近の接地面から見て一定量を超える上昇が必要なPlain Floorは候補から外す。
    // Stairsは連続的に登れる仕様のままにするため対象外(斜面を歩いて登る/
    // 途中でジャンプする通常の動きを妨げないようにする)。
    constexpr float kMaxUnassistedStepUp = 20.0f;

    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (ignoreUnassistedStepGate && record.placement.type == BuildingType::Stairs) {
            // よじ登り(Eキー)はStairsの下からすり抜けて登れてしまうため対象外にする。
            // Stairsは常に斜面を歩いて登る通常の移動(ignoreUnassistedStepGate=false)
            // だけで到達させる。
            continue;
        }

        float topY = 0.0f;

        if (record.placement.type == BuildingType::Stairs) {
            // Stairsは斜面のため、位置に応じて連続的に変わる支持高さを求める。
            if (!TryGetStairsTopY(record.placement, position, radius, topY)) {
                continue;
            }
        }
        else {
            bool floorCellFound = false;
            float floorCellTopY = 0.0f;
            const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
            for (const CollisionRect& rect : rects) {
                if (position.x < rect.center.x - rect.halfX - radius
                    || position.x > rect.center.x + rect.halfX + radius
                    || position.z < rect.center.z - rect.halfZ - radius
                    || position.z > rect.center.z + rect.halfZ + radius) {
                    continue;
                }

                const float rectTopY = rect.center.y + rect.halfY;
                if (!floorCellFound || rectTopY > floorCellTopY) {
                    floorCellTopY = rectTopY;
                    floorCellFound = true;
                }
            }

            if (!floorCellFound) {
                continue;
            }

            topY = floorCellTopY;
            if (!ignoreUnassistedStepGate && (topY - lastGroundedY) > kMaxUnassistedStepUp) {
                // よじ登りを使わない限り、この高さの床には支持を与えない。
                continue;
            }
        }

        if (position.y < topY - kStepTolerance) {
            // Playerがこの床/階段よりかなり下にいる場合は、横から潜り込んでいるだけとみなす。
            continue;
        }

        if (!found || topY > bestTopY) {
            bestTopY = topY;
            found = true;
        }
    }

    if (found) {
        outTopY = bestTopY;
    }
    return found;
}

// -----------------------------
//  StageEditer 床吸着(F8)用。maxTopY 以下の Floor/Stairs 上面のうち最も高いものを返す。
//  ignore は自己ピース除外。「上階を拾う」「自分の上面へ吸着する」問題を防ぐ。
// -----------------------------
bool BuildingManager::TryGetFloorTopBelow(
    const Vector3& position,
    float radius,
    float maxTopY,
    const BuildingPieceComponent* ignore,
    float& outTopY) const
{
    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }
        if (record.component == ignore) {
            continue;
        }

        float topY = 0.0f;
        if (record.placement.type == BuildingType::Stairs) {
            if (!TryGetStairsTopY(record.placement, position, radius, topY)) {
                continue;
            }
        }
        else {
            bool cellFound = false;
            float cellTopY = 0.0f;
            const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
            for (const CollisionRect& rect : rects) {
                if (position.x < rect.center.x - rect.halfX - radius
                    || position.x > rect.center.x + rect.halfX + radius
                    || position.z < rect.center.z - rect.halfZ - radius
                    || position.z > rect.center.z + rect.halfZ + radius) {
                    continue;
                }
                const float rectTopY = rect.center.y + rect.halfY;
                if (!cellFound || rectTopY > cellTopY) {
                    cellTopY = rectTopY;
                    cellFound = true;
                }
            }
            if (!cellFound) {
                continue;
            }
            topY = cellTopY;
        }

        // 対象ピースの底面より上の面は候補にしない(上階を拾わない)。
        if (topY > maxTopY) {
            continue;
        }
        if (!found || topY > bestTopY) {
            bestTopY = topY;
            found = true;
        }
    }

    if (found) {
        outTopY = bestTopY;
    }
    return found;
}

// -----------------------------
//  落下中に足元がFloor/Stairs上面をまたいだ場合も、すり抜けず支持面として拾う。
// -----------------------------
bool BuildingManager::TryGetFloorSupportTopYAlongMovement(
    const Vector3& previousPosition,
    const Vector3& position,
    float radius,
    float lastGroundedY,
    bool ignoreUnassistedStepGate,
    float& outTopY) const
{
    if (previousPosition.y < position.y) {
        return TryGetFloorSupportTopY(position, radius, lastGroundedY, ignoreUnassistedStepGate, outTopY);
    }

    constexpr float kStepTolerance = 20.0f;
    constexpr float kMaxUnassistedStepUp = 20.0f;

    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (ignoreUnassistedStepGate && record.placement.type == BuildingType::Stairs) {
            continue;
        }

        float topY = 0.0f;

        if (record.placement.type == BuildingType::Stairs) {
            if (!TryGetStairsTopY(record.placement, position, radius, topY)) {
                continue;
            }
        }
        else {
            bool floorCellFound = false;
            float floorCellTopY = 0.0f;
            const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
            for (const CollisionRect& rect : rects) {
                if (position.x < rect.center.x - rect.halfX - radius
                    || position.x > rect.center.x + rect.halfX + radius
                    || position.z < rect.center.z - rect.halfZ - radius
                    || position.z > rect.center.z + rect.halfZ + radius) {
                    continue;
                }

                const float rectTopY = rect.center.y + rect.halfY;
                if (!floorCellFound || rectTopY > floorCellTopY) {
                    floorCellTopY = rectTopY;
                    floorCellFound = true;
                }
            }

            if (!floorCellFound) {
                continue;
            }

            topY = floorCellTopY;
            if (!ignoreUnassistedStepGate && (topY - lastGroundedY) > kMaxUnassistedStepUp) {
                continue;
            }
        }

        const bool currentlyNearOrAboveSupport = position.y >= topY - kStepTolerance;
        const bool crossedSupportTop = previousPosition.y >= topY && position.y <= topY;
        if (!currentlyNearOrAboveSupport && !crossedSupportTop) {
            continue;
        }

        if (!found || topY > bestTopY) {
            bestTopY = topY;
            found = true;
        }
    }

    if (found) {
        outTopY = bestTopY;
    }
    return found;
}

// -----------------------------
//  指定位置の上にある最も近いFloor/Stairs下面Yを探す。
// -----------------------------
bool BuildingManager::TryGetNearestCeilingBottomY(
    const Vector3& position,
    float radius,
    float minBottomY,
    float& outBottomY) const
{
    bool found = false;
    float nearestBottomY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            if (position.x < rect.center.x - rect.halfX - radius
                || position.x > rect.center.x + rect.halfX + radius
                || position.z < rect.center.z - rect.halfZ - radius
                || position.z > rect.center.z + rect.halfZ + radius) {
                continue;
            }

            const float bottomY = rect.center.y - rect.halfY;
            if (bottomY <= minBottomY) {
                continue;
            }

            if (!found || bottomY < nearestBottomY) {
                nearestBottomY = bottomY;
                found = true;
            }
        }
    }

    if (found) {
        outBottomY = nearestBottomY;
    }
    return found;
}

BuildingPieceRecord* BuildingManager::FindRecordByComponent(BuildingPieceComponent* component)
{
    if (!component) {
        return nullptr;
    }

    for (BuildingPieceRecord& record : m_pieces) {
        if (record.component == component && record.gameObject && !record.gameObject->IsDestroyRequested()) {
            return &record;
        }
    }

    return nullptr;
}

const BuildingPieceRecord* BuildingManager::FindWallAtGrid(const BuildingGridCoord& gridCoord) const
{
    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (record.placement.gridCoord == gridCoord) {
            return &record;
        }
    }

    return nullptr;
}

const BuildingPieceRecord* BuildingManager::FindHighestWallAtColumn(int gridX, int gridZ, int yawQuarterTurns) const
{
    const BuildingPieceRecord* highest = nullptr;
    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const BuildingGridCoord& coord = record.placement.gridCoord;
        if (coord.x != gridX || coord.z != gridZ || record.placement.yawQuarterTurns != yawQuarterTurns) {
            continue;
        }

        if (!highest || coord.y > highest->placement.gridCoord.y) {
            highest = &record;
        }
    }

    return highest;
}

const BuildingPieceRecord* BuildingManager::FindWallInFront(
    const Vector3& origin,
    const Vector3& forward,
    float maxDistance,
    float maxLateralDistance) const
{
    const BuildingPieceRecord* nearest = nullptr;
    float nearestForwardDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        Vector3 toWall = record.placement.position - origin;
        toWall.y = 0.0f;
        const float forwardDistance = toWall.Dot(forward);
        if (forwardDistance <= 0.0f || forwardDistance > maxDistance) {
            continue;
        }

        const Vector3 closestPoint = forward * forwardDistance;
        const Vector3 lateral = toWall - closestPoint;
        if (lateral.LengthSquared() > maxLateralDistance * maxLateralDistance) {
            continue;
        }

        if (forwardDistance < nearestForwardDistance) {
            nearestForwardDistance = forwardDistance;
            nearest = &record;
        }
    }

    return nearest;
}

BuildingPieceRecord* BuildingManager::FindEditableWallInFront(
    const Vector3& origin,
    const Vector3& forward,
    float editDistance,
    float maxLateralDistance)
{
    BuildingPieceRecord* nearest = nullptr;
    float nearestFaceDistance = editDistance;

    for (BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (!record.placement.isEditable) {
            // ステージ用のただの壁は編集対象にしない。
            continue;
        }

        Vector3 toWall = record.placement.position - origin;
        toWall.y = 0.0f;
        const float forwardDistance = toWall.Dot(forward);
        const float faceDistance = std::max(0.0f, forwardDistance - record.placement.wallThickness * 0.5f);
        if (forwardDistance <= 0.0f || faceDistance > editDistance) {
            continue;
        }

        const Vector3 closestPoint = forward * forwardDistance;
        const Vector3 lateral = toWall - closestPoint;
        if (lateral.LengthSquared() > maxLateralDistance * maxLateralDistance) {
            continue;
        }

        if (faceDistance < nearestFaceDistance) {
            nearestFaceDistance = faceDistance;
            nearest = &record;
        }
    }

    return nearest;
}

BuildingPieceRecord* BuildingManager::FindEditablePieceAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance)
{
    BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (BuildingPieceRecord& record : m_pieces) {
        if (!record.placement.isEditable || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            float hitDistance = nearestDistance;
            if (TryGetRayHitDistance(rect, origin, direction, nearestDistance, hitDistance)) {
                nearestDistance = hitDistance;
                nearest = &record;
            }
        }
    }

    return nearest;
}

BuildingPieceRecord* BuildingManager::FindPieceAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance)
{
    BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            float hitDistance = nearestDistance;
            if (TryGetRayHitDistance(rect, origin, direction, nearestDistance, hitDistance)) {
                nearestDistance = hitDistance;
                nearest = &record;
            }
        }
    }

    return nearest;
}

const BuildingPieceRecord* BuildingManager::FindDestructiblePieceAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float maxLateralDistance) const
{
    (void)maxLateralDistance;

    const BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.isFixedGeometry || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            // ステージ側の固定ジオメトリは、プレイヤーが破壊できるピースから除外する。
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            float hitDistance = nearestDistance;
            if (TryGetRayHitDistance(rect, origin, direction, nearestDistance, hitDistance)) {
                nearestDistance = hitDistance;
                nearest = &record;
            }
        }
    }

    return nearest;
}

bool BuildingManager::FindNearestPieceHitDistance(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float& outDistance,
    float inflate,
    bool forCamera) const
{
    bool found = false;
    float nearestDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // カメラ用: 階段は傾いた箱で正確に交差判定(立方体近似だと登坂中に
        //  カメラが手前へ潰され、段と段の間で不自然に跳ねる)。
        if (forCamera && record.placement.type == BuildingType::Stairs) {
            bool originInside = false;
            float hit = nearestDistance;
            if (RayHitsStairsBox(record.placement, origin, direction, nearestDistance, inflate, originInside, hit)) {
                nearestDistance = hit;
                found = true;
            }
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (CollisionRect rect : rects) {
            if (inflate > 0.0f) {
                rect.halfX += inflate;
                rect.halfY += inflate;
                rect.halfZ += inflate;
            }
            if (forCamera) {
                // origin(= Camera Pivot)が既に内側にある遮蔽は無視する。
                const bool insideX = std::abs(origin.x - rect.center.x) <= rect.halfX;
                const bool insideY = std::abs(origin.y - rect.center.y) <= rect.halfY;
                const bool insideZ = std::abs(origin.z - rect.center.z) <= rect.halfZ;
                if (insideX && insideY && insideZ) {
                    continue;
                }
            }
            float hitDistance = nearestDistance;
            if (TryGetRayHitDistance(rect, origin, direction, nearestDistance, hitDistance)) {
                nearestDistance = hitDistance;
                found = true;
            }
        }
    }

    if (found) {
        outDistance = nearestDistance;
    }
    return found;
}

bool BuildingManager::UpdatePiecePlacement(BuildingPieceComponent* component, const BuildingPiecePlacement& placement)
{
    BuildingPieceRecord* record = FindRecordByComponent(component);
    if (!record) {
        return false;
    }

    record->placement = placement;
    if (record->component) {
        record->component->SetPlacement(placement);
    }
    InvalidateRootCache();
    return true;
}

const BuildingPieceRecord* BuildingManager::FindPieceAtGrid(BuildingType type, const BuildingGridCoord& gridCoord) const
{
    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != type || !(record.placement.gridCoord == gridCoord)) {
            continue;
        }

        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        return &record;
    }

    return nullptr;
}

#pragma endregion

// -----------------------------
//  根本(Root/Support)判定をまとめる。
// -----------------------------
#pragma region 根本判定

bool BuildingManager::IsRootAnchor(const BuildingPiecePlacement& placement) const
{
    switch (m_rootMode) {
    case RootMode::StageGeometryOnly:
        // StageEditer: 編集不可(ステージ形状)ピースだけが地面。
        return !placement.isEditable;
    case RootMode::GroundPlaneAndFixed:
    default:
        return placement.gridCoord.y <= 0 || placement.isFixedGeometry;
    }
}

bool BuildingManager::SupportsWithRects(
    const BuildingPiecePlacement& supporter, const std::vector<CollisionRect>& ra,
    const BuildingPiecePlacement& supportee, const std::vector<CollisionRect>& rb)
{
    if (ra.empty() || rb.empty()) {
        return false;
    }
    if (!AnyBoundsAdjacent(ra, rb)) {
        return false;
    }

    const auto minY = [](const std::vector<CollisionRect>& v) {
        float m = 1.0e30f;
        for (const CollisionRect& r : v) { m = std::min(m, r.center.y - r.halfY); }
        return m;
    };
    const auto maxY = [](const std::vector<CollisionRect>& v) {
        float m = -1.0e30f;
        for (const CollisionRect& r : v) { m = std::max(m, r.center.y + r.halfY); }
        return m;
    };
    const float aMinY = minY(ra);
    const float aMaxY = maxY(ra);
    const float bMinY = minY(rb);
    const float bMaxY = maxY(rb);
    const float bCenterY = (bMinY + bMaxY) * 0.5f;
    const float g = std::max(1.0f, supportee.gridSize);

    // supporter が supportee を「上からぶら下げているだけ」なら支えとみなさない。
    if (aMinY > bCenterY + g * 0.4f) {
        return false;
    }
    // 床/階段は壁を「上辺」から支えない(壁の底辺の高さにある時だけ支える)。
    if (supportee.type == BuildingType::Wall
        && (supporter.type == BuildingType::Floor || supporter.type == BuildingType::Stairs)) {
        if (aMaxY > bMinY + g * 0.3f) {
            return false;
        }
    }
    return true;
}

bool BuildingManager::PieceSupports(const BuildingPiecePlacement& supporter, const BuildingPiecePlacement& supportee)
{
    return SupportsWithRects(supporter, MakeActiveCollisionRects(supporter),
        supportee, MakeActiveCollisionRects(supportee));
}

void BuildingManager::EnsureRootCache() const
{
    if (m_rootCacheValid) {
        return;
    }
    const std::size_t n = m_pieces.size();
    m_rectsCache.clear();
    m_rectsCache.reserve(n);
    for (const BuildingPieceRecord& r : m_pieces) {
        m_rectsCache.push_back(MakeActiveCollisionRects(r.placement));
    }

    auto alive = [](const BuildingPieceRecord& r) {
        return r.gameObject && !r.gameObject->IsDestroyRequested();
    };

    m_rootedCache.assign(n, false);
    std::vector<std::size_t> queue;
    queue.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (alive(m_pieces[i]) && IsRootAnchor(m_pieces[i].placement)) {
            m_rootedCache[i] = true;
            queue.push_back(i);
        }
    }
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        const std::size_t cur = queue[qi];
        for (std::size_t j = 0; j < n; ++j) {
            if (m_rootedCache[j] || !alive(m_pieces[j])) {
                continue;
            }
            if (SupportsWithRects(m_pieces[cur].placement, m_rectsCache[cur],
                    m_pieces[j].placement, m_rectsCache[j])) {
                m_rootedCache[j] = true;
                queue.push_back(j);
            }
        }
    }
    m_rootCacheValid = true;
}

std::vector<bool> BuildingManager::ComputeRootedFlags() const
{
    EnsureRootCache();
    return m_rootedCache;
}

bool BuildingManager::IsGroundOrSupportReachable(const BuildingPiecePlacement& placement) const
{
    if (IsRootAnchor(placement)) {
        return true;
    }
    const std::vector<CollisionRect> candidateBounds = MakeActiveCollisionRects(placement);
    if (candidateBounds.empty()) {
        return false;
    }

    EnsureRootCache();
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (i >= m_rootedCache.size() || !m_rootedCache[i]) {
            continue;
        }
        if (SupportsWithRects(m_pieces[i].placement, m_rectsCache[i], placement, candidateBounds)) {
            return true;
        }
    }
    return false;
}

std::size_t BuildingManager::CollapseUnsupportedPieces()
{
    if (m_pieces.empty()) {
        return 0;
    }

    EnsureRootCache();
    const std::vector<bool> rooted = m_rootedCache;   // erase 前のインデックスで参照する

    std::size_t collapsedCount = 0;
    for (std::size_t i = m_pieces.size(); i-- > 0; ) {
        if ((i < rooted.size() && rooted[i]) || IsRootAnchor(m_pieces[i].placement)) {
            continue;
        }
        // 保険: ステージ形状は絶対に崩壊させない。
        if (!m_pieces[i].placement.isEditable && m_pieces[i].placement.isFixedGeometry) {
            continue;
        }

        if (m_pieces[i].gameObject) {
            m_pieces[i].gameObject->Destroy();
        }
        m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
        ++collapsedCount;
    }

    if (collapsedCount > 0) {
        InvalidateRootCache();
    }
    return collapsedCount;
}

bool BuildingManager::DestroyPieceAtGrid(BuildingType type, const BuildingGridCoord& gridCoord)
{
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (m_pieces[i].placement.type != type || !(m_pieces[i].placement.gridCoord == gridCoord)) {
            continue;
        }

        if (m_pieces[i].gameObject) {
            m_pieces[i].gameObject->Destroy();
        }
        m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
        InvalidateRootCache();
        CollapseUnsupportedPieces();
        return true;
    }

    return false;
}

#pragma endregion

std::size_t BuildingManager::GetPlayerPlacedCount() const
{
    std::size_t count = 0;
    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested() || record.placement.isFixedGeometry) {
            continue;
        }
        ++count;
    }
    return count;
}

// -----------------------------
//  内部判定用の補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

BuildingManager::CollisionRect BuildingManager::MakeCollisionRect(const BuildingPiecePlacement& placement, int cellIndex)
{
    CollisionRect rect;
    rect.center = placement.position;

    float localWidth = placement.size.x;
    float localHeight = placement.size.y;
    if (cellIndex >= 0 && cellIndex < 9) {
        const int row = cellIndex / 3;
        const int column = cellIndex % 3;
        const float cellWidth = std::max(1.0f, placement.size.x / 3.0f);
        const float cellHeight = std::max(1.0f, placement.size.y / 3.0f);
        const float localX = (static_cast<float>(column) - 1.0f) * cellWidth;
        const float localY = (1.0f - static_cast<float>(row)) * cellHeight;
        rect.center += GetWallRight(placement.yawQuarterTurns) * localX;
        rect.center.y += localY;
        localWidth = cellWidth;
        localHeight = cellHeight;
    }

    const bool rotateRightAngle = (std::abs(placement.yawQuarterTurns) % 2) != 0;
    const float width = rotateRightAngle ? placement.size.z : localWidth;
    const float depth = rotateRightAngle ? localWidth : placement.size.z;

    rect.halfX = width * 0.5f;
    rect.halfY = localHeight * 0.5f;
    rect.halfZ = depth * 0.5f;
    return rect;
}

BuildingManager::CollisionRect BuildingManager::MakeFloorCellCollisionRect(const BuildingPiecePlacement& placement, int cellIndex)
{
    CollisionRect rect;
    rect.center = placement.position;

    const int clampedIndex = std::clamp(cellIndex, 0, 3);
    const int row = clampedIndex / 2;
    const int column = clampedIndex % 2;
    const float cellWidth = std::max(1.0f, placement.size.x * 0.5f);
    const float cellDepth = std::max(1.0f, placement.size.z * 0.5f);
    const float localX = (static_cast<float>(column) - 0.5f) * cellWidth;
    const float localZ = (0.5f - static_cast<float>(row)) * cellDepth;

    const Vector3 right = GetWallRight(placement.yawQuarterTurns);
    const Vector3 forward = GetWallForward(placement.yawQuarterTurns);
    rect.center += right * localX;
    rect.center += forward * localZ;

    rect.halfX = (std::abs(right.x) * cellWidth + std::abs(forward.x) * cellDepth) * 0.5f;
    rect.halfY = std::max(1.0f, placement.size.y) * 0.5f;
    rect.halfZ = (std::abs(right.z) * cellWidth + std::abs(forward.z) * cellDepth) * 0.5f;
    return rect;
}

std::vector<BuildingManager::CollisionRect> BuildingManager::MakeActiveCollisionRects(const BuildingPiecePlacement& placement)
{
    std::vector<CollisionRect> rects;

    if (placement.type == BuildingType::Wall) {
        rects.reserve(9);
        for (int cellIndex = 0; cellIndex < 9; ++cellIndex) {
            if (!placement.wallCells[cellIndex]) {
                continue;
            }
            rects.push_back(MakeCollisionRect(placement, cellIndex));
        }
        return rects;
    }

    if (placement.type == BuildingType::Floor) {
        rects.reserve(4);
        for (int cellIndex = 0; cellIndex < 4; ++cellIndex) {
            if (!placement.floorCells[cellIndex]) {
                continue;
            }
            rects.push_back(MakeFloorCellCollisionRect(placement, cellIndex));
        }
        return rects;
    }

    rects.push_back(MakeCollisionRect(placement));
    return rects;
}

bool BuildingManager::IsOverlapping(const CollisionRect& left, const CollisionRect& right)
{
    constexpr float kOverlapMargin = 0.5f;

    return std::abs(left.center.x - right.center.x) < (left.halfX + right.halfX - kOverlapMargin)
        && std::abs(left.center.y - right.center.y) < (left.halfY + right.halfY - kOverlapMargin)
        && std::abs(left.center.z - right.center.z) < (left.halfZ + right.halfZ - kOverlapMargin);
}

bool BuildingManager::AreBoundsAdjacent(const CollisionRect& left, const CollisionRect& right)
{
    // 各軸ごとの隙間(負なら重なっている)を求め、3軸とも許容量以下なら
    // 「面が触れている/わずかに重なっている」とみなして接続扱いにする。
    constexpr float kTouchTolerance = 8.0f;

    const float gapX = std::abs(left.center.x - right.center.x) - (left.halfX + right.halfX);
    const float gapY = std::abs(left.center.y - right.center.y) - (left.halfY + right.halfY);
    const float gapZ = std::abs(left.center.z - right.center.z) - (left.halfZ + right.halfZ);

    return gapX <= kTouchTolerance && gapY <= kTouchTolerance && gapZ <= kTouchTolerance;
}

bool BuildingManager::AnyBoundsAdjacent(const std::vector<CollisionRect>& left, const std::vector<CollisionRect>& right)
{
    for (const CollisionRect& leftRect : left) {
        for (const CollisionRect& rightRect : right) {
            if (AreBoundsAdjacent(leftRect, rightRect)) {
                return true;
            }
        }
    }

    return false;
}

bool BuildingManager::TryGetRayHitDistance(const CollisionRect& rect, const Vector3& origin, const Vector3& direction, float maxDistance, float& outDistance)
{
    const float axesOrigin[3] = { origin.x, origin.y, origin.z };
    const float axesDir[3] = { direction.x, direction.y, direction.z };
    const float axesMin[3] = {
        rect.center.x - rect.halfX,
        rect.center.y - rect.halfY,
        rect.center.z - rect.halfZ,
    };
    const float axesMax[3] = {
        rect.center.x + rect.halfX,
        rect.center.y + rect.halfY,
        rect.center.z + rect.halfZ,
    };

    float tMin = 0.0f;
    float tMax = maxDistance;

    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(axesDir[axis]) < 0.000001f) {
            if (axesOrigin[axis] < axesMin[axis] || axesOrigin[axis] > axesMax[axis]) {
                return false;
            }
            continue;
        }

        float t1 = (axesMin[axis] - axesOrigin[axis]) / axesDir[axis];
        float t2 = (axesMax[axis] - axesOrigin[axis]) / axesDir[axis];
        if (t1 > t2) {
            std::swap(t1, t2);
        }

        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) {
            return false;
        }
    }

    if (tMin < 0.0f || tMin > maxDistance) {
        return false;
    }

    outDistance = tMin;
    return true;
}

// 階段の傾いた箱(45 度ランプ)へのレイ交差。カメラ遮蔽用。
//  outOriginInside: origin が箱の内側なら true(登坂中に踏んでいるランプ等)。
bool BuildingManager::RayHitsStairsBox(
    const BuildingPiecePlacement& placement,
    const Vector3& origin, const Vector3& direction,
    float maxDistance, float inflate,
    bool& outOriginInside, float& outDistance)
{
    outOriginInside = false;

    constexpr float kCos45 = 0.70710678f;
    const Vector3 right = GetWallRight(placement.yawQuarterTurns);
    const Vector3 fwd = GetWallForward(placement.yawQuarterTurns);
    const Vector3 up(0.0f, 1.0f, 0.0f);
    // ローカル軸(ワールド): X=幅 / Z=斜面(奥へ登る) / Y=踏み面の法線。
    const Vector3 axX = right;
    const Vector3 axZ = fwd * kCos45 + up * kCos45;
    const Vector3 axY = fwd * (-kCos45) + up * kCos45;

    const float hx = std::max(1.0f, placement.size.x) * 0.5f + inflate;
    const float hy = std::max(1.0f, placement.size.y) * 0.5f + inflate;
    const float hz = (std::max(1.0f, placement.size.z) / kCos45) * 0.5f + inflate;

    const Vector3 rel = origin - placement.position;
    const float lo[3] = { rel.Dot(axX), rel.Dot(axY), rel.Dot(axZ) };
    const float ld[3] = { direction.Dot(axX), direction.Dot(axY), direction.Dot(axZ) };
    const float h[3] = { hx, hy, hz };

    if (std::abs(lo[0]) <= hx && std::abs(lo[1]) <= hy && std::abs(lo[2]) <= hz) {
        outOriginInside = true;
        return false;
    }

    float tMin = 0.0f;
    float tMax = maxDistance;
    for (int a = 0; a < 3; ++a) {
        if (std::abs(ld[a]) < 0.000001f) {
            if (lo[a] < -h[a] || lo[a] > h[a]) return false;
            continue;
        }
        float t1 = (-h[a] - lo[a]) / ld[a];
        float t2 = (h[a] - lo[a]) / ld[a];
        if (t1 > t2) std::swap(t1, t2);
        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) return false;
    }
    if (tMin < 0.0f || tMin > maxDistance) return false;
    outDistance = tMin;
    return true;
}

Vector3 BuildingManager::GetWallRight(int yawQuarterTurns)
{
    switch ((yawQuarterTurns % 4 + 4) % 4) {
    case 1:
        return Vector3(0.0f, 0.0f, -1.0f);
    case 2:
        return Vector3(-1.0f, 0.0f, 0.0f);
    case 3:
        return Vector3(0.0f, 0.0f, 1.0f);
    default:
        return Vector3(1.0f, 0.0f, 0.0f);
    }
}

Vector3 BuildingManager::GetWallForward(int yawQuarterTurns)
{
    switch ((yawQuarterTurns % 4 + 4) % 4) {
    case 1:
        return Vector3(1.0f, 0.0f, 0.0f);
    case 2:
        return Vector3(0.0f, 0.0f, -1.0f);
    case 3:
        return Vector3(-1.0f, 0.0f, 0.0f);
    default:
        return Vector3(0.0f, 0.0f, 1.0f);
    }
}

// -----------------------------
//  Stairsの斜面上で、指定位置の直下にある支持面のYを求める。
//  GetWallForward(yaw)方向が低い端(-halfSize)から高い端(+halfSize)へ上る向きになる
//  (BuildingPieceComponent側の描画ピッチと対応させているため、向きを変える場合は
//  両方を合わせて直すこと)。
// -----------------------------
bool BuildingManager::TryGetStairsTopY(const BuildingPiecePlacement& placement, const Vector3& position, float radius, float& outTopY)
{
    const float gridSize = std::max(1.0f, placement.gridSize);
    const float halfSize = gridSize * 0.5f;

    const Vector3 toPoint = position - placement.position;
    const float lateral = toPoint.Dot(GetWallRight(placement.yawQuarterTurns));
    const float along = toPoint.Dot(GetWallForward(placement.yawQuarterTurns));

    if (lateral < -halfSize - radius || lateral > halfSize + radius) {
        return false;
    }
    if (along < -halfSize - radius || along > halfSize + radius) {
        return false;
    }

    // BuildingPieceComponent側はピッチ45度で傾けた箱のローカルY=+厚み/2の面を
    // 踏み面(見た目の上面)として描画している。当たり判定側はこれまで箱の中心
    // (ローカルY=0、gridSizeだけで決まる理想対角線)を基準にしていたため、
    // 厚みの半分だけ実際の踏み面より低い位置で足を止めてしまい、下半身が
    // めり込んで見えていた。踏み面は中心よりcos45度*厚み/2だけ高いため、
    // その分をここで足し上げて実際の見た目の上面に合わせる。
    constexpr float kCosPitch45 = 0.70710678118654752440f;
    const float thickness = std::max(1.0f, placement.size.y);
    const float treadRise = thickness * 0.5f * kCosPitch45;

    // 歩行アニメーションは物理位置と独立して動くため、45度斜面を歩く時に
    // 足の踏み込みモーションが踏み面よりわずかに低く沈んで見えることがある。
    // 見た目のめり込みを吸収するため、踏み面の支持高さを少しだけ底上げする
    // (浮きが目立たない範囲の小さな値に留める)。
    constexpr float kStairsFootSinkMargin = 4.0f;

    const float clampedAlong = std::clamp(along, -halfSize, halfSize);
    const float baseY = placement.position.y - halfSize;
    outTopY = baseY + (clampedAlong + halfSize) + treadRise + kStairsFootSinkMargin;
    return true;
}

#pragma endregion

