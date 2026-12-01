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
// 「上端あたり」の幅(斜面・壁の高さに対する割合)。
float g_placementTopBand = 1.0f / 6.0f;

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

float GameScene::GetPlacementTopBand()
{
    return g_placementTopBand;
}

void GameScene::SetPlacementTopBand(float band)
{
    g_placementTopBand = std::clamp(band, 0.02f, 0.49f);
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
    // 同じマス・足元の段に床がある時は、その床に立っている(下の階段の高い端と同じ高さでも、床を足場にする。
    //  2026-12-01 依頼者「階段の上に床がある時、床をすり抜けて階段の所にプレビューが出る」。下の階段を足場と思い込み、
    //  今いるマスの階段を下の階段の段(埋まっている所)に出していた)。
    else if (m_buildingManager.FindPieceAtGrid(BuildingType::Floor, BuildingGridCoord{ footing.cellX, footing.layer, footing.cellZ })) {
        // 床が足場。footing.stairs は無し・段はそのまま。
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
    // 階段の上では、登る先の列(真っすぐ先と、その右・左の斜めのマス)だけ1段上。横・後ろは同じ段。
    const Vector3 uphill = BuildingManager::GetWallForward(footing.stairs->placement.yawQuarterTurns);
    const int along = (cellX - footing.cellX) * static_cast<int>(std::lround(uphill.x))
        + (cellZ - footing.cellZ) * static_cast<int>(std::lround(uphill.z));
    return (along > 0) ? footing.layer + 1 : footing.layer;
}

float GameScene::GetStairsSlopeT(const BuildingPiecePlacement& stairs, const Vector3& point) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const Vector3 uphill = BuildingManager::GetWallForward(stairs.yawQuarterTurns);
    const Vector3 center((static_cast<float>(stairs.gridCoord.x) + 0.5f) * gridSize, 0.0f, (static_cast<float>(stairs.gridCoord.z) + 0.5f) * gridSize);
    const float along = (point.x - center.x) * uphill.x + (point.z - center.z) * uphill.z;   // -g/2 〜 +g/2
    return std::clamp(along / gridSize + 0.5f, 0.0f, 1.0f);
}

// -----------------------------
//  ② 狙う点 P と ③ マス M。
//  線は画面の照準そのもの(カメラの位置 → 画面の真ん中)。キャラの横あたりから、キャラから水平に1マスの所まで
//  少しずつ進め、最初に当たった物を P にする。
//   ・壁の面(編集で開けた穴は素通り)。上半分か・上端あたりか。
//   ・壁の上を越えた(壁の上端から1段の高さまでの空を通った)時も「壁の上」(指摘4)。
//   ・階段の斜面(includeStairs の時。立っている階段も含む。指摘1)。登る向きでどこか(0〜1)。
//   ・足元の高さの平らな面・頭上の面(useUpperPlane の時だけ)。
//  M は P の入るマス。斜めのマスもそのまま(指摘2・案A)。壁の面・壁の上の時は壁の手前のマス。
// -----------------------------
GameScene::PlacementAim GameScene::ComputePlacementAim(const PlacementFooting& footing, bool includeStairs, bool useUpperPlane) const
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
    const float topBand = GetPlacementTopBand();

    // 始める所: カメラからキャラの手前(体の太さの分)まで、水平に進んだ所。
    float startT = 0.0f;
    if (horizontal > 0.001f) {
        const float toPlayer = std::sqrt((player.x - origin.x) * (player.x - origin.x) + (player.z - origin.z) * (player.z - origin.z));
        startT = std::max(0.0f, (toPlayer - GetPlayerBodyRadius()) / horizontal);
    }
    const float maxT = startT + gridSize * 4.0f;

    // 壁の面。
    float wallHitT = -1.0f;
    float wallDistance = 0.0f;
    const BuildingPieceRecord* wall = m_buildingManager.FindWallAlongRay(origin + direction * startT, direction, maxT - startT, wallDistance);
    if (wall) {
        wallHitT = startT + wallDistance;
    }

    // 周りの階段。今いるマスの周り 3×3・足場の段の上下1段。
    std::vector<const BuildingPieceRecord*> nearbyStairs;
    if (includeStairs) {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dy = -1; dy <= 1; ++dy) {
                    const BuildingPieceRecord* stairs = m_buildingManager.FindPieceAtGrid(
                        BuildingType::Stairs, BuildingGridCoord{ footing.cellX + dx, footing.layer + dy, footing.cellZ + dz });
                    if (stairs) {
                        nearbyStairs.push_back(stairs);
                    }
                }
            }
        }
    }

    const float footY = footing.surfaceY;
    const float upperY = footing.surfaceY + rise;
    const float step = std::max(1.0f, gridSize / 60.0f);
    bool found = false;
    Vector3 previous = origin + direction * startT;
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
            const float top = bottom + wall->placement.Rise();
            aim.upperHalf = aim.point.y > bottom + wall->placement.Rise() * 0.5f;
            aim.wallTopBand = aim.point.y > top - wall->placement.Rise() * topBand;
            found = true;
            break;
        }
        // 壁の上を越えたか(壁はグリッドの線の上にあるので、線をまたいだ所だけ真下を調べる)。
        const bool crossX = FloorDiv(q.x, gridSize) != FloorDiv(previous.x, gridSize);
        const bool crossZ = FloorDiv(q.z, gridSize) != FloorDiv(previous.z, gridSize);
        if (crossX || crossZ) {
            // 壁の厚みは線のどちら側にもあり得るので、線をまたいだ前後の点と、その間の点で真下を調べる。
            const Vector3 down(0.0f, -1.0f, 0.0f);
            const Vector3 middle = (q + previous) * 0.5f;
            const Vector3 probes[3] = { previous, middle, q };
            const BuildingPieceRecord* below = nullptr;
            for (const Vector3& probe : probes) {
                float downDistance = 0.0f;
                below = m_buildingManager.FindWallAlongRay(probe, down, rise + 1.0f, downDistance);
                if (below) {
                    break;
                }
            }
            if (below) {
                const float top = kBuildingGroundY + static_cast<float>(below->placement.gridCoord.y + 1) * below->placement.Rise();
                if (top > footY + 5.0f && q.y >= top - 1.0f) {
                    aim.kind = PlacementHitKind::Wall;
                    aim.piece = below;
                    aim.point = Vector3(q.x, top, q.z);
                    aim.upperHalf = true;
                    aim.wallTopBand = true;
                    aim.overWallTop = true;
                    found = true;
                    break;
                }
            }
        }
        for (const BuildingPieceRecord* stairs : nearbyStairs) {
            const BuildingPiecePlacement& s = stairs->placement;
            if (FloorDiv(q.x, gridSize) != s.gridCoord.x || FloorDiv(q.z, gridSize) != s.gridCoord.z) {
                continue;
            }
            const float slopeT = GetStairsSlopeT(s, q);
            const float bottom = kBuildingGroundY + static_cast<float>(s.gridCoord.y) * rise;
            const float surface = bottom + slopeT * rise;
            if (q.y <= surface && q.y >= bottom - 1.0f) {
                aim.kind = PlacementHitKind::Stairs;
                aim.piece = stairs;
                aim.point = q;
                aim.slopeT = slopeT;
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
        previous = q;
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
    }

    // ③ M。壁の面・壁の上の時は、壁の手前(キャラの側)のマス。斜めのマスもそのまま(案A)。
    Vector3 cellPoint = aim.point;
    if (aim.kind == PlacementHitKind::Wall && aim.piece) {
        const BuildingPiecePlacement& w = aim.piece->placement;
        const bool alongX = (std::abs(w.yawQuarterTurns) % 2) != 0;   // 壁の面が X の線上
        const float line = alongX ? w.position.x : w.position.z;
        const float playerAxis = alongX ? player.x : player.z;
        const float nearSide = (playerAxis < line) ? -1.0f : 1.0f;
        if (alongX) {
            cellPoint.x = line + nearSide * 1.0f;
        }
        else {
            cellPoint.z = line + nearSide * 1.0f;
        }
    }
    aim.cellX = std::clamp(FloorDiv(cellPoint.x, gridSize), footing.cellX - 1, footing.cellX + 1);
    aim.cellZ = std::clamp(FloorDiv(cellPoint.z, gridSize), footing.cellZ - 1, footing.cellZ + 1);
    return aim;
}

// -----------------------------
//  当たった物と種類の表で、置く所を決める(設計 §3 の表・§5.2 の指摘1〜4)。
// -----------------------------
bool GameScene::TryCreateNewPlacement(BuildingType type, BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const float topBand = GetPlacementTopBand();
    const Vector3 player = m_playerObject->GetTransform().GetPosition();
    const PlacementFooting footing = ComputePlacementFooting();
    // 壁は階段の斜面に当てない(カーソルの向きに、階段越しに出す。指摘1 の表)。頭上の面は床だけ。
    PlacementAim aim = ComputePlacementAim(footing, type != BuildingType::Wall, type == BuildingType::Floor);
    // 指摘5 案2 境目にゆとり: 照準の点がマスの境目を少し越えただけなら、前のフレームのマスのまま(プレビューがちらつかない)。
    {
        constexpr float kCellStickiness = 0.125f;   // 1/8 マス
        const bool fromPoint = (aim.kind == PlacementHitKind::FootPlane || aim.kind == PlacementHitKind::Reach
            || aim.kind == PlacementHitKind::UpperPlane);
        if (fromPoint && m_placementHasLastCell && m_placementLastType == type
            && m_placementLastFootX == footing.cellX && m_placementLastFootZ == footing.cellZ
            && (m_placementLastCellX != aim.cellX || m_placementLastCellZ != aim.cellZ)) {
            const float margin = gridSize * kCellStickiness;
            const float minX = static_cast<float>(m_placementLastCellX) * gridSize - margin;
            const float minZ = static_cast<float>(m_placementLastCellZ) * gridSize - margin;
            if (aim.point.x >= minX && aim.point.x <= minX + gridSize + margin * 2.0f
                && aim.point.z >= minZ && aim.point.z <= minZ + gridSize + margin * 2.0f) {
                aim.cellX = m_placementLastCellX;
                aim.cellZ = m_placementLastCellZ;
            }
        }
        m_placementHasLastCell = fromPoint;
        m_placementLastType = type;
        m_placementLastCellX = aim.cellX;
        m_placementLastCellZ = aim.cellZ;
        m_placementLastFootX = footing.cellX;
        m_placementLastFootZ = footing.cellZ;
    }
    const bool isGrounded = !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded();
    const bool ownCell = (aim.cellX == footing.cellX && aim.cellZ == footing.cellZ);
    const bool onPlane = (aim.kind == PlacementHitKind::FootPlane || aim.kind == PlacementHitKind::Reach);
    // キャラが立っている階段の上端あたりにいるか(壁を階段の上端の辺に立てる。指摘1 の表)。
    const bool playerAtStairsTop = footing.stairs && GetStairsSlopeT(footing.stairs->placement, player) >= 1.0f - topBand;

    // 壁越しはグリッドで決める: 今いるマスとそのマスの間に、その段の高さで壁があるか(肩の高さは使わない)。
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
    const auto applyWallMode = [&](BuildingPiecePlacement& placement) {
        placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
        placement.isFixedGeometry = false;
    };
    const auto supported = [&](BuildingPiecePlacement placement) {
        placement.isFixedGeometry = false;
        return m_buildingManager.IsGroundOrSupportReachable(placement);
    };
    // 壁を越えた向こうのマスと、そちらへの向き。
    const auto acrossWall = [&](const BuildingPiecePlacement& w, int& outX, int& outZ, int& outYaw) {
        const bool alongX = (std::abs(w.yawQuarterTurns) % 2) != 0;
        const float line = alongX ? w.position.x : w.position.z;
        const float playerAxis = alongX ? player.x : player.z;
        const int toward = (line >= playerAxis) ? 1 : -1;
        outX = aim.cellX + (alongX ? toward : 0);
        outZ = aim.cellZ + (alongX ? 0 : toward);
        outYaw = alongX ? YawFromStep(toward, 0) : YawFromStep(0, toward);
    };

    // 指摘5 案1 埋まったマスを飛ばす(床・階段): 決めたマスに置けない(もう置いてある・支えが無いなど)時は、
    // 照準の点 P に近い順に周りのマス(今いるマスの周り・P から半マス以内)を見て、空いていて置けるマスにする。
    const auto preferFreeNear = [&](const BuildingPiecePlacement& chosen) {
        if (GetPlacementDenyReason(chosen) == PlaceDenyReason::None) {
            return chosen;
        }
        // 長押しで続けて置いている間は飛ばさない(今置いたマスが埋まると隣へ寄り、立ったままでも次々に広がって置かれるため)。
        if (m_buildHoldArmed) {
            return chosen;
        }
        struct Candidate { int x; int z; float distance; };
        std::vector<Candidate> candidates;
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                const int cx = footing.cellX + dx;
                const int cz = footing.cellZ + dz;
                if (cx == chosen.gridCoord.x && cz == chosen.gridCoord.z) {
                    continue;
                }
                // 寄せる先は今いるマスと前後左右だけ(斜めへは寄せない。2026-12-01 依頼者「床を続けて置くと、目の前の床の
                //  左か右にプレビューが出る。床は1マスまで」。目の前の床が埋まると、斜め前のマスへ寄っていた)。
                if (std::abs(dx) + std::abs(dz) > 1) {
                    continue;
                }
                const float minX = static_cast<float>(cx) * gridSize;
                const float minZ = static_cast<float>(cz) * gridSize;
                const float ex = std::max({ 0.0f, minX - aim.point.x, aim.point.x - (minX + gridSize) });
                const float ez = std::max({ 0.0f, minZ - aim.point.z, aim.point.z - (minZ + gridSize) });
                const float distance = std::sqrt(ex * ex + ez * ez);
                // 照準の点がそのマスの境目のすぐそば(1/4 マス以内)の時だけ寄せる。マスの真ん中あたりを狙っている時は
                //  寄せない(隙間をねらって少しずれた時だけ助ける。2026-12-01 前は半マスで、真ん中を狙っても横へ寄っていた)。
                if (distance <= gridSize * 0.25f) {
                    candidates.push_back({ cx, cz, distance });
                }
            }
        }
        std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.distance < b.distance; });
        for (const Candidate& c : candidates) {
            const int layer = onPlane ? GetFootingEdgeLayer(footing, c.x, c.z) : chosen.gridCoord.y;
            if (blockedTo(c.x, c.z, layer)) {
                continue;
            }
            BuildingPiecePlacement candidate = CreateFloorOrStairsPlacementAtGrid(chosen.type, BuildingGridCoord{ c.x, layer, c.z }, chosen.yawQuarterTurns);
            candidate.isFixedGeometry = false;
            if (GetPlacementDenyReason(candidate) == PlaceDenyReason::None) {
                return candidate;
            }
        }
        return chosen;
    };

    // 端のすぐ先の下を見下ろす(今の「端で見下ろすと1段下」をそのまま表の1行に入れる)。
    int beyondX = 0, beyondZ = 0, edgeLayer = 0, edgeYaw = 0;
    const bool edgeLookDown = onPlane && TryGetEdgeLookDown(beyondX, beyondZ, edgeLayer, edgeYaw);

    // ---------------- 壁 ----------------
    if (type == BuildingType::Wall) {
        if (aim.kind == PlacementHitKind::Wall && aim.piece) {
            // 壁の上半分・壁の上を越えた → その壁の上に積む(支えがあり、足場の1段上まで)。下半分 → その壁(埋まっているので赤)。
            BuildingGridCoord coord = aim.piece->placement.gridCoord;
            const int yaw = aim.piece->placement.yawQuarterTurns;
            if ((aim.upperHalf || aim.overWallTop) && coord.y + 1 <= footing.layer + 1) {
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

        // 段: その辺の面と照準が交わる高さ(足場の段から1段上まで)。階段の上では、上端あたりに立っている時だけ
        // 登る先の辺は上端の上(1段上)に決める(指摘1 の表)。それ以外は階段越しにカーソルの向きの高さ。
        int baseLayer = footing.layer;
        bool forceTop = false;
        if (playerAtStairsTop && GetFootingEdgeLayer(footing, footing.cellX + stepX, footing.cellZ + stepZ) > footing.layer) {
            baseLayer = footing.layer + 1;
            forceTop = true;
        }
        int layer = baseLayer;
        if (!forceTop) {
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
        }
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
        case PlacementHitKind::Wall: {
            const BuildingPiecePlacement& w = aim.piece->placement;
            const float wallTop = kBuildingGroundY + static_cast<float>(w.gridCoord.y + 1) * w.Rise();
            const float shoulderY = player.y - kPlayerFootOffset + kPlayerShoulderHeight;
            if (shoulderY > wallTop) {
                // キャラが壁より上に出ている → 壁の奥へ伸ばす床(壁の上端の高さ。指摘4・前の置き方と同じ)。
                int farX = 0, farZ = 0, farYaw = 0;
                acrossWall(w, farX, farZ, farYaw);
                coord = BuildingGridCoord{ farX, w.gridCoord.y + 1, farZ };
            }
            else {
                // 壁の上半分・壁の上 → 手前の天井(上の辺)。下半分 → 手前の下の辺。
                coord.y = w.gridCoord.y + ((aim.upperHalf || aim.overWallTop) ? 1 : 0);
            }
            break;
        }
        case PlacementHitKind::Stairs: {
            // 階段の斜面: 下半分 → 階段の下・上半分 → 階段にふたをする床・上端あたり → 高い端の先のマス(指摘1)。
            const BuildingPiecePlacement& s = aim.piece->placement;
            coord = s.gridCoord;
            if (aim.slopeT >= 1.0f - topBand) {
                const Vector3 uphill = BuildingManager::GetWallForward(s.yawQuarterTurns);
                coord.x += static_cast<int>(std::lround(uphill.x));
                coord.z += static_cast<int>(std::lround(uphill.z));
                coord.y += 1;
            }
            else if (aim.slopeT >= 0.5f) {
                coord.y += 1;
            }
            break;
        }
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
        outPlacement = preferFreeNear(floor);
        return true;
    }

    // ---------------- 階段 ----------------
    const Vector3 lookForward = CalculateCameraForward();
    int yaw = CalculateYawQuarterTurnsFromForward(lookForward);
    BuildingGridCoord coord{ aim.cellX, GetFootingEdgeLayer(footing, aim.cellX, aim.cellZ), aim.cellZ };
    bool checkBlocked = true;
    // 見ている向き(4方向)の隣のマスに、足場の辺の高さ(「ふつうの決まり」)。
    const auto normalFront = [&]() {
        const Vector3 f = BuildingManager::GetWallForward(yaw);
        const int nx = footing.cellX + static_cast<int>(std::lround(f.x));
        const int nz = footing.cellZ + static_cast<int>(std::lround(f.z));
        return BuildingGridCoord{ nx, GetFootingEdgeLayer(footing, nx, nz), nz };
    };
    switch (aim.kind) {
    case PlacementHitKind::Wall: {
        const BuildingPiecePlacement& w = aim.piece->placement;
        if (aim.overWallTop || aim.wallTopBand) {
            // 壁の上端あたり・壁の上を越えた → 壁の上から向こうへ登る階段(低い端が壁の上端に付く。指摘4)。
            int farX = 0, farZ = 0, farYaw = 0;
            acrossWall(w, farX, farZ, farYaw);
            coord = BuildingGridCoord{ farX, w.gridCoord.y + 1, farZ };
            yaw = farYaw;
            checkBlocked = false;
        }
        else if (aim.upperHalf) {
            // 壁の上半分 → 壁の手前のマスに、壁へ登る向きで、高い端が壁の上の辺に付く段(壁にもたれる)。
            int farX = 0, farZ = 0, farYaw = 0;
            acrossWall(w, farX, farZ, farYaw);
            yaw = farYaw;
            coord.y = w.gridCoord.y;
            checkBlocked = false;
        }
        break;
    }
    case PlacementHitKind::Stairs: {
        const BuildingPiecePlacement& s = aim.piece->placement;
        const Vector3 uphill = BuildingManager::GetWallForward(s.yawQuarterTurns);
        const Vector3 side(uphill.z, 0.0f, -uphill.x);   // 登る向きに直角
        const bool standing = (aim.piece == footing.stairs);
        const bool lookingSideways = std::abs(lookForward.x * side.x + lookForward.z * side.z)
            > std::abs(lookForward.x * uphill.x + lookForward.z * uphill.z);
        if (standing && lookingSideways) {
            // 乗っている階段を横向きに狙った → 真ん中の線より右なら右・左なら左のマスに、同じ段の階段(指摘2 の補足)。
            // 向きはほかの所と同じく見ている向き(地面を狙って横のマスに出す時と同じにする)。
            const Vector3 center((static_cast<float>(s.gridCoord.x) + 0.5f) * gridSize, 0.0f, (static_cast<float>(s.gridCoord.z) + 0.5f) * gridSize);
            const float lateral = (aim.point.x - center.x) * side.x + (aim.point.z - center.z) * side.z;
            const int sign = (lateral >= 0.0f) ? 1 : -1;
            coord = BuildingGridCoord{ s.gridCoord.x + sign * static_cast<int>(std::lround(side.x)), s.gridCoord.y,
                                       s.gridCoord.z + sign * static_cast<int>(std::lround(side.z)) };
        }
        else if (aim.slopeT >= 0.5f) {
            // 上半分・上端あたり → その階段を伸ばす所(高い端の先・1段上。置ける距離は置けるかの判定で見る。指摘1・2)。
            coord = BuildingGridCoord{ s.gridCoord.x + static_cast<int>(std::lround(uphill.x)), s.gridCoord.y + 1,
                                       s.gridCoord.z + static_cast<int>(std::lround(uphill.z)) };
            yaw = s.yawQuarterTurns;
        }
        else {
            // 下半分 → ふつうの決まり(見ている向きの隣のマス・足場の辺の高さ)。
            coord = normalFront();
        }
        break;
    }
    default:
        // 今いるマス(足元)は足場の段。ジャンプ中に足元へ置くのもこれ(⑤ で上に乗る)。
        if (ownCell) {
            coord.y = footing.layer;
        }
        break;
    }
    // 階段の上から、その横・斜め前(登る先の列の右・左)に置く階段は、乗っている階段と同じ向きで並べる
    // (指摘2・3。見ている向きにすると横向きの階段になり、支えが無くて置けなかった)。
    if (footing.stairs && aim.kind != PlacementHitKind::Wall) {
        const BuildingPiecePlacement& f = footing.stairs->placement;
        const Vector3 uphill = BuildingManager::GetWallForward(f.yawQuarterTurns);
        const int dx = coord.x - footing.cellX;
        const int dz = coord.z - footing.cellZ;
        const int along = dx * static_cast<int>(std::lround(uphill.x)) + dz * static_cast<int>(std::lround(uphill.z));
        const int across = std::abs(dx * static_cast<int>(std::lround(uphill.z)) - dz * static_cast<int>(std::lround(uphill.x)));
        if (across == 1 && along >= 0 && along <= 1) {
            yaw = f.yawQuarterTurns;
        }
    }
    // 壁越しなら今いるマス(足場の段)。
    if (checkBlocked && blockedTo(coord.x, coord.z, coord.y)) {
        coord = BuildingGridCoord{ footing.cellX, footing.layer, footing.cellZ };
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
    outPlacement = preferFreeNear(stairs);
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
    // ASSERT_CAMERA_Y_MIN y … カメラの高さが y 以上か(見上げても地面にめり込まない。2026-11-25)。
    // ASSERT_CAMERA_PITCH_MAX 度 … 視点の上向きの角度が その度 以下か(見上げの上限)。
    if (command == "ASSERT_CAMERA_Y_MIN" || command == "ASSERT_CAMERA_PITCH_MAX") {
        float want = 0.0f;
        args >> want;
        const float actual = (command == "ASSERT_CAMERA_Y_MIN")
            ? CameraManager::GetActiveCameraPosition().y
            : (m_tpsCamera ? RadiansToDegrees(m_tpsCamera->GetPitch()) : 0.0f);
        const bool pass = (command == "ASSERT_CAMERA_Y_MIN") ? (actual >= want) : (actual <= want + 0.01f);
        m_debugScriptStatus = command + (pass ? ": OK " : ": NG got ") + std::to_string(actual) + " want " + std::to_string(want);
        if (!pass) {
            m_debugScriptActive = false;
        }
        return true;
    }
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
