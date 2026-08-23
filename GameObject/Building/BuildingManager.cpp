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
bool BuildingManager::TryGetFloorSupportTopY(const Vector3& position, float radius, float& outTopY) const
{
    // 横からぶつかった時に上へ引き上げないよう、現在位置よりかなり下の床は無視する。
    constexpr float kStepTolerance = 20.0f;

    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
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

    const float clampedAlong = std::clamp(along, -halfSize, halfSize);
    const float baseY = placement.position.y - halfSize;
    outTopY = baseY + (clampedAlong + halfSize);
    return true;
}

#pragma endregion

