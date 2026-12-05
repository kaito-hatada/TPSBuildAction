// -----------------------------
//  編集の形の決まり(EditPatterns.txt)を読み、壁 511・床 15 の全部の形を「使える/使えない」に分ける。
//  形ごとに通れるか(壁)・落ちられるか(床)を求め、形のお手本のリストも作る。詳しくは EditPatterns.h。
// -----------------------------

#include "GameObject/Building/EditPatterns.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace EditPatterns
{
namespace
{
int CellCount(Kind kind) { return kind == Kind::Wall ? kWallCells : kFloorCells; }
int Columns(Kind kind) { return kind == Kind::Wall ? 3 : 2; }
std::uint16_t AllMask(Kind kind) { return kind == Kind::Wall ? kWallAll : kFloorAll; }

int BitCount(std::uint16_t mask)
{
    int count = 0;
    for (; mask != 0; mask &= static_cast<std::uint16_t>(mask - 1)) {
        ++count;
    }
    return count;
}

bool IsOpen(std::uint16_t mask, int row, int column, int columns)
{
    return (mask >> (row * columns + column)) & 1u;
}

// x を割った時に必要なマスの数(ちょうど割り切れる時に 1 つ多くならないよう少しだけ引く)。
int CellsNeeded(float length, float cellSize)
{
    if (cellSize <= 0.0f) {
        return 99;
    }
    return std::max(1, static_cast<int>(std::ceil(length / cellSize - 0.001f)));
}

bool ParseKind(const std::string& text, Kind& outKind)
{
    if (text == "wall") { outKind = Kind::Wall; return true; }
    if (text == "floor") { outKind = Kind::Floor; return true; }
    return false;
}

// 「key=value」を読む(値に空白は入らない)。
bool SplitKeyValue(const std::string& token, std::string& key, std::string& value)
{
    const std::size_t eq = token.find('=');
    if (eq == std::string::npos) {
        return false;
    }
    key = token.substr(0, eq);
    value = token.substr(eq + 1);
    return true;
}
}

Catalog& Get()
{
    static Catalog catalog;
    static bool initialized = false;
    if (!initialized) {
        initialized = true;
        catalog.ResetToDefaults();
    }
    return catalog;
}

void Catalog::ResetToDefaults()
{
    m_defaultAllow[0] = true;
    m_defaultAllow[1] = true;
    m_rules.clear();
    // 全部開ける形は、こわすのと同じになるので使わない(docs/編集の見直し_仕様書.md §9-1)。
    Rule wallAll;
    wallAll.allow = false;
    wallAll.kind = Kind::Wall;
    wallAll.rule = "allOpen";
    m_rules.push_back(wallAll);
    Rule floorAll = wallAll;
    floorAll.kind = Kind::Floor;
    m_rules.push_back(floorAll);

    m_list.clear();
    const struct { Kind kind; const char8_t* name; const char* shape; } defaults[] = {
        { Kind::Wall, u8"左のドア", "###/..#/..#" },
        { Kind::Wall, u8"右のドア", "###/#../#.." },
        { Kind::Wall, u8"アーチ", "###/.../..." },
        { Kind::Wall, u8"窓", "###/#.#/###" },
        { Kind::Wall, u8"横長の窓", "###/.../###" },
        { Kind::Wall, u8"左半分", "..#/..#/..#" },
        { Kind::Floor, u8"1マス", "##/#." },
        { Kind::Floor, u8"半分", "##/.." },
        { Kind::Floor, u8"3マス", "#./.." },
    };
    for (const auto& d : defaults) {
        RawEntry raw;
        raw.kind = d.kind;
        raw.entry.name = reinterpret_cast<const char*>(d.name);
        ParseShape(d.kind, d.shape, raw.entry.mask);
        m_list.push_back(raw);
    }
    Rebuild();
}

void Catalog::Load(const std::string& path, std::vector<std::string>& log)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        ResetToDefaults();
        return;
    }
    m_defaultAllow[0] = true;
    m_defaultAllow[1] = true;
    m_rules.clear();
    m_list.clear();

    std::string line;
    int lineNo = 0;
    while (std::getline(file, line)) {
        ++lineNo;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) line = line.substr(3);   // BOM
        std::istringstream stream(line);
        std::vector<std::string> tokens;
        std::string token;
        while (stream >> token) {
            if (token[0] == '#') break;   // 行の途中からのコメント(形は shape= の中なので当たらない)
            tokens.push_back(token);
        }
        if (tokens.empty()) {
            continue;
        }
        const auto bad = [&](const std::string& why) {
            log.push_back(path + ":" + std::to_string(lineNo) + " skipped (" + why + ")");
        };
        const std::string& type = tokens[0];
        if (type == "DEFAULT") {
            for (std::size_t i = 1; i < tokens.size(); ++i) {
                std::string key, value;
                Kind kind = Kind::Wall;
                if (!SplitKeyValue(tokens[i], key, value) || !ParseKind(key, kind) || (value != "allow" && value != "deny")) {
                    bad("DEFAULT wall=allow|deny floor=allow|deny");
                    continue;
                }
                m_defaultAllow[static_cast<int>(kind)] = (value == "allow");
            }
            continue;
        }
        if (type == "ALLOW" || type == "DENY" || type == "LIST") {
            Kind kind = Kind::Wall;
            if (tokens.size() < 2 || !ParseKind(tokens[1], kind)) {
                bad("need wall or floor");
                continue;
            }
            Rule rule;
            rule.allow = (type == "ALLOW");
            rule.kind = kind;
            std::string name;
            bool hasShape = false;
            bool hasRule = false;
            bool skip = false;
            for (std::size_t i = 2; i < tokens.size(); ++i) {
                std::string key, value;
                if (!SplitKeyValue(tokens[i], key, value)) {
                    continue;
                }
                if (key == "shape") {
                    if (!ParseShape(kind, value, rule.mask)) {
                        bad("bad shape " + value);
                        skip = true;
                    }
                    hasShape = true;
                }
                else if (key == "rule") {
                    rule.rule = value;
                    hasRule = true;
                    if (value.rfind("open>=", 0) == 0 || value.rfind("open<=", 0) == 0) {
                        rule.number = std::atoi(value.c_str() + 6);
                    }
                    else if (value != "allOpen" && value != "notPassable") {
                        bad("unknown rule " + value);
                        skip = true;
                    }
                }
                else if (key == "name") {
                    name = value;
                }
                else if (key == "mode") {
                    // ゲームモードで分ける書き方は将来(今は無視する。§3.2)。
                    bad("mode= is not supported yet");
                    skip = true;
                }
            }
            if (skip) {
                continue;
            }
            if (type == "LIST") {
                if (!hasShape) {
                    bad("LIST needs shape=");
                    continue;
                }
                RawEntry raw;
                raw.kind = kind;
                raw.entry.name = name.empty() ? FormatShape(kind, rule.mask) : name;
                raw.entry.mask = rule.mask;
                m_list.push_back(raw);
                continue;
            }
            if (hasShape == hasRule) {
                bad("ALLOW/DENY needs shape= or rule=");
                continue;
            }
            rule.byShape = hasShape;
            m_rules.push_back(rule);
            continue;
        }
        bad("unknown type " + type);
    }
    Rebuild();
}

void Catalog::SetBodyParams(float gridSize, float bodyDiameter, float headHeight, float levelHeight)
{
    if (gridSize == m_gridSize && bodyDiameter == m_bodyDiameter && headHeight == m_headHeight && levelHeight == m_levelHeight) {
        return;
    }
    m_gridSize = std::max(1.0f, gridSize);
    m_bodyDiameter = std::max(1.0f, bodyDiameter);
    m_headHeight = std::max(1.0f, headHeight);
    m_levelHeight = std::max(0.0f, levelHeight);
    Rebuild();
}

Info Catalog::GetInfo(Kind kind, std::uint16_t mask) const
{
    Info info;
    mask &= AllMask(kind);
    info.open = BitCount(mask);
    info.allOpen = (mask == AllMask(kind));
    if (kind == Kind::Wall) {
        // どの高さでも「縦 rows × 横 cols」がすべて開いていれば通れる(体の直径・頭の高さから必要なマス数を求める)。
        // 下に残したマスはジャンプ(1段の高さまで届く)で越えられるので、足元に届いていなくてよい(2026-12-06 依頼者「縦2マスにして」)。
        const float cell = m_gridSize / 3.0f;
        const int cols = CellsNeeded(m_bodyDiameter, cell);
        const int rows = CellsNeeded(m_headHeight, ((m_levelHeight > 0.0f) ? m_levelHeight : m_gridSize) / 3.0f);   // 縦のマスは壁の高さ / 3
        if (cols <= 3 && rows <= 3) {
            for (int r0 = 0; r0 + rows <= 3 && !info.passable; ++r0) {
                for (int c0 = 0; c0 + cols <= 3 && !info.passable; ++c0) {
                    bool open = true;
                    for (int r = r0; r < r0 + rows && open; ++r) {
                        for (int c = c0; c < c0 + cols && open; ++c) {
                            open = IsOpen(mask, r, c, 3);
                        }
                    }
                    info.passable = open;
                }
            }
        }
    }
    else {
        // 体が入る広さ(縦横 n マス)がどこか開いていれば落ちられる。
        const float cell = m_gridSize / 2.0f;
        const int n = CellsNeeded(m_bodyDiameter, cell);
        if (n <= 2) {
            for (int r0 = 0; r0 + n <= 2 && !info.fallthrough; ++r0) {
                for (int c0 = 0; c0 + n <= 2 && !info.fallthrough; ++c0) {
                    bool open = true;
                    for (int r = r0; r < r0 + n && open; ++r) {
                        for (int c = c0; c < c0 + n && open; ++c) {
                            open = IsOpen(mask, r, c, 2);
                        }
                    }
                    info.fallthrough = open;
                }
            }
        }
    }
    return info;
}

bool Catalog::RuleMatches(const Rule& rule, Kind kind, std::uint16_t mask) const
{
    if (rule.kind != kind) {
        return false;
    }
    if (rule.byShape) {
        return rule.mask == mask;
    }
    const Info info = GetInfo(kind, mask);
    if (rule.rule == "allOpen") return info.allOpen;
    if (rule.rule == "notPassable") return kind == Kind::Wall ? !info.passable : !info.fallthrough;
    if (rule.rule.rfind("open>=", 0) == 0) return info.open >= rule.number;
    if (rule.rule.rfind("open<=", 0) == 0) return info.open <= rule.number;
    return false;
}

void Catalog::Rebuild()
{
    for (int k = 0; k < 2; ++k) {
        const Kind kind = static_cast<Kind>(k);
        const int count = 1 << CellCount(kind);
        for (int mask = 0; mask < count; ++mask) {
            bool allowed = (mask != 0) && m_defaultAllow[k];
            if (mask != 0) {
                // 上から順に当てはめ、後の行が勝つ。
                for (const Rule& rule : m_rules) {
                    if (RuleMatches(rule, kind, static_cast<std::uint16_t>(mask))) {
                        allowed = rule.allow;
                    }
                }
            }
            if (kind == Kind::Wall) m_wallAllowed[mask] = allowed;
            else m_floorAllowed[mask] = allowed;
        }
    }
}

bool Catalog::IsAllowed(Kind kind, std::uint16_t mask) const
{
    mask &= AllMask(kind);
    return (kind == Kind::Wall) ? m_wallAllowed[mask] : m_floorAllowed[mask];
}

std::vector<ListEntry> Catalog::GetList(Kind kind) const
{
    std::vector<ListEntry> result;
    for (const RawEntry& raw : m_list) {
        if (raw.kind == kind && IsAllowed(kind, raw.entry.mask)) {
            result.push_back(raw.entry);
        }
    }
    return result;
}

int Catalog::CountAllowed(Kind kind) const
{
    int count = 0;
    const int total = 1 << CellCount(kind);
    for (int mask = 1; mask < total; ++mask) {
        if (IsAllowed(kind, static_cast<std::uint16_t>(mask))) {
            ++count;
        }
    }
    return count;
}

bool Catalog::ParseShape(Kind kind, const std::string& text, std::uint16_t& outMask)
{
    const int columns = Columns(kind);
    const int rows = CellCount(kind) / columns;
    std::uint16_t mask = 0;
    int row = 0;
    int column = 0;
    for (char ch : text) {
        if (ch == ' ') {
            continue;
        }
        if (ch == '/') {
            if (column != columns) return false;
            ++row;
            column = 0;
            continue;
        }
        if (ch != '#' && ch != '.') return false;
        if (row >= rows || column >= columns) return false;
        if (ch == '.') {
            mask |= static_cast<std::uint16_t>(1u << (row * columns + column));
        }
        ++column;
    }
    if (row != rows - 1 || column != columns) {
        return false;
    }
    outMask = mask;
    return true;
}

std::string Catalog::FormatShape(Kind kind, std::uint16_t mask)
{
    const int columns = Columns(kind);
    const int rows = CellCount(kind) / columns;
    std::string text;
    for (int r = 0; r < rows; ++r) {
        if (r > 0) text += '/';
        for (int c = 0; c < columns; ++c) {
            text += IsOpen(mask, r, c, columns) ? '.' : '#';
        }
    }
    return text;
}

std::uint16_t Catalog::Mirror(Kind kind, std::uint16_t mask)
{
    const int columns = Columns(kind);
    const int rows = CellCount(kind) / columns;
    std::uint16_t result = 0;
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < columns; ++c) {
            if (IsOpen(mask, r, c, columns)) {
                result |= static_cast<std::uint16_t>(1u << (r * columns + (columns - 1 - c)));
            }
        }
    }
    return result;
}
}
