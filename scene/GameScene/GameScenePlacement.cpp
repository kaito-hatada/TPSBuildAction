// -----------------------------
//  建築の設置の新しい置き方(2026-11-24 依頼者「例外を足していくとバグの元。設計を練り直したい」)。
//  docs/第3回審査会/建築の設置_設計.md §3。今はフリービルドだけ(試して、だめならアルゴリズムから直す)。
//   ① 足場   : 立っている面と段。階段の上なら、登る先の辺だけ 1段上。
//   ② 狙う点 P: 画面の照準の線で最初に当たった物(壁・階段の斜面・足元の面・頭上の面)。
//               1マスより遠い時は1マスで止めて、その真下の足元の面の点。
//   ③ マス M  : P の入るマス。今いるマスか前後左右(斜め・2マス先はキャラ→P の向きで多い方へ寄せる)。
//   表        : 当たった物と種類(壁・床・階段)で置く所を決める。
//   ⑤         : 今いるマスに階段を置いたら、真ん中より手前は上に乗る・奥は下に残る。
//   置けるか  : 今のまま(GetPlacementDenyReason)。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

namespace
{
// フリービルドで新しい置き方を使うか(ステージを読み直しても続ける。根元判定の切り替えと同じ扱い)。
bool g_newPlacementInFreeBuild = true;

int FloorDiv(float value, float size)
{
    return static_cast<int>(std::floor(value / size));
}

int SignOf(float value)
{
    return (value > 0.0f) ? 1 : ((value < 0.0f) ? -1 : 0);
}

// 向き(マスの増え方)から壁・階段の yaw。+z=0・+x=1・-z=2・-x=3(GetWallForward と同じ)。
int YawFromStep(int dx, int dz)
{
    if (dz > 0) return 0;
    if (dx > 0) return 1;
    if (dz < 0) return 2;
    return 3;
}
}

bool GameScene::IsNewPlacementActive() const
{
    return g_newPlacementInFreeBuild && IsFreeBuildStage() && !m_isCreateStageMode;
}

void GameScene::SetNewPlacementInFreeBuild(bool on)
{
    g_newPlacementInFreeBuild = on;
}

bool GameScene::GetNewPlacementInFreeBuild()
{
    return g_newPlacementInFreeBuild;
}

// -----------------------------
//  ① 足場。足元の高さ(落ち始め1段以内は直前に立っていた高さ)・段・今いるマス・立っている階段。
// -----------------------------
GameScene::PlacementFooting GameScene::ComputePlacementFooting() const
{
    PlacementFooting footing;
    if (!m_playerObject) {
        return footing;
    }
    constexpr float kLayerEpsilon = 5.0f;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const Vector3 position = m_playerObject->GetTransform().GetPosition();
    float feetY = position.y - kPlayerFootOffset;
    if (m_playerGroundCollisionComponent && !m_playerGroundCollisionComponent->IsGrounded()
        && m_playerGroundCollisionComponent->GetVerticalVelocity() <= 0.0f) {
        const float lastY = m_playerGroundCollisionComponent->GetLastGroundedY();
        if (lastY > feetY && lastY - feetY < rise) {
            feetY = lastY;   // 足場から外れて落ち始めた所(1段以内)は、直前に立っていた面
        }
    }
    footing.surfaceY = feetY;
    footing.layer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kLayerEpsilon) / rise));
    footing.cellX = FloorDiv(position.x, gridSize);
    footing.cellZ = FloorDiv(position.z, gridSize);

    // 立っている階段。斜面の途中なら同じ段、登り切った所(高い端の上)なら1段下の階段。
    if (const BuildingPieceRecord* stairs = m_buildingManager.FindPieceAtGrid(
            BuildingType::Stairs, BuildingGridCoord{ footing.cellX, footing.layer, footing.cellZ })) {
        footing.stairs = stairs;
    }
    else if (const BuildingPieceRecord* below = m_buildingManager.FindPieceAtGrid(
                 BuildingType::Stairs, BuildingGridCoord{ footing.cellX, footing.layer - 1, footing.cellZ })) {
        const float topY = kBuildingGroundY + static_cast<float>(footing.layer) * rise;
        if (feetY - topY < kLayerEpsilon * 2.0f) {
            footing.stairs = below;
            footing.layer -= 1;
        }
    }
    return footing;
}

int GameScene::GetFootingEdgeLayer(const PlacementFooting& footing, int cellX, int cellZ) const
{
    if (!footing.stairs) {
        return footing.layer;
    }
    const Vector3 uphill = BuildingManager::GetWallForward(footing.stairs->placement.yawQuarterTurns);
    const int upX = footing.cellX + static_cast<int>(std::lround(uphill.x));
    const int upZ = footing.cellZ + static_cast<int>(std::lround(uphill.z));
    return (cellX == upX && cellZ == upZ) ? footing.layer + 1 : footing.layer;
}

// -----------------------------
//  ② 狙う点 P と ③ マス M。
//  線は画面の照準そのもの(カメラの位置 → 画面の真ん中)。キャラの横あたりから、キャラから水平に1マスの所まで
//  少しずつ進め、最初に当たった物を P にする。立っている階段の斜面は「足元の面」として扱う(足元の高さの平らな面)。
// -----------------------------
GameScene::PlacementAim GameScene::ComputePlacementAim(const PlacementFooting& footing, bool useUpperPlane) const
{
    PlacementAim aim;
    if (!m_playerObject) {
        return aim;
    }
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const Vector3 player = m_playerObject->GetTransform().GetPosition();
    const Vector3 origin = CameraManager::GetActiveCameraPosition();
    const Vector3 direction = CalculateCursorAimDirection();
    const float reach = gridSize;
    const float horizontal = std::sqrt(direction.x * direction.x + direction.z * direction.z);

    // 始める所: カメラからキャラの手前(体の太さの分)まで、水平に進んだ所。
    float startT = 0.0f;
    if (horizontal > 0.001f) {
        const float toPlayer = std::sqrt((player.x - origin.x) * (player.x - origin.x) + (player.z - origin.z) * (player.z - origin.z));
        startT = std::max(0.0f, (toPlayer - GetPlayerBodyRadius()) / horizontal);
    }
    // 終わる所: 水平にキャラから1マスより先へ出たら止める。真上・真下を向いている時の上限も置く。
    const float maxT = startT + gridSize * 4.0f;

    // 壁(編集で開けた穴は素通り)。
    float wallHitT = -1.0f;
    float wallDistance = 0.0f;
    const BuildingPieceRecord* wall = m_buildingManager.FindWallAlongRay(origin + direction * startT, direction, maxT - startT, wallDistance);
    if (wall) {
        wallHitT = startT + wallDistance;
    }

    // 周りの階段(立っている階段は除く)。今いるマスの周り 3×3・足場の段の上下1段。
    std::vector<const BuildingPieceRecord*> nearbyStairs;
    for (int dz = -1; dz <= 1; ++dz) {
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                const BuildingPieceRecord* stairs = m_buildingManager.FindPieceAtGrid(
                    BuildingType::Stairs, BuildingGridCoord{ footing.cellX + dx, footing.layer + dy, footing.cellZ + dz });
                if (stairs && stairs != footing.stairs) {
                    nearbyStairs.push_back(stairs);
                }
            }
        }
    }
    const auto stairsSurfaceY = [&](const BuildingPiecePlacement& stairs, const Vector3& point, bool& inside) {
        const int cx = FloorDiv(point.x, gridSize);
        const int cz = FloorDiv(point.z, gridSize);
        inside = (cx == stairs.gridCoord.x && cz == stairs.gridCoord.z);
        const Vector3 uphill = BuildingManager::GetWallForward(stairs.yawQuarterTurns);
        const Vector3 center((static_cast<float>(stairs.gridCoord.x) + 0.5f) * gridSize, 0.0f, (static_cast<float>(stairs.gridCoord.z) + 0.5f) * gridSize);
        const float along = (point.x - center.x) * uphill.x + (point.z - center.z) * uphill.z;   // -g/2 〜 +g/2
        const float t = std::clamp(along / gridSize + 0.5f, 0.0f, 1.0f);
        return kBuildingGroundY + (static_cast<float>(stairs.gridCoord.y) + t) * rise;
    };

    const float footY = footing.surfaceY;
    const float upperY = footing.surfaceY + rise;
    const float step = std::max(1.0f, gridSize / 60.0f);
    Vector3 lastInReach = Vector3(player.x, footY, player.z);
    bool found = false;
    for (float t = startT; t <= maxT; t += step) {
        const Vector3 q = origin + direction * t;
        const float dxp = q.x - player.x;
        const float dzp = q.z - player.z;
        if (dxp * dxp + dzp * dzp > reach * reach) {
            break;   // 1マスより先
        }
        if (wallHitT >= 0.0f && t >= wallHitT) {
            aim.kind = PlacementHitKind::Wall;
            aim.piece = wall;
            aim.point = origin + direction * wallHitT;
            const float bottom = kBuildingGroundY + static_cast<float>(wall->placement.gridCoord.y) * wall->placement.Rise();
            aim.upperHalf = aim.point.y > bottom + wall->placement.Rise() * 0.5f;
            found = true;
            break;
        }
        for (const BuildingPieceRecord* stairs : nearbyStairs) {
            bool inside = false;
            const float surface = stairsSurfaceY(stairs->placement, q, inside);
            const float bottom = kBuildingGroundY + static_cast<float>(stairs->placement.gridCoord.y) * rise;
            if (inside && q.y <= surface && q.y >= bottom - 1.0f) {
                aim.kind = PlacementHitKind::Stairs;
                aim.piece = stairs;
                aim.point = q;
                found = true;
                break;
            }
        }
        if (found) {
            break;
        }
        if (direction.y < 0.0f && q.y <= footY) {
            aim.kind = PlacementHitKind::FootPlane;
            const float exactT = (footY - origin.y) / direction.y;
            aim.point = origin + direction * std::max(startT, exactT);
            aim.point.y = footY;
            found = true;
            break;
        }
        if (useUpperPlane && direction.y > 0.0f && q.y >= upperY) {
            aim.kind = PlacementHitKind::UpperPlane;
            aim.point = q;
            aim.point.y = upperY;
            found = true;
            break;
        }
        lastInReach = q;
    }
    if (!found) {
        // 1マスで止めて、その真下の足元の面(水平に見ている・見上げて何にも当たらない時も)。
        aim.kind = PlacementHitKind::Reach;
        Vector3 flat(direction.x, 0.0f, direction.z);
        if (flat.LengthSquared() < 0.000001f) {
            flat = CalculateCameraForward();
        }
        flat.Normalize();
        aim.point = Vector3(player.x + flat.x * reach, footY, player.z + flat.z * reach);
        (void)lastInReach;
    }

    // ③ M。壁に当たった時は、壁の手前(キャラの側)のマス。
    Vector3 cellPoint = aim.point;
    if (aim.kind == PlacementHitKind::Wall && horizontal > 0.001f) {
        cellPoint = aim.point - Vector3(direction.x, 0.0f, direction.z) * (2.0f / horizontal);
    }
    int dx = FloorDiv(cellPoint.x, gridSize) - footing.cellX;
    int dz = FloorDiv(cellPoint.z, gridSize) - footing.cellZ;
    if (std::abs(dx) + std::abs(dz) > 1) {
        const float vx = cellPoint.x - player.x;
        const float vz = cellPoint.z - player.z;
        if (std::abs(vx) >= std::abs(vz)) { dx = SignOf(vx); dz = 0; }
        else { dz = SignOf(vz); dx = 0; }
    }
    aim.cellX = footing.cellX + dx;
    aim.cellZ = footing.cellZ + dz;
    return aim;
}

// -----------------------------
//  当たった物と種類の表で、置く所を決める(設計 §3 の表)。
// -----------------------------
bool GameScene::TryCreateNewPlacement(BuildingType type, BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const Vector3 player = m_playerObject->GetTransform().GetPosition();
    const PlacementFooting footing = ComputePlacementFooting();
    const PlacementAim aim = ComputePlacementAim(footing, type == BuildingType::Floor);
    const bool isGrounded = !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded();
    const bool ownCell = (aim.cellX == footing.cellX && aim.cellZ == footing.cellZ);
    // 壁越しはグリッドで決める: 今いるマスと隣のマスの間の辺に、その段の高さで壁があるか(肩の高さは使わない)。
    // 編集で開けた穴は素通りする(FindWallAlongRay と同じ)。
    const auto blockedTo = [&](int cellX, int cellZ, int layer) {
        if (cellX == footing.cellX && cellZ == footing.cellZ) {
            return false;
        }
        const float y = kBuildingGroundY + (static_cast<float>(layer) + 0.5f) * rise;
        const Vector3 from(player.x, y, player.z);
        Vector3 to((static_cast<float>(cellX) + 0.5f) * gridSize - player.x, 0.0f, (static_cast<float>(cellZ) + 0.5f) * gridSize - player.z);
        const float length = to.Length();
        if (length < 0.001f) {
            return false;
        }
        to.Normalize();
        float distance = 0.0f;
        return m_buildingManager.FindWallAlongRay(from, to, length, distance) != nullptr;
    };
    // 隣のマスか今いるマスか(斜め・2マス先は届かない)。
    const auto withinOne = [&](int cellX, int cellZ) {
        return std::abs(cellX - footing.cellX) + std::abs(cellZ - footing.cellZ) <= 1;
    };
    const bool onPlane = (aim.kind == PlacementHitKind::FootPlane || aim.kind == PlacementHitKind::Reach);

    const auto applyWallMode = [&](BuildingPiecePlacement& placement) {
        placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
        placement.isFixedGeometry = false;
    };
    const auto supported = [&](BuildingPiecePlacement placement) {
        placement.isFixedGeometry = false;
        return m_buildingManager.IsGroundOrSupportReachable(placement);
    };

    // 端のすぐ先の下を見下ろす(今の「端で見下ろすと1段下」をそのまま表の1行に入れる)。
    int beyondX = 0, beyondZ = 0, edgeLayer = 0, edgeYaw = 0;
    const bool edgeLookDown = onPlane && TryGetEdgeLookDown(beyondX, beyondZ, edgeLayer, edgeYaw);

    // ---------------- 壁 ----------------
    if (type == BuildingType::Wall) {
        if (aim.kind == PlacementHitKind::Wall && aim.piece) {
            // 壁の上半分 → その壁の上に積む(支えがあり、足場の1段上まで)。下半分 → その壁(埋まっているので赤)。
            BuildingGridCoord coord = aim.piece->placement.gridCoord;
            const int yaw = aim.piece->placement.yawQuarterTurns;
            if (aim.upperHalf && coord.y + 1 <= footing.layer + 1) {
                BuildingPiecePlacement stacked = CreateWallPlacementAtGrid(BuildingGridCoord{ coord.x, coord.y + 1, coord.z }, yaw);
                applyWallMode(stacked);
                if (supported(stacked)) {
                    outPlacement = stacked;
                    return true;
                }
            }
            outPlacement = CreateWallPlacementAtGrid(coord, yaw);
            applyWallMode(outPlacement);
            return true;
        }

        // 辺: キャラ → P の線が、今いるマスのどの辺を越えるか(P がキャラのすぐ近くなら見ている向き)。
        Vector3 toward(aim.point.x - player.x, 0.0f, aim.point.z - player.z);
        if (toward.LengthSquared() < (gridSize * 0.25f) * (gridSize * 0.25f)) {
            toward = CalculateCameraForward();
        }
        const float cellMinX = static_cast<float>(footing.cellX) * gridSize;
        const float cellMinZ = static_cast<float>(footing.cellZ) * gridSize;
        const float exitX = (std::abs(toward.x) < 0.0001f) ? 1.0e9f
            : ((toward.x > 0.0f ? cellMinX + gridSize - player.x : player.x - cellMinX) / std::abs(toward.x));
        const float exitZ = (std::abs(toward.z) < 0.0001f) ? 1.0e9f
            : ((toward.z > 0.0f ? cellMinZ + gridSize - player.z : player.z - cellMinZ) / std::abs(toward.z));
        int stepX = 0, stepZ = 0;
        if (exitX < exitZ) { stepX = SignOf(toward.x); }
        else { stepZ = SignOf(toward.z); }
        const int yaw = YawFromStep(stepX, stepZ);
        BuildingGridCoord coord{ footing.cellX, 0, footing.cellZ };
        if (stepZ > 0) coord.z = footing.cellZ + 1;
        if (stepX > 0) coord.x = footing.cellX + 1;

        // 段: その辺の面と照準が交わる高さ(足場の、その辺の側の段から1段上まで)。
        const int baseLayer = GetFootingEdgeLayer(footing, footing.cellX + stepX, footing.cellZ + stepZ);
        int layer = baseLayer;
        const Vector3 origin = CameraManager::GetActiveCameraPosition();
        const Vector3 direction = CalculateCursorAimDirection();
        const bool alongX = (stepX != 0);
        const float planeCoord = alongX ? static_cast<float>(coord.x) * gridSize : static_cast<float>(coord.z) * gridSize;
        const float axisOrigin = alongX ? origin.x : origin.z;
        const float axisDirection = alongX ? direction.x : direction.z;
        if (std::abs(axisDirection) > 0.0001f) {
            const float t = (planeCoord - axisOrigin) / axisDirection;
            if (t > 0.0f) {
                layer = static_cast<int>(std::floor((origin.y + direction.y * t - kBuildingGroundY) / rise));
            }
        }
        layer = std::clamp(layer, baseLayer, baseLayer + 1);
        coord.y = layer;
        if (isGrounded && coord.y > baseLayer) {
            BuildingPiecePlacement upper = CreateWallPlacementAtGrid(coord, yaw);
            applyWallMode(upper);
            if (!supported(upper)) {
                coord.y = baseLayer;
            }
        }
        // ジャンプ中は、その列に壁があればその上に積む(今と同じ)。
        if (!isGrounded) {
            if (const BuildingPieceRecord* topWall = m_buildingManager.FindHighestWallAtColumn(coord.x, coord.z, yaw)) {
                const int stackedLayer = topWall->placement.gridCoord.y + 1;
                if (stackedLayer > coord.y && stackedLayer <= baseLayer + 1) {
                    coord.y = stackedLayer;
                }
            }
        }
        // 端で見下ろす → ぶら下がる壁(支えがある時だけ)。
        if (edgeLookDown && coord.y == footing.layer && edgeLayer == footing.layer && (edgeYaw % 2) == (yaw % 2)) {
            BuildingPiecePlacement hanging = CreateWallPlacementAtGrid(BuildingGridCoord{ coord.x, coord.y - 1, coord.z }, yaw);
            applyWallMode(hanging);
            if (supported(hanging)) {
                outPlacement = hanging;
                return true;
            }
        }
        outPlacement = CreateWallPlacementAtGrid(coord, yaw);
        applyWallMode(outPlacement);
        return true;
    }

    // ---------------- 床 ----------------
    if (type == BuildingType::Floor) {
        BuildingGridCoord coord{ aim.cellX, footing.layer, aim.cellZ };
        switch (aim.kind) {
        case PlacementHitKind::Wall:
            coord.y = aim.piece->placement.gridCoord.y + (aim.upperHalf ? 1 : 0);   // 壁の上の辺／下の辺
            break;
        case PlacementHitKind::Stairs:
            coord = aim.piece->placement.gridCoord;
            coord.y += 1;                                                          // その階段の上の段
            break;
        case PlacementHitKind::UpperPlane:
            coord.y = static_cast<int>(std::floor((aim.point.y - kBuildingGroundY + 5.0f) / rise));   // 頭上の段
            break;
        default:
            coord.y = GetFootingEdgeLayer(footing, aim.cellX, aim.cellZ);
            break;
        }
        // 壁越しなら今いるマス(足場の段。頭上の面なら頭上の段のまま)。
        if ((onPlane || aim.kind == PlacementHitKind::UpperPlane) && blockedTo(coord.x, coord.z, coord.y)) {
            coord.x = footing.cellX;
            coord.z = footing.cellZ;
            if (onPlane) {
                coord.y = footing.layer;
            }
        }
        BuildingPiecePlacement floor = CreateFloorOrStairsPlacementAtGrid(BuildingType::Floor, coord, 0);
        // 端で見下ろす → 同じ段に支えが無く、1段下に支えがある時だけ1段下。
        if (edgeLookDown && !supported(floor)) {
            BuildingPiecePlacement lower = CreateFloorOrStairsPlacementAtGrid(
                BuildingType::Floor, BuildingGridCoord{ beyondX, edgeLayer - 1, beyondZ }, 0);
            if (supported(lower)) {
                floor = lower;
            }
        }
        floor.isFixedGeometry = false;
        outPlacement = floor;
        return true;
    }

    // ---------------- 階段 ----------------
    int yaw = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    BuildingGridCoord coord{ aim.cellX, GetFootingEdgeLayer(footing, aim.cellX, aim.cellZ), aim.cellZ };
    switch (aim.kind) {
    case PlacementHitKind::Wall:
        if (aim.upperHalf) {
            // 壁の上半分 → 壁の手前のマスに、壁へ登る向きで、高い端が壁の上の辺に付く段(壁に付く)。
            const BuildingPiecePlacement& w = aim.piece->placement;
            const bool alongX = (std::abs(w.yawQuarterTurns) % 2) != 0;   // 壁の面が X の線上
            const float line = alongX ? w.position.x : w.position.z;
            const float playerAxis = alongX ? player.x : player.z;
            const int toward = (line >= playerAxis) ? 1 : -1;
            yaw = alongX ? YawFromStep(toward, 0) : YawFromStep(0, toward);
            coord.y = w.gridCoord.y;
        }
        break;
    case PlacementHitKind::Stairs: {
        // ほかの階段の斜面 → その高い端の先に続ける(今いるマスか隣のマスの時だけ。遠ければ狙ったマスのまま = 埋まっていて赤)。
        const BuildingPiecePlacement& s = aim.piece->placement;
        const Vector3 uphill = BuildingManager::GetWallForward(s.yawQuarterTurns);
        const BuildingGridCoord next{ s.gridCoord.x + static_cast<int>(std::lround(uphill.x)), s.gridCoord.y + 1,
                                      s.gridCoord.z + static_cast<int>(std::lround(uphill.z)) };
        if (withinOne(next.x, next.z)) {
            coord = next;
            yaw = s.yawQuarterTurns;
        }
        break;
    }
    default:
        break;
    }
    // 壁越しなら今いるマス(足場の段)。
    if (aim.kind != PlacementHitKind::Wall && blockedTo(coord.x, coord.z, coord.y)) {
        coord = BuildingGridCoord{ footing.cellX, footing.layer, footing.cellZ };
    }
    // 今いるマス(足元)は足場の段。ジャンプ中に足元へ置くのもこれ(⑤ で上に乗る)。
    if (ownCell && aim.kind != PlacementHitKind::Stairs && aim.kind != PlacementHitKind::Wall) {
        coord.y = footing.layer;
    }
    BuildingPiecePlacement stairs = CreateFloorOrStairsPlacementAtGrid(BuildingType::Stairs, coord, yaw);
    // 端で見下ろす → 端から下へ降りる階段(高い端が足場の端に付く向き)。
    if (edgeLookDown) {
        BuildingPiecePlacement down = CreateFloorOrStairsPlacementAtGrid(
            BuildingType::Stairs, BuildingGridCoord{ beyondX, edgeLayer - 1, beyondZ }, (edgeYaw + 2) % 4);
        if (supported(down)) {
            stairs = down;
        }
    }
    stairs.isFixedGeometry = false;
    outPlacement = stairs;
    return true;
}

// -----------------------------
//  ⑤ 今いるマスに階段を置いた時のキャラ(置いた瞬間に1回だけ)。
//  登る向きで見て、マスの真ん中より手前(低い側)なら斜面の上に乗せる。奥(高い側)なら下に残し、
//  斜面の裏が頭に掛かる所では、頭が当たらない所まで高い側へ押す(押しきれない時は上に乗せる)。
//  足元がもう斜面より上(ジャンプ中)なら何もしない(そのまま落ちて乗る)。
// -----------------------------
void GameScene::ApplyOwnCellStairsToPlayer(const BuildingPiecePlacement& stairs)
{
    if (!m_playerObject || stairs.type != BuildingType::Stairs) {
        return;
    }
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, stairs.Rise());
    Vector3 position = m_playerObject->GetTransform().GetPosition();
    if (FloorDiv(position.x, gridSize) != stairs.gridCoord.x || FloorDiv(position.z, gridSize) != stairs.gridCoord.z) {
        return;
    }
    const Vector3 uphill = BuildingManager::GetWallForward(stairs.yawQuarterTurns);
    const Vector3 center((static_cast<float>(stairs.gridCoord.x) + 0.5f) * gridSize, 0.0f, (static_cast<float>(stairs.gridCoord.z) + 0.5f) * gridSize);
    const float along = (position.x - center.x) * uphill.x + (position.z - center.z) * uphill.z;
    const float t = std::clamp(along / gridSize + 0.5f, 0.0f, 1.0f);   // 0 = 低い端、1 = 高い端
    const float baseY = kBuildingGroundY + static_cast<float>(stairs.gridCoord.y) * rise;
    const float feetY = position.y - kPlayerFootOffset;
    const PlayerBodyShape& shape = m_buildingManager.GetPlayerBodyShape();

    // 斜面の上の高さ(体の円の分だけ高い側で見る = 足が斜面に埋まらない)。
    const float bodyT = std::clamp(t + shape.BodyRadius() / gridSize, 0.0f, 1.0f);
    const float topY = baseY + bodyT * rise;
    if (feetY >= baseY + t * rise - 1.0f) {
        return;   // もう斜面より上
    }

    bool putOnTop = (t < 0.5f);
    float newAlong = along;
    if (!putOnTop) {
        // 斜面の裏の高さ = 斜面 - 板の厚み(縦の分)。頭の円の手前の端で、頭の上より上になる所まで押す。
        const float slabVertical = stairs.wallThickness * std::sqrt(1.0f + (rise / gridSize) * (rise / gridSize));
        const float neededT = (feetY + shape.headTop + slabVertical - baseY) / rise + shape.headRadius / gridSize;
        const float maxT = 1.0f - shape.BodyRadius() / gridSize;
        if (t < neededT) {
            if (neededT <= maxT) {
                newAlong = (neededT - 0.5f) * gridSize + 0.5f;   // 0.5 は境目ちょうどにしない余裕
            }
            else {
                putOnTop = true;   // 下に入れる所が無い
            }
        }
    }

    if (putOnTop) {
        position.y = topY + kPlayerFootOffset + 0.5f;
        if (m_playerGroundCollisionComponent) {
            m_playerGroundCollisionComponent->ResetVerticalVelocity();
            m_playerGroundCollisionComponent->SetLastGroundedY(position.y);
        }
    }
    else {
        position.x += uphill.x * (newAlong - along);
        position.z += uphill.z * (newAlong - along);
    }
    m_playerObject->GetTransform().SetPosition(position);
    if (m_playerBuildingCollisionComponent) {
        m_playerBuildingCollisionComponent->ForgetPreviousPosition();
    }
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本: PLACE_RULE new|legacy … フリービルドの置き方を選ぶ(初めは new)。
// -----------------------------
bool GameScene::ExecuteDebugScriptPlacementCommand(const std::string& command, std::istringstream& args)
{
    if (command != "PLACE_RULE") {
        return false;
    }
    std::string value;
    args >> value;
    SetNewPlacementInFreeBuild(value != "legacy");
    RefreshWallPreview();
    m_debugScriptStatus = command + ": OK";
    return true;
}
#endif // GAME_ENABLE_DEBUG_UI
