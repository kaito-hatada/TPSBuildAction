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
    // ignoreUnassistedStepGateがfalseの間、lastGroundedYから見て一定量を超える
    // 上昇が必要なPlain Floor(平らな床)は候補から除外する(ジャンプだけで
    // 壁1マス分上の床へ届かないようにするための制限。Stairsはこの制限の対象外)。
    // よじ登り(RequestClimb)からはtrueを渡し、制限を無視して候補を探す。
    bool TryGetFloorSupportTopY(
        const Vector3& position,
        float radius,
        float lastGroundedY,
        bool ignoreUnassistedStepGate,
        float& outTopY) const;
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
//  根本(Root/Support)判定をまとめる。
//  「地面、または地面まで接続済みの既存建築に隣接しているか」で、
//  空中への単独建築を禁止する。isFixedGeometry(CreateStageのステージ用ピース)は
//  常に有効な接続先として扱い、崩壊対象からも除外する(レベルデザイン用の
//  固定ジオメトリはプレイヤーの建築ルールと切り離すため)。
// -----------------------------
#pragma region 根本判定

    // まだ配置していない候補が、地面またはすでに配置済みの建築(=不変条件として
    // 全て地面まで接続済み)へ隣接しているかを判定する。
    bool IsGroundOrSupportReachable(const BuildingPiecePlacement& placement) const;

    // 建築が1つ破壊された直後に呼ぶ。地面(またはisFixedGeometryな既存建築)まで
    // 接続をたどれなくなった非固定ピースを検出し、GameObjectごと削除(崩壊)する。
    // 削除した数を返す。
    std::size_t CollapseUnsupportedPieces();

    // Debug/検証用: 指定した種類・グリッド座標のピースを1つ破壊し、
    // CollapseUnsupportedPiecesまで実行する(崩壊挙動をAIが自動検証するための経路)。
    bool DestroyPieceAtGrid(BuildingType type, const BuildingGridCoord& gridCoord);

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
    // 根本判定用: 2つの建築のバウンディングがほぼ接している(=隣接している)かを見る。
    // IsOverlappingと違い、深い重なりだけでなく面が触れている程度の近さも接続とみなす。
    static bool AreBoundsAdjacent(const CollisionRect& left, const CollisionRect& right);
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

