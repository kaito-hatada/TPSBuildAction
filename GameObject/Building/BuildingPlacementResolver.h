#pragma once

#include <functional>

#include "GameObject/Building/BuildingManager.h"

struct BuildingPlacementResolverContext
{
    using CreateWallPlacementFunc = std::function<BuildingPiecePlacement(const BuildingGridCoord&, int)>;
    using CreateFloorOrStairsPlacementFunc = std::function<BuildingPiecePlacement(BuildingType, const BuildingGridCoord&, int)>;
    using IsPlacementAllowedFunc = std::function<bool(const BuildingPiecePlacement&)>;

    const BuildingManager* buildingManager = nullptr;
    Vector3 playerPosition = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 playerForward = Vector3(0.0f, 0.0f, 1.0f);
    Vector3 cameraForward = Vector3(0.0f, 0.0f, 1.0f);
    Vector3 aimOrigin = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 aimDirection = Vector3(0.0f, 0.0f, 1.0f);
    float gridSize = 90.0f;
    float buildMaxDistance = 240.0f;
    int cursorVerticalLayerOffset = 0;
    CreateWallPlacementFunc createWallPlacement;
    CreateFloorOrStairsPlacementFunc createFloorOrStairsPlacement;
    IsPlacementAllowedFunc isPlacementAllowed;
};

class BuildingPlacementResolver final
{
public:
    bool TryCreateAttachedWallPlacement(
        const BuildingPlacementResolverContext& context,
        BuildingPiecePlacement& outPlacement) const;

    bool TryCreateAttachedFloorPlacement(
        const BuildingPlacementResolverContext& context,
        BuildingPiecePlacement& outPlacement) const;

private:
    struct AttachmentSourceMetrics
    {
        float frontGrid = 0.0f;
        float lateralGrid = 0.0f;
    };

    bool TryGetAttachmentSourceMetrics(
        const BuildingPiecePlacement& placement,
        const BuildingPlacementResolverContext& context,
        AttachmentSourceMetrics& outMetrics) const;

    bool TryGetPlacementPriorityScore(
        const BuildingPiecePlacement& placement,
        int priorityBand,
        const BuildingPlacementResolverContext& context,
        float& outScore) const;
};
