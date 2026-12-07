#include "GameObject/Stage/StageScale.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace StageScale
{
namespace
{
// ファイルの数は小数4桁まで(StageObjectsIO の %.4f・配置の6桁)。ファイルの数へ戻す時(snap)は 1/10000 で丸め、
// 掛けたり割ったりした時の小さな誤差(1885.0002 など)を消す。今の倍率へ掛ける時は丸めない。
float Snap(const Factor& f, float value)
{
    if (!f.snap) {
        return value;
    }
    // 掛けて割った誤差は float の数目盛りくらい(2000 なら 0.0002 ほど)。その範囲に入る一番粗い丸め
    // (整数・0.1・0.01・0.001・0.0001 の順)を選ぶ。1935.0002 → 1935、-19.7123 は小数4桁のまま。
    const double v = static_cast<double>(value);
    const double tolerance = std::max(1.0e-6, std::abs(v) * 1.0e-6);
    for (double step : { 1.0, 0.1, 0.01, 0.001, 0.0001 }) {
        const double rounded = std::round(v / step) * step;
        if (std::abs(rounded - v) <= tolerance) {
            return static_cast<float>(rounded);
        }
    }
    return static_cast<float>(std::round(v * 10000.0) / 10000.0);
}
float H(const Factor& f, float value) { return Snap(f, value * f.h); }
float V(const Factor& f, float value) { return Snap(f, value * f.v); }
Vector3 P(const Factor& f, const Vector3& value) { return f.Point(value); }
}

bool Factor::IsIdentity() const
{
    return std::abs(h - 1.0f) < 1.0e-5f && std::abs(v - 1.0f) < 1.0e-5f;
}

Factor Factor::Inverse() const
{
    Factor out;
    out.h = (std::abs(h) > 1.0e-6f) ? 1.0f / h : 1.0f;
    out.v = (std::abs(v) > 1.0e-6f) ? 1.0f / v : 1.0f;
    out.snap = true;   // 割って戻す時は、ファイルの数(小数4桁)へ丸める
    return out;
}

bool Factor::operator==(const Factor& other) const
{
    return std::abs(h - other.h) < 1.0e-5f && std::abs(v - other.v) < 1.0e-5f;
}

Vector3 Factor::Point(const Vector3& p) const
{
    return Vector3(Snap(*this, p.x * h), Snap(*this, p.y * v), Snap(*this, p.z * h));
}

Factor FromGrid(float gridSize, float levelHeight)
{
    Factor f;
    f.h = std::max(1.0f, gridSize) / kAuthoredGrid;
    f.v = std::max(1.0f, levelHeight) / kAuthoredRise;
    return f;
}

void ScalePlacement(BuildingPiecePlacement& p, const Factor& f)
{
    if (f.IsIdentity() && !f.snap) {
        return;
    }
    if (p.isRespawnZone || p.isMarker) {
        // 範囲の箱(復活の範囲など): 全部の向きに掛ける。
        p.position = P(f, p.position);
        p.size = Vector3(H(f, p.size.x), V(f, p.size.y), H(f, p.size.z));
        p.respawnPoint = P(f, p.respawnPoint);
        return;
    }
    switch (p.type) {
    case BuildingType::Wall: {
        // 壁: 幅は横・高さは縦・厚みはそのまま(size.x はいつも壁の幅。向きは yaw で回す)。
        // 真ん中の高さは段の真ん中なので、縦にそのまま掛ける。
        p.position = P(f, p.position);
        p.size = Vector3(H(f, p.size.x), V(f, p.size.y), p.size.z);
        break;
    }
    case BuildingType::Floor: {
        // 床: 上面の高さを段に合わせ、厚みはそのまま(真ん中 = 上面 − 厚みの半分)。
        const float top = p.position.y + p.size.y * 0.5f;
        p.position = Vector3(H(f, p.position.x), Snap(f, V(f, top) - p.size.y * 0.5f), H(f, p.position.z));
        p.size = Vector3(H(f, p.size.x), p.size.y, H(f, p.size.z));
        break;
    }
    case BuildingType::Stairs:
    default:
        // 階段: 真ん中は段の真ん中。幅・奥行きは横、厚みはそのまま。傾きは levelHeight(読み込む側で決める)。
        p.position = P(f, p.position);
        p.size = Vector3(H(f, p.size.x), p.size.y, H(f, p.size.z));
        break;
    }
}

std::string ScaleDoneText(const std::string& done, const Factor& f)
{
    if ((f.IsIdentity() && !f.snap) || done.find("area:") == std::string::npos) {
        return done;
    }
    std::string out;
    std::size_t start = 0;
    while (start <= done.size()) {
        const std::size_t bar = done.find('|', start);
        const std::string part = done.substr(start, (bar == std::string::npos) ? std::string::npos : bar - start);
        std::string scaled = part;
        if (part.rfind("area:", 0) == 0) {
            float a[6] = {};
            // "2790..2500" を %f で続けて読むと "2790." まで数に取られて ".." が合わないので、".." で先に分ける(ParseLessonBox と同じ)。
            const std::string box = part.substr(5);
            const std::size_t dots = box.find("..");
            if (dots != std::string::npos
                && sscanf_s(box.substr(0, dots).c_str(), "%f,%f,%f", &a[0], &a[1], &a[2]) == 3
                && sscanf_s(box.substr(dots + 2).c_str(), "%f,%f,%f", &a[3], &a[4], &a[5]) == 3) {
                const Vector3 lo = f.Point(Vector3(a[0], a[1], a[2]));
                const Vector3 hi = f.Point(Vector3(a[3], a[4], a[5]));
                char buffer[160] = {};
                std::snprintf(buffer, sizeof(buffer), "area:%g,%g,%g..%g,%g,%g", lo.x, lo.y, lo.z, hi.x, hi.y, hi.z);
                scaled = buffer;
            }
        }
        out += scaled;
        if (bar == std::string::npos) {
            break;
        }
        out += '|';
        start = bar + 1;
    }
    return out;
}

void ScaleObjects(StageObjectSet& s, const Factor& f)
{
    if (f.IsIdentity() && !f.snap) {
        return;
    }
    // スタート・ゴール・落ちたらやられる高さ。
    s.spawnPos = P(f, s.spawnPos);
    s.goalPos = P(f, s.goalPos);
    s.goalRadius = H(f, s.goalRadius);
    s.goalPole = V(f, s.goalPole);
    s.fallDeathY = V(f, s.fallDeathY);

    // 動く壁: 位置・レーンの幅と長さ・板の高さと厚み・速さ(閉じる・開く時間を秒で同じにする)・復活地点・罠の範囲。
    for (CrusherDef& c : s.crushers) {
        c.center = P(f, c.center);
        c.lane = H(f, c.lane);
        c.length = H(f, c.length);
        c.height = V(f, c.height);
        c.thickness = H(f, c.thickness);
        c.closeSpeed = H(f, c.closeSpeed);
        c.openSpeed = H(f, c.openSpeed);
        c.respawn = P(f, c.respawn);
        c.triggerMin = P(f, c.triggerMin);
        c.triggerMax = P(f, c.triggerMax);
    }
    // とげ: 範囲・根元とやられる高さ・とげの高さ(縦)・太さと間隔(横)。
    for (SpikeDef& sp : s.spikes) {
        sp.minX = H(f, sp.minX);
        sp.minZ = H(f, sp.minZ);
        sp.maxX = H(f, sp.maxX);
        sp.maxZ = H(f, sp.maxZ);
        sp.baseY = V(f, sp.baseY);
        sp.killY = V(f, sp.killY);
        sp.height = V(f, sp.height);
        sp.radius = H(f, sp.radius);
        sp.spacing = H(f, sp.spacing);
    }
    // 砲台: 位置・弾の速さと飛ぶ距離(横。秒で同じに)。
    for (TurretDef& t : s.turrets) {
        t.pos = P(f, t.pos);
        t.speed = H(f, t.speed);
        t.range = H(f, t.range);
    }
    for (NoBuildDef& nb : s.noBuilds) {
        nb.min = P(f, nb.min);
        nb.max = P(f, nb.max);
    }
    for (GuideDef& g : s.guides) {
        g.pos = P(f, g.pos);
        g.radius = H(f, g.radius);
    }
    // 演出のカメラ: 範囲・注目先・俯瞰の高さ(縦)・離れて見る距離(横)。
    for (CamCueDef& c : s.camCues) {
        c.triggerMin = P(f, c.triggerMin);
        c.triggerMax = P(f, c.triggerMax);
        c.look = P(f, c.look);
        c.height = V(f, c.height);
        c.dist = H(f, c.dist);
    }
    // 目印: 位置・高さ(縦)。大きさの倍率は見た目なのでそのまま。
    for (MarkerDef& m : s.markers) {
        m.pos = P(f, m.pos);
        m.height = V(f, m.height);
    }
    // 文: 出す範囲だけ(画面の位置・文字の大きさ・秒数はそのまま)。
    for (TextUiDef& t : s.texts) {
        t.areaMin = P(f, t.areaMin);
        t.areaMax = P(f, t.areaMax);
    }
    // やることリスト: 範囲と、行の条件の中の area の箱(目印 GHOST はマスの番号なのでそのまま)。
    for (LessonDef& l : s.lessons) {
        l.areaMin = P(f, l.areaMin);
        l.areaMax = P(f, l.areaMax);
        l.blockMin = P(f, l.blockMin);
        l.blockMax = P(f, l.blockMax);
    }
    for (StepDef& st : s.steps) {
        st.done = ScaleDoneText(st.done, f);
        st.start = ScaleDoneText(st.start, f);   // 行を出す条件(start=)の area も同じく(2026-12-07)
    }
}
}
