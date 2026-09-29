#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <unordered_set>
#include <vector>

#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  ステージの範囲(プレイヤーが入れる・建築できるXZの範囲)を、建築グリッドのマスの集まりで持つ。
//  チュートリアルではステージの床・階段・とげ床のマスから自動で作る(GameScene::RebuildStageBoundsIfNeeded)。
//  高さは見ない(範囲の上空・下も範囲内)。
// -----------------------------
class StageBounds final
{
public:

    // 範囲の外周の1辺(マス1つ分)。outward は範囲の外へ向かう向き(XZ)。
    struct Edge
    {
        Vector3 start{};
        Vector3 end{};
        Vector3 outward{};
    };

    void Clear();
    void SetCellSize(float cellSize);
    float GetCellSize() const { return m_cellSize; }

    // XZの矩形が重なるマスを範囲に足す(縁ちょうどに接するだけのマスは足さない)。
    void AddRect(float minX, float minZ, float maxX, float maxZ);

    bool IsEmpty() const { return m_cells.empty(); }
    std::size_t GetCellCount() const { return m_cells.size(); }

    // XZの点が範囲の中か。
    bool ContainsPoint(float x, float z) const;

    // XZの矩形が重なるマスが全部範囲の中か(床・階段の置き場所の判定)。
    bool IsRectInside(float minX, float minZ, float maxX, float maxZ) const;

    // XZの矩形が重なる(縁に接するマスも含む)マスのどれかが範囲の中か(グリッド線上の壁の判定)。
    bool TouchesRect(float minX, float minZ, float maxX, float maxZ) const;

    // 点から maxDistance 以内にある外周の辺を集める(境界の見た目を近くだけ出すため)。
    void CollectEdgesNear(float x, float z, float maxDistance, std::vector<Edge>& outEdges) const;

    // 点から一番近い外周の辺までの距離(XZ)。辺が近くに無ければ maxDistance を返す。
    float DistanceToNearestEdge(float x, float z, float maxDistance) const;

private:

    static std::int64_t Key(int cellX, int cellZ);
    bool HasCell(int cellX, int cellZ) const;
    int ToCell(float value) const;

    float m_cellSize = 90.0f;
    std::unordered_set<std::int64_t> m_cells;
};
