#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "BuildingTypes.h"

// -----------------------------
//  根元判定(新しい判定)。docs/第3回審査会/根元判定_設計.md
//  ・建築を「線の集まり」で表し、同じ線を持っている2つはつながっている。
//  ・線は1マス(グリッド)を6つに分けた長さ(単位 = グリッド/6)。端の点は全部整数になる。
//  ・壁・床は残っているマスを塊に分け、塊ごとに1つの点にする(編集で開けたマスの所の線は持たない)。
//  ・地面(ステージのピース、フリービルドなら高さ0の水平な線)から幅優先探索でたどり、届かない点が浮いている。
//  ここは形だけを見る(GameObject に触らない)。BuildingManager が中身を詰めて呼ぶ。
// -----------------------------
class BuildingConnectivity
{
public:
    // 判定に入れる建築1つ。
    struct Input
    {
        const BuildingPiecePlacement* placement = nullptr;
        bool isGround = false;   // ステージのピース(地面)
        int pieceIndex = -1;     // 呼ぶ側の番号(m_pieces の番号など)
    };

    // 点 = 残っているマスの塊(階段・地面は1つの点)。
    struct Node
    {
        int pieceIndex = -1;
        std::uint16_t cellMask = 0;   // 塊のマス(壁 9・床 4 の番号のビット)。階段は 0
        bool isGround = false;
        bool touchesPlane = false;    // 高さ0の水平な線を持つ(フリービルドの地面に乗っている)
        int step = -1;                // 地面から何歩目か(地面 = 0、届かない = -1)
        int parent = -1;              // どの点から届いたか(-1 = 地面・届かない)
        Vector3 center = Vector3(0.0f, 0.0f, 0.0f);
        std::vector<std::uint64_t> lines;
    };

    // 作り直す。unit = グリッド/6。groundPlane = 高さ0の水平な線を地面にする(フリービルド)。
    // unitY = 縦の単位(1段の高さ/6)。0 なら unit と同じ。
    void Build(const std::vector<Input>& inputs, float unit, bool groundPlane, float unitY = 0.0f);

    const std::vector<Node>& GetNodes() const { return m_nodes; }
    // 同じ線を持つ点の組(表示用。重なりなし)。
    std::vector<std::pair<int, int>> CollectEdges() const;
    // たどった順(コマ送り用)。
    const std::vector<int>& GetSearchOrder() const { return m_order; }
    int GetMaxStep() const { return m_maxStep; }
    std::size_t GetLineCount() const { return m_table.size(); }
    double GetLastMilliseconds() const { return m_lastMs; }

    // 地面に届いている点が持つ線(または地面の線)を1つでも持つか(新しい建築を置けるか)。
    bool TouchesReachable(const std::vector<std::uint64_t>& lines) const;

    // 建築1つが持つ線を並べる(cellMask = 残すマス。0xFFFF なら全部)。
    static void AppendLines(const BuildingPiecePlacement& placement, std::uint16_t cellMask, float unit, std::vector<std::uint64_t>& out, float unitY = 0.0f);
    // 壁・床の残っているマスを上下左右のつながりで塊に分ける(塊ごとのマスのビット)。階段などは 1 つ(0)。
    static std::vector<std::uint16_t> SplitClumps(const BuildingPiecePlacement& placement);
    // 線が「高さ0の水平な線」か(フリービルドの地面)。
    static bool IsPlaneLine(std::uint64_t key);
    // 線の端の点(単位の整数)を世界の位置へ(表示用)。
    static void DecodeLine(std::uint64_t key, float unit, Vector3& outA, Vector3& outB, float unitY = 0.0f);

private:
    std::vector<Node> m_nodes;
    std::unordered_map<std::uint64_t, std::vector<int>> m_table;   // 線 → その線を持つ点
    std::vector<int> m_order;
    bool m_groundPlane = false;
    int m_maxStep = 0;
    double m_lastMs = 0.0;
};
