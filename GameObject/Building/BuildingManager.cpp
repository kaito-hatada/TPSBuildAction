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

        if (record.placement.type == placement.type && record.placement.gridCoord == placement.gridCoord) {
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
            const float halfX = record.placement.size.x * 0.5f;
            const float halfZ = record.placement.size.z * 0.5f;
            const float halfY = record.placement.size.y * 0.5f;

            if (position.x < record.placement.position.x - halfX - radius
                || position.x > record.placement.position.x + halfX + radius
                || position.z < record.placement.position.z - halfZ - radius
                || position.z > record.placement.position.z + halfZ + radius) {
                continue;
            }

            topY = record.placement.position.y + halfY;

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

const BuildingPieceRecord* BuildingManager::FindDestructiblePieceAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float maxLateralDistance) const
{
    const BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.isFixedGeometry || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            // ステージ側の固定ジオメトリは、プレイヤーが破壊できるピースから除外する。
            continue;
        }

        const Vector3 toPiece = record.placement.position - origin;
        const float forwardDistance = toPiece.Dot(direction);
        if (forwardDistance <= 0.0f || forwardDistance > maxDistance) {
            continue;
        }

        const Vector3 closestPoint = direction * forwardDistance;
        const Vector3 lateral = toPiece - closestPoint;

        // ピースの対角半径分だけ許容範囲を広げ、正面付近のものを狙えるようにする。
        const float pieceRadius = std::max({ record.placement.size.x, record.placement.size.y, record.placement.size.z }) * 0.5f;
        const float allowedLateral = maxLateralDistance + pieceRadius;
        if (lateral.LengthSquared() > allowedLateral * allowedLateral) {
            continue;
        }

        if (forwardDistance < nearestDistance) {
            nearestDistance = forwardDistance;
            nearest = &record;
        }
    }

    return nearest;
}

bool BuildingManager::FindNearestWallHitDistance(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float& outDistance) const
{
    bool found = false;
    float nearestDistance = maxDistance;

    const float axesOrigin[3] = { origin.x, origin.y, origin.z };
    const float axesDir[3] = { direction.x, direction.y, direction.z };

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // Wallのyawは90度単位のみのため、回転後もワールド軸並行AABBのまま扱える。
        const bool rotateRightAngle = (std::abs(record.placement.yawQuarterTurns) % 2) != 0;
        const float halfX = (rotateRightAngle ? record.placement.size.z : record.placement.size.x) * 0.5f;
        const float halfY = record.placement.size.y * 0.5f;
        const float halfZ = (rotateRightAngle ? record.placement.size.x : record.placement.size.z) * 0.5f;

        const float axesMin[3] = {
            record.placement.position.x - halfX,
            record.placement.position.y - halfY,
            record.placement.position.z - halfZ,
        };
        const float axesMax[3] = {
            record.placement.position.x + halfX,
            record.placement.position.y + halfY,
            record.placement.position.z + halfZ,
        };

        float tMin = 0.0f;
        float tMax = nearestDistance;
        bool hit = true;

        for (int axis = 0; axis < 3 && hit; ++axis) {
            if (std::abs(axesDir[axis]) < 0.000001f) {
                if (axesOrigin[axis] < axesMin[axis] || axesOrigin[axis] > axesMax[axis]) {
                    hit = false;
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
                hit = false;
            }
        }

        if (hit && tMin >= 0.0f && tMin < nearestDistance) {
            nearestDistance = tMin;
            found = true;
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
    return true;
}

#pragma endregion

// -----------------------------
//  根本(Root/Support)判定をまとめる。
// -----------------------------
#pragma region 根本判定

bool BuildingManager::IsGroundOrSupportReachable(const BuildingPiecePlacement& placement) const
{
    if (placement.gridCoord.y <= 0) {
        // グリッド層0(地面境界)は地面へ直接接続できるとみなす。
        return true;
    }

    const CollisionRect candidateBounds = MakeCollisionRect(placement);
    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // 既存ピースは(isFixedGeometryな固定ジオメトリを含めて)全て「地面まで
        // 接続済み」という不変条件を前提にしているため、隣接していれば接続可能。
        const CollisionRect existingBounds = MakeCollisionRect(record.placement);
        if (AreBoundsAdjacent(candidateBounds, existingBounds)) {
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

    std::vector<CollisionRect> bounds;
    bounds.reserve(m_pieces.size());
    for (const BuildingPieceRecord& record : m_pieces) {
        bounds.push_back(MakeCollisionRect(record.placement));
    }

    // isFixedGeometry(CreateStageのステージ用ピース)は常に「地面扱い」として
    // 崩壊対象から除外し、他のピースの接続先としてだけ使う。
    std::vector<bool> reachable(m_pieces.size(), false);
    std::vector<std::size_t> queue;
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (m_pieces[i].placement.gridCoord.y <= 0 || m_pieces[i].placement.isFixedGeometry) {
            reachable[i] = true;
            queue.push_back(i);
        }
    }

    for (std::size_t queueIndex = 0; queueIndex < queue.size(); ++queueIndex) {
        const std::size_t current = queue[queueIndex];
        for (std::size_t j = 0; j < m_pieces.size(); ++j) {
            if (reachable[j]) {
                continue;
            }
            if (AreBoundsAdjacent(bounds[current], bounds[j])) {
                reachable[j] = true;
                queue.push_back(j);
            }
        }
    }

    std::size_t collapsedCount = 0;
    for (std::size_t i = m_pieces.size(); i-- > 0; ) {
        if (reachable[i] || m_pieces[i].placement.isFixedGeometry) {
            continue;
        }

        if (m_pieces[i].gameObject) {
            m_pieces[i].gameObject->Destroy();
        }
        m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
        ++collapsedCount;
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
        CollapseUnsupportedPieces();
        return true;
    }

    return false;
}

#pragma endregion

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

