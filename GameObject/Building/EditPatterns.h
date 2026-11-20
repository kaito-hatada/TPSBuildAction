#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

// -----------------------------
//  編集の形(全パターン)と「使える/使えない」の決まり、編集リスト(docs/編集の見直し_仕様書.md §2・§3)。
//  形は「開けるマス」のビットで表す(ビット i が 1 = i 番のマスを開ける)。
//   壁: 3x3 = 9 ビット。i = 行*3 + 列。行0 = 上の段、列0 = 壁の左(壁から見た向き。BuildingPieceComponent の wallCells と同じ)。
//   床: 2x2 = 4 ビット。i = 行*2 + 列。行0 = 床の奥(床の向きの前)側。
//  人が読み書きする時は文字の形: 行を / で区切り、# = 残る、. = 開ける(壁は上の段から3行、床は奥の行から2行)。
// -----------------------------
namespace EditPatterns
{
enum class Kind { Wall, Floor };

constexpr int kWallCells = 9;
constexpr int kFloorCells = 4;
constexpr std::uint16_t kWallAll = 0x1FF;
constexpr std::uint16_t kFloorAll = 0xF;

// 形ごとに自動で求める情報(決まりの材料)。
struct Info
{
    int open = 0;             // 開けたマスの数
    bool passable = false;    // 壁: キャラが通り抜けられるか
    bool fallthrough = false; // 床: キャラが落ちられるか
    bool allOpen = false;     // 全部開ける形か
};

// 編集リストの1行。
struct ListEntry
{
    std::string name;
    std::uint16_t mask = 0;
};

class Catalog
{
public:
    // ファイル(EditPatterns.txt)を読む。無い・読めない時は初期の決まりとリストにする。読めなかった行は log へ。
    void Load(const std::string& path, std::vector<std::string>& log);
    // 初期の決まり(全部開ける形だけ使えない)と初期のリスト。
    void ResetToDefaults();
    // 通れる/落ちられるの計算に使う大きさ(グリッドの大きさ・体の直径・頭の高さ)。変わったら決まりを当て直す。
    void SetBodyParams(float gridSize, float bodyDiameter, float headHeight, float levelHeight = 0.0f);   // levelHeight = 壁の高さ(0 = gridSize と同じ)

    bool IsAllowed(Kind kind, std::uint16_t mask) const;
    Info GetInfo(Kind kind, std::uint16_t mask) const;
    // 編集リスト(使える形だけ。ファイルの順)。
    std::vector<ListEntry> GetList(Kind kind) const;
    // 使える形の数(開けるマスが1つ以上の形のうち)。
    int CountAllowed(Kind kind) const;

    static bool ParseShape(Kind kind, const std::string& text, std::uint16_t& outMask);
    static std::string FormatShape(Kind kind, std::uint16_t mask);
    // 左右反転(壁: 列 0 と 2 を入れ替え / 床: 列 0 と 1 を入れ替え)。
    static std::uint16_t Mirror(Kind kind, std::uint16_t mask);

private:
    struct Rule
    {
        bool allow = true;
        Kind kind = Kind::Wall;
        bool byShape = false;
        std::uint16_t mask = 0;
        std::string rule;     // allOpen / notPassable / open>=N / open<=N
        int number = 0;
    };
    struct RawEntry
    {
        Kind kind = Kind::Wall;
        ListEntry entry;
    };

    bool RuleMatches(const Rule& rule, Kind kind, std::uint16_t mask) const;
    void Rebuild();

    bool m_defaultAllow[2] = { true, true };
    std::vector<Rule> m_rules;
    std::vector<RawEntry> m_list;
    float m_gridSize = 90.0f;
    float m_bodyDiameter = 36.0f;
    float m_headHeight = 55.0f;
    float m_levelHeight = 0.0f;   // 壁の高さ(0 = グリッドと同じ。縦のマスは これ / 3)
    std::array<bool, 512> m_wallAllowed{};
    std::array<bool, 16> m_floorAllowed{};
};

// ゲーム全体で1つの決まり。
Catalog& Get();
}
