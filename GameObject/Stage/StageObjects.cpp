// -----------------------------
//  ステージのピース以外の物(スタート・ゴール・ギミック・文・やることリストなど)を <レイアウト名>.objects.txt から読み書きする(Load / Save)。
//  1行1オブジェクトの「キー=値」。動いている状態は GameScene 側で持つ(StageObjects.h)。
// -----------------------------

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Stage/StageObjects.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <set>
#include <sstream>

#pragma endregion

namespace
{

// -----------------------------
//  「キー=値」の並びを分解する。値は "…" で囲めば空白を含められる(\" と \\ でエスケープ)。
// -----------------------------
bool SplitKeyValues(const std::string& rest, std::map<std::string, std::string>& out, std::string& error)
{
    std::size_t i = 0;
    const std::size_t n = rest.size();
    while (i < n) {
        while (i < n && (rest[i] == ' ' || rest[i] == '\t' || rest[i] == '\r')) ++i;
        if (i >= n) break;
        const std::size_t keyStart = i;
        while (i < n && rest[i] != '=' && rest[i] != ' ' && rest[i] != '\t') ++i;
        if (i >= n || rest[i] != '=') {
            error = "missing '=' near: " + rest.substr(keyStart, 20);
            return false;
        }
        const std::string key = rest.substr(keyStart, i - keyStart);
        ++i;   // '='
        std::string value;
        if (i < n && rest[i] == '"') {
            ++i;
            bool closed = false;
            while (i < n) {
                const char c = rest[i];
                // 「\n」は改行の印として2文字のまま持つ(練習の説明の札で改行する。Inspector でも見えて直せるように。2026-12-07)。
                // ほかは次の1文字をそのまま。
                if (c == '\\' && i + 1 < n && rest[i + 1] == 'n') { value += "\\n"; i += 2; continue; }
                if (c == '\\' && i + 1 < n) { value.push_back(rest[i + 1]); i += 2; continue; }
                if (c == '"') { closed = true; ++i; break; }
                value.push_back(c);
                ++i;
            }
            if (!closed) {
                error = "unterminated quote for " + key;
                return false;
            }
        }
        else {
            while (i < n && rest[i] != ' ' && rest[i] != '\t' && rest[i] != '\r') { value.push_back(rest[i]); ++i; }
        }
        out[key] = value;
    }
    return true;
}

bool ToFloat(const std::string& s, float& out)
{
    try {
        std::size_t used = 0;
        out = std::stof(s, &used);
        return used > 0;
    }
    catch (...) {
        return false;
    }
}

bool ToVec3(const std::string& s, Vector3& out)
{
    float v[3] = {};
    std::stringstream ss(s);
    std::string part;
    int count = 0;
    while (std::getline(ss, part, ',') && count < 3) {
        if (!ToFloat(part, v[count])) return false;
        ++count;
    }
    if (count != 3) return false;
    out = Vector3(v[0], v[1], v[2]);
    return true;
}

bool ToVec2(const std::string& s, float& a, float& b)
{
    std::stringstream ss(s);
    std::string p0, p1;
    if (!std::getline(ss, p0, ',') || !std::getline(ss, p1, ',')) return false;
    return ToFloat(p0, a) && ToFloat(p1, b);
}

bool ToColor(const std::string& s, Color& out)
{
    float v[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
    std::stringstream ss(s);
    std::string part;
    int count = 0;
    while (std::getline(ss, part, ',') && count < 4) {
        if (!ToFloat(part, v[count])) return false;
        ++count;
    }
    if (count < 3) return false;
    out = Color(v[0], v[1], v[2], v[3]);
    return true;
}

// "x,y,z..x,y,z"
bool ToBox(const std::string& s, Vector3& lo, Vector3& hi)
{
    const std::size_t dots = s.find("..");
    if (dots == std::string::npos) return false;
    Vector3 a, b;
    if (!ToVec3(s.substr(0, dots), a) || !ToVec3(s.substr(dots + 2), b)) return false;
    lo = Vector3(std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z));
    hi = Vector3(std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z));
    return true;
}

// 数値を短く書く(末尾の0を落とす)。
std::string Num(float v)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.4f", static_cast<double>(v));
    std::string s(buf);
    if (s.find('.') != std::string::npos) {
        while (!s.empty() && s.back() == '0') s.pop_back();
        if (!s.empty() && s.back() == '.') s.pop_back();
    }
    if (s == "-0") s = "0";
    return s;
}

std::string V3(const Vector3& v) { return Num(v.x) + "," + Num(v.y) + "," + Num(v.z); }
std::string Box(const Vector3& lo, const Vector3& hi) { return V3(lo) + ".." + V3(hi); }

std::string Quote(const std::string& s)
{
    std::string out = "\"";
    for (std::size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        // 改行の印「\n」はそのまま書く(読む時に2文字のまま戻る)。
        if (c == '\\' && i + 1 < s.size() && s[i + 1] == 'n') { out += "\\n"; ++i; continue; }
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('"');
    return out;
}

template <typename T>
bool GetF(const std::map<std::string, std::string>& kv, const char* key, T& out)
{
    const auto it = kv.find(key);
    if (it == kv.end()) return true;   // 無ければ既定値のまま
    float v = 0.0f;
    if (!ToFloat(it->second, v)) return false;
    out = static_cast<T>(v);
    return true;
}

bool GetB(const std::map<std::string, std::string>& kv, const char* key, bool& out)
{
    const auto it = kv.find(key);
    if (it == kv.end()) return true;
    out = !(it->second == "0" || it->second == "false");
    return true;
}

bool GetV3(const std::map<std::string, std::string>& kv, const char* key, Vector3& out)
{
    const auto it = kv.find(key);
    if (it == kv.end()) return true;
    return ToVec3(it->second, out);
}

bool GetBox(const std::map<std::string, std::string>& kv, const char* key, Vector3& lo, Vector3& hi)
{
    const auto it = kv.find(key);
    if (it == kv.end()) return true;
    return ToBox(it->second, lo, hi);
}

std::string GetS(const std::map<std::string, std::string>& kv, const char* key, const std::string& fallback = std::string())
{
    const auto it = kv.find(key);
    return (it == kv.end()) ? fallback : it->second;
}

}

// -----------------------------
//  比較(エディタの「変更があるか」判定・保存の往復テストで使う)。
// -----------------------------
namespace
{
bool Eq(const Vector3& a, const Vector3& b) { return a.x == b.x && a.y == b.y && a.z == b.z; }
bool Eq(const Color& a, const Color& b) { return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w; }
bool Eq(const CrusherDef& a, const CrusherDef& b)
{
    return a.name == b.name && a.mode == b.mode && a.axis == b.axis && Eq(a.center, b.center)
        && a.lane == b.lane && a.length == b.length && a.height == b.height && a.thickness == b.thickness
        && a.closeSpeed == b.closeSpeed && a.openSpeed == b.openSpeed && a.closedHold == b.closedHold
        && a.openHold == b.openHold && a.startDelay == b.startDelay && a.kill == b.kill
        && Eq(a.respawn, b.respawn) && Eq(a.triggerMin, b.triggerMin) && Eq(a.triggerMax, b.triggerMax)
        && a.plates == b.plates && a.fromB == b.fromB;
}
bool Eq(const SpikeDef& a, const SpikeDef& b)
{
    return a.name == b.name && a.minX == b.minX && a.minZ == b.minZ && a.maxX == b.maxX && a.maxZ == b.maxZ
        && a.baseY == b.baseY && a.killY == b.killY && a.radius == b.radius && a.height == b.height && a.spacing == b.spacing
        && a.rise == b.rise && a.downHold == b.downHold && a.warn == b.warn && a.riseTime == b.riseTime
        && a.upHold == b.upHold && a.lowerTime == b.lowerTime && a.startDelay == b.startDelay;
}
bool Eq(const TurretDef& a, const TurretDef& b)
{
    return a.name == b.name && Eq(a.pos, b.pos) && a.dir == b.dir && a.interval == b.interval
        && a.startDelay == b.startDelay && a.speed == b.speed && a.range == b.range && a.hits == b.hits;
}
bool Eq(const NoBuildDef& a, const NoBuildDef& b) { return a.name == b.name && Eq(a.min, b.min) && Eq(a.max, b.max); }
bool Eq(const GuideDef& a, const GuideDef& b) { return a.order == b.order && Eq(a.pos, b.pos) && a.radius == b.radius; }
bool Eq(const CamCueDef& a, const CamCueDef& b)
{
    return a.name == b.name && a.startOnSpawn == b.startOnSpawn && Eq(a.triggerMin, b.triggerMin) && Eq(a.triggerMax, b.triggerMax)
        && Eq(a.look, b.look) && a.turn == b.turn && a.hold == b.hold && a.ret == b.ret && a.zoomFov == b.zoomFov
        && a.zoomIn == b.zoomIn && a.lock == b.lock && a.once == b.once
        && a.style == b.style && a.height == b.height && a.dist == b.dist && a.rise == b.rise
        && a.travel == b.travel && a.marker == b.marker && a.crusher == b.crusher && a.skip == b.skip;
}
bool Eq(const MarkerDef& a, const MarkerDef& b)
{
    return a.name == b.name && a.targetGoal == b.targetGoal && Eq(a.pos, b.pos) && Eq(a.color, b.color)
        && a.size == b.size && a.height == b.height && a.bob == b.bob && a.spin == b.spin && a.beam == b.beam
        && a.showAlways == b.showAlways && a.showCue == b.showCue && a.hideNear == b.hideNear;
}
bool Eq(const TextUiDef& a, const TextUiDef& b)
{
    return a.name == b.name && a.text == b.text && a.posX == b.posX && a.posY == b.posY && a.size == b.size
        && a.scale == b.scale && a.rot == b.rot && Eq(a.color, b.color) && a.shadow == b.shadow && a.plate == b.plate
        && Eq(a.areaMin, b.areaMin) && Eq(a.areaMax, b.areaMax) && a.seconds == b.seconds
        && a.fadeIn == b.fadeIn && a.fadeOut == b.fadeOut && a.once == b.once && a.cue == b.cue;
}
bool Eq(const LessonDef& a, const LessonDef& b)
{
    return a.name == b.name && a.title == b.title && Eq(a.areaMin, b.areaMin) && Eq(a.areaMax, b.areaMax) && a.doneText == b.doneText
        && Eq(a.blockMin, b.blockMin) && Eq(a.blockMax, b.blockMax) && a.blockUntil == b.blockUntil && a.blockText == b.blockText;
}
bool Eq(const StepDef& a, const StepDef& b)
{
    return a.lesson == b.lesson && a.order == b.order && a.text == b.text && a.padText == b.padText && a.done == b.done && a.key == b.key
        && a.intro == b.intro && a.padIntro == b.padIntro && a.allow == b.allow
        && std::abs(a.delay - b.delay) < 0.0001f && a.start == b.start && a.setup == b.setup;
}
bool Eq(const GhostDef& a, const GhostDef& b)
{
    return a.name == b.name && a.kind == b.kind && a.gridX == b.gridX && a.gridY == b.gridY && a.gridZ == b.gridZ
        && a.yaw == b.yaw && a.cells == b.cells && a.step == b.step;
}
template <typename T>
bool EqList(const std::vector<T>& a, const std::vector<T>& b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) if (!Eq(a[i], b[i])) return false;
    return true;
}
}

bool StageObjectSet::operator==(const StageObjectSet& o) const
{
    return hasSpawn == o.hasSpawn && Eq(spawnPos, o.spawnPos) && spawnYaw == o.spawnYaw
        && hasGoal == o.hasGoal && Eq(goalPos, o.goalPos) && goalRadius == o.goalRadius
        && goalPole == o.goalPole && goalClothYaw == o.goalClothYaw
        && hasFallDeathY == o.hasFallDeathY && fallDeathY == o.fallDeathY && buildLimit == o.buildLimit
        && EqList(crushers, o.crushers) && EqList(spikes, o.spikes) && EqList(turrets, o.turrets) && EqList(noBuilds, o.noBuilds)
        && EqList(guides, o.guides) && EqList(camCues, o.camCues) && EqList(texts, o.texts)
        && EqList(markers, o.markers) && EqList(lessons, o.lessons) && EqList(steps, o.steps) && EqList(ghosts, o.ghosts);
}

namespace StageObjectsIO
{

std::string ObjectsFileNameFor(const std::string& layoutFileName)
{
    const std::size_t dot = layoutFileName.rfind(".txt");
    if (dot != std::string::npos && dot == layoutFileName.size() - 4) {
        return layoutFileName.substr(0, dot) + ".objects.txt";
    }
    return layoutFileName + ".objects.txt";
}

bool ParseLine(const std::string& lineIn, StageObjectSet& set, std::string& error)
{
    std::string line = lineIn;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    // 先頭の BOM を落とす(ファイル1行目)。
    if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF
        && static_cast<unsigned char>(line[1]) == 0xBB && static_cast<unsigned char>(line[2]) == 0xBF) {
        line = line.substr(3);
    }
    std::size_t start = line.find_first_not_of(" \t");
    if (start == std::string::npos || line[start] == '#') {
        return true;
    }
    const std::size_t typeEnd = line.find_first_of(" \t", start);
    const std::string type = line.substr(start, typeEnd == std::string::npos ? std::string::npos : typeEnd - start);
    std::map<std::string, std::string> kv;
    if (!SplitKeyValues(typeEnd == std::string::npos ? std::string() : line.substr(typeEnd), kv, error)) {
        return false;
    }

    bool ok = true;
    if (type == "SPAWN") {
        set.hasSpawn = true;
        ok = GetV3(kv, "pos", set.spawnPos) && GetF(kv, "yaw", set.spawnYaw);
    }
    else if (type == "GOAL") {
        set.hasGoal = true;
        ok = GetV3(kv, "pos", set.goalPos) && GetF(kv, "radius", set.goalRadius)
            && GetF(kv, "pole", set.goalPole) && GetF(kv, "clothYaw", set.goalClothYaw);
    }
    else if (type == "FALL_DEATH_Y") {
        set.hasFallDeathY = true;
        ok = GetF(kv, "y", set.fallDeathY);
    }
    else if (type == "BUILD_LIMIT") {
        float count = 0.0f;
        ok = GetF(kv, "count", count);
        set.buildLimit = std::max(0, static_cast<int>(count + 0.5f));
    }
    else if (type == "CRUSHER") {
        CrusherDef d;
        d.name = GetS(kv, "name", "Crusher");
        d.mode = (GetS(kv, "mode", "Cycle") == "Trap") ? CrusherMode::Trap : CrusherMode::Cycle;
        d.axis = (GetS(kv, "axis", "X") == "Z") ? CrusherAxis::Z : CrusherAxis::X;
        ok = GetV3(kv, "center", d.center) && GetF(kv, "lane", d.lane) && GetF(kv, "length", d.length)
            && GetF(kv, "height", d.height) && GetF(kv, "thickness", d.thickness)
            && GetF(kv, "closeSpeed", d.closeSpeed) && GetF(kv, "openSpeed", d.openSpeed)
            && GetF(kv, "closedHold", d.closedHold) && GetF(kv, "openHold", d.openHold)
            && GetF(kv, "startDelay", d.startDelay) && GetB(kv, "kill", d.kill)
            && GetV3(kv, "respawn", d.respawn) && GetBox(kv, "trigger", d.triggerMin, d.triggerMax)
            && GetF(kv, "plates", d.plates);
        d.plates = std::clamp(d.plates, 1, 2);
        d.fromB = (GetS(kv, "side", "A") == "B");
        if (ok) set.crushers.push_back(d);
    }
    else if (type == "SPIKES") {
        SpikeDef d;
        d.name = GetS(kv, "name", "Spikes");
        if (kv.count("min")) ok = ok && ToVec2(kv["min"], d.minX, d.minZ);
        if (kv.count("max")) ok = ok && ToVec2(kv["max"], d.maxX, d.maxZ);
        ok = ok && GetF(kv, "baseY", d.baseY) && GetF(kv, "killY", d.killY) && GetF(kv, "radius", d.radius)
            && GetF(kv, "height", d.height) && GetF(kv, "spacing", d.spacing)
            && GetB(kv, "rise", d.rise) && GetF(kv, "downHold", d.downHold) && GetF(kv, "warn", d.warn)
            && GetF(kv, "riseTime", d.riseTime) && GetF(kv, "upHold", d.upHold) && GetF(kv, "lowerTime", d.lowerTime)
            && GetF(kv, "startDelay", d.startDelay);
        if (d.minX > d.maxX) std::swap(d.minX, d.maxX);
        if (d.minZ > d.maxZ) std::swap(d.minZ, d.maxZ);
        if (ok) set.spikes.push_back(d);
    }
    else if (type == "TURRET") {
        TurretDef d;
        d.name = GetS(kv, "name", "Turret");
        const std::string dir = GetS(kv, "dir", "north");
        bool dirOk = false;
        for (int k = 0; k < 6; ++k) {
            if (dir == TurretDirName(static_cast<TurretDir>(k))) { d.dir = static_cast<TurretDir>(k); dirOk = true; }
        }
        ok = dirOk && GetV3(kv, "pos", d.pos) && GetF(kv, "interval", d.interval) && GetF(kv, "startDelay", d.startDelay)
            && GetF(kv, "speed", d.speed) && GetF(kv, "range", d.range) && GetF(kv, "hits", d.hits);
        d.interval = std::max(0.1f, d.interval);
        d.speed = std::max(1.0f, d.speed);
        d.range = std::max(1.0f, d.range);
        d.hits = std::max(1, d.hits);
        if (ok) set.turrets.push_back(d);
    }
    else if (type == "NOBUILD") {
        NoBuildDef d;
        d.name = GetS(kv, "name", "NoBuild");
        ok = GetBox(kv, "box", d.min, d.max);
        if (ok) set.noBuilds.push_back(d);
    }
    else if (type == "GUIDE") {
        GuideDef d;
        ok = GetF(kv, "order", d.order) && GetV3(kv, "pos", d.pos) && GetF(kv, "radius", d.radius);
        if (ok) set.guides.push_back(d);
    }
    else if (type == "CAMCUE") {
        CamCueDef d;
        d.name = GetS(kv, "name", "CameraCue");
        d.startOnSpawn = (GetS(kv, "start", "trigger") == "spawn");
        ok = GetBox(kv, "trigger", d.triggerMin, d.triggerMax) && GetV3(kv, "look", d.look)
            && GetF(kv, "turn", d.turn) && GetF(kv, "hold", d.hold) && GetF(kv, "return", d.ret)
            && GetF(kv, "zoomFov", d.zoomFov) && GetF(kv, "zoomIn", d.zoomIn)
            && GetB(kv, "lock", d.lock) && GetB(kv, "once", d.once)
            && GetF(kv, "height", d.height) && GetF(kv, "dist", d.dist)
            && GetF(kv, "rise", d.rise) && GetF(kv, "travel", d.travel) && GetB(kv, "skip", d.skip);
        const std::string style = GetS(kv, "style", "turn");
        d.style = (style == "flyover") ? CamCueStyle::Flyover
            : (style == "overhead") ? CamCueStyle::Overhead : CamCueStyle::Turn;
        d.marker = GetS(kv, "marker", "");
        d.crusher = GetS(kv, "crusher", "");
        if (ok) set.camCues.push_back(d);
    }
    else if (type == "TEXTUI") {
        TextUiDef d;
        d.name = GetS(kv, "name", "Text");
        d.text = GetS(kv, "text", "");
        // 保存時に改行を \n(バックスラッシュ + n)で書いている。SplitKeyValues は \X を X にするため、
        // 改行は "\x01" の印で受け取る(Quote 参照)。
        std::replace(d.text.begin(), d.text.end(), '\x01', '\n');
        if (kv.count("pos")) ok = ok && ToVec2(kv["pos"], d.posX, d.posY);
        if (kv.count("color")) ok = ok && ToColor(kv["color"], d.color);
        ok = ok && GetF(kv, "size", d.size) && GetF(kv, "scale", d.scale) && GetF(kv, "rot", d.rot)
            && GetB(kv, "shadow", d.shadow) && GetB(kv, "plate", d.plate) && GetBox(kv, "area", d.areaMin, d.areaMax)
            && GetF(kv, "seconds", d.seconds) && GetF(kv, "fadeIn", d.fadeIn) && GetF(kv, "fadeOut", d.fadeOut)
            && GetB(kv, "once", d.once);
        d.cue = GetS(kv, "cue", "");
        if (ok) set.texts.push_back(d);
    }
    else if (type == "MARKER") {
        MarkerDef d;
        d.name = GetS(kv, "name", "Marker");
        d.targetGoal = (GetS(kv, "target", "goal") == "goal");
        if (kv.count("color")) ok = ok && ToColor(kv["color"], d.color);
        ok = ok && GetV3(kv, "pos", d.pos) && GetF(kv, "size", d.size) && GetF(kv, "height", d.height)
            && GetB(kv, "bob", d.bob) && GetB(kv, "spin", d.spin) && GetB(kv, "beam", d.beam);
        // show = always / cue / near を , でつなぐ(書いていなければ cue,near)。
        if (kv.count("show")) {
            const std::string show = "," + kv["show"] + ",";
            d.showAlways = show.find(",always,") != std::string::npos;
            d.showCue = show.find(",cue,") != std::string::npos;
            d.hideNear = show.find(",near,") != std::string::npos;
        }
        if (ok) set.markers.push_back(d);
    }
    // ---- 練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3.1)----
    else if (type == "LESSON") {
        LessonDef d;
        d.name = GetS(kv, "name", "Lesson");
        d.title = GetS(kv, "title", "");
        d.doneText = GetS(kv, "doneText", "");
        d.blockText = GetS(kv, "blockText", "");
        ok = GetBox(kv, "area", d.areaMin, d.areaMax) && GetBox(kv, "block", d.blockMin, d.blockMax)
            && GetF(kv, "blockUntil", d.blockUntil);
        if (ok) set.lessons.push_back(d);
    }
    else if (type == "STEP") {
        StepDef d;
        d.lesson = GetS(kv, "lesson", "");
        d.text = GetS(kv, "text", "");
        d.padText = GetS(kv, "padtext", "");
        d.done = GetS(kv, "done", "");
        d.key = GetS(kv, "key", "");
        d.intro = GetS(kv, "intro", "");
        d.padIntro = GetS(kv, "padintro", "");
        d.allow = GetS(kv, "allow", "");
        d.start = GetS(kv, "start", "");
        d.setup = GetS(kv, "setup", "");
        if (kv.count("delay")) {
            GetF(kv, "delay", d.delay);
            d.delay = std::max(0.0f, d.delay);
        }
        ok = GetF(kv, "order", d.order);
        if (ok) set.steps.push_back(d);
    }
    else if (type == "GHOST") {
        GhostDef d;
        d.name = GetS(kv, "name", "Ghost");
        const std::string kind = GetS(kv, "kind", "wall");
        d.kind = (kind == "floor") ? GhostKind::Floor : (kind == "stairs") ? GhostKind::Stairs
            : (kind == "editwall") ? GhostKind::EditWall : (kind == "editfloor") ? GhostKind::EditFloor : GhostKind::Wall;
        Vector3 grid(0.0f, 0.0f, 0.0f);
        ok = GetV3(kv, "grid", grid) && GetF(kv, "yaw", d.yaw);
        d.gridX = static_cast<int>(std::lround(grid.x));
        d.gridY = static_cast<int>(std::lround(grid.y));
        d.gridZ = static_cast<int>(std::lround(grid.z));
        d.yaw = ((d.yaw % 4) + 4) % 4;
        d.cells = GetS(kv, "cells", "");
        d.step = GetS(kv, "step", "");
        if (ok) set.ghosts.push_back(d);
    }
    else {
        error = "unknown type " + type;
        return false;
    }
    if (!ok) {
        error = "bad value in " + type;
    }
    return ok;
}

bool Load(const std::string& path, StageObjectSet& set, std::vector<std::string>& log)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    set = StageObjectSet();
    std::string line;
    int lineNo = 0;
    while (std::getline(file, line)) {
        ++lineNo;
        std::string error;
        if (!ParseLine(line, set, error)) {
            log.push_back(path + ":" + std::to_string(lineNo) + " skipped (" + error + ")");
        }
    }
    std::stable_sort(set.guides.begin(), set.guides.end(),
        [](const GuideDef& a, const GuideDef& b) { return a.order < b.order; });
    const int renamed = MakeNamesUnique(set);
    if (renamed > 0) {
        log.push_back(path + ": renamed " + std::to_string(renamed) + " duplicated name(s)");
    }
    return true;
}

std::string FormatCrusher(const CrusherDef& d)
{
    std::string s = "CRUSHER name=" + d.name
        + " mode=" + (d.mode == CrusherMode::Trap ? "Trap" : "Cycle")
        + " axis=" + (d.axis == CrusherAxis::Z ? "Z" : "X")
        + " center=" + V3(d.center) + " lane=" + Num(d.lane) + " length=" + Num(d.length)
        + " height=" + Num(d.height) + " thickness=" + Num(d.thickness)
        + " closeSpeed=" + Num(d.closeSpeed) + " openSpeed=" + Num(d.openSpeed)
        + " closedHold=" + Num(d.closedHold) + " openHold=" + Num(d.openHold)
        + " startDelay=" + Num(d.startDelay) + " kill=" + (d.kill ? "1" : "0")
        + " respawn=" + V3(d.respawn);
    // 1枚の時だけ書く(2枚の今までの行は変えない)。
    if (d.plates == 1) {
        s += std::string(" plates=1 side=") + (d.fromB ? "B" : "A");
    }
    if (d.mode == CrusherMode::Trap) {
        s += " trigger=" + Box(d.triggerMin, d.triggerMax);
    }
    return s;
}

std::string FormatSpike(const SpikeDef& d)
{
    return "SPIKES name=" + d.name + " min=" + Num(d.minX) + "," + Num(d.minZ)
        + " max=" + Num(d.maxX) + "," + Num(d.maxZ) + " baseY=" + Num(d.baseY) + " killY=" + Num(d.killY)
        + " radius=" + Num(d.radius) + " height=" + Num(d.height) + " spacing=" + Num(d.spacing)
        + (d.rise ? " rise=1 downHold=" + Num(d.downHold) + " warn=" + Num(d.warn) + " riseTime=" + Num(d.riseTime)
            + " upHold=" + Num(d.upHold) + " lowerTime=" + Num(d.lowerTime) + " startDelay=" + Num(d.startDelay)
            : std::string());
}

const char* TurretDirName(TurretDir dir)
{
    switch (dir) {
    case TurretDir::North: return "north";
    case TurretDir::South: return "south";
    case TurretDir::East:  return "east";
    case TurretDir::West:  return "west";
    case TurretDir::Up:    return "up";
    case TurretDir::Down:  return "down";
    }
    return "north";
}

Vector3 TurretDirVector(TurretDir dir)
{
    switch (dir) {
    case TurretDir::North: return Vector3(0.0f, 0.0f, 1.0f);
    case TurretDir::South: return Vector3(0.0f, 0.0f, -1.0f);
    case TurretDir::East:  return Vector3(1.0f, 0.0f, 0.0f);
    case TurretDir::West:  return Vector3(-1.0f, 0.0f, 0.0f);
    case TurretDir::Up:    return Vector3(0.0f, 1.0f, 0.0f);
    case TurretDir::Down:  return Vector3(0.0f, -1.0f, 0.0f);
    }
    return Vector3(0.0f, 0.0f, 1.0f);
}

std::string FormatTurret(const TurretDef& d)
{
    return "TURRET name=" + d.name + " pos=" + V3(d.pos) + " dir=" + TurretDirName(d.dir)
        + " interval=" + Num(d.interval) + " startDelay=" + Num(d.startDelay) + " speed=" + Num(d.speed)
        + " range=" + Num(d.range) + " hits=" + std::to_string(d.hits);
}

std::string FormatNoBuild(const NoBuildDef& d)
{
    return "NOBUILD name=" + d.name + " box=" + Box(d.min, d.max);
}

std::string FormatGuide(const GuideDef& d)
{
    return "GUIDE order=" + std::to_string(d.order) + " pos=" + V3(d.pos) + " radius=" + Num(d.radius);
}

std::string FormatCamCue(const CamCueDef& d)
{
    std::string s = "CAMCUE name=" + d.name + " start=" + (d.startOnSpawn ? "spawn" : "trigger");
    if (!d.startOnSpawn) {
        s += " trigger=" + Box(d.triggerMin, d.triggerMax);
    }
    s += " look=" + V3(d.look) + " turn=" + Num(d.turn) + " hold=" + Num(d.hold) + " return=" + Num(d.ret)
        + " zoomFov=" + Num(d.zoomFov) + " zoomIn=" + Num(d.zoomIn)
        + " lock=" + (d.lock ? "1" : "0") + " once=" + (d.once ? "1" : "0");
    // 演出カメラのキーは Turn 以外の時だけ書く(今までの行は変えない)。
    if (d.style != CamCueStyle::Turn) {
        s += std::string(" style=") + (d.style == CamCueStyle::Flyover ? "flyover" : "overhead")
            + " height=" + Num(d.height) + " dist=" + Num(d.dist) + " rise=" + Num(d.rise) + " travel=" + Num(d.travel);
    }
    if (!d.marker.empty()) {
        s += " marker=" + d.marker;
    }
    if (!d.crusher.empty()) {
        s += " crusher=" + d.crusher;
    }
    if (!d.skip) {
        s += " skip=0";
    }
    return s;
}

std::string FormatMarker(const MarkerDef& d)
{
    std::string show;
    const auto add = [&show](bool on, const char* key) { if (on) { show += (show.empty() ? "" : ","); show += key; } };
    add(d.showCue, "cue");
    add(d.showAlways, "always");
    add(d.hideNear, "near");
    if (show.empty()) show = "none";
    return "MARKER name=" + d.name + " target=" + (d.targetGoal ? "goal" : "pos") + " pos=" + V3(d.pos)
        + " kind=arrow color=" + Num(d.color.x) + "," + Num(d.color.y) + "," + Num(d.color.z) + "," + Num(d.color.w)
        + " size=" + Num(d.size) + " height=" + Num(d.height)
        + " bob=" + (d.bob ? "1" : "0") + " spin=" + (d.spin ? "1" : "0") + " beam=" + (d.beam ? "1" : "0")
        + " show=" + show;
}

const char* GhostKindName(GhostKind kind)
{
    switch (kind) {
    case GhostKind::Floor:     return "floor";
    case GhostKind::Stairs:    return "stairs";
    case GhostKind::EditWall:  return "editwall";
    case GhostKind::EditFloor: return "editfloor";
    case GhostKind::Wall:
    default:                   return "wall";
    }
}

std::string FormatLesson(const LessonDef& d)
{
    return "LESSON name=" + d.name + " title=" + Quote(d.title) + " area=" + Box(d.areaMin, d.areaMax)
        + " doneText=" + Quote(d.doneText)
        + ((d.blockMax - d.blockMin).LengthSquared() > 0.0f ? " block=" + Box(d.blockMin, d.blockMax) + " blockUntil=" + std::to_string(d.blockUntil) : std::string())
        + (d.blockText.empty() ? std::string() : " blockText=" + Quote(d.blockText));
}

std::string FormatStep(const StepDef& d)
{
    return "STEP lesson=" + d.lesson + " order=" + std::to_string(d.order) + " text=" + Quote(d.text)
        + (d.padText.empty() ? std::string() : " padtext=" + Quote(d.padText)) + " done=" + Quote(d.done) + (d.key.empty() ? std::string() : " key=" + d.key)
        + (d.intro.empty() ? std::string() : " intro=" + Quote(d.intro))
        + (d.padIntro.empty() ? std::string() : " padintro=" + Quote(d.padIntro))
        + (d.allow.empty() ? std::string() : " allow=" + d.allow)
        + (d.delay > 0.0f ? " delay=" + Num(d.delay) : std::string())
        + (d.start.empty() ? std::string() : " start=" + Quote(d.start))
        + (d.setup.empty() ? std::string() : " setup=" + d.setup);
}

std::string FormatGhost(const GhostDef& d)
{
    std::string s = std::string("GHOST name=") + d.name + " kind=" + GhostKindName(d.kind)
        + " grid=" + std::to_string(d.gridX) + "," + std::to_string(d.gridY) + "," + std::to_string(d.gridZ)
        + " yaw=" + std::to_string(d.yaw);
    if (!d.cells.empty()) s += " cells=" + d.cells;
    if (!d.step.empty()) s += " step=" + d.step;
    return s;
}

std::string FormatText(const TextUiDef& d)
{
    // 改行は \x01 の印にして書く(読み込み側で戻す)。
    std::string text = d.text;
    std::replace(text.begin(), text.end(), '\n', '\x01');
    return "TEXTUI name=" + d.name + " text=" + Quote(text)
        + " pos=" + Num(d.posX) + "," + Num(d.posY) + " size=" + Num(d.size) + " scale=" + Num(d.scale)
        + " rot=" + Num(d.rot) + " color=" + Num(d.color.x) + "," + Num(d.color.y) + "," + Num(d.color.z) + "," + Num(d.color.w)
        + " shadow=" + (d.shadow ? "1" : "0") + " plate=" + (d.plate ? "1" : "0") + " area=" + Box(d.areaMin, d.areaMax)
        + " seconds=" + Num(d.seconds) + " fadeIn=" + Num(d.fadeIn) + " fadeOut=" + Num(d.fadeOut)
        + " once=" + (d.once ? "1" : "0")
        + (d.cue.empty() ? std::string() : " cue=" + d.cue);
}

std::vector<std::string> FormatLines(const StageObjectSet& set)
{
    std::vector<std::string> lines;
    if (set.hasSpawn) {
        lines.push_back("SPAWN pos=" + V3(set.spawnPos) + " yaw=" + Num(set.spawnYaw));
    }
    if (set.hasGoal) {
        lines.push_back("GOAL pos=" + V3(set.goalPos) + " radius=" + Num(set.goalRadius)
            + " pole=" + Num(set.goalPole) + " clothYaw=" + Num(set.goalClothYaw));
    }
    if (set.hasFallDeathY) {
        lines.push_back("FALL_DEATH_Y y=" + Num(set.fallDeathY));
    }
    if (set.buildLimit > 0) {
        lines.push_back("BUILD_LIMIT count=" + std::to_string(set.buildLimit));
    }
    for (const auto& d : set.crushers) lines.push_back(FormatCrusher(d));
    for (const auto& d : set.spikes) lines.push_back(FormatSpike(d));
    for (const auto& d : set.turrets) lines.push_back(FormatTurret(d));
    for (const auto& d : set.noBuilds) lines.push_back(FormatNoBuild(d));
    for (const auto& d : set.guides) lines.push_back(FormatGuide(d));
    for (const auto& d : set.camCues) lines.push_back(FormatCamCue(d));
    for (const auto& d : set.texts) lines.push_back(FormatText(d));
    for (const auto& d : set.markers) lines.push_back(FormatMarker(d));
    for (const auto& d : set.lessons) lines.push_back(FormatLesson(d));
    for (const auto& d : set.steps) lines.push_back(FormatStep(d));
    for (const auto& d : set.ghosts) lines.push_back(FormatGhost(d));
    return lines;
}

bool Save(const std::string& path, const StageObjectSet& set)
{
    std::ofstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    file << "# TPSBuildAction stage objects v1\n";
    for (const std::string& line : FormatLines(set)) {
        file << line << '\n';
    }
    return static_cast<bool>(file);
}

namespace
{
const char* U8s(const char8_t* s) { return reinterpret_cast<const char*>(s); }

// 1行を「種類」と key=value の並びに分ける(値の "…" は空白を含んでよい)。
struct ObjLine
{
    std::string kind;
    std::vector<std::pair<std::string, std::string>> values;
    std::string Get(const std::string& key) const
    {
        for (const auto& kv : values) if (kv.first == key) return kv.second;
        return std::string();
    }
};

ObjLine SplitObjLine(const std::string& line)
{
    ObjLine out;
    std::size_t i = 0;
    const std::size_t n = line.size();
    const auto skipSpace = [&]() { while (i < n && line[i] == ' ') ++i; };
    skipSpace();
    while (i < n && line[i] != ' ') out.kind += line[i++];
    while (true) {
        skipSpace();
        if (i >= n) break;
        std::string key;
        while (i < n && line[i] != '=' && line[i] != ' ') key += line[i++];
        std::string value;
        if (i < n && line[i] == '=') {
            ++i;
            bool quoted = false;
            while (i < n && (quoted || line[i] != ' ')) {
                if (line[i] == '"') quoted = !quoted;
                value += line[i++];
            }
        }
        out.values.emplace_back(key, value);
    }
    return out;
}

// オブジェクトを見分ける名前(Hierarchy と同じ書き方)。
std::string ObjDisplayName(const ObjLine& l)
{
    if (l.kind == "CRUSHER") return l.Get("name") + U8s(u8" (動く壁)");
    if (l.kind == "SPIKES")  return l.Get("name") + (l.Get("rise") == "1" ? U8s(u8" (上がるとげ)") : U8s(u8" (とげ)"));
    if (l.kind == "TURRET")  return l.Get("name") + U8s(u8" (砲台)");
    if (l.kind == "NOBUILD") return l.Get("name") + U8s(u8" (建築禁止)");
    if (l.kind == "GUIDE")   return "G" + l.Get("order") + U8s(u8" (矢印の中継地点)");
    if (l.kind == "CAMCUE")  return l.Get("name") + U8s(u8" (カメラ演出)");
    if (l.kind == "TEXTUI")  return l.Get("name") + U8s(u8" (テキスト)");
    if (l.kind == "MARKER")  return l.Get("name") + U8s(u8" (目印)");
    if (l.kind == "LESSON")  return l.Get("name") + U8s(u8" (やることリスト)");
    if (l.kind == "STEP")    return l.Get("lesson") + " > " + l.Get("order") + U8s(u8". (やることの行)");
    if (l.kind == "GHOST")   return l.Get("name") + U8s(u8" (練習の目印)");
    if (l.kind == "SPAWN")   return U8s(u8"PlayerSpawn (スタート)");
    if (l.kind == "GOAL")    return U8s(u8"Goal (ゴール)");
    if (l.kind == "FALL_DEATH_Y") return U8s(u8"落下でやられる高さ");
    return l.kind;
}

// 前と後を結び付ける鍵(種類＋名前)。
std::string ObjKey(const ObjLine& l)
{
    if (l.kind == "GUIDE") return l.kind + "#" + l.Get("order");
    if (l.kind == "STEP") return l.kind + "#" + l.Get("lesson") + "#" + l.Get("order");
    if (l.kind == "SPAWN" || l.kind == "GOAL" || l.kind == "FALL_DEATH_Y" || l.kind == "BUILD_LIMIT") return l.kind;
    return l.kind + "#" + l.Get("name");
}

// 長い値(テキストなど)は窓からはみ出さないように切る。
std::string ShortValue(const std::string& v)
{
    if (v.empty()) return U8s(u8"(なし)");
    constexpr std::size_t kMax = 40;
    if (v.size() <= kMax) return v;
    std::size_t cut = kMax;
    while (cut > 0 && (static_cast<unsigned char>(v[cut]) & 0xC0) == 0x80) --cut;   // UTF-8 の途中で切らない
    return v.substr(0, cut) + "...";
}
}

std::vector<std::string> DescribeChanges(const StageObjectSet& before, const StageObjectSet& after)
{
    std::vector<std::string> out;

    // 建築の上限は Inspector の StageManager の欄(0 は「なし」)。
    if (before.buildLimit != after.buildLimit) {
        const auto limitText = [](int v) { return v > 0 ? std::to_string(v) : std::string(U8s(u8"なし")); };
        out.push_back(std::string(U8s(u8"StageManager > 建築の上限 > 建てられる数: ")) + limitText(before.buildLimit) + " -> " + limitText(after.buildLimit));
    }

    std::vector<ObjLine> beforeLines;
    for (const std::string& s : FormatLines(before)) {
        ObjLine l = SplitObjLine(s);
        if (l.kind != "BUILD_LIMIT") beforeLines.push_back(std::move(l));
    }
    std::vector<ObjLine> afterLines;
    for (const std::string& s : FormatLines(after)) {
        ObjLine l = SplitObjLine(s);
        if (l.kind != "BUILD_LIMIT") afterLines.push_back(std::move(l));
    }
    const auto findByKey = [](const std::vector<ObjLine>& list, const std::string& key) -> const ObjLine* {
        for (const ObjLine& l : list) if (ObjKey(l) == key) return &l;
        return nullptr;
    };

    for (const ObjLine& a : afterLines) {
        const ObjLine* b = findByKey(beforeLines, ObjKey(a));
        if (!b) {
            out.push_back(std::string(U8s(u8"追加: ")) + ObjDisplayName(a));
            continue;
        }
        // 変わった値だけを「名前 > キー: 前 -> 後」で出す。
        for (const auto& kv : a.values) {
            const std::string old = b->Get(kv.first);
            if (old != kv.second) {
                out.push_back(ObjDisplayName(a) + " > " + kv.first + ": " + ShortValue(old) + " -> " + ShortValue(kv.second));
            }
        }
        for (const auto& kv : b->values) {
            if (a.Get(kv.first).empty() && !kv.second.empty()
                && std::none_of(a.values.begin(), a.values.end(), [&](const auto& x) { return x.first == kv.first; })) {
                out.push_back(ObjDisplayName(a) + " > " + kv.first + ": " + ShortValue(kv.second) + " -> " + ShortValue(std::string()));
            }
        }
    }
    for (const ObjLine& b : beforeLines) {
        if (!findByKey(afterLines, ObjKey(b))) {
            out.push_back(std::string(U8s(u8"削除: ")) + ObjDisplayName(b));
        }
    }
    return out;
}

namespace
{
template <typename T>
int Uniq(std::vector<T>& list)
{
    int changed = 0;
    std::set<std::string> used;
    for (auto& d : list) {
        if (d.name.empty()) d.name = "Object";
        std::string candidate = d.name;
        int suffix = 2;
        while (used.count(candidate)) {
            candidate = d.name + "_" + std::to_string(suffix++);
        }
        if (candidate != d.name) { d.name = candidate; ++changed; }
        used.insert(candidate);
    }
    return changed;
}
}

int MakeNamesUnique(StageObjectSet& set)
{
    return Uniq(set.crushers) + Uniq(set.spikes) + Uniq(set.turrets) + Uniq(set.noBuilds) + Uniq(set.camCues) + Uniq(set.texts)
        + Uniq(set.markers) + Uniq(set.lessons) + Uniq(set.ghosts);
}

std::size_t Utf8Length(const std::string& text)
{
    std::size_t count = 0;
    for (unsigned char c : text) {
        if ((c & 0xC0) != 0x80) ++count;
    }
    return count;
}

}
