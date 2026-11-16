#include "GameObject/Building/BuildingPlacementResolver.h"
#include "system/DebugOutputPath.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <vector>

#include "GameObject/Core/GameObject.h"

namespace
{
constexpr float kAttachmentCandidateRayRangeScale = 1.25f;
constexpr float kAttachmentPriorityBandWeight = 100000.0f;
constexpr float kTargetPlacementFaceDepthToleranceGrid = 1.25f;
constexpr float kTargetPlacementFaceFineDepthWeight = 2500.0f;
constexpr float kTargetPlacementFaceLateralWeight = 25000.0f;
constexpr float kTargetConnectionFaceFineDepthWeight = 500.0f;
constexpr float kTargetConnectionFaceLateralWeight = 1000.0f;
constexpr float kMultiAttachmentSupportWeight = 20000.0f;
constexpr float kPlacementRearRejectGridScale = 0.15f;

struct PlanarPlacementMetrics
{
    float frontGrid = 0.0f;
    float lateralGrid = 0.0f;
};

Vector3 RightFromForward(const Vector3& forward)
{
    return Vector3(forward.z, 0.0f, -forward.x);
}

bool TryGetPlanarPlacementMetrics(
    const BuildingPiecePlacement& placement,
    const Vector3& origin,
    const Vector3& forward,
    float gridSize,
    PlanarPlacementMetrics& outMetrics)
{
    Vector3 normalizedForward = forward;
    normalizedForward.y = 0.0f;
    if (normalizedForward.LengthSquared() <= 0.000001f) {
        return false;
    }
    normalizedForward.Normalize();

    const Vector3 right = RightFromForward(normalizedForward);
    float minForward = std::numeric_limits<float>::max();
    float maxForward = -std::numeric_limits<float>::max();
    float minLateral = std::numeric_limits<float>::max();
    float maxLateral = -std::numeric_limits<float>::max();

    const auto addPoint = [&](float x, float z)
    {
        Vector3 offset(x - origin.x, 0.0f, z - origin.z);
        const float forwardDistance = offset.Dot(normalizedForward);
        const float lateralDistance = offset.Dot(right);
        minForward = std::min(minForward, forwardDistance);
        maxForward = std::max(maxForward, forwardDistance);
        minLateral = std::min(minLateral, lateralDistance);
        maxLateral = std::max(maxLateral, lateralDistance);
    };

    const float safeGridSize = std::max(1.0f, gridSize);
    const BuildingGridCoord& coord = placement.gridCoord;
    if (placement.type == BuildingType::Wall) {
        const bool wallRunsAlongZ = (std::abs(placement.yawQuarterTurns) % 2) != 0;
        if (wallRunsAlongZ) {
            const float x = static_cast<float>(coord.x) * safeGridSize;
            const float z0 = static_cast<float>(coord.z) * safeGridSize;
            const float z1 = static_cast<float>(coord.z + 1) * safeGridSize;
            addPoint(x, z0);
            addPoint(x, z1);
        }
        else {
            const float x0 = static_cast<float>(coord.x) * safeGridSize;
            const float x1 = static_cast<float>(coord.x + 1) * safeGridSize;
            const float z = static_cast<float>(coord.z) * safeGridSize;
            addPoint(x0, z);
            addPoint(x1, z);
        }
    }
    else if (placement.type == BuildingType::Floor || placement.type == BuildingType::Stairs) {
        const float x0 = static_cast<float>(coord.x) * safeGridSize;
        const float x1 = static_cast<float>(coord.x + 1) * safeGridSize;
        const float z0 = static_cast<float>(coord.z) * safeGridSize;
        const float z1 = static_cast<float>(coord.z + 1) * safeGridSize;
        addPoint(x0, z0);
        addPoint(x1, z0);
        addPoint(x0, z1);
        addPoint(x1, z1);
    }
    else {
        return false;
    }

    if (maxForward < -safeGridSize * kPlacementRearRejectGridScale) {
        return false;
    }

    const float lateralDistance = (minLateral <= 0.0f && maxLateral >= 0.0f)
        ? 0.0f
        : std::min(std::abs(minLateral), std::abs(maxLateral));
    outMetrics.frontGrid = std::max(0.0f, minForward / safeGridSize);
    outMetrics.lateralGrid = lateralDistance / safeGridSize;
    return true;
}

int NormalizeWallSlotAxis(int yawQuarterTurns)
{
    return std::abs(yawQuarterTurns) % 2;
}

bool IsSamePlacementSlot(const BuildingPiecePlacement& left, const BuildingPiecePlacement& right)
{
    if (left.type != right.type || !(left.gridCoord == right.gridCoord)) {
        return false;
    }

    if (left.type != BuildingType::Wall) {
        return true;
    }

    return NormalizeWallSlotAxis(left.yawQuarterTurns) == NormalizeWallSlotAxis(right.yawQuarterTurns);
}

bool IsResolverDumpEnabled()
{
    char* value = nullptr;
    std::size_t length = 0;
    const errno_t err = _dupenv_s(&value, &length, "TPS_DUMP_PLACEMENT_RESOLVER");
    const bool enabled = (err == 0 && value && value[0] == '1');
    std::free(value);
    return enabled;
}
}

bool BuildingPlacementResolver::TryCreateAttachedWallPlacement(
    const BuildingPlacementResolverContext& context,
    BuildingPiecePlacement& outPlacement) const
{
    if (!context.buildingManager
        || !context.createWallPlacement
        || !context.isPlacementAllowed) {
        return false;
    }

    struct WallCandidate
    {
        BuildingPiecePlacement placement;
        float sourceFrontGrid = 0.0f;
        float sourceLateralGrid = 0.0f;
        float targetFrontGrid = 0.0f;
        float targetLateralGrid = 0.0f;
        int priorityBand = 0;
        float placementScore = 0.0f;
    };

    std::vector<WallCandidate> candidates;

    for (const BuildingPieceRecord& record : context.buildingManager->GetPieces()) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const BuildingPiecePlacement& existing = record.placement;
        const BuildingGridCoord& coord = existing.gridCoord;
        const Vector3 sourcePosition = existing.position;
        AttachmentSourceMetrics sourceMetrics;
        if (!TryGetAttachmentSourceMetrics(existing, context, sourceMetrics)) {
            continue;
        }

        const auto forwardPriority = [&](const BuildingPiecePlacement& candidate, int priorityBand)
        {
            Vector3 offset = candidate.position - sourcePosition;
            offset.y = 0.0f;
            if (offset.LengthSquared() <= 0.000001f) {
                return priorityBand;
            }

            offset.Normalize();
            return (offset.Dot(context.playerForward) < -0.2f) ? priorityBand + 1 : priorityBand;
        };
        const auto evaluateForwardCandidate = [&](const BuildingGridCoord& gridCoord, int yawQuarterTurns, int priorityBand)
        {
            const BuildingPiecePlacement candidate = context.createWallPlacement(gridCoord, yawQuarterTurns);
            const int adjustedPriorityBand = forwardPriority(candidate, priorityBand);
            float score = 0.0f;
            if (!TryGetPlacementPriorityScore(candidate, adjustedPriorityBand, context, score)) {
                return;
            }

            PlanarPlacementMetrics targetMetrics;
            if (!TryGetPlanarPlacementMetrics(candidate, context.playerPosition, context.cameraForward, context.gridSize, targetMetrics)) {
                return;
            }

            candidates.push_back(WallCandidate{
                candidate,
                sourceMetrics.frontGrid,
                sourceMetrics.lateralGrid,
                targetMetrics.frontGrid,
                targetMetrics.lateralGrid,
                adjustedPriorityBand,
                score
                });
        };

        if (existing.type == BuildingType::Floor || existing.type == BuildingType::Stairs) {
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, 0, 0);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z + 1 }, 0, 0);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, 1, 0);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x + 1, coord.y, coord.z }, 1, 0);
            continue;
        }

        if (existing.type != BuildingType::Wall) {
            continue;
        }

        const int axis = std::abs(existing.yawQuarterTurns) % 2;
        const int sameYaw = axis;
        const int crossYaw = 1 - axis;

        evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y + 1, coord.z }, sameYaw, 1);
        if (axis == 0) {
            evaluateForwardCandidate(BuildingGridCoord{ coord.x - 1, coord.y, coord.z }, sameYaw, 2);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x + 1, coord.y, coord.z }, sameYaw, 2);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, crossYaw, 0);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x + 1, coord.y, coord.z }, crossYaw, 0);
        }
        else {
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z - 1 }, sameYaw, 2);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z + 1 }, sameYaw, 2);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, crossYaw, 0);
            evaluateForwardCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z + 1 }, crossYaw, 0);
        }
    }

    if (candidates.empty()) {
        return false;
    }

    const int bestPriorityBand = std::min_element(
        candidates.begin(),
        candidates.end(),
        [](const WallCandidate& left, const WallCandidate& right)
        {
            return left.priorityBand < right.priorityBand;
        })->priorityBand;
    float nearestTargetFrontGrid = std::numeric_limits<float>::max();
    for (const WallCandidate& candidate : candidates) {
        if (candidate.priorityBand == bestPriorityBand) {
            nearestTargetFrontGrid = std::min(nearestTargetFrontGrid, candidate.targetFrontGrid);
        }
    }

    float bestScore = 0.0f;
    bool found = false;
    for (const WallCandidate& candidate : candidates) {
        if (candidate.priorityBand != bestPriorityBand) {
            continue;
        }
        if (candidate.targetFrontGrid > nearestTargetFrontGrid + kTargetPlacementFaceDepthToleranceGrid) {
            continue;
        }

        const int matchingCandidateCount = static_cast<int>(std::count_if(
            candidates.begin(),
            candidates.end(),
            [&](const WallCandidate& other)
            {
                return IsSamePlacementSlot(candidate.placement, other.placement);
            }));

        const float score =
            candidate.targetFrontGrid * kTargetPlacementFaceFineDepthWeight
            + candidate.targetLateralGrid * candidate.targetLateralGrid * kTargetPlacementFaceLateralWeight
            + candidate.sourceFrontGrid * kTargetConnectionFaceFineDepthWeight
            + candidate.sourceLateralGrid * candidate.sourceLateralGrid * kTargetConnectionFaceLateralWeight
            + candidate.placementScore
            - static_cast<float>(std::max(0, matchingCandidateCount - 1)) * kMultiAttachmentSupportWeight;
        if (!found || score < bestScore) {
            bestScore = score;
            outPlacement = candidate.placement;
            found = true;
        }
    }

    return found;
}

bool BuildingPlacementResolver::TryCreateAttachedFloorPlacement(
    const BuildingPlacementResolverContext& context,
    BuildingPiecePlacement& outPlacement) const
{
    if (!context.buildingManager
        || !context.createFloorOrStairsPlacement
        || !context.isPlacementAllowed) {
        return false;
    }

    struct FloorCandidate
    {
        BuildingPiecePlacement placement;
        float sourceFrontGrid = 0.0f;
        float sourceLateralGrid = 0.0f;
        float targetFrontGrid = 0.0f;
        float targetLateralGrid = 0.0f;
        int priorityBand = 0;
        float placementScore = 0.0f;
    };

    std::vector<FloorCandidate> candidates;

    const auto evaluateCandidate = [&](const BuildingGridCoord& gridCoord, int priorityBand, const Vector3& sourcePosition, const AttachmentSourceMetrics& sourceMetrics)
    {
        const BuildingPiecePlacement candidate = context.createFloorOrStairsPlacement(BuildingType::Floor, gridCoord, 0);
        Vector3 offset = candidate.position - sourcePosition;
        offset.y = 0.0f;
        if (offset.LengthSquared() > 0.000001f) {
            offset.Normalize();
            const float placementForwardDot = offset.Dot(context.cameraForward);
            if (placementForwardDot > 0.45f) {
                priorityBand += 0;
            }
            else if (placementForwardDot > -0.2f) {
                priorityBand += 1;
            }
            else {
                priorityBand += 2;
            }
        }

        const int adjustedPriorityBand = priorityBand;
        float score = 0.0f;
        if (!TryGetPlacementPriorityScore(candidate, adjustedPriorityBand, context, score)) {
            return;
        }

        PlanarPlacementMetrics targetMetrics;
        if (!TryGetPlanarPlacementMetrics(candidate, context.playerPosition, context.cameraForward, context.gridSize, targetMetrics)) {
            return;
        }

        candidates.push_back(FloorCandidate{
            candidate,
            sourceMetrics.frontGrid,
            sourceMetrics.lateralGrid,
            targetMetrics.frontGrid,
            targetMetrics.lateralGrid,
            adjustedPriorityBand,
            score
            });
    };

    for (const BuildingPieceRecord& record : context.buildingManager->GetPieces()) {
        if (!record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }

        const BuildingPiecePlacement& existing = record.placement;
        const BuildingGridCoord& coord = existing.gridCoord;
        const Vector3 sourcePosition = existing.position;
        AttachmentSourceMetrics sourceMetrics;
        if (!TryGetAttachmentSourceMetrics(existing, context, sourceMetrics)) {
            continue;
        }

        if (existing.type == BuildingType::Floor || existing.type == BuildingType::Stairs) {
            evaluateCandidate(BuildingGridCoord{ coord.x - 1, coord.y, coord.z }, 0, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x + 1, coord.y, coord.z }, 0, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z - 1 }, 0, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z + 1 }, 0, sourcePosition, sourceMetrics);
            continue;
        }

        if (existing.type != BuildingType::Wall) {
            continue;
        }

        const bool preferUpperFloor = context.cursorVerticalLayerOffset > 0;
        const int sidePriorityBand = preferUpperFloor ? 1 : 0;
        const int upperPriorityBand = preferUpperFloor ? 0 : 1;
        const int axis = std::abs(existing.yawQuarterTurns) % 2;
        if (axis == 0) {
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z - 1 }, sidePriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, sidePriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y + 1, coord.z - 1 }, upperPriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y + 1, coord.z }, upperPriorityBand, sourcePosition, sourceMetrics);
        }
        else {
            evaluateCandidate(BuildingGridCoord{ coord.x - 1, coord.y, coord.z }, sidePriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y, coord.z }, sidePriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x - 1, coord.y + 1, coord.z }, upperPriorityBand, sourcePosition, sourceMetrics);
            evaluateCandidate(BuildingGridCoord{ coord.x, coord.y + 1, coord.z }, upperPriorityBand, sourcePosition, sourceMetrics);
        }
    }

    if (candidates.empty()) {
        return false;
    }

    const int bestPriorityBand = std::min_element(
        candidates.begin(),
        candidates.end(),
        [](const FloorCandidate& left, const FloorCandidate& right)
        {
            return left.priorityBand < right.priorityBand;
        })->priorityBand;
    float nearestTargetFrontGrid = std::numeric_limits<float>::max();
    for (const FloorCandidate& candidate : candidates) {
        if (candidate.priorityBand == bestPriorityBand) {
            nearestTargetFrontGrid = std::min(nearestTargetFrontGrid, candidate.targetFrontGrid);
        }
    }

    std::ofstream dumpFile;
    if (IsResolverDumpEnabled()) {
        dumpFile.open(DebugOutput::Path("placement_resolver_candidates.txt"), std::ios::app);
        if (dumpFile) {
            dumpFile << "FloorCandidates bestPriorityBand " << bestPriorityBand
                << " nearestTargetFrontGrid " << nearestTargetFrontGrid << '\n'
                << "PlayerForward " << context.playerForward.x << ' ' << context.playerForward.y << ' ' << context.playerForward.z << '\n'
                << "CameraForward " << context.cameraForward.x << ' ' << context.cameraForward.y << ' ' << context.cameraForward.z << '\n';
        }
    }

    float bestScore = 0.0f;
    bool found = false;
    for (const FloorCandidate& candidate : candidates) {
        if (candidate.priorityBand != bestPriorityBand) {
            if (dumpFile) {
                dumpFile << "RejectBand Floor "
                    << candidate.placement.gridCoord.x << ' '
                    << candidate.placement.gridCoord.y << ' '
                    << candidate.placement.gridCoord.z
                    << " band " << candidate.priorityBand << '\n';
            }
            continue;
        }
        if (candidate.targetFrontGrid > nearestTargetFrontGrid + kTargetPlacementFaceDepthToleranceGrid) {
            if (dumpFile) {
                dumpFile << "RejectDepth Floor "
                    << candidate.placement.gridCoord.x << ' '
                    << candidate.placement.gridCoord.y << ' '
                    << candidate.placement.gridCoord.z << " targetFront " << candidate.targetFrontGrid << '\n';
            }
            continue;
        }

        const int matchingCandidateCount = static_cast<int>(std::count_if(
            candidates.begin(),
            candidates.end(),
            [&](const FloorCandidate& other)
            {
                return IsSamePlacementSlot(candidate.placement, other.placement);
            }));

        // 複数の既存ピースに接する床は優先するが、加点は1回分までにする。接している数に
        // 比例させると、側面の壁が何枚も接する通路の端のマスが照準の正面のマスより優先され、
        // カーソルの先ではなく左右の端に床が置かれていた。
        const float multiAttachmentBonus = (matchingCandidateCount > 1) ? kMultiAttachmentSupportWeight : 0.0f;
        const float score =
            candidate.targetFrontGrid * kTargetPlacementFaceFineDepthWeight
            + candidate.targetLateralGrid * candidate.targetLateralGrid * kTargetPlacementFaceLateralWeight
            + candidate.sourceFrontGrid * kTargetConnectionFaceFineDepthWeight
            + candidate.sourceLateralGrid * candidate.sourceLateralGrid * kTargetConnectionFaceLateralWeight
            + candidate.placementScore
            - multiAttachmentBonus;
        if (dumpFile) {
            dumpFile << "Score Floor "
                << candidate.placement.gridCoord.x << ' '
                << candidate.placement.gridCoord.y << ' '
                << candidate.placement.gridCoord.z
                << " targetFront " << candidate.targetFrontGrid
                << " targetLat " << candidate.targetLateralGrid
                << " sourceFront " << candidate.sourceFrontGrid
                << " sourceLat " << candidate.sourceLateralGrid
                << " band " << candidate.priorityBand
                << " placementScore " << candidate.placementScore
                << " matches " << matchingCandidateCount
                << " total " << score << '\n';
        }
        if (!found || score < bestScore) {
            bestScore = score;
            outPlacement = candidate.placement;
            found = true;
        }
    }

    if (dumpFile && found) {
        dumpFile << "Chosen Floor "
            << outPlacement.gridCoord.x << ' '
            << outPlacement.gridCoord.y << ' '
            << outPlacement.gridCoord.z << "\n\n";
    }

    return found;
}

bool BuildingPlacementResolver::TryGetAttachmentSourceMetrics(
    const BuildingPiecePlacement& placement,
    const BuildingPlacementResolverContext& context,
    AttachmentSourceMetrics& outMetrics) const
{
    PlanarPlacementMetrics metrics;
    if (!TryGetPlanarPlacementMetrics(placement, context.playerPosition, context.playerForward, context.gridSize, metrics)) {
        return false;
    }

    outMetrics.frontGrid = metrics.frontGrid;
    outMetrics.lateralGrid = metrics.lateralGrid;
    return true;
}

bool BuildingPlacementResolver::TryGetPlacementPriorityScore(
    const BuildingPiecePlacement& placement,
    int priorityBand,
    const BuildingPlacementResolverContext& context,
    float& outScore) const
{
    // 照準の線から離れた候補を先に落とす。配置可否(isPlacementAllowed)は全ピースを
    // 走査するため重く、全候補に先に掛けると毎フレーム「候補数×ピース数」になっていた
    // (Debug ビルドで壁・床のプレビュー中に FPS が 20 前後まで落ちていた)。
    // どちらも満たす必要がある条件なので、順番を入れ替えても選ばれる候補は変わらない。
    const Vector3 toPlacement = placement.position - context.aimOrigin;
    const float forwardDistance = toPlacement.Dot(context.aimDirection);
    if (forwardDistance <= 0.0f) {
        return false;
    }

    const Vector3 closestPointOnRay = context.aimOrigin + context.aimDirection * forwardDistance;
    const Vector3 rayOffset = placement.position - closestPointOnRay;
    const float rayDistanceSquared = rayOffset.LengthSquared();
    const float maxRayDistance = placement.gridSize * kAttachmentCandidateRayRangeScale;
    if (rayDistanceSquared > maxRayDistance * maxRayDistance) {
        return false;
    }

    if (!context.isPlacementAllowed(placement)) {
        return false;
    }

    Vector3 playerDistance = placement.position - context.playerPosition;
    playerDistance.y = 0.0f;

    outScore =
        static_cast<float>(priorityBand) * kAttachmentPriorityBandWeight
        + rayDistanceSquared
        + forwardDistance * 0.1f
        + playerDistance.LengthSquared() * 0.001f;
    return true;
}
