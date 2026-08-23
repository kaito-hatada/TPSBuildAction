#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstddef>
#include <string>
#include <vector>

#include "GameObject/Building/BuildingTypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class BuildingPieceComponent;
class GameObject;

#pragma endregion

struct BuildingPieceRecord
{
    GameObject* gameObject = nullptr;
    BuildingPieceComponent* component = nullptr;
    BuildingPiecePlacement placement;
};

class BuildingManager final
{
public:

// -----------------------------
//  建築物の登録・削除処理をまとめる。
// -----------------------------
#pragma region 管理

    std::string CreateObjectName(BuildingType type);
    void RegisterPlacedPiece(GameObject* gameObject, BuildingPieceComponent* component, const BuildingPiecePlacement& placement);
    bool DestroyLastPlacedPiece();
    void DestroyAllPlacedPieces();

#pragma endregion

// -----------------------------
//  建築判定をまとめる。
// -----------------------------
#pragma region 判定

    bool CanPlace(const BuildingPiecePlacement& placement) const;
    bool ResolvePlayerCollision(Vector3& position, float radius, float height) const;
    bool TryGetFloorSupportTopY(const Vector3& position, float radius, float& outTopY) const;
    BuildingPieceRecord* FindRecordByComponent(BuildingPieceComponent* component);
    const BuildingPieceRecord* FindWallAtGrid(const BuildingGridCoord& gridCoord) const;
    const BuildingPieceRecord* FindHighestWallAtColumn(int gridX, int gridZ, int yawQuarterTurns) const;
    const BuildingPieceRecord* FindWallInFront(
        const Vector3& origin,
        const Vector3& forward,
        float maxDistance,
        float maxLateralDistance) const;
    BuildingPieceRecord* FindEditableWallInFront(
        const Vector3& origin,
        const Vector3& forward,
        float editDistance,
        float maxLateralDistance);
    bool UpdatePiecePlacement(BuildingPieceComponent* component, const BuildingPiecePlacement& placement);

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    std::size_t GetPlacedCount() const { return m_pieces.size(); }
    const std::vector<BuildingPieceRecord>& GetPieces() const { return m_pieces; }
    std::vector<BuildingPieceRecord>& GetMutablePieces() { return m_pieces; }

#pragma endregion

private:

// -----------------------------
//  内部判定用の型と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

    struct CollisionRect
    {
        Vector3 center = Vector3(0.0f, 0.0f, 0.0f);
        float halfX = 0.0f;
        float halfY = 0.0f;
        float halfZ = 0.0f;
    };

    static CollisionRect MakeCollisionRect(const BuildingPiecePlacement& placement, int cellIndex = -1);
    static bool IsOverlapping(const CollisionRect& left, const CollisionRect& right);
    static Vector3 GetWallRight(int yawQuarterTurns);
    static Vector3 GetWallForward(int yawQuarterTurns);
    static bool TryGetStairsTopY(const BuildingPiecePlacement& placement, const Vector3& position, float radius, float& outTopY);

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    std::vector<BuildingPieceRecord> m_pieces;
    unsigned int m_nextObjectNumber = 1;

#pragma endregion
};

