#include "BuildingConnectivity.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <unordered_set>

#include "BuildingManager.h"

// -----------------------------
//  線の鍵: 端の点(単位 = グリッド/6 の整数)と向き。
//  x・y・z を 16 ビットずつ(+32768 して負の数も入れる)、向きを 3 ビット。
//  向き: 0 = +x、1 = +y、2 = +z、3 = (+x,+y)、4 = (-x,+y)、5 = (+z,+y)、6 = (-z,+y)。
//  斜めは低い方の端、まっすぐな線は小さい方の端を始まりにそろえる(同じ線なら同じ鍵になる)。
// -----------------------------
namespace
{
struct Int3
{
    int x = 0;
    int y = 0;
    int z = 0;
};

Int3 operator+(const Int3& a, const Int3& b) { return Int3{ a.x + b.x, a.y + b.y, a.z + b.z }; }
Int3 operator*(const Int3& a, int s) { return Int3{ a.x * s, a.y * s, a.z * s }; }

constexpr int kOffset = 32768;

Int3 ToUnits(const Vector3& v, float unit, float unitY)
{
    return Int3{
        static_cast<int>(std::lround(v.x / unit)),
        static_cast<int>(std::lround(v.y / unitY)),
        static_cast<int>(std::lround(v.z / unit)) };
}

Int3 AxisInt(const Vector3& v)
{
    return Int3{ static_cast<int>(std::lround(v.x)), static_cast<int>(std::lround(v.y)), static_cast<int>(std::lround(v.z)) };
}

// 隣り合う2点(1単位の線)の鍵。向きが7つのどれでもなければ 0(使わない)。
std::uint64_t MakeKey(Int3 a, Int3 b)
{
    if (b.y < a.y || (b.y == a.y && (b.x < a.x || b.z < a.z))) {
        std::swap(a, b);
    }
    const Int3 d{ b.x - a.x, b.y - a.y, b.z - a.z };
    int dir = -1;
    if (d.y == 0) {
        if (d.x == 1 && d.z == 0) dir = 0;
        else if (d.x == 0 && d.z == 1) dir = 2;
    }
    else if (d.y == 1) {
        if (d.x == 0 && d.z == 0) dir = 1;
        else if (d.x == 1 && d.z == 0) dir = 3;
        else if (d.x == -1 && d.z == 0) dir = 4;
        else if (d.x == 0 && d.z == 1) dir = 5;
        else if (d.x == 0 && d.z == -1) dir = 6;
    }
    if (dir < 0) {
        return 0;
    }
    const auto pack = [](int v) { return static_cast<std::uint64_t>(std::clamp(v + kOffset, 0, 65535)); };
    return pack(a.x) | (pack(a.y) << 16) | (pack(a.z) << 32) | (static_cast<std::uint64_t>(dir) << 48);
}

void PushKey(std::vector<std::uint64_t>& out, const Int3& a, const Int3& b)
{
    const std::uint64_t key = MakeKey(a, b);
    if (key != 0) {
        out.push_back(key);
    }
}

bool CellOn(std::uint16_t mask, int index) { return ((mask >> index) & 1u) != 0; }
}

// -----------------------------
//  建築1つが持つ線を並べる。種類ごとの場合分けはここだけ。
//   壁: 下・上・左右の縦の辺、面の斜めの線2本(階段の側面と合わせるため)。マスの番号は 行(0 = 上)×3 + 列(0 = 右向きの逆側)。
//   床: 4つの辺。マスの番号は 行(0 = 前)×2 + 列(0 = 右向きの逆側)。
//   階段: 低い端・高い端の線と、両側面の斜めの線(編集できないので全部)。
//  辺の6つの区切りは、それぞれ接しているマスが残っている時だけ持つ(壁の1マス = 2つ、床の1マス = 3つ)。
// -----------------------------
void BuildingConnectivity::AppendLines(const BuildingPiecePlacement& placement, std::uint16_t cellMask, float unit, std::vector<std::uint64_t>& out, float unitY)
{
    unit = std::max(0.001f, unit);
    unitY = (unitY > 0.0f) ? std::max(0.001f, unitY) : unit;   // 縦の単位(1段の高さ/6。ふだんは横と同じ)
    const Int3 up{ 0, 1, 0 };
    const Int3 right = AxisInt(BuildingManager::GetWallRight(placement.yawQuarterTurns));
    const Int3 forward = AxisInt(BuildingManager::GetWallForward(placement.yawQuarterTurns));
    const Vector3 rightF = BuildingManager::GetWallRight(placement.yawQuarterTurns);
    const Vector3 forwardF = BuildingManager::GetWallForward(placement.yawQuarterTurns);

    // 壁
    if (placement.type == BuildingType::Wall) {
        const int nw = std::max(1, static_cast<int>(std::lround(placement.size.x / unit)));
        const int nh = std::max(1, static_cast<int>(std::lround(placement.size.y / unitY)));
        // マスを見るのは 6×6(グリッドと同じ大きさ)の時だけ。違う大きさのステージの壁は全部のマスがある物として扱う。
        const bool cells = (nw == 6 && nh == 6);
        const auto on = [&](int row, int col) { return !cells || CellOn(cellMask, row * 3 + col); };
        const Vector3 cornerF = placement.position - rightF * (placement.size.x * 0.5f) - Vector3(0.0f, placement.size.y * 0.5f, 0.0f);
        const Int3 c = ToUnits(cornerF, unit, unitY);
        const auto P = [&](int a, int b) { return c + right * a + up * b; };
        for (int a = 0; a < nw; ++a) {
            if (on(2, a / 2)) PushKey(out, P(a, 0), P(a + 1, 0));       // 下の辺
            if (on(0, a / 2)) PushKey(out, P(a, nh), P(a + 1, nh));     // 上の辺
        }
        for (int b = 0; b < nh; ++b) {
            if (on(2 - b / 2, 0)) PushKey(out, P(0, b), P(0, b + 1));   // 左の縦の辺
            if (on(2 - b / 2, 2)) PushKey(out, P(nw, b), P(nw, b + 1)); // 右の縦の辺
        }
        if (nw == nh) {
            for (int k = 0; k < nw; ++k) {
                // 左下 → 右上: k 番目は 列 k/2・下から k/2 段目のマスの中。
                if (on(2 - k / 2, k / 2)) PushKey(out, P(k, k), P(k + 1, k + 1));
                // 右下 → 左上。
                if (on(2 - k / 2, 2 - k / 2)) PushKey(out, P(nw - k, k), P(nw - k - 1, k + 1));
            }
        }
        return;
    }

    // 床
    if (placement.type == BuildingType::Floor) {
        const int nr = std::max(1, static_cast<int>(std::lround(placement.size.x / unit)));
        const int nf = std::max(1, static_cast<int>(std::lround(placement.size.z / unit)));
        const bool cells = (nr == 6 && nf == 6);
        const auto on = [&](int row, int col) { return !cells || CellOn(cellMask, row * 2 + col); };
        // 線は床の上面の高さ(壁の上の辺・下の辺、階段の端と同じ高さ)。
        Vector3 cornerF = placement.position - rightF * (placement.size.x * 0.5f) - forwardF * (placement.size.z * 0.5f);
        cornerF.y = placement.position.y + placement.size.y * 0.5f;
        const Int3 c = ToUnits(cornerF, unit, unitY);
        const auto P = [&](int a, int f) { return c + right * a + forward * f; };
        for (int a = 0; a < nr; ++a) {
            const int col = (a * 2) / nr;
            if (on(1, col)) PushKey(out, P(a, 0), P(a + 1, 0));       // 後ろの辺(行1)
            if (on(0, col)) PushKey(out, P(a, nf), P(a + 1, nf));     // 前の辺(行0)
        }
        for (int f = 0; f < nf; ++f) {
            const int row = ((f * 2) / nf == 0) ? 1 : 0;
            if (on(row, 0)) PushKey(out, P(0, f), P(0, f + 1));       // 左の辺
            if (on(row, 1)) PushKey(out, P(nr, f), P(nr, f + 1));     // 右の辺
        }
        return;
    }

    // 階段
    if (placement.type == BuildingType::Stairs) {
        const float g = std::max(1.0f, placement.gridSize);
        const int n = std::max(1, static_cast<int>(std::lround(g / unit)));
        // 低い端の左(右向きの逆側)。斜面は 中心 - 半マス(前・上) から 中心 + 半マス。
        const Vector3 lowLeft = placement.position - forwardF * (g * 0.5f) - rightF * (g * 0.5f) - Vector3(0.0f, placement.Rise() * 0.5f, 0.0f);
        const Int3 c = ToUnits(lowLeft, unit, unitY);
        const auto P = [&](int a, int s) { return c + right * a + forward * s + up * s; };   // s = 斜面を登った量
        for (int a = 0; a < n; ++a) {
            PushKey(out, P(a, 0), P(a + 1, 0));   // 低い端
            PushKey(out, P(a, n), P(a + 1, n));   // 高い端
        }
        for (int s = 0; s < n; ++s) {
            PushKey(out, P(0, s), P(0, s + 1));   // 左の側面の斜め
            PushKey(out, P(n, s), P(n, s + 1));   // 右の側面の斜め
        }
    }
}

std::vector<std::uint16_t> BuildingConnectivity::SplitClumps(const BuildingPiecePlacement& placement)
{
    const bool isWall = placement.type == BuildingType::Wall;
    const bool isFloor = placement.type == BuildingType::Floor;
    if (!isWall && !isFloor) {
        return { 0 };
    }
    const int rows = isWall ? 3 : 2;
    const int cols = isWall ? 3 : 2;
    const int count = rows * cols;
    const auto isOn = [&](int i) { return isWall ? placement.wallCells[static_cast<std::size_t>(i)] : placement.floorCells[static_cast<std::size_t>(i)]; };

    std::vector<std::uint16_t> clumps;
    std::uint16_t visited = 0;
    for (int start = 0; start < count; ++start) {
        if (!isOn(start) || CellOn(visited, start)) {
            continue;
        }
        std::uint16_t mask = 0;
        std::vector<int> stack{ start };
        visited |= static_cast<std::uint16_t>(1u << start);
        while (!stack.empty()) {
            const int cur = stack.back();
            stack.pop_back();
            mask |= static_cast<std::uint16_t>(1u << cur);
            const int r = cur / cols;
            const int c = cur % cols;
            const int dr[4] = { -1, 1, 0, 0 };
            const int dc[4] = { 0, 0, -1, 1 };
            for (int k = 0; k < 4; ++k) {
                const int nr = r + dr[k];
                const int nc = c + dc[k];
                if (nr < 0 || nr >= rows || nc < 0 || nc >= cols) continue;
                const int ni = nr * cols + nc;
                if (isOn(ni) && !CellOn(visited, ni)) {
                    visited |= static_cast<std::uint16_t>(1u << ni);
                    stack.push_back(ni);
                }
            }
        }
        clumps.push_back(mask);
    }
    return clumps;
}

bool BuildingConnectivity::IsPlaneLine(std::uint64_t key)
{
    const int dir = static_cast<int>((key >> 48) & 0x7u);
    const int y = static_cast<int>((key >> 16) & 0xFFFFu) - kOffset;
    return (dir == 0 || dir == 2) && y == 0;
}

void BuildingConnectivity::DecodeLine(std::uint64_t key, float unit, Vector3& outA, Vector3& outB, float unitY)
{
    const int x = static_cast<int>(key & 0xFFFFu) - kOffset;
    const int y = static_cast<int>((key >> 16) & 0xFFFFu) - kOffset;
    const int z = static_cast<int>((key >> 32) & 0xFFFFu) - kOffset;
    const int dir = static_cast<int>((key >> 48) & 0x7u);
    static const int kDir[7][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 }, { 1, 1, 0 }, { -1, 1, 0 }, { 0, 1, 1 }, { 0, 1, -1 } };
    if (unitY <= 0.0f) { unitY = unit; }
    outA = Vector3(x * unit, y * unitY, z * unit);
    outB = Vector3((x + kDir[dir][0]) * unit, (y + kDir[dir][1]) * unitY, (z + kDir[dir][2]) * unit);
}

// -----------------------------
//  ① 点(塊)ごとに線を並べて「線 → 点」の表を作る。② 地面から幅優先探索でたどる。
// -----------------------------
void BuildingConnectivity::Build(const std::vector<Input>& inputs, float unit, bool groundPlane, float unitY)
{
    const auto startTime = std::chrono::high_resolution_clock::now();
    m_nodes.clear();
    m_table.clear();
    m_order.clear();
    m_groundPlane = groundPlane;
    m_maxStep = 0;
    unit = std::max(0.001f, unit);
    unitY = (unitY > 0.0f) ? std::max(0.001f, unitY) : unit;   // 縦の単位(1段の高さ/6。ふだんは横と同じ)

    // ①点を作り、表（線 → その線を持つ点の一覧）に入れる
    // 置いてある建築全部
    for (const Input& input : inputs) {
        if (!input.placement) {
            continue;
        }
        const BuildingPiecePlacement& p = *input.placement;
        const Vector3 rightF = BuildingManager::GetWallRight(p.yawQuarterTurns);
        const Vector3 forwardF = BuildingManager::GetWallForward(p.yawQuarterTurns);
        
        // 塊ごとに点を1つ
        for (std::uint16_t mask : SplitClumps(p)) {

            // ステージのピース = 地面
            Node node;
            node.pieceIndex = input.pieceIndex;
            node.cellMask = mask;
            node.isGround = input.isGround;
            AppendLines(p, (p.type == BuildingType::Stairs) ? 0xFFFFu : mask, unit, node.lines, unitY);

            // 同じ線を2回入れない
            std::sort(node.lines.begin(), node.lines.end());
            node.lines.erase(std::unique(node.lines.begin(), node.lines.end()), node.lines.end());
            // 点の位置(表示用) = 塊のマスの真ん中の平均。
            Vector3 sum(0.0f, 0.0f, 0.0f);
            int count = 0;
            for (int i = 0; i < 9; ++i) {
                if (!CellOn(mask, i)) continue;
                if (p.type == BuildingType::Wall) {
                    const int row = i / 3;
                    const int col = i % 3;
                    sum += p.position + rightF * ((col - 1) * p.size.x / 3.0f) + Vector3(0.0f, (1 - row) * p.size.y / 3.0f, 0.0f);
                    ++count;
                }
                else if (p.type == BuildingType::Floor && i < 4) {
                    const int row = i / 2;
                    const int col = i % 2;
                    sum += p.position + rightF * ((col - 0.5f) * p.size.x * 0.5f) + forwardF * ((0.5f - row) * p.size.z * 0.5f);
                    ++count;
                }
            }
            node.center = (count > 0) ? sum * (1.0f / static_cast<float>(count)) : p.position;
            // 地面のあるステージだけ
            if (groundPlane) {
                node.touchesPlane = std::any_of(node.lines.begin(), node.lines.end(), IsPlaneLine);
            }
            const int index = static_cast<int>(m_nodes.size());
            for (std::uint64_t key : node.lines) {
                m_table[key].push_back(index);
            }
            m_nodes.push_back(std::move(node));
        }
    }

    // ②始まり：地面 = 0歩目、高さ0の線に乗っている点 ＝ 1歩目
    std::vector<int> queue;
    queue.reserve(m_nodes.size());
    for (int i = 0; i < static_cast<int>(m_nodes.size()); ++i) {
        // 地面＝0歩目
        if (m_nodes[i].isGround) { 
            m_nodes[i].step = 0;
            queue.push_back(i);
        }
    }
    for (int i = 0; i < static_cast<int>(m_nodes.size()); ++i) {
        // 高さ0の線に乗っている点＝1歩目
        if (!m_nodes[i].isGround && m_nodes[i].touchesPlane) {
            m_nodes[i].step = 1;
            queue.push_back(i);
        }
    }
     
    // ③幅優先探索：点 → その点の線 → 表を引く → 同じ線を持つ点
    for (std::size_t qi = 0; qi < queue.size(); ++qi) {
        const int cur = queue[qi];
        m_order.push_back(cur); // 辿った順
        m_maxStep = std::max(m_maxStep, m_nodes[cur].step);
        for (std::uint64_t key : m_nodes[cur].lines) {
            const auto it = m_table.find(key);
            if (it == m_table.end()) continue;
            for (int next : it->second) {
                if (m_nodes[next].step >= 0) continue;      // もうたどった
                m_nodes[next].step = m_nodes[cur].step + 1; // 何歩目か
                m_nodes[next].parent = cur;                 // どこから来たか
                queue.push_back(next);
            }
        }
    }

    // ④ step が -1のまま = 地面に届かない = 浮いている

    const auto endTime = std::chrono::high_resolution_clock::now();
    m_lastMs = std::chrono::duration<double, std::milli>(endTime - startTime).count(); // かかった時間
}

std::vector<std::pair<int, int>> BuildingConnectivity::CollectEdges() const
{
    std::unordered_set<std::uint64_t> seen;
    std::vector<std::pair<int, int>> edges;
    for (const auto& entry : m_table) {
        const std::vector<int>& list = entry.second;
        for (std::size_t i = 0; i < list.size(); ++i) {
            for (std::size_t j = i + 1; j < list.size(); ++j) {
                const int a = std::min(list[i], list[j]);
                const int b = std::max(list[i], list[j]);
                if (a == b) continue;
                const std::uint64_t id = (static_cast<std::uint64_t>(a) << 32) | static_cast<std::uint32_t>(b);
                if (seen.insert(id).second) {
                    edges.emplace_back(a, b);
                }
            }
        }
    }
    return edges;
}

bool BuildingConnectivity::TouchesReachable(const std::vector<std::uint64_t>& lines) const
{
    for (std::uint64_t key : lines) {
        if (m_groundPlane && IsPlaneLine(key)) {
            return true;
        }
        const auto it = m_table.find(key);
        if (it == m_table.end()) continue;
        for (int index : it->second) {
            if (m_nodes[index].step >= 0) {
                return true;
            }
        }
    }
    return false;
}
