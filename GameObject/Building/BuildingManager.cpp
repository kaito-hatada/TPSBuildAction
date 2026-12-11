// -----------------------------
//  建てた物(壁・床・階段)の一覧の管理。
//  置けるか(重なり)・支え(根本判定)・崩れる・編集で宙に浮くか・照準の先のピース探し・キャラとの当たり判定を受け持つ。
// -----------------------------

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Building/BuildingManager.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_map>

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
    RememberBroken(record.placement);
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
    // 崩れる途中の物も消す。
    for (PendingCollapse& pending : m_pendingCollapse) {
        if (pending.gameObject) {
            pending.gameObject->Destroy();
        }
    }
    m_pendingCollapse.clear();
    m_recentlyBroken.clear();
    InvalidateRootCache();
}

bool BuildingManager::RemovePiece(BuildingPieceComponent* component)
{
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (m_pieces[i].component != component) {
            continue;
        }
        RememberBroken(m_pieces[i].placement);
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

bool BuildingManager::ResolvePlayerCollision(Vector3& position, const PlayerBodyShape& shape) const
{
    // 高さを分けない判定(近くの床・階段を探す範囲)には、体のいちばん太い段の半径を使う。
    const float radius = shape.BodyRadius();
    const float height = shape.torsoTop;
    if (radius <= 0.0f || height <= 0.0f) {
        return false;
    }

    bool resolvedAny = false;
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

        // 階段の真下(踏み面よりずっと低い位置)にいる時は対象外にする。そうしないと、
        // 階段の下の地面から、隣の壁を「階段に埋もれた壁」として素通りできてしまう。
        constexpr float kStairsUnderMargin = 30.0f;
        float stairsTopY = 0.0f;
        if (TryGetStairsTopY(stairsRecord.placement, position, radius, stairsTopY)
            && position.y >= stairsTopY - kStairsUnderMargin) {
            nearbyStairsSupportTopY = std::max(nearbyStairsSupportTopY, stairsTopY);
        }
    }

    // 床(Floor)の上に立っているか。立っている間は、その床の高さ以下で終わる壁セル
    // (床の縁の真下にある壁)を押し返さない。壁セルの判定には上下に余白があるため、
    // 床と壁の上面がそろった継ぎ目が「見えない段差」になりジャンプが必要になっていた。
    // 空中(ジャンプで壁を越えようとしている時)は対象外なので、壁の越えやすさは変わらない。
    constexpr float kStandingSurfaceTolerance = 1.0f;
    bool standingOnFloor = std::abs(nearbyStairsSupportTopY - playerBottomY) <= kStandingSurfaceTolerance;
    // 床の少し上まで降りてきた時も同じ。壁セルの上の余白で押し戻すと、足元の円が体より小さいので
    // 床の端から離れてしまい、ジャンプで着地できなかった。上に床が無い壁の越えやすさは変わらない。
    for (const BuildingPieceRecord& floorRecord : m_pieces) {
        if (standingOnFloor) {
            break;
        }
        if (floorRecord.placement.type != BuildingType::Floor || floorRecord.placement.isMarker
            || !floorRecord.gameObject || floorRecord.gameObject->IsDestroyRequested()) {
            continue;
        }
        const float landingHeight = floorRecord.placement.Rise() / 3.0f * 0.25f;
        for (const CollisionRect& rect : MakeActiveCollisionRects(floorRecord.placement)) {
            const float heightAboveFloor = playerBottomY - (rect.center.y + rect.halfY);
            if (heightAboveFloor >= -kStandingSurfaceTolerance && heightAboveFloor <= landingHeight
                && position.x >= rect.center.x - rect.halfX - radius && position.x <= rect.center.x + rect.halfX + radius
                && position.z >= rect.center.z - rect.halfZ - radius && position.z <= rect.center.z + rect.halfZ + radius) {
                standingOnFloor = true;
                break;
            }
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
            // 上下の余白は、マスとマスのつなぎ目・壁の上下の端にだけ付ける。編集で開けた穴に面する側には付けない
            // (2026-11-21。穴の上に残ったマスの余白で穴が低くなり、体の高さ 53 では高さ 60 の扉をくぐれなかった。
            //  通れる形の決まり EditPatterns の passable は余白なしの穴の高さで決めているので、それとそろえる)。
            // 段 0 が上・段 2 が下。
            const float verticalPadding = record.placement.Rise() / 3.0f * 0.25f;
            const bool openBelow = row < 2 && !record.placement.wallCells[(row + 1) * 3 + column];
            const bool openAbove = row > 0 && !record.placement.wallCells[(row - 1) * 3 + column];
            const float cellBottomY = rect.center.y - rect.halfY - (openBelow ? 0.0f : verticalPadding);
            const float cellTopY = rect.center.y + rect.halfY + (openAbove ? 0.0f : verticalPadding);

            if (rect.center.y + rect.halfY <= nearbyStairsSupportTopY + m_stairsStepUpHeight) {
                // このWallセルの上端が、近くのStairsが今この位置で提供している支持面から
                // 段差として登れる高さまでに収まっている(=階段の下に埋もれている・階段の頂上の
                // 先の壁の上へ登る所)ため、登る妨げにならないよう押し返しをスキップする。
                // 前は下端で見ていたので、階段の面より上へ突き出した壁のマス(階段の横に建てた壁)まで
                // 素通りでき、階段の中ほどから横の壁をすり抜けて外へ出ていた(2026-11-09 依頼者指摘)。
                continue;
            }

            if (playerTopY < cellBottomY || playerBottomY > cellTopY) {
                continue;
            }

            if (standingOnFloor && rect.center.y + rect.halfY <= playerBottomY + kStandingSurfaceTolerance) {
                continue;
            }

            // このセルの高さに掛かる段(脚・胴)の半径で押し返す(10/3 案B: 高さごとに太さが違う)。
            const float cellRadius = shape.RadiusForSpan(cellBottomY - playerBottomY, cellTopY - playerBottomY);
            if (cellRadius <= 0.0f) {
                continue;
            }
            const float radiusSquared = cellRadius * cellRadius;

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
                const float push = cellRadius - distance;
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
                    position.x = (pushLeft < pushRight) ? (minX - cellRadius) : (maxX + cellRadius);
                }
                else {
                    position.z = (pushBack < pushFront) ? (minZ - cellRadius) : (maxZ + cellRadius);
                }

                resolvedAny = true;
                break;
            }
        }
    }

    return resolvedAny;
}

// -----------------------------
//  頭の円(半径10・足元から55)がFloorの板の中に入っているかを返す(9/17 依頼者確定)。
//  階段の上に床を置いた時に床をすり抜けない・頭がめり込まないようにするための判定。
//  ・体の半径(18)ではなく頭の円で見るので、編集で開けた穴の下は今までどおり通れる。
//  ・呼び出し側(PlayerBuildingCollisionComponent)は「入る向きの成分だけ打ち消す」。
//    押し出すと、めり込み→押し戻しの繰り返しでキャラとカメラが震えるため採用しない。
//  ・段差として登れる高さ(kBodyBlockMinHeight)より上の板だけを見るので、少し高い床へ
//    普通に乗る動き・1段上の床の下をくぐる動きは妨げない。
// -----------------------------
bool BuildingManager::IsHeadInsideFloorSlab(const Vector3& position, float lastGroundedY, bool fallingFromLedge) const
{
    constexpr float kBodyBlockMinHeight = 20.0f;
    const float radius = m_playerShape.headRadius;
    const float feetY = position.y;
    const float headY = position.y + m_playerShape.headTop;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.isMarker || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // 階段(斜面)。踏み面が体の高さに掛かる所へは進めない(9/17 依頼者確定)。
        //  ・踏み面が頭より上 = 階段の下に潜り込めるので通す。
        //  ・踏み面が「登れる高さ」以下 = そのまま歩いて乗れるので通す。登れる高さの基準は
        //    直近で接地していた面(lastGroundedY)。これにより、地面からジャンプしても
        //    階段の高い所へは入れない(=ジャンプで階段の上に乗れない)。
        if (record.placement.type == BuildingType::Stairs) {
            // ここは「体が斜面に入るか」の判定で、前へ届く長さは頭の太さとは別物。頭の半径を
            // 小さくすると止まる位置だけ奥へずれ、足場の判定と食い違って階段の上で止まった後に
            // 下へ抜けた(10/3)。調整済みの値(10)のまま固定し、頭の半径の調整から切り離す。
            constexpr float stairsReach = kPlayerHeadRadius;
            const float halfSize = std::max(1.0f, record.placement.gridSize) * 0.5f;
            const float slope = record.placement.StairsSlope();   // 斜面の傾き(高さ ÷ 奥行き)。ふだんは 1
            const Vector3 right = GetWallRight(record.placement.yawQuarterTurns);
            const Vector3 forward = GetWallForward(record.placement.yawQuarterTurns);
            const Vector3 toPlayer = position - record.placement.position;
            const float lateral = toPlayer.Dot(right);
            const float along = toPlayer.Dot(forward);
            if (std::abs(lateral) > halfSize + stairsReach) {
                continue;
            }

            // 基準は「直近で接地していた面」。今の足元(ジャンプ中は高くなる)を使うと、
            // 地面からジャンプしただけで階段の高い所へ乗れてしまう(9/17 依頼者指定②)。
            const float stepUpBaseY = lastGroundedY + m_stairsStepUpHeight;
            const float solidMinAlong = (stepUpBaseY - record.placement.position.y) / slope;
            const float solidMaxAlong = (headY - record.placement.position.y) / slope;
            const float clampedMin = std::max(solidMinAlong, -halfSize);
            const float clampedMax = std::min(solidMaxAlong, halfSize);
            if (clampedMin >= clampedMax) {
                continue;   // 登れる高さ、または頭より上(潜り込める)
            }
            // 足元が踏み面の近くより上なら止めない(そこは着地の判定が拾う。ジャンプで階段の上へ着地できる)。
            // 足元よりずっと上の踏み面は止めるので、ジャンプで階段を下からすり抜けることはない。
            float treadTopY = 0.0f;
            if (TryGetStairsTopY(record.placement, position, stairsReach, treadTopY)
                && feetY >= treadTopY - kStairsLandingMargin) {
                continue;
            }
            // 体の中心がまだ階段の手前(低い端より前)でも、体の前の端が入る所の踏み面より足元が上なら止めない。
            // 中心で見る上の判定は手前では効かないので、下の階段から跳んで足元が十分上がっていても、
            // 前の端が入った所で空中で止められていた(2026-11-11 依頼者指摘)。
            const float treadAtFrontY = record.placement.position.y + std::clamp(along + stairsReach, -halfSize, halfSize) * slope;
            if (along < -halfSize && feetY >= treadAtFrontY - kStairsLandingMargin) {
                continue;
            }
            // 体の中心の真下(斜面の外なら一番近い端)の踏み面が「登れる高さ」なら、体の前の端(stairsReach)
            // ではなく中心で見る。前の端で見ると、45度の斜面は前の端の所でさらに stairsReach だけ高いので、
            // 下端が登れる高さより stairsReach 低くないと乗れず、壁の上に置いた階段などへ「30 まで登れる」はずの
            // 段差で見えない壁に止められていた(2026-11-09 依頼者指摘)。中心が乗れば接地で踏み面の高さへ上がる。
            const float treadUnderCenterY = record.placement.position.y + std::clamp(along, -halfSize, halfSize) * slope;
            const float frontReach = (treadUnderCenterY <= stepUpBaseY) ? 0.0f : stairsReach;
            if (along + frontReach > clampedMin && along - stairsReach < clampedMax) {
                return true;
            }
            continue;
        }

        if (record.placement.type != BuildingType::Floor) {
            continue;
        }

        for (const CollisionRect& rect : MakeActiveCollisionRects(record.placement)) {
            const float slabBottomY = rect.center.y - rect.halfY;
            if (fallingFromLedge) {
                // 足場から外れて落ちている途中は、上面が足元より上の板へは引き上げてもらえない。
                // その板の横に体(脚・胴の太さ)が入る所へは進めない(開けた穴に落ちながら、奥の残った床に
                // めり込んでいた。2026-11-11 依頼者指摘)。上面が足元以下の板は着地の判定に任せる。
                constexpr float kLedgeSideTopMargin = 0.5f;
                const float slabTopY = rect.center.y + rect.halfY;
                // 落ちる前に立っていた高さより上の板(上の階段の下に敷いた床など)は見ない。FPS が低いと、
                // 階段を登る途中で1フレームだけ接地が外れ、その床の横で止められていた(StairsWall の3)。
                if (slabTopY > feetY + kLedgeSideTopMargin && slabTopY <= lastGroundedY + kLedgeSideTopMargin
                    && slabBottomY < headY) {
                    float sideRadius = m_playerShape.RadiusForSpan(slabBottomY - feetY, slabTopY - feetY);
                    if (sideRadius <= 0.0f) {
                        sideRadius = radius;   // 頭の高さだけに掛かる板は頭の円で見る
                    }
                    if (position.x > rect.center.x - rect.halfX - sideRadius
                        && position.x < rect.center.x + rect.halfX + sideRadius
                        && position.z > rect.center.z - rect.halfZ - sideRadius
                        && position.z < rect.center.z + rect.halfZ + sideRadius) {
                        return true;
                    }
                    continue;
                }
            }
            if (slabBottomY <= feetY + kBodyBlockMinHeight || slabBottomY >= headY) {
                continue;
            }
            if (position.x < rect.center.x - rect.halfX - radius
                || position.x > rect.center.x + rect.halfX + radius
                || position.z < rect.center.z - rect.halfZ - radius
                || position.z > rect.center.z + rect.halfZ + radius) {
                continue;
            }
            return true;
        }
    }

    return false;
}

// -----------------------------
//  体(半径・高さ)がピースの中へ食い込んでいるかを返す(自走検証用のすり抜け検出)。
//  乗っている・触れているだけで反応しないよう、めり込み量が kInsideMargin を超えた時だけ true。
//  階段は踏み面の下へ潜り込んでいる時だけ「中」とみなす(斜面の上を歩くのは正常)。
// -----------------------------
bool BuildingManager::IsBodyInsidePiece(const Vector3& position, float radius, float height) const
{
    constexpr float kInsideMargin = 6.0f;
    const float bodyBottomY = position.y + kInsideMargin;
    const float bodyTopY = position.y + height - kInsideMargin;
    if (bodyTopY <= bodyBottomY) {
        return false;
    }

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.isMarker || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (record.placement.type == BuildingType::Stairs) {
            const float halfSize = std::max(1.0f, record.placement.gridSize) * 0.5f;
            const Vector3 toPoint = position - record.placement.position;
            const float lateral = toPoint.Dot(GetWallRight(record.placement.yawQuarterTurns));
            const float along = toPoint.Dot(GetWallForward(record.placement.yawQuarterTurns));
            if (std::abs(lateral) > halfSize - kInsideMargin || std::abs(along) > halfSize - kInsideMargin) {
                continue;
            }
            // 斜面が体を貫いている時だけ「中」とみなす。踏み面より上に立つのも、
            // 踏み面より下(階段の下に潜り込む)のも正常なので中にはしない。
            const float treadY = record.placement.position.y + along * record.placement.StairsSlope();
            const float bodyHeadY = position.y + std::max(height, m_playerShape.headTop);
            if (treadY > position.y + kInsideMargin && treadY < bodyHeadY - kInsideMargin) {
                return true;
            }
            continue;
        }

        for (const CollisionRect& rect : MakeActiveCollisionRects(record.placement)) {
            const float rectBottomY = rect.center.y - rect.halfY;
            const float rectTopY = rect.center.y + rect.halfY;
            if (bodyTopY <= rectBottomY || bodyBottomY >= rectTopY) {
                continue;
            }

            const float closestX = std::clamp(position.x, rect.center.x - rect.halfX, rect.center.x + rect.halfX);
            const float closestZ = std::clamp(position.z, rect.center.z - rect.halfZ, rect.center.z + rect.halfZ);
            const float diffX = position.x - closestX;
            const float diffZ = position.z - closestZ;
            const float limit = std::max(0.0f, radius - kInsideMargin);
            if ((diffX * diffX + diffZ * diffZ) < limit * limit) {
                return true;
            }
        }
    }

    return false;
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

    // ジャンプで頭が板に入らないよう、頭は見た目の身長(55)・小さい円(10)で見る
    // (9/17 依頼者確定 ①: 当たり判定の高さ40のままだと見た目の頭が15めり込む)。
    const float headHeight = std::max(height, m_playerShape.headTop);
    const float headRadius = std::min(radius, m_playerShape.headRadius);

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || record.placement.isMarker
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const std::vector<CollisionRect> rects = MakeActiveCollisionRects(record.placement);
        for (const CollisionRect& rect : rects) {
            const float minX = rect.center.x - rect.halfX;
            const float maxX = rect.center.x + rect.halfX;
            const float minZ = rect.center.z - rect.halfZ;
            const float maxZ = rect.center.z + rect.halfZ;

            if (position.x < minX - headRadius
                || position.x > maxX + headRadius
                || position.z < minZ - headRadius
                || position.z > maxZ + headRadius) {
                continue;
            }

            float ceilingBottomY = rect.center.y - rect.halfY;
            if (record.placement.type == BuildingType::Stairs) {
                // 階段の箱はマスの真ん中の高さの平らな板なので、天井は「その位置の斜面の裏」で見る。
                // 平らな板のままだと、低い側から跳び乗る時に斜面はまだ低いのに頭が真ん中の板に当たって
                // 押し下げられ、突っかかっていた(2026-11-11 依頼者指摘)。
                const float half = std::max(1.0f, record.placement.gridSize) * 0.5f;
                const Vector3 forward = GetWallForward(record.placement.yawQuarterTurns);
                const Vector3 offset = position - record.placement.position;
                const float along = std::clamp(offset.x * forward.x + offset.z * forward.z, -half, half);
                ceilingBottomY = record.placement.position.y + along * record.placement.StairsSlope() - rect.halfY;
            }
            const float playerBottomY = position.y;
            const float previousPlayerTopY = previousPosition.y + headHeight;
            const float playerTopY = position.y + headHeight;

            if (playerBottomY >= ceilingBottomY
                || previousPlayerTopY > ceilingBottomY
                || playerTopY <= ceilingBottomY) {
                continue;
            }

            position.y = ceilingBottomY - headHeight - kCeilingSkin;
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
            || record.placement.isMarker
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
            // 直近の接地面から登れる高さを超える踏み面は支持面にしない(9/17 依頼者指定②:
            // 地面からジャンプしただけで階段の高い所に乗れてしまうのを防ぐ)。歩いて登る間は
            // lastGroundedY が毎フレーム更新されるので、連続して登る動きは妨げない。
            // 高さは「体の後ろの端の所の斜面」で比べる。中心の真下で比べると、FPS が低くて1フレームに大きく
            // 進んだ時(中心がもう斜面を少し登った所にある)に差が登れる高さを超え、下の階段から壁の上の階段へ
            // 乗れずに手前で止まっていた(2026-11-11 依頼者指摘)。
            const float stairsHalf = std::max(1.0f, record.placement.gridSize) * 0.5f;
            const Vector3 toStairs = position - record.placement.position;
            const float stairsAlong = toStairs.Dot(GetWallForward(record.placement.yawQuarterTurns));
            const float gateTopY = record.placement.position.y + std::clamp(stairsAlong - radius, -stairsHalf, stairsHalf) * record.placement.StairsSlope();
            if (!ignoreUnassistedStepGate && (gateTopY - lastGroundedY) > m_stairsStepUpHeight) {
                continue;
            }
            if (position.y < gateTopY - std::max(kStepTolerance, m_stairsStepUpHeight)) {
                continue;
            }
        }
        else {
            float floorCellTopY = 0.0f;
            if (!TryGetFloorPieceSupportTopY(record.placement, position, radius, floorCellTopY)) {
                continue;
            }

            topY = floorCellTopY;
            if (!ignoreUnassistedStepGate && (topY - lastGroundedY) > kMaxUnassistedStepUp) {
                // よじ登りを使わない限り、この高さの床には支持を与えない。
                continue;
            }
        }

        // 階段は「登れる高さ(30)」まで下から乗れる(進めるかの判定 IsHeadInsideFloorSlab と同じ高さ。
        // 20 のままだと、差が 20〜30 の階段の下端へは進めるのに持ち上がらず、斜面の中で止まった。2026-11-09)。
        // 階段は上で体の後ろの端の斜面で確かめたので、ここは床だけ。
        if (record.placement.type != BuildingType::Stairs && position.y < topY - kStepTolerance) {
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
            || record.placement.isMarker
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
    bool fellFromLedge,
    float& outTopY) const
{
    if (previousPosition.y < position.y) {
        bool foundWhileRising = TryGetFloorSupportTopY(position, radius, lastGroundedY, ignoreUnassistedStepGate, outTopY);
        // 上昇中でも、前へ進んで斜面が足元に追いついたら階段へ着地する(空中で止まらないように)。
        for (const BuildingPieceRecord& record : m_pieces) {
            if (record.placement.type != BuildingType::Stairs || record.placement.isMarker
                || !record.gameObject || record.gameObject->IsDestroyRequested()) {
                continue;
            }
            float topY = 0.0f;
            if (!ignoreUnassistedStepGate && TryGetStairsTopY(record.placement, position, radius, topY)
                && position.y >= topY - kStairsLandingMargin && position.y <= topY
                && (!foundWhileRising || topY > outTopY)) {
                outTopY = topY;
                foundWhileRising = true;
            }
        }
        return foundWhileRising;
    }

    constexpr float kStepTolerance = 20.0f;
    constexpr float kMaxUnassistedStepUp = 20.0f;

    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.type != BuildingType::Floor && record.placement.type != BuildingType::Stairs)
            || record.placement.isMarker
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
            // 直近の接地面から登れる高さを超える踏み面は支持面にしない(9/17 依頼者指定②)。
            // ただし上から降りてきた時は着地できる(足元より下の踏み面をすり抜けないように)。
            // 前へ進むと踏み面も上がるので、少し下までは着地に含める。
            const bool landingFromAbove = previousPosition.y >= topY - kStairsLandingMargin;
            if (!ignoreUnassistedStepGate && !landingFromAbove && (topY - lastGroundedY) > m_stairsStepUpHeight) {
                continue;
            }
        }
        else {
            float floorCellTopY = 0.0f;
            if (!TryGetFloorPieceSupportTopY(record.placement, position, radius, floorCellTopY)) {
                continue;
            }

            topY = floorCellTopY;
            // 前フレームで足元が上面以上にあった(上から降りてきた = 通常の着地)なら、段差の制限は掛けない。
            // 制限は「足元より上の床へ下から引き上げない(ジャンプで1マスの床へ乗れない)」ためのもの。
            // 上から降りてきた場合まで外すと、階段の途中からジャンプして高台の上へ出た時に、
            // 高台の床をすり抜けて中へ落ちていた(直近の接地面=階段の途中から20以上高いため)。
            // ジャンプの最高点は約80で1マス(90)に届かないため、地面からのジャンプで床へ乗れるようにはならない。
            const bool landingFromAbove = previousPosition.y >= topY;
            if (!ignoreUnassistedStepGate && !landingFromAbove && (topY - lastGroundedY) > kMaxUnassistedStepUp) {
                continue;
            }
        }

        // 足場から外れて落ちている間は、足元が既に上面より下の床へ引き上げない。
        // 階段は対象外(斜面なので踏み面が足元より少し上になることがあり、乗れなくなる)。
        if (fellFromLedge && record.placement.type == BuildingType::Floor && previousPosition.y < topY) {
            continue;
        }

        // 階段は「登れる高さ(30)」まで下から乗れる(TryGetFloorSupportTopY と同じ。2026-11-09)。
        const float stepTolerance = (record.placement.type == BuildingType::Stairs)
            ? std::max(kStepTolerance, m_stairsStepUpHeight) : kStepTolerance;
        const bool currentlyNearOrAboveSupport = position.y >= topY - stepTolerance;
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
            || record.placement.isMarker
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        if (record.placement.type == BuildingType::Stairs) {
            // 階段は 45 度の斜面。以前は MakeActiveCollisionRects(= セル中心高さの 90x90 の水平な板)で
            // 天井を判定していたため、下り階段の終端の谷など「踏み面が足元より下」の場所でも頭上
            // (セル中心の高さ)に架空の天井があると誤認し、カメラの注視点を足元近くまで下げていた
            // (カメラが背中に密着し腰より下しか写らない)。問い合わせ位置の真上にある踏み面スラブの裏側だけを天井候補にする。
            const float halfSize = std::max(1.0f, record.placement.gridSize) * 0.5f;
            const Vector3 toPoint = position - record.placement.position;
            const float lateral = toPoint.Dot(GetWallRight(record.placement.yawQuarterTurns));
            const float along = toPoint.Dot(GetWallForward(record.placement.yawQuarterTurns));
            // 横方向は床と同じく半径ぶん広げる。斜面方向は広げない(広げると端の高さの棚ができる)。
            if (std::abs(lateral) > halfSize + radius || std::abs(along) > halfSize) {
                continue;
            }
            const float treadY = record.placement.position.y + along * record.placement.StairsSlope();   // TryGetStairsTopY と同じ理想対角線
            const float bottomY = treadY - std::max(1.0f, record.placement.size.y);
            if (bottomY <= minBottomY) {
                continue;
            }
            if (!found || bottomY < nearestBottomY) {
                nearestBottomY = bottomY;
                found = true;
            }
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
    float maxDistance,
    bool wholeForType,
    BuildingType wholeType)
{
    BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (BuildingPieceRecord& record : m_pieces) {
        if (!record.placement.isEditable || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // 持っている建築と同じ種類は、開けた穴も含めた全体の箱で当てる(穴を見ても編集の相手にする)。
        const std::vector<CollisionRect> rects = (wholeForType && record.placement.type == wholeType)
            ? std::vector<CollisionRect>{ MakeCollisionRect(record.placement) }
            : MakeActiveCollisionRects(record.placement);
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
    float maxDistance,
    bool skipMarkers,
    float* outDistance)
{
    BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }
        if (skipMarkers && record.placement.isMarker) {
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

    if (nearest && outDistance) {
        *outDistance = nearestDistance;
    }
    return nearest;
}

const BuildingPieceRecord* BuildingManager::FindWallAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float& outDistance) const
{
    const BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (record.placement.type != BuildingType::Wall || record.placement.isMarker
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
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

    if (nearest) {
        outDistance = nearestDistance;
    }
    return nearest;
}

const BuildingPieceRecord* BuildingManager::FindDestructiblePieceAlongRay(
    const Vector3& origin,
    const Vector3& direction,
    float maxDistance,
    float maxLateralDistance,
    bool wholeForType,
    BuildingType wholeType) const
{
    (void)maxLateralDistance;

    const BuildingPieceRecord* nearest = nullptr;
    float nearestDistance = maxDistance;

    for (const BuildingPieceRecord& record : m_pieces) {
        if ((record.placement.isFixedGeometry && !record.placement.isBreakable)
            || record.placement.isMarker || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            // ステージ側の固定ジオメトリは、プレイヤーが破壊できるピースから除外する。
            // ただし「壊せる」印(BREAKABLE)の付いたステージの壁・床は X で壊せる(docs/動く壁に乗る_仕様書.md §3)。
            continue;
        }

        // 持っている建築と同じ種類は、開けた穴も含めた全体の箱で当てる(穴を見ても こわす の相手にする)。
        const std::vector<CollisionRect> rects = (wholeForType && record.placement.type == wholeType)
            ? std::vector<CollisionRect>{ MakeCollisionRect(record.placement) }
            : MakeActiveCollisionRects(record.placement);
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
    bool forCamera,
    CameraProbeDebugInfo* outDebug) const
{
    bool found = false;
    float nearestDistance = maxDistance;
    if (outDebug) {
        *outDebug = CameraProbeDebugInfo{};
    }

    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        // PlayerSpawn / Goal マーカーは参照点であって障害物ではない。
        //  小さな床ピースで表現されているため、除外しないとスポーン地点に立った
        //  瞬間カメラがマーカーに当たって手前へ寄ってしまう。
        if (forCamera && record.placement.isMarker) {
            continue;
        }
        // 半透明(ガラス)の壁は向こうが見えるので、カメラは通り抜けてよい(外周の壁の前に立っても
        // カメラがキャラの真後ろへ寄らない)。キャラの当たり判定・建築の照準は普通の壁と同じ。
        if (forCamera && record.placement.isGlass) {
            continue;
        }

        // カメラ用の遮蔽は 壁 / 床 / 階段 すべてを対象にする。
        //  以前は「壁だけ」にしていたが、ピッチが見下ろし 8.6 度までしか無く
        //  下り坂でカメラを斜面の上へ逃がせなかったため、階段を遮蔽に入れると
        //  背中へ張り付いてしまうという副作用への対症療法だった。
        //  ピッチを ±80 度へ広げた今は、階段を含めるのが正しい挙動になる。
        if (forCamera && record.placement.type == BuildingType::Stairs) {
            // 階段は 45 度に傾いた薄いスラブ。AABB では表現できないので専用の判定を使う。
            float stairsHit = nearestDistance;
            bool insideOrigin = false;
            if (outDebug) {
                ++outDebug->stairsConsidered;
            }
            if (TryGetStairsSlabHitDistance(
                    record.placement, origin, direction, nearestDistance, inflate,
                    stairsHit, insideOrigin)) {
                nearestDistance = stairsHit;
                found = true;
                if (outDebug) {
                    ++outDebug->stairsHit;
                    // [一時診断] 始点がスラブ内側だったフレーム数。修正1が効いていれば 0 になる。
                    if (insideOrigin) {
                        ++outDebug->stairsInsideOriginSkipped;
                    }
                }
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
                if (outDebug) {
                    ++outDebug->rectHit;
                }
            }
        }
    }

    if (found) {
        outDistance = nearestDistance;
    }
    return found;
}

BuildingPieceComponent* BuildingManager::FindBulletHit(const Vector3& origin, const Vector3& direction, float maxDistance,
    float radius, float& outDistance) const
{
    BuildingPieceComponent* hit = nullptr;
    float nearest = maxDistance;
    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested() || !record.component
            || record.placement.isMarker || record.placement.isRespawnZone) {
            continue;
        }
        if (record.placement.type == BuildingType::Stairs) {
            float stairsHit = nearest;
            bool insideOrigin = false;
            if (TryGetStairsSlabHitDistance(record.placement, origin, direction, nearest, radius, stairsHit, insideOrigin)) {
                nearest = stairsHit;
                hit = record.component;
            }
            continue;
        }
        for (CollisionRect rect : MakeActiveCollisionRects(record.placement)) {
            rect.halfX += radius;
            rect.halfY += radius;
            rect.halfZ += radius;
            float d = nearest;
            if (TryGetRayHitDistance(rect, origin, direction, nearest, d)) {
                nearest = d;
                hit = record.component;
            }
        }
    }
    if (hit) {
        outDistance = nearest;
    }
    return hit;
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
        // StageEditer: 編集不可のステージのピースだけが地面。エディタの Play でプレイヤーが置いた階段
        // (編集不可・固定の形ではない)は地面にしない(前は地面扱いで、宙に置けていた。2026-11-12)。
        return !placement.isEditable && placement.isFixedGeometry;
    case RootMode::GroundPlaneAndFixed:
    default:
        return placement.gridCoord.y <= 0 || placement.isFixedGeometry;
    }
}

bool BuildingManager::SupportsWithRects(
    const BuildingPiecePlacement& supporter, const std::vector<CollisionRect>& supporterRects,
    const BuildingPiecePlacement& supportee, const std::vector<CollisionRect>& supporteeRects)
{
    if (supporterRects.empty() || supporteeRects.empty()) {
        return false;
    }

    // 階段の支えの箱は MakeSupportRects が斜面の両端の線で作る(マスの高さいっぱいには広げない)。
    const std::vector<CollisionRect>& ra = supporterRects;
    const std::vector<CollisionRect>& rb = supporteeRects;

    if (supporter.type == BuildingType::Stairs || supportee.type == BuildingType::Stairs) {
        // 階段の端の線は、角(点)だけで触れている物を支えにしない(壁の「角だけの支えは認めない」と同じ考え。
        // 真上のマスの階段が、低い端の角だけ下の壁の端に触れて置けていた)。横のどちらかの向きに 0.2 マス以上重なる時だけ。
        const float minOverlap = std::max(1.0f, std::max(supporter.gridSize, supportee.gridSize)) * 0.2f;
        bool touching = false;
        for (const CollisionRect& a : ra) {
            for (const CollisionRect& b : rb) {
                if (!AreBoundsAdjacent(a, b)) {
                    continue;
                }
                const float overlapX = std::min(a.center.x + a.halfX, b.center.x + b.halfX) - std::max(a.center.x - a.halfX, b.center.x - b.halfX);
                const float overlapZ = std::min(a.center.z + a.halfZ, b.center.z + b.halfZ) - std::max(a.center.z - a.halfZ, b.center.z - b.halfZ);
                if (overlapX >= minOverlap || overlapZ >= minOverlap) {
                    touching = true;
                    break;
                }
            }
            if (touching) {
                break;
            }
        }
        if (!touching) {
            return false;
        }
    }
    else if (!AnyBoundsAdjacent(ra, rb)) {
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
    const float gv = std::max(1.0f, supportee.Rise());   // 縦の目安は1段の高さ

    // supporter が supportee を「上からぶら下げているだけ」なら支えとみなさない。
    if (aMinY > bCenterY + gv * 0.4f) {
        return false;
    }
    // 壁は「真下の支え」だけで立つ(9/16 依頼者指定 ②)。床/階段は壁の底辺の高さにある時だけ支え、
    // 壁どうしも下に積まれている時だけ支えとみなす。横に並んでいるだけ・ステージ壁の端に
    // くっついているだけでは、宙に浮いた壁が置けてしまうため支えにしない。
    if (supportee.type == BuildingType::Wall
        && (supporter.type == BuildingType::Floor || supporter.type == BuildingType::Stairs
            || supporter.type == BuildingType::Wall)) {
        if (aMaxY > bMinY + gv * 0.3f) {
            return false;
        }

        // 壁の向きに沿った重なりが無い(角だけ触れている)支えは認めない。
        // 斜め下の床の角に触れているだけで、宙に浮いた壁が置けてしまうため。
        const bool wallRunsAlongZ = (std::abs(supportee.yawQuarterTurns) % 2) != 0;
        const auto spanRange = [wallRunsAlongZ](const std::vector<CollisionRect>& v, float& outMin, float& outMax) {
            outMin = 1.0e30f;
            outMax = -1.0e30f;
            for (const CollisionRect& r : v) {
                const float center = wallRunsAlongZ ? r.center.z : r.center.x;
                const float half = wallRunsAlongZ ? r.halfZ : r.halfX;
                outMin = std::min(outMin, center - half);
                outMax = std::max(outMax, center + half);
            }
        };
        float aMinS = 0.0f, aMaxS = 0.0f, bMinS = 0.0f, bMaxS = 0.0f;
        spanRange(ra, aMinS, aMaxS);
        spanRange(rb, bMinS, bMaxS);
        if (std::min(aMaxS, bMaxS) - std::max(aMinS, bMinS) < g * 0.2f) {
            return false;
        }
    }
    return true;
}

bool BuildingManager::PieceSupports(const BuildingPiecePlacement& supporter, const BuildingPiecePlacement& supportee)
{
    return SupportsWithRects(supporter, MakeSupportRects(supporter),
        supportee, MakeSupportRects(supportee));
}

// -----------------------------
//  支え合いの判定に使う箱。壁・床は編集で開けたマスも含めた「形の全体」で支える
//  (docs/編集の見直し_仕様書.md §5。全パターンを開けられるので、開け方しだいで急に崩れないように)。
//  プレイヤーとの当たり判定は今までどおりマスごと(MakeActiveCollisionRects)。
// -----------------------------
std::vector<BuildingManager::CollisionRect> BuildingManager::MakeSupportRects(const BuildingPiecePlacement& placement)
{
    // 階段は斜面の「低い端の線」と「高い端の線」の2本で支え合う。マスの高さいっぱいの箱で見ると、
    // 真上のマスの階段(低い端どうしが反対側の辺で離れている)まで支えがあることになり、空中に置けていた
    // (2026-11-11 依頼者指摘)。続けて前に登る階段・壁や床の上の階段・高い端の上の床は今までどおり支え合う。
    if (placement.type == BuildingType::Stairs) {
        const float half = std::max(1.0f, placement.gridSize) * 0.5f;
        const Vector3 forward = GetWallForward(placement.yawQuarterTurns);
        const Vector3 right = GetWallRight(placement.yawQuarterTurns);
        constexpr float kEdgeHalf = 1.0f;
        const bool rightAlongX = std::abs(right.x) > 0.5f;
        std::vector<CollisionRect> edges(2);
        for (int i = 0; i < 2; ++i) {
            const float s = (i == 0) ? -1.0f : 1.0f;   // 0 = 低い端、1 = 高い端
            CollisionRect& r = edges[static_cast<std::size_t>(i)];
            r.center = placement.position + forward * (half * s) + Vector3(0.0f, placement.Rise() * 0.5f * s, 0.0f);
            r.halfX = rightAlongX ? half : kEdgeHalf;
            r.halfZ = rightAlongX ? kEdgeHalf : half;
            r.halfY = kEdgeHalf;
        }
        return edges;
    }
    BuildingPiecePlacement whole = placement;
    whole.wallCells.fill(true);
    whole.floorCells.fill(true);
    return MakeActiveCollisionRects(whole);
}

// 根元判定：幅優先探索（地面から辿り着くか）
// 作り直すときは、物が置かれた・壊れた時
void BuildingManager::EnsureRootCache() const
{
    if (m_rootCacheValid) {
        return;
    }
    const std::size_t n = m_pieces.size();
    m_rectsCache.clear();
    m_rectsCache.reserve(n);
    for (const BuildingPieceRecord& r : m_pieces) {
        m_rectsCache.push_back(MakeSupportRects(r.placement));
    }

    if (m_supportRule == SupportRule::Lines) {
        // 新しい判定: 表を作ってたどり、ピースの全部の塊が届いていれば「根元あり」。
        BuildConnectivity(m_connectivityCache, nullptr, nullptr, nullptr);
        m_rootedCache.assign(n, true);
        for (const BuildingConnectivity::Node& node : m_connectivityCache.GetNodes()) {
            if (node.step < 0 && node.pieceIndex >= 0 && static_cast<std::size_t>(node.pieceIndex) < n) {
                m_rootedCache[static_cast<std::size_t>(node.pieceIndex)] = false;
            }
        }
        m_rootCacheValid = true;
        return;
    }

    ComputeLegacyRoots(m_rectsCache, m_rootedCache, nullptr, nullptr, nullptr, nullptr, nullptr);
    m_rootCacheValid = true;
}

// 今の判定のたどり方。地面(IsRootAnchor)から始め、毎回すべてのピースと「支えているか」を比べる(ピース数の2乗)。
void BuildingManager::ComputeLegacyRoots(const std::vector<std::vector<CollisionRect>>& rects, std::vector<bool>& outRooted,
    std::vector<int>* outParent, std::vector<int>* outStep, std::vector<int>* outOrder, std::size_t* outComparisons,
    const BuildingPieceComponent* excluded) const
{
    const std::size_t n = m_pieces.size();
    auto alive = [excluded](const BuildingPieceRecord& r) {
        return r.gameObject && !r.gameObject->IsDestroyRequested() && (!excluded || r.component != excluded);
    };

    outRooted.assign(n, false);
    if (outParent) outParent->assign(n, -1);
    if (outStep) outStep->assign(n, -1);
    if (outOrder) outOrder->clear();
    std::size_t comparisons = 0;
    std::vector<std::size_t> queue;
    queue.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        if (alive(m_pieces[i]) && IsRootAnchor(m_pieces[i].placement)) {
            outRooted[i] = true;
            if (outStep) (*outStep)[i] = 0;
            queue.push_back(i);
        }
    }
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        const std::size_t cur = queue[qi];
        if (outOrder) outOrder->push_back(static_cast<int>(cur));
        for (std::size_t j = 0; j < n; ++j) {
            if (outRooted[j] || !alive(m_pieces[j])) {
                continue;
            }
            ++comparisons;
            if (SupportsWithRects(m_pieces[cur].placement, rects[cur],
                    m_pieces[j].placement, rects[j])) {
                outRooted[j] = true;
                if (outParent) (*outParent)[j] = static_cast<int>(cur);
                if (outStep) (*outStep)[j] = (*outStep)[cur] + 1;
                queue.push_back(j);
            }
        }
    }
    if (outComparisons) *outComparisons = comparisons;
}

std::vector<bool> BuildingManager::ComputeRootedFlags() const
{
    EnsureRootCache();
    return m_rootedCache;
}

bool BuildingManager::FindFloatingEditCells(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::array<bool, 9>& outFloating) const
{
    if (m_supportRule == SupportRule::Lines) {
        return FindFloatingEditCellsByLines(target, edited, outFloating);
    }
    return FindFloatingCellsWith(target, edited, nullptr, nullptr, outFloating);
}

bool BuildingManager::FindNeighborsFloatingAfterEdit(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::vector<FloatingPiece>& outPieces) const
{
    if (m_supportRule == SupportRule::Lines) {
        return FindNeighborsFloatingByLines(target, edited, outPieces);
    }
    outPieces.clear();
    const float reach = std::max(1.0f, edited.gridSize) * 1.5f;
    std::array<bool, 9> cells{};
    for (const BuildingPieceRecord& r : m_pieces) {
        const BuildingPiecePlacement& p = r.placement;
        if (r.component == target || !r.component || !r.gameObject || r.gameObject->IsDestroyRequested()
            || p.isMarker || p.isRespawnZone || p.isFixedGeometry
            || (p.type != BuildingType::Wall && p.type != BuildingType::Floor)) {
            continue;
        }
        // 接していられるのは隣のマスの物だけなので、離れた物は調べない。
        const Vector3 d = p.position - edited.position;
        if (std::abs(d.x) > reach || std::abs(d.y) > reach || std::abs(d.z) > reach) {
            continue;
        }
        // 今すでに浮いている物は、この編集のせいではないので数えない。
        if (FindFloatingCellsWith(r.component, p, nullptr, nullptr, cells)) {
            continue;
        }
        if (FindFloatingCellsWith(r.component, p, target, &edited, cells)) {
            outPieces.push_back({ r.component, cells });
        }
    }
    return !outPieces.empty();
}

bool BuildingManager::FindFloatingCellsWith(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited,
    const BuildingPieceComponent* changed, const BuildingPiecePlacement* changedPlacement, std::array<bool, 9>& outFloating) const
{
    outFloating.fill(false);
    const bool isWall = (edited.type == BuildingType::Wall);
    const bool isFloor = (edited.type == BuildingType::Floor);
    if (!isWall && !isFloor) {
        return false;
    }
    const int rows = isWall ? 3 : 2;
    const int cols = isWall ? 3 : 2;
    const int cellCount = rows * cols;
    const auto isOn = [&](int i) { return isWall ? edited.wallCells[i] : edited.floorCells[i]; };
    const auto cellRect = [&](int i) { return isWall ? MakeCollisionRect(edited, i) : MakeFloorCellCollisionRect(edited, i); };

    // ほかの物の残っている部分の箱(階段は支えの判定と同じく、マスの高さいっぱいの箱)。
    std::vector<CollisionRect> others;
    for (const BuildingPieceRecord& r : m_pieces) {
        if (r.component == target || !r.gameObject || r.gameObject->IsDestroyRequested()
            || r.placement.isMarker || r.placement.isRespawnZone) {
            continue;
        }
        const BuildingPiecePlacement* other = &r.placement;
        if (changed && r.component == changed) {
            if (!changedPlacement) {
                continue;
            }
            other = changedPlacement;
        }
        std::vector<CollisionRect> rects = MakeActiveCollisionRects(*other);
        if (other->type == BuildingType::Stairs) {
            for (CollisionRect& rect : rects) {
                rect.halfY = other->Rise() * 0.5f;
            }
        }
        others.insert(others.end(), rects.begin(), rects.end());
    }
    const auto touchesOthers = [&](const CollisionRect& probe) {
        return std::any_of(others.begin(), others.end(), [&](const CollisionRect& o) { return IsOverlapping(probe, o); });
    };
    // 地面: 支えの判定と同じく1段目(ステージ作成のエディタではステージのピースだけが地面なので、ここでは数えない)。
    const bool groundAvailable = (m_rootMode != RootMode::StageGeometryOnly) && edited.gridCoord.y <= 0;

    const auto axisValue = [](const Vector3& v, int axis) { return axis == 0 ? v.x : (axis == 1 ? v.y : v.z); };
    const auto setAxis = [](Vector3& v, int axis, float value) { if (axis == 0) v.x = value; else if (axis == 1) v.y = value; else v.z = value; };
    const auto halfOf = [](const CollisionRect& r, int axis) { return axis == 0 ? r.halfX : (axis == 1 ? r.halfY : r.halfZ); };
    const auto setHalf = [](CollisionRect& r, int axis, float value) { if (axis == 0) r.halfX = value; else if (axis == 1) r.halfY = value; else r.halfZ = value; };
    // 厚みの向き(壁は面の向き、床は上下)。辺の先を調べる箱は、この向きだけ少し太らせる。
    const Vector3 wallRight = GetWallRight(edited.yawQuarterTurns);
    const int thicknessAxis = isFloor ? 1 : (std::abs(wallRight.x) > 0.5f ? 2 : 0);
    constexpr float kProbe = 4.0f;    // 辺の外へ調べる幅
    constexpr float kShrink = 2.0f;   // 角だけで触れている物は数えないよう、辺の長さは少し縮める

    // 残るマスを上下左右のつながりで塊に分ける。
    std::vector<int> group(static_cast<std::size_t>(cellCount), -1);
    int groupCount = 0;
    for (int start = 0; start < cellCount; ++start) {
        if (!isOn(start) || group[start] >= 0) {
            continue;
        }
        std::vector<int> stack{ start };
        group[start] = groupCount;
        while (!stack.empty()) {
            const int cur = stack.back();
            stack.pop_back();
            const int r = cur / cols, c = cur % cols;
            const int dr[4] = { -1, 1, 0, 0 }, dc[4] = { 0, 0, -1, 1 };
            for (int k = 0; k < 4; ++k) {
                const int nr = r + dr[k], nc = c + dc[k];
                if (nr < 0 || nr >= rows || nc < 0 || nc >= cols) continue;
                const int ni = nr * cols + nc;
                if (isOn(ni) && group[ni] < 0) {
                    group[ni] = groupCount;
                    stack.push_back(ni);
                }
            }
        }
        ++groupCount;
    }

    bool anyFloating = false;
    for (int g = 0; g < groupCount; ++g) {
        bool touching = false;
        for (int cell = 0; cell < cellCount && !touching; ++cell) {
            if (group[cell] != g) {
                continue;
            }
            const CollisionRect rect = cellRect(cell);
            if (isFloor) {
                // 床: 1段目なら地面に載っている。下に物(階段・ステージの箱など)があっても接している。
                if (groundAvailable) {
                    touching = true;
                    break;
                }
                CollisionRect below = rect;
                below.center.y -= rect.halfY + kProbe * 0.5f;
                below.halfY = kProbe;
                below.halfX = std::max(0.5f, rect.halfX - kShrink);
                below.halfZ = std::max(0.5f, rect.halfZ - kShrink);
                if (touchesOthers(below)) {
                    touching = true;
                    break;
                }
            }
            // ピースの外側の辺だけを調べる(内側の辺の先は同じピースのマス)。
            const int r = cell / cols, c = cell % cols;
            const int dr[4] = { -1, 1, 0, 0 }, dc[4] = { 0, 0, -1, 1 };
            for (int k = 0; k < 4 && !touching; ++k) {
                const int nr = r + dr[k], nc = c + dc[k];
                if (nr >= 0 && nr < rows && nc >= 0 && nc < cols) {
                    continue;
                }
                // 辺の向き = 反対側の隣のマスからこのマスへ向かう向き。
                const CollisionRect opposite = cellRect((r - dr[k]) * cols + (c - dc[k]));
                const Vector3 dir = rect.center - opposite.center;
                int axis = 0;
                for (int a = 1; a < 3; ++a) {
                    if (std::abs(axisValue(dir, a)) > std::abs(axisValue(dir, axis))) axis = a;
                }
                const float sign = (axisValue(dir, axis) >= 0.0f) ? 1.0f : -1.0f;
                if (isWall && axis == 1 && sign < 0.0f && groundAvailable) {
                    touching = true;   // 1段目の壁の下の辺は地面に接している
                    break;
                }
                CollisionRect probe = rect;
                for (int a = 0; a < 3; ++a) {
                    if (a == axis) {
                        Vector3 center = probe.center;
                        setAxis(center, a, axisValue(rect.center, a) + sign * halfOf(rect, a));
                        probe.center = center;
                        setHalf(probe, a, kProbe);
                    }
                    else if (a == thicknessAxis) {
                        setHalf(probe, a, halfOf(rect, a) + kProbe);
                    }
                    else {
                        setHalf(probe, a, std::max(0.5f, halfOf(rect, a) - kShrink));
                    }
                }
                if (touchesOthers(probe)) {
                    touching = true;
                }
            }
        }
        if (!touching) {
            anyFloating = true;
            for (int cell = 0; cell < cellCount; ++cell) {
                if (group[cell] == g) {
                    outFloating[static_cast<std::size_t>(cell)] = true;
                }
            }
        }
    }
    return anyFloating;
}

// 置こうとしている物が地面に繋がるか
bool BuildingManager::IsGroundOrSupportReachable(const BuildingPiecePlacement& placement) const
{
    // 地面の上（前の判定と共通の入口）
    if (IsRootAnchor(placement)) {
        return true;
    }
    // 真下のマスに階段があっても、それだけでは止めない(ほかの所と同じく支えだけを見る)。
    // 11/12 に「真下に階段があれば置けない」を足したが、見本の階段の上から続けて登る階段まで止めていた
    // (2026-11-16 依頼者「下に階段が置いてあるから上に置けないのはおかしい」)。
    if (m_supportRule == SupportRule::Lines) {
        // 新しい判定: 新しい建築を足しても、ほかの物が浮くことは無いので、
        // 新しい建築の線が、地面に届いている点の線(か地面の線)と1つでも重なるかだけを見る(設計 §4)。
        if (IsGroundPiece(placement)) {
            return true;
        }
        std::vector<std::uint64_t> lines;
        BuildingConnectivity::AppendLines(placement, 0xFFFFu, GetConnectivityUnit(), lines, GetConnectivityUnitY());
        return EnsureConnectivityCache().TouchesReachable(lines);
    }
    const std::vector<CollisionRect> candidateBounds = MakeSupportRects(placement);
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
    // 地面までたどれない物を崩した後、編集したピースで宙に浮いた所も崩す
    // (X・動く壁・砲台で隣が壊れると、それに接していた「上の段だけ」の壁などが浮いていた。2026-11-11 依頼者確定: 浮く壁も崩れる)。
    // 崩すとまた支えが変わるので、変わらなくなるまでくり返す。
    if (m_supportRule == SupportRule::Lines) {
        // 新しい判定は1本なので、1回たどれば崩れる物が全部分かる(くり返さない)。
        return CollapseByLines();
    }
    std::size_t total = 0;
    for (int pass = 0; pass < 16; ++pass) {
        total += CollapseUnrootedPieces();
        const std::size_t floating = CollapseFloatingEditedPieces();
        total += floating;
        if (floating == 0) {
            break;
        }
    }
    return total;
}

std::size_t BuildingManager::CollapseFloatingEditedPieces()
{
    std::size_t changedCount = 0;
    std::array<bool, 9> floating{};
    for (std::size_t i = m_pieces.size(); i-- > 0; ) {
        BuildingPieceRecord& r = m_pieces[i];
        const BuildingPiecePlacement& p = r.placement;
        if (!r.component || !r.gameObject || r.gameObject->IsDestroyRequested()
            || p.isMarker || p.isRespawnZone || p.isFixedGeometry) {
            continue;
        }
        const bool isWall = p.type == BuildingType::Wall;
        const bool isFloor = p.type == BuildingType::Floor;
        if (!isWall && !isFloor) {
            continue;
        }
        // 全部のマスが残っているピースの支えは、今までどおり根本判定(CollapseUnrootedPieces)に任せる。
        const bool full = isWall
            ? std::all_of(p.wallCells.begin(), p.wallCells.end(), [](bool on) { return on; })
            : std::all_of(p.floorCells.begin(), p.floorCells.end(), [](bool on) { return on; });
        if (full || !FindFloatingCellsWith(r.component, p, nullptr, nullptr, floating)) {
            continue;
        }
        BuildingPiecePlacement next = p;
        bool anyLeft = false;
        const std::size_t count = isWall ? next.wallCells.size() : next.floorCells.size();
        for (std::size_t k = 0; k < count && k < floating.size(); ++k) {
            bool& cell = isWall ? next.wallCells[k] : next.floorCells[k];
            if (floating[k]) {
                cell = false;
            }
            anyLeft = anyLeft || cell;
        }
        ++changedCount;
        if (!anyLeft) {
            r.gameObject->Destroy();
            m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(i));
            continue;
        }
        UpdatePiecePlacement(r.component, next);
    }
    if (changedCount > 0) {
        InvalidateRootCache();
    }
    return changedCount;
}

std::size_t BuildingManager::CollapseUnrootedPieces()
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

        RememberBroken(m_pieces[i].placement);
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

// -----------------------------
//  新しい判定(線の表)。docs/第3回審査会/根元判定_設計.md
// -----------------------------
bool BuildingManager::IsGroundPiece(const BuildingPiecePlacement& placement) const
{
    switch (m_rootMode) {
    case RootMode::StageGeometryOnly:
        return !placement.isEditable && placement.isFixedGeometry;
    case RootMode::GroundPlaneAndFixed:
    default:
        return placement.isFixedGeometry;
    }
}

void BuildingManager::BuildConnectivity(BuildingConnectivity& out, const BuildingPieceComponent* overrideTarget,
    const BuildingPiecePlacement* overridePlacement, const BuildingPieceComponent* excluded) const
{
    std::vector<BuildingConnectivity::Input> inputs;
    inputs.reserve(m_pieces.size());
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        const BuildingPieceRecord& r = m_pieces[i];
        if (!r.gameObject || r.gameObject->IsDestroyRequested() || r.placement.isMarker || r.placement.isRespawnZone) {
            continue;
        }
        if (excluded && r.component == excluded) {
            continue;
        }
        BuildingConnectivity::Input input;
        input.placement = (overrideTarget && r.component == overrideTarget && overridePlacement) ? overridePlacement : &r.placement;
        input.isGround = IsGroundPiece(*input.placement);
        input.pieceIndex = static_cast<int>(i);
        inputs.push_back(input);
    }
    out.Build(inputs, GetConnectivityUnit(), UsesGroundPlane(), GetConnectivityUnitY());
}

const BuildingConnectivity& BuildingManager::EnsureConnectivityCache() const
{
    if (m_supportRule == SupportRule::Lines) {
        EnsureRootCache();   // 新しい判定ではキャッシュと一緒に作る
    }
    else {
        BuildConnectivity(m_connectivityCache, nullptr, nullptr, nullptr);
    }
    return m_connectivityCache;
}

bool BuildingManager::FindFloatingEditCellsByLines(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::array<bool, 9>& outFloating) const
{
    // 編集した後の形で表を作り直してたどり、編集したピースの塊のうち届かない物のマスを返す。
    outFloating.fill(false);
    BuildingConnectivity after;
    BuildConnectivity(after, target, &edited, nullptr);
    bool any = false;
    for (const BuildingConnectivity::Node& node : after.GetNodes()) {
        if (node.step >= 0 || node.pieceIndex < 0 || m_pieces[static_cast<std::size_t>(node.pieceIndex)].component != target) {
            continue;
        }
        for (int i = 0; i < 9; ++i) {
            if ((node.cellMask >> i) & 1u) {
                outFloating[static_cast<std::size_t>(i)] = true;
                any = true;
            }
        }
    }
    return any;
}

bool BuildingManager::FindNeighborsFloatingByLines(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::vector<FloatingPiece>& outPieces) const
{
    // 編集の前は届いていて、編集の後に届かなくなる塊を持つ、ほかのプレイヤーの物。
    outPieces.clear();
    const BuildingConnectivity& before = EnsureConnectivityCache();
    std::vector<bool> reachedBefore(m_pieces.size(), true);
    for (const BuildingConnectivity::Node& node : before.GetNodes()) {
        if (node.step < 0 && node.pieceIndex >= 0) {
            reachedBefore[static_cast<std::size_t>(node.pieceIndex)] = false;
        }
    }
    BuildingConnectivity after;
    BuildConnectivity(after, target, &edited, nullptr);
    for (const BuildingConnectivity::Node& node : after.GetNodes()) {
        if (node.step >= 0 || node.isGround || node.pieceIndex < 0) {
            continue;
        }
        const BuildingPieceRecord& r = m_pieces[static_cast<std::size_t>(node.pieceIndex)];
        if (r.component == target || !reachedBefore[static_cast<std::size_t>(node.pieceIndex)]) {
            continue;   // 編集しているピース自身・前から浮いていた物は数えない
        }
        auto it = std::find_if(outPieces.begin(), outPieces.end(), [&](const FloatingPiece& f) { return f.component == r.component; });
        if (it == outPieces.end()) {
            outPieces.push_back({ r.component, {} });
            it = outPieces.end() - 1;
        }
        if (r.placement.type == BuildingType::Wall || r.placement.type == BuildingType::Floor) {
            for (int i = 0; i < 9; ++i) {
                if ((node.cellMask >> i) & 1u) it->cells[static_cast<std::size_t>(i)] = true;
            }
        }
        else {
            it->cells.fill(true);
        }
    }
    return !outPieces.empty();
}

void BuildingManager::RememberBroken(const BuildingPiecePlacement& placement)
{
    if (m_supportRule == SupportRule::Lines) {
        m_recentlyBroken.push_back(placement);
    }
}

void BuildingManager::QueueCollapse(std::size_t pieceIndex, float delay)
{
    BuildingPieceRecord& r = m_pieces[pieceIndex];
    if (r.gameObject) {
        if (delay <= 0.0f) {
            r.gameObject->Destroy();
        }
        else {
            m_pendingCollapse.push_back({ r.gameObject, delay, !r.placement.isFixedGeometry && !r.placement.isMarker });
        }
    }
    m_pieces.erase(m_pieces.begin() + static_cast<std::ptrdiff_t>(pieceIndex));
}

// -----------------------------
//  崩す(新しい判定)。壊した後の形でたどり、届かなかった点(塊)を崩す。
//  壁・床は浮いた塊のマスだけ崩し、残らなければピースごと(今の決まりと同じ)。
//  崩れる順番: 崩れる物の中で、壊した物の線から幅優先探索して「何歩目か」を出し、1歩ごとに m_collapseStepSeconds 遅らせる(設計 §5.1)。
// -----------------------------
std::size_t BuildingManager::CollapseByLines()
{
    const std::vector<BuildingPiecePlacement> broken = std::move(m_recentlyBroken);
    m_recentlyBroken.clear();
    if (m_pieces.empty()) {
        return 0;
    }
    InvalidateRootCache();
    const BuildingConnectivity& graph = EnsureConnectivityCache();
    const std::vector<BuildingConnectivity::Node>& nodes = graph.GetNodes();

    // 崩れる点と、ピースごとの崩れるマス。
    std::vector<int> falling;
    std::vector<std::uint16_t> fallingMask(m_pieces.size(), 0);
    std::vector<int> survivingClumps(m_pieces.size(), 0);
    for (int i = 0; i < static_cast<int>(nodes.size()); ++i) {
        const BuildingConnectivity::Node& node = nodes[static_cast<std::size_t>(i)];
        if (node.pieceIndex < 0) continue;
        if (node.step >= 0 || node.isGround) {
            ++survivingClumps[static_cast<std::size_t>(node.pieceIndex)];
            continue;
        }
        falling.push_back(i);
        fallingMask[static_cast<std::size_t>(node.pieceIndex)] |= node.cellMask;
    }
    if (falling.empty()) {
        return 0;
    }

    // 崩れる点どうしで、壊した物の線から何歩目かを出す(届かない物は1歩目)。
    std::unordered_map<std::uint64_t, std::vector<int>> table;
    for (int index : falling) {
        for (std::uint64_t key : nodes[static_cast<std::size_t>(index)].lines) {
            table[key].push_back(index);
        }
    }
    std::unordered_map<int, int> order;
    std::vector<int> queue;
    std::vector<std::uint64_t> brokenLines;
    for (const BuildingPiecePlacement& p : broken) {
        BuildingConnectivity::AppendLines(p, 0xFFFFu, GetConnectivityUnit(), brokenLines, GetConnectivityUnitY());
    }
    for (std::uint64_t key : brokenLines) {
        const auto it = table.find(key);
        if (it == table.end()) continue;
        for (int index : it->second) {
            if (order.emplace(index, 1).second) queue.push_back(index);
        }
    }
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        const int cur = queue[qi];
        for (std::uint64_t key : nodes[static_cast<std::size_t>(cur)].lines) {
            for (int next : table[key]) {
                if (order.emplace(next, order[cur] + 1).second) queue.push_back(next);
            }
        }
    }
    // ピースごとの遅れ = そのピースの崩れる点のうち一番早い歩数。
    std::vector<int> pieceStep(m_pieces.size(), 0);
    for (int index : falling) {
        const auto it = order.find(index);
        const int step = (it != order.end()) ? it->second : 1;
        int& s = pieceStep[static_cast<std::size_t>(nodes[static_cast<std::size_t>(index)].pieceIndex)];
        s = (s == 0) ? step : std::min(s, step);
    }

    std::size_t changed = 0;
    for (std::size_t i = m_pieces.size(); i-- > 0; ) {
        if (fallingMask[i] == 0 && pieceStep[i] == 0) {
            continue;
        }
        const BuildingPiecePlacement& p = m_pieces[i].placement;
        if (IsGroundPiece(p)) {
            continue;   // 保険: ステージのピースは崩さない
        }
        ++changed;
        if (survivingClumps[i] == 0) {
            QueueCollapse(i, static_cast<float>(pieceStep[i]) * m_collapseStepSeconds);
            continue;
        }
        // 一部の塊だけ浮く: そのマスだけ崩す。当たり判定・支えからはすぐ外し、見た目は「崩れるマスだけの写し」を
        // 近い順の時間まで残してから消す(ピースごと崩れる時と同じく、その場で順に消える。2026-11-22)。
        const float delay = static_cast<float>(pieceStep[i]) * m_collapseStepSeconds;
        if (delay > 0.0f && m_collapseGhostSpawner) {
            BuildingPiecePlacement ghost = p;
            for (int k = 0; k < 9; ++k) {
                const bool fallingCell = ((fallingMask[i] >> k) & 1u) != 0;
                if (p.type == BuildingType::Wall) ghost.wallCells[static_cast<std::size_t>(k)] = fallingCell && p.wallCells[static_cast<std::size_t>(k)];
                else if (p.type == BuildingType::Floor && k < 4) ghost.floorCells[static_cast<std::size_t>(k)] = fallingCell && p.floorCells[static_cast<std::size_t>(k)];
            }
            if (GameObject* ghostObject = m_collapseGhostSpawner(ghost, m_pieces[i].component)) {
                m_pendingCollapse.push_back({ ghostObject, delay, false });
            }
        }
        BuildingPiecePlacement next = p;
        for (int k = 0; k < 9; ++k) {
            if (((fallingMask[i] >> k) & 1u) == 0) continue;
            if (p.type == BuildingType::Wall) next.wallCells[static_cast<std::size_t>(k)] = false;
            else if (p.type == BuildingType::Floor && k < 4) next.floorCells[static_cast<std::size_t>(k)] = false;
        }
        UpdatePiecePlacement(m_pieces[i].component, next);
    }
    InvalidateRootCache();
    return changed;
}

void BuildingManager::UpdatePendingCollapse(float deltaSeconds)
{
    for (std::size_t i = m_pendingCollapse.size(); i-- > 0; ) {
        PendingCollapse& pending = m_pendingCollapse[i];
        pending.delay -= std::max(0.0f, deltaSeconds);
        if (pending.delay > 0.0f) {
            continue;
        }
        if (pending.gameObject) {
            pending.gameObject->Destroy();
        }
        m_pendingCollapse.erase(m_pendingCollapse.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

bool BuildingManager::IsPieceRooted(std::size_t pieceIndex) const
{
    EnsureRootCache();
    return pieceIndex < m_rootedCache.size() && m_rootedCache[pieceIndex];
}

// -----------------------------
//  見える化のデータ。毎回作り直す(数百個までなので軽い。かかった時間も数字で出す)。
// -----------------------------
void BuildingManager::BuildRootView(RootView& out) const
{
    out = RootView();
    out.rule = m_supportRule;
    out.pieceCount = m_pieces.size();
    if (m_supportRule == SupportRule::Lines) {
        BuildingConnectivity graph;
        BuildConnectivity(graph, nullptr, nullptr, nullptr);
        for (const BuildingConnectivity::Node& node : graph.GetNodes()) {
            RootViewNode v;
            v.position = node.center;
            v.pieceIndex = node.pieceIndex;
            v.cellMask = node.cellMask;
            v.isGround = node.isGround;
            v.step = node.step;
            v.parent = node.parent;
            out.nodes.push_back(v);
        }
        out.edges = graph.CollectEdges();
        out.searchOrder = graph.GetSearchOrder();
        out.maxStep = graph.GetMaxStep();
        out.lineCount = graph.GetLineCount();
        out.milliseconds = graph.GetLastMilliseconds();
        return;
    }

    const auto startTime = std::chrono::high_resolution_clock::now();
    std::vector<std::vector<CollisionRect>> rects;
    rects.reserve(m_pieces.size());
    for (const BuildingPieceRecord& r : m_pieces) {
        rects.push_back(MakeSupportRects(r.placement));
    }
    std::vector<bool> rooted;
    std::vector<int> parent;
    std::vector<int> step;
    ComputeLegacyRoots(rects, rooted, &parent, &step, &out.searchOrder, &out.comparisonCount, nullptr);
    const auto endTime = std::chrono::high_resolution_clock::now();
    out.milliseconds = std::chrono::duration<double, std::milli>(endTime - startTime).count();
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        const BuildingPieceRecord& r = m_pieces[i];
        RootViewNode v;
        v.position = r.placement.position;
        v.pieceIndex = static_cast<int>(i);
        v.cellMask = 0x1FF;
        v.isGround = IsRootAnchor(r.placement);
        v.step = step[i];
        v.parent = parent[i];
        out.maxStep = std::max(out.maxStep, v.step);
        out.nodes.push_back(v);
        if (parent[i] >= 0) {
            out.edges.emplace_back(parent[i], static_cast<int>(i));
        }
        // 今の判定の2本目: 編集したピースの、何にも接していない塊のマス。
        const BuildingPiecePlacement& p = r.placement;
        const bool editable = (p.type == BuildingType::Wall || p.type == BuildingType::Floor) && !p.isFixedGeometry && !p.isMarker;
        if (editable && r.component) {
            std::array<bool, 9> floating{};
            if (FindFloatingCellsWith(r.component, p, nullptr, nullptr, floating)) {
                std::uint16_t mask = 0;
                for (int k = 0; k < 9; ++k) if (floating[static_cast<std::size_t>(k)]) mask |= static_cast<std::uint16_t>(1u << k);
                out.floatingCells.emplace_back(static_cast<int>(i), mask);
            }
        }
    }
}

std::vector<std::pair<int, std::uint16_t>> BuildingManager::PredictCollapseIfRemoved(const BuildingPieceComponent* excluded) const
{
    std::vector<std::pair<int, std::uint16_t>> result;
    if (!excluded) {
        return result;
    }
    if (m_supportRule == SupportRule::Lines) {
        // 壊した後の形でたどり、今は届いていて壊した後に届かなくなる点を集める。
        const BuildingConnectivity& before = EnsureConnectivityCache();
        std::vector<std::uint16_t> reachedBefore(m_pieces.size(), 0);
        for (const BuildingConnectivity::Node& node : before.GetNodes()) {
            if (node.step >= 0 && node.pieceIndex >= 0) {
                reachedBefore[static_cast<std::size_t>(node.pieceIndex)] |= (node.cellMask == 0 ? 0xFFFFu : node.cellMask);
            }
        }
        BuildingConnectivity after;
        BuildConnectivity(after, nullptr, nullptr, excluded);
        for (const BuildingConnectivity::Node& node : after.GetNodes()) {
            if (node.step >= 0 || node.isGround || node.pieceIndex < 0) continue;
            const std::uint16_t mask = (node.cellMask == 0) ? 0xFFFFu : node.cellMask;
            if ((reachedBefore[static_cast<std::size_t>(node.pieceIndex)] & mask) == 0) continue;
            result.emplace_back(node.pieceIndex, mask);
        }
        return result;
    }
    // 今の判定: 壊した後に根元が無くなるピース(ピースごと)。
    std::vector<std::vector<CollisionRect>> rects;
    rects.reserve(m_pieces.size());
    for (const BuildingPieceRecord& r : m_pieces) {
        rects.push_back(MakeSupportRects(r.placement));
    }
    std::vector<bool> before;
    std::vector<bool> after;
    ComputeLegacyRoots(rects, before, nullptr, nullptr, nullptr, nullptr, nullptr);
    ComputeLegacyRoots(rects, after, nullptr, nullptr, nullptr, nullptr, excluded);
    for (std::size_t i = 0; i < m_pieces.size(); ++i) {
        if (m_pieces[i].component == excluded || IsRootAnchor(m_pieces[i].placement)) continue;
        if (before[i] && !after[i]) {
            result.emplace_back(static_cast<int>(i), static_cast<std::uint16_t>(0xFFFFu));
        }
    }
    return result;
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
    // 崩れる途中(見た目だけ残っている)物は、消えるまで数に入れる(消えた時に「+1」が出るように)。
    for (const PendingCollapse& pending : m_pendingCollapse) {
        if (pending.countsAsPlayerBuild && pending.gameObject && !pending.gameObject->IsDestroyRequested()) {
            ++count;
        }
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

bool BuildingManager::TryGetFloorPieceSupportTopY(const BuildingPiecePlacement& placement, const Vector3& position, float margin, float& outTopY)
{
    const std::vector<CollisionRect> rects = MakeActiveCollisionRects(placement);
    if (rects.empty()) {
        return false;
    }

    // 足元が床の外周の内側なら、余裕なしで「真下のマスが残っているか」だけを見る。
    // 余裕を床の中でも効かせると、抜いたマス(1辺45)が両側の残りのマスの余裕で埋まり、穴へ落ちられなかった(10/3)。
    const CollisionRect footprint = MakeCollisionRect(placement);
    const bool insideFootprint =
        std::abs(position.x - footprint.center.x) < footprint.halfX
        && std::abs(position.z - footprint.center.z) < footprint.halfZ;
    const float reach = insideFootprint ? 0.0f : margin;

    bool found = false;
    for (const CollisionRect& rect : rects) {
        // 足元の円(半径 reach)が床に掛かっているか。向きに関係なく、角でも同じ距離だけ立てる。
        const float outX = std::max(0.0f, std::abs(position.x - rect.center.x) - rect.halfX);
        const float outZ = std::max(0.0f, std::abs(position.z - rect.center.z) - rect.halfZ);
        if (outX * outX + outZ * outZ > reach * reach) {
            continue;
        }
        const float rectTopY = rect.center.y + rect.halfY;
        if (!found || rectTopY > outTopY) {
            outTopY = rectTopY;
            found = true;
        }
    }
    return found;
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
bool BuildingManager::TryGetStairsSlabHitDistance(
    const BuildingPiecePlacement& placement, const Vector3& origin, const Vector3& direction,
    float maxDistance, float inflate, float& outDistance, bool& outInsideOrigin)
{
    outInsideOrigin = false;

    const float halfSize = std::max(1.0f, placement.gridSize) * 0.5f;
    const Vector3 right = GetWallRight(placement.yawQuarterTurns);
    const Vector3 forward = GetWallForward(placement.yawQuarterTurns);

    // ピース中心を原点にしたローカル座標 (L=横, A=奥, Y=縦) へ移す。
    const Vector3 toOrigin = origin - placement.position;
    const float oL = toOrigin.Dot(right);
    const float oA = toOrigin.Dot(forward);
    const float oY = toOrigin.y;
    const float dL = direction.Dot(right);
    const float dA = direction.Dot(forward);
    const float dY = direction.y;

    const float r = std::max(0.0f, inflate);
    // 踏み面は TryGetStairsTopY と同じ理想対角線 = ローカルで平面 Y = s * A(s は傾き。ふだん 1 = 45度)。
    // その面からの垂直距離 |Y - sA| / √(1+s²) が スラブ厚み/2 以内をスラブ実体とみなす。
    const float slope = placement.StairsSlope();
    const float slopeNorm = std::sqrt(1.0f + slope * slope);
    const float slabHalfThickness = std::max(2.0f, placement.size.y * 0.5f) + r;
    const float slabBand = slabHalfThickness * slopeNorm;

    float tMin = 0.0f;
    float tMax = maxDistance;
    bool separated = false;

    // 半空間 n·x <= c で線分区間 [tMin, tMax] を刻む。
    const auto clip = [&](float nL, float nA, float nY, float c) {
        if (separated) {
            return;
        }
        const float denom = nL * dL + nA * dA + nY * dY;
        const float num = c - (nL * oL + nA * oA + nY * oY);
        if (std::abs(denom) < 1.0e-6f) {
            if (num < 0.0f) {
                separated = true;   // 面と平行かつ外側 = 交差しない
            }
            return;
        }
        const float t = num / denom;
        if (denom > 0.0f) {
            tMax = std::min(tMax, t);   // 進むほど外へ出る
        }
        else {
            tMin = std::max(tMin, t);   // 進むほど内へ入る
        }
        if (tMin > tMax) {
            separated = true;
        }
    };

    clip(1.0f, 0.0f, 0.0f, halfSize + r);    //  L <= h
    clip(-1.0f, 0.0f, 0.0f, halfSize + r);   // -L <= h
    clip(0.0f, 1.0f, 0.0f, halfSize + r);    //  A <= h
    clip(0.0f, -1.0f, 0.0f, halfSize + r);   // -A <= h
    clip(0.0f, -slope, 1.0f, slabBand);      //  (Y - sA) <=  band   踏み面より上の面
    clip(0.0f, slope, -1.0f, slabBand);      // -(Y - sA) <=  band   踏み面より下の面

    if (separated || tMax < 0.0f) {
        return false;
    }
    if (tMin <= 0.0f) {
        // [修正3] 始点が既にスラブ内部(= Pivot が踏み面に埋まっている)。
        //  以前はこのピースを遮蔽物から丸ごと外していたため、カメラがランプを
        //  すり抜けて裏側(オリーブ色の面)へ回り込んでいた。除外せず距離 0 を返し、
        //  カメラを手前へ寄せる。0 まで潰れないことは GameScene 側の
        //  最小アーム距離(kMinCameraDistance)が保証する。
        outInsideOrigin = true;
        outDistance = 0.0f;
        return true;
    }
    outDistance = tMin;
    return true;
}

bool BuildingManager::TryGetStairsTopY(const BuildingPiecePlacement& placement, const Vector3& position, float radius, float& outTopY)
{
    const float gridSize = std::max(1.0f, placement.gridSize);
    const float halfSize = gridSize * 0.5f;

    const Vector3 toPoint = position - placement.position;
    const float lateral = toPoint.Dot(GetWallRight(placement.yawQuarterTurns));
    const float along = toPoint.Dot(GetWallForward(placement.yawQuarterTurns));

    // 横方向は Player の半径ぶん広げてよい(斜面の縁に立った時に足場が消えないため)。
    if (lateral < -halfSize - radius || lateral > halfSize + radius) {
        return false;
    }
    // 斜面方向は「上端側だけ」広げる。
    //  上端側: 頂上を少し越えた所を頂上高さの平らな踏み面として支える(降り際に落ちない)。
    //  下端側: 以前はここも radius ぶん広げていたため、上側の階段が自分の始点より
    //   18 手前まで「自分の最下段の高さ」を主張し、下側の階段の本当の斜面の上に
    //   長さ 18・高さ差 15 の平らな棚を作っていた(継ぎ目の段差の正体)。
    //   下端側の手前は必ず隣のピースか地面が支えるので、拡張は不要かつ有害。
    if (along < -halfSize || along > halfSize + radius) {
        return false;
    }

    // BuildingPieceComponent側はピッチ45度で傾けた箱のローカルY=+厚み/2の面を
    // 踏み面(見た目の上面)として描画している。当たり判定側はこれまで箱の中心
    // (ローカルY=0、gridSizeだけで決まる理想対角線)を基準にしていたため、
    // 厚みの半分だけ実際の踏み面より低い位置で足を止めてしまい、下半身が
    // めり込んで見えていた。踏み面は中心よりcos45度*厚み/2だけ高いため、
    // その分をここで足し上げて実際の見た目の上面に合わせる。
    // 傾きが 45 度でない時(フリービルドの試しの壁の高さ)は、その角度の cos を使う。
    const float slope = placement.StairsSlope();
    const float cosPitch = 1.0f / std::sqrt(1.0f + slope * slope);
    const float thickness = std::max(1.0f, placement.size.y);
    const float treadRise = thickness * 0.5f * cosPitch;

    // 歩行アニメーションは物理位置と独立して動くため、45度斜面を歩く時に
    // 足の踏み込みモーションが踏み面よりわずかに低く沈んで見えることがある。
    // 見た目のめり込みを吸収するため、踏み面の支持高さを少しだけ底上げする
    // (浮きが目立たない範囲の小さな値に留める)。
    constexpr float kStairsFootSinkMargin = 4.0f;

    const float clampedAlong = std::clamp(along, -halfSize, halfSize);
    const float baseY = placement.position.y - placement.Rise() * 0.5f;
    // 幾何的な踏み面(ピースの理想対角線)。上端で baseY + gridSize、下端で baseY。
    const float geometricTopY = baseY + (clampedAlong + halfSize) * slope;

    // 沈み込み防止の底上げ(treadRise + margin)は斜面の中ほどだけに効かせ、
    // 上端 / 下端付近では 0 へ収束させる。こうすると階段の端が隣接する平面 /
    // 階段(いずれも底上げ無し)と同じ高さになり、
    //   ・頂上で立ち止まった時の「足が浮く」
    //   ・頂上を過ぎた瞬間に支持面が段差ぶん落ちる「ワープ」
    // が消える。中ほどでは従来どおり底上げされるので歩行中の沈み込みは吸収する。
    constexpr float kEdgeLiftFadeSpan = 26.0f;
    const float distFromBottomEdge = along + halfSize;   // 下端で 0
    const float distFromTopEdge = halfSize - along;      // 上端で 0(越えると負)
    const float edgeDistance = std::min(distFromBottomEdge, distFromTopEdge);
    const float edgeLiftFactor = std::clamp(edgeDistance / kEdgeLiftFadeSpan, 0.0f, 1.0f);
    const float supportLift = (treadRise + kStairsFootSinkMargin) * edgeLiftFactor;

    outTopY = geometricTopY + supportLift;
    return true;
}

// -----------------------------
//  指定 XZ 位置の直下にある「歩ける面」(Plain Floor / Stairs 斜面)の上面Yを返す。
//  カメラの後頭部プローブ用: Player 背後すぐに斜面 / 床が迫っているかの判定に使う。
//  歩行判定(TryGetFloorSupportTopY)のような段差ゲートは掛けず、純粋に面の高さだけを返す。
// -----------------------------
bool BuildingManager::TryGetWalkSurfaceYAt(const Vector3& position, float radius, float& outTopY) const
{
    bool found = false;
    float bestTopY = 0.0f;

    for (const BuildingPieceRecord& record : m_pieces) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const BuildingType type = record.placement.type;
        if ((type != BuildingType::Floor && type != BuildingType::Stairs)
            || record.placement.isMarker) {
            continue;
        }

        float topY = 0.0f;

        if (type == BuildingType::Stairs) {
            if (!TryGetStairsTopY(record.placement, position, radius, topY)) {
                continue;
            }
        }
        else {
            bool cellFound = false;
            float cellTopY = 0.0f;
            for (const CollisionRect& rect : MakeActiveCollisionRects(record.placement)) {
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

#pragma endregion

