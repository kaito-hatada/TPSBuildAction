// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Stage/StageBounds.h"

#include <algorithm>
#include <cmath>

#pragma endregion

namespace {

// 矩形の縁ちょうどに接するだけのマスを数えないための余白。
constexpr float kEdgeEpsilon = 1.0f;

} // namespace

void StageBounds::Clear()
{
    m_cells.clear();
}

void StageBounds::SetCellSize(float cellSize)
{
    m_cellSize = std::max(1.0f, cellSize);
}

std::int64_t StageBounds::Key(int cellX, int cellZ)
{
    return (static_cast<std::int64_t>(cellX) << 32) ^ static_cast<std::uint32_t>(cellZ);
}

bool StageBounds::HasCell(int cellX, int cellZ) const
{
    return m_cells.find(Key(cellX, cellZ)) != m_cells.end();
}

int StageBounds::ToCell(float value) const
{
    return static_cast<int>(std::floor(value / m_cellSize));
}

void StageBounds::AddRect(float minX, float minZ, float maxX, float maxZ)
{
    // 範囲が極端に広い時にマスを数え切れなくならないよう、1辺のマス数に上限を掛ける。
    constexpr int kMaxCellsPerSide = 512;
    const int x0 = ToCell(std::min(minX, maxX) + kEdgeEpsilon);
    const int x1 = std::min(ToCell(std::max(minX, maxX) - kEdgeEpsilon), x0 + kMaxCellsPerSide);
    const int z0 = ToCell(std::min(minZ, maxZ) + kEdgeEpsilon);
    const int z1 = std::min(ToCell(std::max(minZ, maxZ) - kEdgeEpsilon), z0 + kMaxCellsPerSide);
    for (int cx = x0; cx <= x1; ++cx) {
        for (int cz = z0; cz <= z1; ++cz) {
            m_cells.insert(Key(cx, cz));
        }
    }
}

bool StageBounds::ContainsPoint(float x, float z) const
{
    return HasCell(ToCell(x), ToCell(z));
}

bool StageBounds::IsRectInside(float minX, float minZ, float maxX, float maxZ) const
{
    const int x0 = ToCell(std::min(minX, maxX) + kEdgeEpsilon);
    const int x1 = ToCell(std::max(minX, maxX) - kEdgeEpsilon);
    const int z0 = ToCell(std::min(minZ, maxZ) + kEdgeEpsilon);
    const int z1 = ToCell(std::max(minZ, maxZ) - kEdgeEpsilon);
    for (int cx = x0; cx <= x1; ++cx) {
        for (int cz = z0; cz <= z1; ++cz) {
            if (!HasCell(cx, cz)) {
                return false;
            }
        }
    }
    return true;
}

bool StageBounds::TouchesRect(float minX, float minZ, float maxX, float maxZ) const
{
    const int x0 = ToCell(std::min(minX, maxX) - kEdgeEpsilon);
    const int x1 = ToCell(std::max(minX, maxX) + kEdgeEpsilon);
    const int z0 = ToCell(std::min(minZ, maxZ) - kEdgeEpsilon);
    const int z1 = ToCell(std::max(minZ, maxZ) + kEdgeEpsilon);
    for (int cx = x0; cx <= x1; ++cx) {
        for (int cz = z0; cz <= z1; ++cz) {
            if (HasCell(cx, cz)) {
                return true;
            }
        }
    }
    return false;
}

void StageBounds::CollectEdgesNear(float x, float z, float maxDistance, std::vector<Edge>& outEdges) const
{
    outEdges.clear();
    if (m_cells.empty()) {
        return;
    }
    const int reach = static_cast<int>(std::ceil(maxDistance / m_cellSize)) + 1;
    const int px = ToCell(x);
    const int pz = ToCell(z);
    const float s = m_cellSize;
    for (int cx = px - reach; cx <= px + reach; ++cx) {
        for (int cz = pz - reach; cz <= pz + reach; ++cz) {
            if (!HasCell(cx, cz)) {
                continue;
            }
            const float x0 = static_cast<float>(cx) * s;
            const float z0 = static_cast<float>(cz) * s;
            const float x1 = x0 + s;
            const float z1 = z0 + s;
            // 隣が範囲外の辺だけが外周。
            const auto addEdge = [&](float ax, float az, float bx, float bz, float ox, float oz) {
                // 点から辺(線分)までの距離で絞る。
                const float ex = bx - ax;
                const float ez = bz - az;
                const float len2 = ex * ex + ez * ez;
                const float t = (len2 > 0.0f) ? std::clamp(((x - ax) * ex + (z - az) * ez) / len2, 0.0f, 1.0f) : 0.0f;
                const float dx = x - (ax + ex * t);
                const float dz = z - (az + ez * t);
                if (dx * dx + dz * dz > maxDistance * maxDistance) {
                    return;
                }
                outEdges.push_back({ Vector3(ax, 0.0f, az), Vector3(bx, 0.0f, bz), Vector3(ox, 0.0f, oz) });
            };
            if (!HasCell(cx - 1, cz)) addEdge(x0, z0, x0, z1, -1.0f, 0.0f);
            if (!HasCell(cx + 1, cz)) addEdge(x1, z0, x1, z1, 1.0f, 0.0f);
            if (!HasCell(cx, cz - 1)) addEdge(x0, z0, x1, z0, 0.0f, -1.0f);
            if (!HasCell(cx, cz + 1)) addEdge(x0, z1, x1, z1, 0.0f, 1.0f);
        }
    }
}

float StageBounds::DistanceToNearestEdge(float x, float z, float maxDistance) const
{
    std::vector<Edge> edges;
    CollectEdgesNear(x, z, maxDistance, edges);
    float best = maxDistance;
    for (const Edge& e : edges) {
        const float ex = e.end.x - e.start.x;
        const float ez = e.end.z - e.start.z;
        const float len2 = ex * ex + ez * ez;
        const float t = (len2 > 0.0f) ? std::clamp(((x - e.start.x) * ex + (z - e.start.z) * ez) / len2, 0.0f, 1.0f) : 0.0f;
        const float dx = x - (e.start.x + ex * t);
        const float dz = z - (e.start.z + ez * t);
        best = std::min(best, std::sqrt(dx * dx + dz * dz));
    }
    return best;
}
