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

#include "system/LineDrawer.h"

#include <DirectXMath.h>
#include <array>

using namespace GameSceneInternal;

namespace
{
// フリービルドの置き方(ステージを読み直しても続ける。根元判定の切り替えと同じ扱い)。
//  0 新しい置き方 / 1 今の置き方 / 2 照準で選ぶ(2026-12-01)。
int g_placementRule = 0;
// チュートリアル1〜3・ステージ1 の置き方(2026-12-07)。-1 = まだ決めていない(照準で選ぶ。自走検証は今の置き方)。
int g_stagePlacementRule = -1;
// 照準で選ぶ置き方の線と点を描くか(Hierarchy「建築」の欄・台本 AIM_DEBUG)。
bool g_aimDebugVisible = false;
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

// 画面に出す日本語(u8"…" を const char* に)。
const char* U8(const char8_t* text) { return reinterpret_cast<const char*>(text); }

// 向き(マスの増え方)から壁・階段の yaw。+z=0・+x=1・-z=2・-x=3(GetWallForward と同じ)。
int YawFromStep(int dx, int dz)
{
    if (dz > 0) return 0;
    if (dx > 0) return 1;
    if (dz < 0) return 2;
    return 3;
}
}

// 照準で選ぶ置き方も、足場・⑤・置けるかの扱いは新しい置き方と同じなので「新しい置き方が効いている」に入れる。
bool GameScene::IsNewPlacementActive() const
{
    return GetPlacementRule() != 1 && (IsFreeBuildStage() || UsesStagePlacementRule()) && !m_isCreateStageMode;
}

bool GameScene::IsAimPlacementActive() const
{
    return GetPlacementRule() == 2 && IsNewPlacementActive();
}

// チュートリアル1〜3・ステージ1(objects を使うステージ)にも、フリービルドの置き方を入れる(2026-12-07 依頼者「講評会に向けて」)。
// 置き方はフリービルドと別に覚える(初めは「照準で選ぶ」)。
bool GameScene::UsesStagePlacementRule() const
{
    return !IsFreeBuildStage() && !m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesObjectsFile;
}

void GameScene::SetNewPlacementInFreeBuild(bool on)
{
    SetPlacementRule(on ? 0 : 1);
}

bool GameScene::IsAimDebugVisible()
{
    return g_aimDebugVisible;
}

void GameScene::SetAimDebugVisible(bool on)
{
    g_aimDebugVisible = on;
}

int GameScene::GetPlacementRule() const
{
    if (IsFreeBuildStage()) {
        return g_placementRule;
    }
    // ステージの置き方。まだ決めていなければ「照準で選ぶ」。自走検証では今の置き方のまま
    // (今までの台本は今の置き方で書いてある。照準で選ぶを確かめる台本は PLACE_RULE aim で切り替える)。
    if (g_stagePlacementRule < 0) {
        return CDirectInput::IsAutomationLaunch() ? 1 : 2;
    }
    return g_stagePlacementRule;
}

void GameScene::SetPlacementRule(int rule)
{
    (IsFreeBuildStage() ? g_placementRule : g_stagePlacementRule) = std::clamp(rule, 0, 2);
}

float GameScene::GetPlacementTopBand()
{
    return g_placementTopBand;
}

void GameScene::SetPlacementTopBand(float band)
{
    g_placementTopBand = std::clamp(band, 0.02f, 0.49f);
}

bool GameScene::GetNewPlacementInFreeBuild() const
{
    return GetPlacementRule() != 1;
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
    m_placementShowUnsupported = false;
    // 置き方「照準で選ぶ」: 表は使わない(照準のそばに置ける枠が無ければプレビューを出さない)。
    if (IsAimPlacementActive()) {
        return TryCreateAimPlacement(type, outPlacement);
    }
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
    // 階段の上から、その横・斜め前(登る先の列の右・左)に置く階段も、照準の向き(2026-12-01 依頼者「カーソルの向いている
    //  方向に階段を出したい」。11/24 の指摘2・3 では乗っている階段と同じ向きにしていた)。乗っている階段と違う向きだと
    //  角でしか触れず支えが無いことが多いが、その時もプレビューを消さずに赤で見せる(依頼者「照準の向きのまま赤で出す」)。
    bool besideStandingStairs = false;
    if (footing.stairs && aim.kind != PlacementHitKind::Wall) {
        const BuildingPiecePlacement& f = footing.stairs->placement;
        const Vector3 uphill = BuildingManager::GetWallForward(f.yawQuarterTurns);
        const int dx = coord.x - footing.cellX;
        const int dz = coord.z - footing.cellZ;
        const int along = dx * static_cast<int>(std::lround(uphill.x)) + dz * static_cast<int>(std::lround(uphill.z));
        const int across = std::abs(dx * static_cast<int>(std::lround(uphill.z)) - dz * static_cast<int>(std::lround(uphill.x)));
        besideStandingStairs = (across == 1 && along >= 0 && along <= 1 && yaw != f.yawQuarterTurns);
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
    // 乗っている階段の横に照準の向きで出した階段が、支えが無いだけで置けない時は、ほかのマスへ寄せずにそのまま赤で見せる。
    if (besideStandingStairs && GetPlacementDenyReason(stairs) == PlaceDenyReason::NoSupport) {
        outPlacement = stairs;
        m_placementShowUnsupported = true;
        return true;
    }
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

// -----------------------------
//  置き方「カーソルで決める」(Hierarchy の名前は「照準で選ぶ」のまま。2026-12-02 依頼者。設計 §5.10)。
//  置き場所はカーソル(画面の真ん中の印)から出る線だけで決める。キャラの足元から引く線は使わない。
//   カーソルの点 : カーソルの線が最初に当たる物(壁の面・床の上面・階段の斜面・地面)の点。乗っている物には当てない。
//                  キャラから水平に1マスより先・何にも当たらない時は、線の上のキャラから水平に1マスの点。
//                  画面ではいつもカーソルの真後ろ。
//   置くマス     : カーソルの点の真下のマス(今いるマスと周りの8マス。斜めも入る)。
//   高さ         : 立っている高さ(階段の上なら、その階段の登っていく先のマスは1段上 = 階段の続き)。
//                  カーソルの線が1段上の所だけを通る時は1段上(支えがある時だけ)。
//   登る向き     : カメラの向き(階段)。
//   壁を立てる辺 : 置くマスの辺のうち、キャラの側を向いている辺で、カーソルの点に近い方(今いるマスなら4つの辺から)。
//   そのほか     : 壁越しは今いるマス。置いてある所は赤。乗っている階段の横の階段は支えが無くても赤(§5.8 A)。
//  表示用に、決めた理由を m_aimDebug に入れる(DrawAimDebug3D・DrawAimDebugOverlay)。
// -----------------------------
bool GameScene::TryCreateAimPlacement(BuildingType type, BuildingPiecePlacement& outPlacement) const
{
    m_aimDebug = AimDebug{};
    m_aimLastAngle = -1.0f;
    m_aimLastCandidates = 0;
    if (!m_playerObject) {
        return false;
    }
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const Vector3 player = m_playerObject->GetTransform().GetPosition();
    const PlacementFooting footing = ComputePlacementFooting();
    const Vector3 origin = CameraManager::GetActiveCameraPosition();
    Vector3 direction = CalculateCursorAimDirection();
    if (direction.LengthSquared() < 0.000001f) {
        return false;
    }
    direction.Normalize();
    const int cursorYaw = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    const bool isWall = (type == BuildingType::Wall);

    // 線はカメラからキャラの手前(体の太さの分)まで進んだ所から見る(カメラとキャラの間の物には当てない)。
    float startT = 0.0f;
    const float horizontal = std::sqrt(direction.x * direction.x + direction.z * direction.z);
    if (horizontal > 0.001f) {
        const float toPlayer = std::sqrt((player.x - origin.x) * (player.x - origin.x) + (player.z - origin.z) * (player.z - origin.z));
        startT = std::max(0.0f, (toPlayer - GetPlayerBodyRadius()) / horizontal);
    }
    const Vector3 start = origin + direction * startT;

    // ---- カーソルの点 ----
    // 線の上で、キャラから水平に1マスになる所(2次方程式の大きい方の解)。
    float reachT = gridSize * 4.0f;
    {
        const float ox = start.x - player.x;
        const float oz = start.z - player.z;
        const float a = direction.x * direction.x + direction.z * direction.z;
        const float b = 2.0f * (ox * direction.x + oz * direction.z);
        const float c = ox * ox + oz * oz - gridSize * gridSize;
        const float disc = b * b - 4.0f * a * c;
        if (a > 0.000001f && disc >= 0.0f) {
            reachT = std::max(0.0f, (-b + std::sqrt(disc)) / (2.0f * a));
        }
    }
    float bestT = reachT;
    bool hitSomething = false;
    float wallDistance = 0.0f;
    if (m_buildingManager.FindWallAlongRay(start, direction, reachT, wallDistance)) {
        bestT = std::min(bestT, wallDistance);
        hitSomething = true;
    }
    const auto planeHit = [&](float y, int cellX, int cellZ, bool anyCell) {
        if (std::abs(direction.y) < 0.000001f) {
            return;
        }
        const float t = (y - start.y) / direction.y;
        if (t <= 0.0f || t >= bestT) {
            return;
        }
        const Vector3 q = start + direction * t;
        if (!anyCell && (FloorDiv(q.x, gridSize) != cellX || FloorDiv(q.z, gridSize) != cellZ)) {
            return;
        }
        bestT = t;
        hitSomething = true;
    };
    if (m_buildingManager.IsGroundPlaneUsed()) {
        planeHit(kBuildingGroundY, 0, 0, true);
    }
    for (int dz = -2; dz <= 2; ++dz) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int cx = footing.cellX + dx;
            const int cz = footing.cellZ + dz;
            for (int layer = footing.layer - 2; layer <= footing.layer + 2; ++layer) {
                const BuildingGridCoord coord{ cx, layer, cz };
                // 乗っている物(足元の床・階段)には当てない(足元の物は置き場所にならないので、カーソルは向こうを指す)。
                const bool standingFloor = (cx == footing.cellX && cz == footing.cellZ && layer == footing.layer && !footing.stairs);
                if (!standingFloor && m_buildingManager.FindPieceAtGrid(BuildingType::Floor, coord)) {
                    planeHit(kBuildingGroundY + static_cast<float>(layer) * rise, cx, cz, false);
                }
                if (const BuildingPieceRecord* stairs = m_buildingManager.FindPieceAtGrid(BuildingType::Stairs, coord)) {
                    if (stairs == footing.stairs) {
                        continue;
                    }
                    // 斜面の高さ = 下 + (低い端からの距離) × 傾き。線の高さと等しくなる t を解く。
                    const Vector3 uphill = BuildingManager::GetWallForward(stairs->placement.yawQuarterTurns);
                    const float baseY = kBuildingGroundY + static_cast<float>(layer) * rise;
                    const float lowAlong = (uphill.x != 0.0f)
                        ? ((uphill.x > 0.0f) ? static_cast<float>(cx) * gridSize : static_cast<float>(cx + 1) * gridSize)
                        : ((uphill.z > 0.0f) ? static_cast<float>(cz) * gridSize : static_cast<float>(cz + 1) * gridSize);
                    const float alongStart = (uphill.x != 0.0f) ? (start.x - lowAlong) * uphill.x : (start.z - lowAlong) * uphill.z;
                    const float alongDir = uphill.x * direction.x + uphill.z * direction.z;
                    const float slope = rise / gridSize;
                    const float denom = direction.y - slope * alongDir;
                    if (std::abs(denom) < 0.000001f) {
                        continue;
                    }
                    const float t = (baseY + slope * alongStart - start.y) / denom;
                    if (t <= 0.0f || t >= bestT) {
                        continue;
                    }
                    const Vector3 q = start + direction * t;
                    if (FloorDiv(q.x, gridSize) == cx && FloorDiv(q.z, gridSize) == cz) {
                        bestT = t;
                        hitSomething = true;
                    }
                }
            }
        }
    }
    const Vector3 cursorPoint = start + direction * bestT;
    // 当たった面の上の点は、どちらのマスか決まらないので、線を少し戻した所でマスを決める(手前側のマス)。
    const Vector3 cellProbe = hitSomething ? start + direction * std::max(0.0f, bestT - 1.0f) : cursorPoint;

    // ---- 置くマス ----
    const int cellX = std::clamp(FloorDiv(cellProbe.x, gridSize), footing.cellX - 1, footing.cellX + 1);
    const int cellZ = std::clamp(FloorDiv(cellProbe.z, gridSize), footing.cellZ - 1, footing.cellZ + 1);
    const bool ownCell = (cellX == footing.cellX && cellZ == footing.cellZ);

    // ---- 壁を立てる辺: 置くマスの辺のうち、キャラの側を向いている辺で、カーソルの点に一番近い辺 ----
    //  (今いるマスなら4つの辺から。カメラは右肩の後ろなので、カーソルの線が通った辺で決めると右の辺に寄る)
    int edgeAxis = 0;     // 0 = z の線(向き 0/2)、1 = x の線(向き 1/3)
    int edgeSide = 1;     // そのマスの +側(1)か -側(0)
    {
        const float minX = static_cast<float>(cellX) * gridSize;
        const float minZ = static_cast<float>(cellZ) * gridSize;
        const float px = std::clamp(cursorPoint.x, minX, minX + gridSize);
        const float pz = std::clamp(cursorPoint.z, minZ, minZ + gridSize);
        struct EdgeCandidate { int axis; int side; float distance; };
        std::vector<EdgeCandidate> edges;
        const bool any = ownCell;
        if (any || cellX < footing.cellX) edges.push_back({ 1, 1, std::abs(minX + gridSize - px) });
        if (any || cellX > footing.cellX) edges.push_back({ 1, 0, std::abs(px - minX) });
        if (any || cellZ < footing.cellZ) edges.push_back({ 0, 1, std::abs(minZ + gridSize - pz) });
        if (any || cellZ > footing.cellZ) edges.push_back({ 0, 0, std::abs(pz - minZ) });
        if (!edges.empty()) {
            const auto best = std::min_element(edges.begin(), edges.end(),
                [](const EdgeCandidate& a, const EdgeCandidate& b) { return a.distance < b.distance; });
            edgeAxis = best->axis;
            edgeSide = best->side;
        }
    }
    // 壁の格子座標と向き(キャラから遠ざかる向き)。
    BuildingGridCoord wallCoord{ cellX + ((edgeAxis == 1 && edgeSide == 1) ? 1 : 0), 0, cellZ + ((edgeAxis == 0 && edgeSide == 1) ? 1 : 0) };
    int wallYaw = 0;
    if (edgeAxis == 0) {
        wallYaw = (static_cast<float>(wallCoord.z) * gridSize > player.z) ? 0 : 2;
    }
    else {
        wallYaw = (static_cast<float>(wallCoord.x) * gridSize > player.x) ? 1 : 3;
    }

    // ---- 高さ ----
    int baseLayer = footing.layer;
    AimHeightReason heightReason = AimHeightReason::Standing;
    if (!ownCell) {
        const int edgeLayer = GetFootingEdgeLayer(footing, cellX, cellZ);
        if (edgeLayer > footing.layer) {
            baseLayer = edgeLayer;
            heightReason = AimHeightReason::StairsContinue;
        }
    }
    else if (isWall && footing.stairs) {
        // 今いるマスの辺の壁: 出ていく先が立っている階段の登る先なら、その辺は1段上(階段の上の端)。
        const int nx = cellX + ((edgeAxis == 1) ? (edgeSide == 1 ? 1 : -1) : 0);
        const int nz = cellZ + ((edgeAxis == 0) ? (edgeSide == 1 ? 1 : -1) : 0);
        if (GetFootingEdgeLayer(footing, nx, nz) > footing.layer) {
            baseLayer = footing.layer + 1;
            heightReason = AimHeightReason::StairsContinue;
        }
    }

    const auto makeSlot = [&](int layer) {
        BuildingPiecePlacement p;
        if (isWall) {
            p = CreateWallPlacementAtGrid(BuildingGridCoord{ wallCoord.x, layer, wallCoord.z }, wallYaw);
            p.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
        }
        else {
            p = CreateFloorOrStairsPlacementAtGrid(type, BuildingGridCoord{ cellX, layer, cellZ },
                                                   (type == BuildingType::Stairs) ? cursorYaw : 0);
        }
        p.isFixedGeometry = false;
        return p;
    };
    // 枠の面(長方形)をカーソルの線が通るか。
    const auto dot = [](const Vector3& a, const Vector3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; };
    const auto rayCrosses = [&](const BuildingPiecePlacement& p) {
        const float baseY = kBuildingGroundY + static_cast<float>(p.gridCoord.y) * rise;
        Vector3 corner, edgeA, edgeB;
        if (p.type == BuildingType::Wall) {
            const bool zLine = (p.yawQuarterTurns % 2) == 0;
            corner = zLine ? Vector3(p.position.x - gridSize * 0.5f, baseY, p.position.z) : Vector3(p.position.x, baseY, p.position.z - gridSize * 0.5f);
            edgeA = zLine ? Vector3(gridSize, 0.0f, 0.0f) : Vector3(0.0f, 0.0f, gridSize);
            edgeB = Vector3(0.0f, rise, 0.0f);
        }
        else if (p.type == BuildingType::Stairs) {
            const Vector3 up = BuildingManager::GetWallForward(p.yawQuarterTurns);
            const Vector3 side(up.z, 0.0f, -up.x);
            corner = Vector3(p.position.x - up.x * gridSize * 0.5f - side.x * gridSize * 0.5f, baseY, p.position.z - up.z * gridSize * 0.5f - side.z * gridSize * 0.5f);
            edgeA = side * gridSize;
            edgeB = Vector3(up.x * gridSize, rise, up.z * gridSize);
        }
        else {
            corner = Vector3(static_cast<float>(p.gridCoord.x) * gridSize, baseY, static_cast<float>(p.gridCoord.z) * gridSize);
            edgeA = Vector3(gridSize, 0.0f, 0.0f);
            edgeB = Vector3(0.0f, 0.0f, gridSize);
        }
        const Vector3 normal(edgeA.y * edgeB.z - edgeA.z * edgeB.y, edgeA.z * edgeB.x - edgeA.x * edgeB.z, edgeA.x * edgeB.y - edgeA.y * edgeB.x);
        const float denom = dot(direction, normal);
        if (std::abs(denom) < 0.000001f) {
            return false;
        }
        const float t = dot(corner - origin, normal) / denom;
        if (t <= 0.0f) {
            return false;
        }
        const Vector3 h = origin + direction * t - corner;
        const float a = dot(h, edgeA) / std::max(0.0001f, dot(edgeA, edgeA));
        const float b = dot(h, edgeB) / std::max(0.0001f, dot(edgeB, edgeB));
        return a >= 0.0f && a <= 1.0f && b >= 0.0f && b <= 1.0f;
    };

    const auto supportedSlot = [&](BuildingPiecePlacement p) { return m_buildingManager.IsGroundOrSupportReachable(p); };
    BuildingPiecePlacement chosen = makeSlot(baseLayer);
    if (isWall) {
        // 壁の高さ: カーソルの線が「壁を立てる辺」の面を通る高さ(立っている高さか1段上。2026-12-02 依頼者
        //  「階段の上で、階段と同じ段の正面に壁が出ない」)。通った高さに支えが無ければ、もう一方の高さ。
        const float line = (edgeAxis == 0) ? static_cast<float>(wallCoord.z) * gridSize : static_cast<float>(wallCoord.x) * gridSize;
        const float axisOrigin = (edgeAxis == 0) ? origin.z : origin.x;
        const float axisDirection = (edgeAxis == 0) ? direction.z : direction.x;
        if (std::abs(axisDirection) > 0.000001f) {
            const float t = (line - axisOrigin) / axisDirection;
            if (t > 0.0f) {
                const float h = origin.y + direction.y * t;
                const int cursorLayer = std::clamp(static_cast<int>(std::floor((h - kBuildingGroundY) / rise)), footing.layer, footing.layer + 1);
                BuildingPiecePlacement atCursor = makeSlot(cursorLayer);
                const int otherLayer = (cursorLayer == footing.layer) ? footing.layer + 1 : footing.layer;
                const BuildingPiecePlacement other = makeSlot(otherLayer);
                if (supportedSlot(atCursor) || !supportedSlot(other)) {
                    chosen = atCursor;
                    heightReason = AimHeightReason::CursorHeight;
                }
                else {
                    chosen = other;
                    heightReason = AimHeightReason::CursorHeightNoSupport;
                }
            }
        }
    }
    else {
        const BuildingPiecePlacement upper = makeSlot(baseLayer + 1);
        if (rayCrosses(upper) && !rayCrosses(chosen) && supportedSlot(upper)) {
            chosen = upper;
            heightReason = AimHeightReason::CursorAbove;
        }
    }
    // 床の天井: カーソルの線が下から、今いるマスの天井(今いるマスの1段上の床の面)を、今いるマスの中で通る時は、
    //  今いるマスの天井(2026-12-02 依頼者「階段にいる状態で、階段に天井を付ける床を出すのに大分上を見ないといけない」)。
    //  支えがある時だけ。地面に立っている時も同じ。
    bool ceiling = false;
    if (type == BuildingType::Floor && direction.y > 0.000001f) {
        const float ceilingY = kBuildingGroundY + static_cast<float>(footing.layer + 1) * rise;
        if (origin.y < ceilingY) {
            const float t = (ceilingY - origin.y) / direction.y;
            const Vector3 q = origin + direction * t;
            if (t > 0.0f && FloorDiv(q.x, gridSize) == footing.cellX && FloorDiv(q.z, gridSize) == footing.cellZ) {
                BuildingPiecePlacement lid = CreateFloorOrStairsPlacementAtGrid(BuildingType::Floor,
                    BuildingGridCoord{ footing.cellX, footing.layer + 1, footing.cellZ }, 0);
                lid.isFixedGeometry = false;
                if (supportedSlot(lid)) {
                    chosen = lid;
                    heightReason = AimHeightReason::Ceiling;
                    ceiling = true;
                }
            }
        }
    }

    // 壁越し(キャラと置くマスの間に壁がある)なら、床・階段は今いるマスの立っている高さ。
    bool blocked = false;
    if (!isWall && !ownCell && !ceiling) {
        const float y = kBuildingGroundY + (static_cast<float>(chosen.gridCoord.y) + 0.5f) * rise;
        const Vector3 from(player.x, y, player.z);
        Vector3 to(chosen.position.x - player.x, 0.0f, chosen.position.z - player.z);
        const float length = to.Length();
        float distance = 0.0f;
        if (length > 0.001f) {
            to.Normalize();
            if (m_buildingManager.FindWallAlongRay(from, to, length, distance)) {
                chosen = CreateFloorOrStairsPlacementAtGrid(type, BuildingGridCoord{ footing.cellX, footing.layer, footing.cellZ },
                                                            (type == BuildingType::Stairs) ? cursorYaw : 0);
                chosen.isFixedGeometry = false;
                blocked = true;
                heightReason = AimHeightReason::Standing;
            }
        }
    }

    // 乗っている階段の横に、カメラの向きの階段を出す時は、支えが無くても赤で見せる(§5.8 A)。
    if (type == BuildingType::Stairs && footing.stairs && chosen.yawQuarterTurns != footing.stairs->placement.yawQuarterTurns) {
        const BuildingPiecePlacement& f = footing.stairs->placement;
        const Vector3 uphill = BuildingManager::GetWallForward(f.yawQuarterTurns);
        const int ddx = chosen.gridCoord.x - footing.cellX;
        const int ddz = chosen.gridCoord.z - footing.cellZ;
        const int along = ddx * static_cast<int>(std::lround(uphill.x)) + ddz * static_cast<int>(std::lround(uphill.z));
        const int across = std::abs(ddx * static_cast<int>(std::lround(uphill.z)) - ddz * static_cast<int>(std::lround(uphill.x)));
        if (across == 1 && along >= 0 && along <= 1 && GetPlacementDenyReason(chosen) == PlaceDenyReason::NoSupport) {
            m_placementShowUnsupported = true;
        }
    }

    // ---- 表示用 ----
    m_aimDebug.valid = true;
    m_aimDebug.origin = origin;
    m_aimDebug.direction = direction;
    m_aimDebug.cursorPoint = cursorPoint;
    m_aimDebug.cellX = (blocked || ceiling) ? footing.cellX : cellX;
    m_aimDebug.cellZ = (blocked || ceiling) ? footing.cellZ : cellZ;
    m_aimDebug.cellY = kBuildingGroundY + static_cast<float>(chosen.gridCoord.y) * rise;
    m_aimDebug.isWall = isWall;
    m_aimDebug.blocked = blocked;
    m_aimDebug.heightReason = heightReason;
    m_aimDebug.cameraYaw = cursorYaw;
    m_aimDebug.chosen = chosen;
    m_aimLastCandidates = 1;
    outPlacement = chosen;
    return true;
}

// -----------------------------
//  置き場所の表示(Hierarchy「建築」の欄「置き場所を見せる」)。カーソルで見て分かる物だけを描く。
//   黄 = 置くマス(その高さに塗る)と、カーソルの点からそのマスへ下ろす点線。水色 = 壁を立てる辺。
//   SceneView だけ、カメラからのカーソルの線(赤)も描く(自分のカメラからは点にしか見えないため GameView では描かない)。
// -----------------------------
void GameScene::DrawAimDebug3D(bool sceneView) const
{
    if (!IsAimDebugVisible() || !m_aimDebug.valid || !m_isBuildingMode) {
        return;
    }
    static std::vector<VERTEX_3D> vertices;
    vertices.clear();
    const auto line = [](const Vector3& a, const Vector3& b, const Color& color) {
        VERTEX_3D v{};
        v.Diffuse = color;
        v.Position = a;
        vertices.push_back(v);
        v.Position = b;
        vertices.push_back(v);
    };
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    const AimDebug& d = m_aimDebug;
    const Color yellow(1.0f, 0.82f, 0.16f, 1.0f);
    const Color cyan(0.24f, 0.78f, 1.0f, 1.0f);
    const Color red(1.0f, 0.25f, 0.25f, 1.0f);

    // 置くマス: 四角の縁を少しずつ内側へ何本も引いて、塗ったように見せる。
    const Vector3 o(static_cast<float>(d.cellX) * gridSize, d.cellY + 1.0f, static_cast<float>(d.cellZ) * gridSize);
    for (int i = 0; i <= 10; ++i) {
        const float inset = gridSize * 0.02f * static_cast<float>(i);
        const Vector3 a = o + Vector3(inset, 0.0f, inset);
        const float w = gridSize - inset * 2.0f;
        line(a, a + Vector3(w, 0.0f, 0.0f), yellow);
        line(a + Vector3(w, 0.0f, 0.0f), a + Vector3(w, 0.0f, w), yellow);
        line(a + Vector3(w, 0.0f, w), a + Vector3(0.0f, 0.0f, w), yellow);
        line(a + Vector3(0.0f, 0.0f, w), a, yellow);
    }
    // カーソルの点から置くマスの高さへ下ろす点線。
    {
        const Vector3 top = d.cursorPoint;
        const Vector3 bottom(top.x, d.cellY + 1.0f, top.z);
        const float length = std::abs(top.y - bottom.y);
        const float dash = std::max(2.0f, gridSize * 0.05f);
        const float sign = (bottom.y < top.y) ? -1.0f : 1.0f;
        for (float s = 0.0f; s < length; s += dash * 2.0f) {
            const float e = std::min(length, s + dash);
            line(Vector3(top.x, top.y + sign * s, top.z), Vector3(top.x, top.y + sign * e, top.z), yellow);
        }
    }
    // 壁を立てる辺(太く見えるように、少しずつずらして何本も)。
    if (d.isWall) {
        const BuildingPiecePlacement& p = d.chosen;
        const bool zLine = (p.yawQuarterTurns % 2) == 0;
        const float baseY = kBuildingGroundY + static_cast<float>(p.gridCoord.y) * rise;
        const Vector3 along = zLine ? Vector3(gridSize, 0.0f, 0.0f) : Vector3(0.0f, 0.0f, gridSize);
        const Vector3 a0 = zLine ? Vector3(p.position.x - gridSize * 0.5f, baseY, p.position.z) : Vector3(p.position.x, baseY, p.position.z - gridSize * 0.5f);
        for (int i = 0; i < 6; ++i) {
            const float lift = 1.0f + static_cast<float>(i) * 1.2f;
            line(a0 + Vector3(0.0f, lift, 0.0f), a0 + along + Vector3(0.0f, lift, 0.0f), cyan);
        }
    }
    if (sceneView) {
        line(d.origin, d.cursorPoint, red);
    }

    if (vertices.size() < 2) {
        return;
    }
    SetLineWidth(1.0f);
    Renderer::SetDepthEnable(false);
    LineDrawerDrawBatch(vertices.data(), static_cast<unsigned int>(vertices.size()), 0);
    Renderer::SetDepthEnable(true);
}

// -----------------------------
//  置き場所の表(画面の右上)と、マス・辺の名札。
// -----------------------------
void GameScene::DrawAimDebugOverlay()
{
    if (!IsAimDebugVisible() || !m_aimDebug.valid || !m_isBuildingMode || !IsAimPlacementActive()) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);
    if (vpW <= 1.0f || vpH <= 1.0f) {
        return;
    }
    const AimDebug& d = m_aimDebug;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float hud = ImGuiSystem::GetHudScale();
    const float fontPx = std::round(16.0f * hud);
    const ImU32 yellow = IM_COL32(255, 210, 40, 255);
    const ImU32 cyan = IM_COL32(60, 200, 255, 255);
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    const ImU32 green = IM_COL32(60, 230, 140, 255);
    const ImU32 redText = IM_COL32(255, 90, 90, 255);
    const ImU32 panel = IM_COL32(20, 24, 40, 225);

    using namespace DirectX;
    const XMMATRIX viewM = view;
    const XMMATRIX projM = projection;
    const XMMATRIX vp = XMMatrixMultiply(viewM, projM);
    const auto project = [&](const Vector3& w, ImVec2& out) {
        const XMVECTOR v = XMVectorSet(w.x, w.y, w.z, 1.0f);
        if (XMVectorGetW(XMVector4Transform(v, vp)) <= 0.05f) return false;
        const XMVECTOR p = XMVector3Project(v, 0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projM, viewM, XMMatrixIdentity());
        out = ImVec2(vpX + XMVectorGetX(p), vpY + XMVectorGetY(p));
        return out.x >= vpX && out.y >= vpY && out.x <= vpX + vpW && out.y <= vpY + vpH;
    };
    const auto tag = [&](const ImVec2& at, const char* text, ImU32 color) {
        const ImVec2 size = font->CalcTextSizeA(fontPx, 1000.0f, 0.0f, text);
        const ImVec2 p(at.x - size.x * 0.5f, at.y);
        drawList->AddRectFilled(ImVec2(p.x - 6.0f, p.y - 3.0f), ImVec2(p.x + size.x + 6.0f, p.y + size.y + 3.0f), panel, 5.0f);
        drawList->AddText(font, fontPx, p, color, text);
    };

    // 名札: 置くマス(マスの手前の縁の真ん中あたり)・壁を立てる辺。
    {
        ImVec2 s;
        const Vector3 cellCenter((static_cast<float>(d.cellX) + 0.5f) * gridSize, d.cellY, (static_cast<float>(d.cellZ) + 0.5f) * gridSize);
        if (project(cellCenter, s)) {
            tag(ImVec2(s.x, s.y + fontPx * 0.6f), U8(u8"置くマス"), yellow);
        }
        if (d.isWall) {
            const Vector3 edgeMid(d.chosen.position.x, kBuildingGroundY + static_cast<float>(d.chosen.gridCoord.y) * rise + 2.0f, d.chosen.position.z);
            if (project(edgeMid, s)) {
                tag(ImVec2(s.x, s.y + fontPx * 0.4f), U8(u8"壁を立てる辺"), cyan);
            }
        }
    }

    // 表の中身。マスの場所はキャラから見た向き(カメラの向きで前後左右)。
    const Vector3 f = BuildingManager::GetWallForward(d.cameraYaw);
    const Vector3 r = BuildingManager::GetWallRight(d.cameraYaw);
    const int footX = static_cast<int>(std::floor(m_playerObject ? m_playerObject->GetTransform().GetPosition().x / gridSize : 0.0f));
    const int footZ = static_cast<int>(std::floor(m_playerObject ? m_playerObject->GetTransform().GetPosition().z / gridSize : 0.0f));
    const int ddx = d.cellX - footX;
    const int ddz = d.cellZ - footZ;
    const int ahead = ddx * static_cast<int>(std::lround(f.x)) + ddz * static_cast<int>(std::lround(f.z));
    const int toRight = ddx * static_cast<int>(std::lround(r.x)) + ddz * static_cast<int>(std::lround(r.z));
    std::string place;
    if (ahead == 0 && toRight == 0) place = U8(u8"今いるマス");
    else {
        if (ahead > 0) place += U8(u8"前");
        else if (ahead < 0) place += U8(u8"後ろ");
        if (toRight > 0) place = U8(u8"右") + place;
        else if (toRight < 0) place = U8(u8"左") + place;
    }

    std::vector<std::pair<std::string, ImU32>> rows;
    rows.emplace_back(U8(u8"置き場所の決め方"), white);
    rows.emplace_back(std::string(U8(u8"置くマス　　")) + place + (d.blocked ? U8(u8"（壁越しなので今いるマス）") : (d.heightReason == AimHeightReason::Ceiling ? U8(u8"（カーソルが今いるマスの天井を通った）") : U8(u8"（カーソルが指しているマス）"))), yellow);
    if (d.isWall) {
        // 辺の向き(キャラから見て、そのマスのどの側か)。
        const Vector3 edgeDir(d.chosen.position.x - (static_cast<float>(d.cellX) + 0.5f) * gridSize, 0.0f,
                              d.chosen.position.z - (static_cast<float>(d.cellZ) + 0.5f) * gridSize);
        const float a = edgeDir.x * f.x + edgeDir.z * f.z;
        const float b = edgeDir.x * r.x + edgeDir.z * r.z;
        const char* side = (std::abs(a) >= std::abs(b)) ? (a < 0.0f ? U8(u8"手前") : U8(u8"奥")) : (b > 0.0f ? U8(u8"右") : U8(u8"左"));
        rows.emplace_back(std::string(U8(u8"壁を立てる辺　")) + side + U8(u8"（キャラ側の辺でカーソルに近い方）"), cyan);
    }
    char buffer[160];
    const char* heightWhy = U8(u8"立っている高さ");
    if (d.heightReason == AimHeightReason::StairsContinue) heightWhy = U8(u8"立っている階段の続き");
    else if (d.heightReason == AimHeightReason::CursorAbove) heightWhy = U8(u8"カーソルが1段上を指している");
    else if (d.heightReason == AimHeightReason::CursorHeight) heightWhy = U8(u8"カーソルが指している高さ");
    else if (d.heightReason == AimHeightReason::CursorHeightNoSupport) heightWhy = U8(u8"カーソルの高さには支えが無いので、もう一方");
    else if (d.heightReason == AimHeightReason::Ceiling) heightWhy = U8(u8"カーソルが今いるマスの天井を通った");
    std::snprintf(buffer, sizeof(buffer), U8(u8"高さ　　　　%d段目（%s）"), d.chosen.gridCoord.y, heightWhy);
    rows.emplace_back(buffer, white);
    if (d.chosen.type == BuildingType::Stairs) {
        // 登る向きはカメラの向きなので、キャラから見るといつも「奥へ」。
        rows.emplace_back(std::string(U8(u8"登る向き　　奥へ")) + U8(u8"（カメラの向き）"), white);
    }
    const PlaceDenyReason deny = GetPlacementDenyReason(d.chosen);
    if (deny == PlaceDenyReason::None || (deny == PlaceDenyReason::NoSupport && m_placementShowUnsupported)) {
        rows.emplace_back(deny == PlaceDenyReason::None ? U8(u8"結果　　　　置ける") : U8(u8"結果　　　　支えが無い（赤で見せる）"),
                          deny == PlaceDenyReason::None ? green : redText);
    }
    else {
        rows.emplace_back(std::string(U8(u8"結果　　　　")) + GetPlaceDenyText(deny), redText);
    }

    float width = 0.0f;
    for (const auto& row : rows) width = std::max(width, font->CalcTextSizeA(fontPx, 10000.0f, 0.0f, row.first.c_str()).x);
    const float lineH = fontPx * 1.5f;
    const float x = vpX + vpW - width - 36.0f * hud;
    float y = vpY + vpH * 0.16f;
    drawList->AddRectFilled(ImVec2(x - 12.0f, y - 8.0f), ImVec2(x + width + 12.0f, y + lineH * static_cast<float>(rows.size()) + 4.0f), panel, 8.0f);
    for (const auto& row : rows) {
        drawList->AddText(font, fontPx, ImVec2(x, y), row.second, row.first.c_str());
        y += lineH;
    }
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本: PLACE_RULE new|legacy|aim … フリービルドの置き方を選ぶ(初めは new。aim = 照準で選ぶ)。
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
    // AIM_DEBUG 0|1 … 照準で選ぶ置き方の線と点を描くか(撮影用)。
    if (command == "AIM_DEBUG") {
        int on = 1;
        args >> on;
        SetAimDebugVisible(on != 0);
        m_debugScriptStatus = command + ": OK";
        return true;
    }
    if (command != "PLACE_RULE") {
        return false;
    }
    std::string value;
    args >> value;
    SetPlacementRule(value == "legacy" ? 1 : (value == "aim" ? 2 : 0));
    m_aimLastValid = false;
    RefreshWallPreview();
    m_debugScriptStatus = command + ": OK";
    return true;
}
#endif // GAME_ENABLE_DEBUG_UI
