// -----------------------------
//  StageEditer のうち、ステージオブジェクト(迫る壁・とげ・建築禁止・矢印の中継地点・
//  カメラ演出・テキストUI)を扱う部分。Palette / Hierarchy / Inspector / SceneView の
//  移動ハンドル / GameView(Pause 中)のテキストギズモ / Apply / スクリプト。
//  仕様: docs/チュートリアルステージ_実装仕様書.md §5
// -----------------------------
#include "scene/StageEditor/StageEditorController.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Building/EditPatterns.h"
#include "GameObject/Core/GameObject.h"
#include "scene/GameScene/GameScene.h"
#include "system/C3DShape.h"
#include "system/Camera/TPSCamera.h"
#include "system/imgui/imgui.h"

namespace
{
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

constexpr float kPi = 3.14159265358979f;
constexpr float kObjHandlePixels = 11.0f;

// 種類ごとの表示色(SceneView の枠・ハンドル)。
Color KindColor(int kind, bool selected)
{
    Color c;
    switch (kind) {
    case 1: c = Color(1.00f, 0.55f, 0.15f, 1.0f); break;   // 迫る壁 = 橙
    case 3: c = Color(0.80f, 0.20f, 0.20f, 1.0f); break;   // とげ = 暗赤
    case 4: c = Color(0.75f, 0.75f, 0.78f, 1.0f); break;   // 建築禁止 = 灰
    case 5: c = Color(0.30f, 0.60f, 1.00f, 1.0f); break;   // 矢印の中継地点 = 青
    case 6: c = Color(0.75f, 0.45f, 1.00f, 1.0f); break;   // カメラ演出 = 紫
    case 7: c = Color(1.00f, 0.45f, 0.80f, 1.0f); break;   // テキストUI = 桃
    case 8: c = Color(1.00f, 0.86f, 0.20f, 1.0f); break;   // 目印 = 金
    case 9:
    case 10: c = Color(0.35f, 0.95f, 0.55f, 1.0f); break;  // やることリスト・その行 = 緑
    case 11: c = Color(1.00f, 0.95f, 0.30f, 1.0f); break;  // 練習の目印 = 黄
    default: c = Color(1.0f, 1.0f, 1.0f, 1.0f); break;
    }
    if (!selected) {
        c = Color(c.x * 0.75f, c.y * 0.75f, c.z * 0.75f, 0.85f);
    }
    return c;
}

void DrawLine3D(const Vector3& a, const Vector3& b, const Color& color, float width)
{
    Segment seg(a, b);
    seg.SetWidth(width);
    seg.Draw(Matrix4x4::Identity, color);
}

void DrawWireBox3D(const Vector3& lo, const Vector3& hi, const Color& color, float width)
{
    const Vector3 c[8] = {
        { lo.x, lo.y, lo.z }, { hi.x, lo.y, lo.z }, { hi.x, lo.y, hi.z }, { lo.x, lo.y, hi.z },
        { lo.x, hi.y, lo.z }, { hi.x, hi.y, lo.z }, { hi.x, hi.y, hi.z }, { lo.x, hi.y, hi.z },
    };
    constexpr int e[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
    for (const auto& k : e) {
        DrawLine3D(c[k[0]], c[k[1]], color, width);
    }
}

void DrawCircle3D(const Vector3& center, float radius, const Color& color, float width)
{
    constexpr int kSegments = 20;
    for (int i = 0; i < kSegments; ++i) {
        const float a0 = 2.0f * kPi * static_cast<float>(i) / kSegments;
        const float a1 = 2.0f * kPi * static_cast<float>(i + 1) / kSegments;
        DrawLine3D(center + Vector3(std::cos(a0) * radius, 0.0f, std::sin(a0) * radius),
                   center + Vector3(std::cos(a1) * radius, 0.0f, std::sin(a1) * radius), color, width);
    }
}

// 迫る壁の板が動く範囲(開いた位置の外側の面 〜 中心)。
void CrusherBounds(const CrusherDef& d, Vector3& lo, Vector3& hi)
{
    const bool axisX = (d.axis == CrusherAxis::X);
    const float halfA = d.lane * 0.5f + d.thickness;
    const float halfL = d.length * 0.5f;
    const float y0 = d.center.y + 1.0f;
    const float y1 = y0 + d.height;
    if (axisX) {
        lo = Vector3(d.center.x - halfA, y0, d.center.z - halfL);
        hi = Vector3(d.center.x + halfA, y1, d.center.z + halfL);
    }
    else {
        lo = Vector3(d.center.x - halfL, y0, d.center.z - halfA);
        hi = Vector3(d.center.x + halfL, y1, d.center.z + halfA);
    }
}

bool InsideBoxXZ(const Vector3& p, const Vector3& lo, const Vector3& hi, float margin)
{
    return p.x > lo.x - margin && p.x < hi.x + margin && p.z > lo.z - margin && p.z < hi.z + margin
        && p.y > lo.y - margin && p.y < hi.y + margin;
}

int KindIndex(int kind) { return kind; }

// やることリストの名前を変えた時、そのリストを指している行・目印も付け替える。
void RenameLessonRefs(StageObjectSet& s, const std::string& from, const std::string& to)
{
    if (from == to) return;
    for (StepDef& step : s.steps) {
        if (step.lesson == from) step.lesson = to;
    }
    for (GhostDef& ghost : s.ghosts) {
        if (ghost.step.rfind(from + ":", 0) == 0) ghost.step = to + ghost.step.substr(from.size());
    }
}

// 目印の名前を変えた時、行の条件の「ghost:名前」も付け替える。
void RenameGhostRefs(StageObjectSet& s, const std::string& from, const std::string& to)
{
    if (from == to) return;
    for (StepDef& step : s.steps) {
        std::string out;
        std::stringstream parts(step.done);
        std::string part;
        bool first = true;
        while (std::getline(parts, part, '|')) {
            if (part == "ghost:" + from) part = "ghost:" + to;
            if (part == "open:" + from) part = "open:" + to;
            out += (first ? "" : "|") + part;
            first = false;
        }
        step.done = out;
    }
}

// 行の表示名("リスト名:行の番号")。目印の step= と同じ書き方。
std::string StepKey(const StepDef& step)
{
    return step.lesson + ":" + std::to_string(step.order);
}
}

// =============================================================
//  選択
// =============================================================

void StageEditorController::SelectObject(ObjKind kind, int index)
{
    if (kind == ObjKind::RisingSpikes) {
        kind = ObjKind::Spikes;
    }
    if (kind == ObjKind::CrusherTrap) {
        kind = ObjKind::Crusher;
    }
    m_objKind = kind;
    m_objIndex = index;
    m_selected = nullptr;
    m_playerSelected = false;
    m_stageManagerSelected = false;
    m_selectedGroupId = 0;
    m_prevSelectedPiece = nullptr;
    m_prevPlayerSelected = false;
    m_prevStageManagerSelected = false;
    m_prevSelectedGroupId = 0;
    m_owner.m_textUiGizmoSelected = (kind == ObjKind::Text) ? index : -1;
}

void StageEditorController::ClearObjectSelection()
{
    m_objKind = ObjKind::None;
    m_objIndex = -1;
    m_objDragActive = false;
    m_textDrag.active = false;
    m_owner.m_textUiGizmoSelected = -1;
}

void StageEditorController::SyncObjectSelection()
{
    // ピース / Player / StageManager / グループのどれかが新しく選ばれたら、オブジェクト選択を外す。
    const bool otherChanged = (m_selected != m_prevSelectedPiece && m_selected != nullptr)
        || (m_playerSelected && !m_prevPlayerSelected)
        || (m_stageManagerSelected && !m_prevStageManagerSelected)
        || (m_selectedGroupId != 0 && m_selectedGroupId != m_prevSelectedGroupId);
    if (otherChanged && IsObjectSelected()) {
        ClearObjectSelection();
    }
    m_prevSelectedPiece = m_selected;
    m_prevPlayerSelected = m_playerSelected;
    m_prevStageManagerSelected = m_stageManagerSelected;
    m_prevSelectedGroupId = m_selectedGroupId;

    // 数が変わって範囲外になった選択は外す。
    const StageObjectSet& s = m_owner.m_stageObjects;
    std::size_t count = 0;
    switch (m_objKind) {
    case ObjKind::Crusher: count = s.crushers.size(); break;
    case ObjKind::Spikes: count = s.spikes.size(); break;
    case ObjKind::Turret: count = s.turrets.size(); break;
    case ObjKind::NoBuild: count = s.noBuilds.size(); break;
    case ObjKind::Guide: count = s.guides.size(); break;
    case ObjKind::CamCue: count = s.camCues.size(); break;
    case ObjKind::Text: count = s.texts.size(); break;
    case ObjKind::Marker: count = s.markers.size(); break;
    case ObjKind::Lesson: count = s.lessons.size(); break;
    case ObjKind::Step: count = s.steps.size(); break;
    case ObjKind::Ghost: count = s.ghosts.size(); break;
    default: break;
    }
    if (IsObjectSelected() && m_objIndex >= static_cast<int>(count)) {
        ClearObjectSelection();
    }
    m_owner.m_textUiGizmoSelected = (m_objKind == ObjKind::Text) ? m_objIndex : -1;
}

std::string StageEditorController::ObjectDisplayName(ObjKind kind, int index) const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    switch (kind) {
    case ObjKind::Crusher:  return (index >= 0 && index < static_cast<int>(s.crushers.size())) ? s.crushers[index].name : "?";
    case ObjKind::Spikes:   return (index >= 0 && index < static_cast<int>(s.spikes.size())) ? s.spikes[index].name : "?";
    case ObjKind::Turret:   return (index >= 0 && index < static_cast<int>(s.turrets.size())) ? s.turrets[index].name : "?";
    case ObjKind::NoBuild:  return (index >= 0 && index < static_cast<int>(s.noBuilds.size())) ? s.noBuilds[index].name : "?";
    case ObjKind::Guide:    return (index >= 0 && index < static_cast<int>(s.guides.size())) ? ("G" + std::to_string(s.guides[index].order)) : "?";
    case ObjKind::CamCue:   return (index >= 0 && index < static_cast<int>(s.camCues.size())) ? s.camCues[index].name : "?";
    case ObjKind::Text:     return (index >= 0 && index < static_cast<int>(s.texts.size())) ? s.texts[index].name : "?";
    case ObjKind::Marker:   return (index >= 0 && index < static_cast<int>(s.markers.size())) ? s.markers[index].name : "?";
    case ObjKind::Lesson:   return (index >= 0 && index < static_cast<int>(s.lessons.size())) ? s.lessons[index].name : "?";
    case ObjKind::Step:     return (index >= 0 && index < static_cast<int>(s.steps.size())) ? StepKey(s.steps[index]) : "?";
    case ObjKind::Ghost:    return (index >= 0 && index < static_cast<int>(s.ghosts.size())) ? s.ghosts[index].name : "?";
    default: return "";
    }
}

// 目印の足元(ゴールに付いていく目印はゴールの位置)。
static Vector3 MarkerBase(const GameScene& owner, const MarkerDef& d)
{
    return d.targetGoal ? owner.GetEditorGoalPosition() : d.pos;
}

// =============================================================
//  移動の基準点
// =============================================================

bool StageEditorController::GetObjectAnchor(ObjKind kind, int index, Vector3& out) const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    const auto boxBottom = [](const Vector3& lo, const Vector3& hi) {
        return Vector3((lo.x + hi.x) * 0.5f, lo.y, (lo.z + hi.z) * 0.5f);
    };
    switch (kind) {
    case ObjKind::Crusher:
        if (index < 0 || index >= static_cast<int>(s.crushers.size())) return false;
        out = s.crushers[index].center;
        return true;
    case ObjKind::Turret:
        if (index < 0 || index >= static_cast<int>(s.turrets.size())) return false;
        out = s.turrets[index].pos;
        return true;
    case ObjKind::Spikes:
        if (index < 0 || index >= static_cast<int>(s.spikes.size())) return false;
        out = Vector3((s.spikes[index].minX + s.spikes[index].maxX) * 0.5f, s.spikes[index].baseY,
                      (s.spikes[index].minZ + s.spikes[index].maxZ) * 0.5f);
        return true;
    case ObjKind::NoBuild:
        if (index < 0 || index >= static_cast<int>(s.noBuilds.size())) return false;
        out = boxBottom(s.noBuilds[index].min, s.noBuilds[index].max);
        return true;
    case ObjKind::Guide:
        if (index < 0 || index >= static_cast<int>(s.guides.size())) return false;
        out = s.guides[index].pos;
        return true;
    case ObjKind::CamCue:
        if (index < 0 || index >= static_cast<int>(s.camCues.size())) return false;
        out = s.camCues[index].startOnSpawn ? s.camCues[index].look
            : boxBottom(s.camCues[index].triggerMin, s.camCues[index].triggerMax);
        return true;
    case ObjKind::Text:
        if (index < 0 || index >= static_cast<int>(s.texts.size())) return false;
        out = boxBottom(s.texts[index].areaMin, s.texts[index].areaMax);
        return true;
    case ObjKind::Marker:
        if (index < 0 || index >= static_cast<int>(s.markers.size())) return false;
        out = MarkerBase(m_owner, s.markers[index]);
        return true;
    case ObjKind::Lesson:
        if (index < 0 || index >= static_cast<int>(s.lessons.size())) return false;
        out = boxBottom(s.lessons[index].areaMin, s.lessons[index].areaMax);
        return true;
    case ObjKind::Ghost:
        if (index < 0 || index >= static_cast<int>(s.ghosts.size())) return false;
        out = m_owner.MakeLessonGhostPlacement(s.ghosts[index]).position;
        return true;
    default:
        // 行(Step)は場所を持たない(Hierarchy / Inspector で選ぶ)。
        return false;
    }
}

// F フォーカス用: ギミックの範囲の箱の中心と、画面に収めたい大きさ(半径)。
bool StageEditorController::GetObjectFocusBounds(ObjKind kind, int index, Vector3& center, float& radius) const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    Vector3 lo, hi;
    switch (kind) {
    case ObjKind::Crusher:
        if (index < 0 || index >= static_cast<int>(s.crushers.size())) return false;
        CrusherBounds(s.crushers[index], lo, hi);
        break;
    case ObjKind::Spikes: {
        if (index < 0 || index >= static_cast<int>(s.spikes.size())) return false;
        const SpikeDef& p = s.spikes[index];
        lo = Vector3(p.minX, p.baseY, p.minZ);
        hi = Vector3(p.maxX, p.baseY + p.height, p.maxZ);
        break;
    }
    case ObjKind::Turret: {
        if (index < 0 || index >= static_cast<int>(s.turrets.size())) return false;
        const Vector3 half(90.0f, 90.0f, 90.0f);
        lo = s.turrets[index].pos - half;
        hi = s.turrets[index].pos + half;
        break;
    }
    case ObjKind::NoBuild:
        if (index < 0 || index >= static_cast<int>(s.noBuilds.size())) return false;
        lo = s.noBuilds[index].min;
        hi = s.noBuilds[index].max;
        break;
    case ObjKind::Guide:
        if (index < 0 || index >= static_cast<int>(s.guides.size())) return false;
        lo = hi = s.guides[index].pos;
        break;
    case ObjKind::CamCue:
        if (index < 0 || index >= static_cast<int>(s.camCues.size())) return false;
        if (s.camCues[index].startOnSpawn) {
            lo = hi = s.camCues[index].look;
        }
        else {
            lo = s.camCues[index].triggerMin;
            hi = s.camCues[index].triggerMax;
        }
        break;
    case ObjKind::Text:
        if (index < 0 || index >= static_cast<int>(s.texts.size())) return false;
        lo = s.texts[index].areaMin;
        hi = s.texts[index].areaMax;
        break;
    case ObjKind::Marker:
        if (index < 0 || index >= static_cast<int>(s.markers.size())) return false;
        lo = MarkerBase(m_owner, s.markers[index]);
        hi = lo + Vector3(0.0f, s.markers[index].height, 0.0f);
        break;
    case ObjKind::Lesson:
        if (index < 0 || index >= static_cast<int>(s.lessons.size())) return false;
        lo = s.lessons[index].areaMin;
        hi = s.lessons[index].areaMax;
        break;
    case ObjKind::Step: {
        // 行はそのリストの範囲を見せる。
        if (index < 0 || index >= static_cast<int>(s.steps.size())) return false;
        const auto it = std::find_if(s.lessons.begin(), s.lessons.end(), [&](const LessonDef& l) { return l.name == s.steps[index].lesson; });
        if (it == s.lessons.end()) return false;
        lo = it->areaMin;
        hi = it->areaMax;
        break;
    }
    case ObjKind::Ghost: {
        if (index < 0 || index >= static_cast<int>(s.ghosts.size())) return false;
        const BuildingPiecePlacement p = m_owner.MakeLessonGhostPlacement(s.ghosts[index]);
        const float r = std::max({ p.size.x, p.size.y, p.size.z }) * 0.5f;
        lo = p.position - Vector3(r, r, r);
        hi = p.position + Vector3(r, r, r);
        break;
    }
    default:
        return false;
    }
    center = (lo + hi) * 0.5f;
    radius = std::max({ std::fabs(hi.x - lo.x), std::fabs(hi.y - lo.y), std::fabs(hi.z - lo.z) }) * 0.5f;
    radius = std::max(radius, 45.0f);
    return true;
}

void StageEditorController::MoveObjectAnchorTo(ObjKind kind, int index, const Vector3& anchor)
{
    Vector3 current;
    if (!GetObjectAnchor(kind, index, current)) {
        return;
    }
    const Vector3 d = anchor - current;
    StageObjectSet& s = m_owner.m_stageObjects;
    switch (kind) {
    case ObjKind::Crusher: {
        CrusherDef& c = s.crushers[index];
        c.center += d;
        c.respawn += d;
        c.triggerMin += d;
        c.triggerMax += d;
        break;
    }
    case ObjKind::Spikes: {
        SpikeDef& p = s.spikes[index];
        p.minX += d.x; p.maxX += d.x; p.minZ += d.z; p.maxZ += d.z;
        p.baseY += d.y; p.killY += d.y;
        break;
    }
    case ObjKind::Turret: s.turrets[index].pos += d; break;
    case ObjKind::NoBuild: s.noBuilds[index].min += d; s.noBuilds[index].max += d; break;
    case ObjKind::Guide: s.guides[index].pos += d; break;
    case ObjKind::CamCue: {
        CamCueDef& q = s.camCues[index];
        if (q.startOnSpawn) {
            q.look += d;
        }
        else {
            q.triggerMin += d; q.triggerMax += d; q.look += d;
        }
        break;
    }
    case ObjKind::Text: s.texts[index].areaMin += d; s.texts[index].areaMax += d; break;
    case ObjKind::Marker:
        // ゴールに付いていく目印は動かさない(動かすとゴールから外れる)。Target を Pos にすると動かせる。
        if (!s.markers[index].targetGoal) s.markers[index].pos += d;
        break;
    case ObjKind::Lesson: s.lessons[index].areaMin += d; s.lessons[index].areaMax += d; break;
    case ObjKind::Ghost: {
        // 目印は建築のマスの番号で持つので、1マス単位で動かす(半マスちょうどで行き来しないよう floor で丸める)。
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        GhostDef& ghost = s.ghosts[index];
        ghost.gridX += static_cast<int>(std::floor(d.x / g + 0.5f));
        ghost.gridY += static_cast<int>(std::floor(d.y / std::max(1.0f, m_owner.m_buildLevelHeight) + 0.5f));
        ghost.gridZ += static_cast<int>(std::floor(d.z / g + 0.5f));
        break;
    }
    default: break;
    }
}

void StageEditorController::OnObjectsEdited()
{
    m_owner.m_stageObjectsActive = true;
    m_owner.RebuildStageObjectRuntime();
}

void StageEditorController::PushObjectEditUndo()
{
    // 値はこのフレームのウィジェットで既に変わっているので、フレーム頭で控えた値を積む。
    if (m_restoringSnapshot) {
        return;
    }
    EditorSnapshot snap = CaptureSnapshot();
    snap.objects = m_objectsBeforeEdit;
    m_undoStack.push_back(snap);
    if (static_cast<int>(m_undoStack.size()) > kUndoLimit) {
        m_undoStack.erase(m_undoStack.begin(), m_undoStack.begin() + (m_undoStack.size() - kUndoLimit));
    }
    m_redoStack.clear();
}

// =============================================================
//  Palette
// =============================================================

void StageEditorController::PaletteAddObject(ObjKind kind)
{
    PushUndo();
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    Vector3 pos = m_camera.target;
    pos.x = (std::floor(pos.x / g) + 0.5f) * g;
    pos.z = (std::floor(pos.z / g) + 0.5f) * g;
    float floorY = 0.0f;
    if (!m_owner.TryGetFloorTopBelow(Vector3(pos.x, pos.y + g * 3.0f, pos.z), floorY)) {
        floorY = 0.0f;
    }
    pos.y = floorY;
    StageObjectSet& s = m_owner.m_stageObjects;
    ObjKind selectKind = kind;
    int selectIndex = -1;

    switch (kind) {
    case ObjKind::Crusher:
    case ObjKind::CrusherTrap: {
        CrusherDef d;
        d.name = (kind == ObjKind::CrusherTrap) ? "CrusherTrap" : "Crusher";
        d.mode = (kind == ObjKind::CrusherTrap) ? CrusherMode::Trap : CrusherMode::Cycle;
        d.axis = CrusherAxis::X;
        d.center = pos;
        d.lane = g * 3.0f;
        d.length = g * 3.0f;
        d.height = g * 2.0f;
        d.thickness = 60.0f;
        d.closeSpeed = 120.0f;
        d.openSpeed = 90.0f;
        d.closedHold = 2.0f;
        d.openHold = 2.0f;
        d.startDelay = 0.0f;
        d.kill = true;
        // 復活地点 = レーンの手前(-Z 側)1マス。
        d.respawn = Vector3(pos.x, pos.y, pos.z - d.length * 0.5f - g * 0.5f);
        // 罠の範囲 = レーンの奥半分。
        d.triggerMin = Vector3(pos.x - d.lane * 0.5f, pos.y - 30.0f, pos.z);
        d.triggerMax = Vector3(pos.x + d.lane * 0.5f, pos.y + d.height, pos.z + d.length * 0.5f);
        s.crushers.push_back(d);
        selectKind = ObjKind::Crusher;
        selectIndex = static_cast<int>(s.crushers.size()) - 1;
        break;
    }
    case ObjKind::Spikes:
    case ObjKind::RisingSpikes: {
        SpikeDef d;
        d.name = (kind == ObjKind::RisingSpikes) ? "RisingSpikes" : "SpikeField";
        d.minX = pos.x - g * 1.5f; d.maxX = pos.x + g * 1.5f;
        d.minZ = pos.z - g * 1.5f; d.maxZ = pos.z + g * 1.5f;
        d.baseY = floorY;
        d.killY = floorY + g * 0.5f;
        // 上がるとげ: 床の上面(floorY)から上がる。床はステージのピースで作っておく。
        d.rise = (kind == ObjKind::RisingSpikes);
        s.spikes.push_back(d);
        selectKind = ObjKind::Spikes;
        selectIndex = static_cast<int>(s.spikes.size()) - 1;
        break;
    }
    case ObjKind::Turret: {
        // 床の上に台を置く(台の中心は床の上面から台の半分の高さ)。向きは北(+Z)。
        TurretDef d;
        d.name = "Turret";
        d.pos = Vector3(pos.x, floorY + 30.0f, pos.z);
        s.turrets.push_back(d);
        selectIndex = static_cast<int>(s.turrets.size()) - 1;
        break;
    }
    case ObjKind::NoBuild: {
        NoBuildDef d;
        d.name = "NoBuildZone";
        d.min = Vector3(pos.x - g * 1.5f, floorY - 10.0f, pos.z - g * 1.5f);
        d.max = Vector3(pos.x + g * 1.5f, floorY + g * 4.0f, pos.z + g * 1.5f);
        s.noBuilds.push_back(d);
        selectIndex = static_cast<int>(s.noBuilds.size()) - 1;
        break;
    }
    case ObjKind::Guide: {
        GuideDef d;
        int maxOrder = 0;
        for (const GuideDef& e : s.guides) maxOrder = std::max(maxOrder, e.order);
        d.order = maxOrder + 1;
        d.pos = pos;
        d.radius = g * 1.5f;
        s.guides.push_back(d);
        selectIndex = static_cast<int>(s.guides.size()) - 1;
        break;
    }
    case ObjKind::CamCue: {
        CamCueDef d;
        d.name = "CameraCue";
        d.startOnSpawn = false;
        d.triggerMin = Vector3(pos.x - g * 1.5f, floorY - 30.0f, pos.z - g * 1.5f);
        d.triggerMax = Vector3(pos.x + g * 1.5f, floorY + g * 2.0f, pos.z + g * 1.5f);
        d.look = Vector3(pos.x, floorY + 60.0f, pos.z + g * 2.0f);
        s.camCues.push_back(d);
        selectIndex = static_cast<int>(s.camCues.size()) - 1;
        break;
    }
    case ObjKind::Text: {
        TextUiDef d;
        d.name = "TextUI";
        d.text = reinterpret_cast<const char*>(u8"テキスト");
        d.posX = 0.5f;
        d.posY = 0.5f;
        d.size = 48.0f;
        d.areaMin = Vector3(pos.x - g * 1.5f, floorY - 30.0f, pos.z - g * 1.5f);
        d.areaMax = Vector3(pos.x + g * 1.5f, floorY + g * 3.0f, pos.z + g * 1.5f);
        d.seconds = 3.0f;
        s.texts.push_back(d);
        selectIndex = static_cast<int>(s.texts.size()) - 1;
        break;
    }
    case ObjKind::Marker: {
        // 置いた所の上に浮かべる目印(ゴールに付けたい時は Inspector の Target を Goal にする)。
        MarkerDef d;
        d.name = "Marker";
        d.targetGoal = false;
        d.pos = Vector3(pos.x, floorY, pos.z);
        d.showAlways = true;
        s.markers.push_back(d);
        selectIndex = static_cast<int>(s.markers.size()) - 1;
        break;
    }
    case ObjKind::Lesson: {
        // やることリストと、その1行目(条件は Inspector で変える)。
        LessonDef d;
        d.name = "Lesson";
        d.title = reinterpret_cast<const char*>(u8"練習");
        d.areaMin = Vector3(pos.x - g * 1.5f, floorY - 30.0f, pos.z - g * 1.5f);
        d.areaMax = Vector3(pos.x + g * 1.5f, floorY + g * 3.0f, pos.z + g * 1.5f);
        d.doneText = reinterpret_cast<const char*>(u8"練習おしまい！");
        s.lessons.push_back(d);
        StageObjectsIO::MakeNamesUnique(s);
        StepDef step;
        step.lesson = s.lessons.back().name;
        step.order = 1;
        step.text = reinterpret_cast<const char*>(u8"T を押して、壁の建築モードにしよう");
        step.done = "build:wall";
        step.key = "wall";
        s.steps.push_back(step);
        selectIndex = static_cast<int>(s.lessons.size()) - 1;
        break;
    }
    case ObjKind::Ghost: {
        // 置いた所のマスに壁の目印。今あるリストの最初の行に出す(Inspector で変える)。
        GhostDef d;
        d.name = "Ghost";
        d.kind = GhostKind::Wall;
        d.gridX = static_cast<int>(std::floor(pos.x / g));
        d.gridY = static_cast<int>(std::lround(floorY / g));
        d.gridZ = static_cast<int>(std::floor(pos.z / g));
        if (!s.steps.empty()) {
            d.step = StepKey(s.steps.front());
        }
        s.ghosts.push_back(d);
        selectIndex = static_cast<int>(s.ghosts.size()) - 1;
        break;
    }
    default:
        return;
    }
    StageObjectsIO::MakeNamesUnique(s);
    OnObjectsEdited();
    SelectObject(selectKind, selectIndex);
    if (!m_owner.UsesStageObjects() || !m_owner.PersistsEditablePieces()) {
        AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] このステージは objects ファイルを読まないため、追加したオブジェクトは保存しても読み込まれません。"));
    }
    AddLog(std::string("[StageEditer] Added ") + ObjectDisplayName(selectKind, selectIndex) + ".");
}

void StageEditorController::DeleteSelectedObject()
{
    if (!IsObjectSelected()) {
        return;
    }
    PushUndo();
    StageObjectSet& s = m_owner.m_stageObjects;
    const int i = m_objIndex;
    switch (m_objKind) {
    case ObjKind::Crusher: s.crushers.erase(s.crushers.begin() + i); break;
    case ObjKind::Spikes:  s.spikes.erase(s.spikes.begin() + i); break;
    case ObjKind::Turret:  s.turrets.erase(s.turrets.begin() + i); break;
    case ObjKind::NoBuild: s.noBuilds.erase(s.noBuilds.begin() + i); break;
    case ObjKind::Guide:   s.guides.erase(s.guides.begin() + i); break;
    case ObjKind::CamCue:  s.camCues.erase(s.camCues.begin() + i); break;
    case ObjKind::Text:    s.texts.erase(s.texts.begin() + i); break;
    case ObjKind::Marker:  s.markers.erase(s.markers.begin() + i); break;
    case ObjKind::Lesson: {
        // リストを消したら、その行も消す(目印は残す。別の行へ付け替えられるように)。
        const std::string name = s.lessons[i].name;
        s.lessons.erase(s.lessons.begin() + i);
        s.steps.erase(std::remove_if(s.steps.begin(), s.steps.end(), [&](const StepDef& step) { return step.lesson == name; }), s.steps.end());
        break;
    }
    case ObjKind::Step:    s.steps.erase(s.steps.begin() + i); break;
    case ObjKind::Ghost:   s.ghosts.erase(s.ghosts.begin() + i); break;
    default: break;
    }
    ClearObjectSelection();
    OnObjectsEdited();
    AddLog("[StageEditer] Deleted object.");
}

void StageEditorController::DuplicateSelectedObject()
{
    if (!IsObjectSelected()) {
        return;
    }
    PushUndo();
    StageObjectSet& s = m_owner.m_stageObjects;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const int i = m_objIndex;
    int newIndex = -1;
    switch (m_objKind) {
    case ObjKind::Crusher: s.crushers.push_back(s.crushers[i]); newIndex = static_cast<int>(s.crushers.size()) - 1; break;
    case ObjKind::Spikes:  s.spikes.push_back(s.spikes[i]); newIndex = static_cast<int>(s.spikes.size()) - 1; break;
    case ObjKind::Turret:  s.turrets.push_back(s.turrets[i]); newIndex = static_cast<int>(s.turrets.size()) - 1; break;
    case ObjKind::NoBuild: s.noBuilds.push_back(s.noBuilds[i]); newIndex = static_cast<int>(s.noBuilds.size()) - 1; break;
    case ObjKind::Guide:   s.guides.push_back(s.guides[i]); s.guides.back().order += 1; newIndex = static_cast<int>(s.guides.size()) - 1; break;
    case ObjKind::CamCue:  s.camCues.push_back(s.camCues[i]); newIndex = static_cast<int>(s.camCues.size()) - 1; break;
    case ObjKind::Text:    s.texts.push_back(s.texts[i]); newIndex = static_cast<int>(s.texts.size()) - 1; break;
    case ObjKind::Marker:  s.markers.push_back(s.markers[i]); s.markers.back().targetGoal = false; newIndex = static_cast<int>(s.markers.size()) - 1; break;
    case ObjKind::Lesson: {
        // リストは行ごと複製する(新しい名前は MakeNamesUnique で決まる)。
        const std::string from = s.lessons[i].name;
        s.lessons.push_back(s.lessons[i]);
        StageObjectsIO::MakeNamesUnique(s);
        const std::string to = s.lessons.back().name;
        const std::size_t stepCount = s.steps.size();
        for (std::size_t k = 0; k < stepCount; ++k) {
            if (s.steps[k].lesson == from) {
                StepDef copy = s.steps[k];
                copy.lesson = to;
                s.steps.push_back(copy);
            }
        }
        newIndex = static_cast<int>(s.lessons.size()) - 1;
        break;
    }
    case ObjKind::Step: {
        // 行はすぐ後ろの番号にする(場所は持たないので動かさない)。
        StepDef copy = s.steps[i];
        int maxOrder = 0;
        for (const StepDef& step : s.steps) if (step.lesson == copy.lesson) maxOrder = std::max(maxOrder, step.order);
        copy.order = maxOrder + 1;
        s.steps.push_back(copy);
        OnObjectsEdited();
        SelectObject(ObjKind::Step, static_cast<int>(s.steps.size()) - 1);
        return;
    }
    case ObjKind::Ghost:   s.ghosts.push_back(s.ghosts[i]); newIndex = static_cast<int>(s.ghosts.size()) - 1; break;
    default: return;
    }
    StageObjectsIO::MakeNamesUnique(s);
    // 複製は1マス横へずらして重ならないようにする。
    Vector3 a;
    if (GetObjectAnchor(m_objKind, newIndex, a)) {
        MoveObjectAnchorTo(m_objKind, newIndex, a + Vector3(g, 0.0f, 0.0f));
    }
    const ObjKind kind = m_objKind;
    OnObjectsEdited();
    SelectObject(kind, newIndex);
}

void StageEditorController::DrawObjectPalette()
{
    ImGui::SeparatorText("Gimmick");
    if (ImGui::Button(U8(u8"Crusher (動く壁)"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Crusher); }
    ImGui::SetItemTooltip("%s", U8(u8"左右2枚の板と動きを1式で置く。開閉の速さ・止まる時間は Inspector で(左右共通)"));
    if (ImGui::Button(U8(u8"Crusher Trap (動く壁(わな))"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::CrusherTrap); }
    ImGui::SetItemTooltip("%s", U8(u8"範囲に入った瞬間に閉じる動く壁"));
    if (ImGui::Button("Spike Field", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Spikes); }
    ImGui::SetItemTooltip("%s", U8(u8"とげの範囲。範囲内で killY より下に来たらやられる"));
    if (ImGui::Button(U8(u8"Rising Spikes (上がるとげ)"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::RisingSpikes); }
    ImGui::SetItemTooltip("%s", U8(u8"ふだんは床の下に隠れていて、決まった間隔で上がるとげ。床はステージのピースで作っておく。上に床・階段を置くとその下で止まる"));
    if (ImGui::Button(U8(u8"Turret (砲台)"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Turret); }
    ImGui::SetItemTooltip("%s", U8(u8"決まった向きへ、一定の間隔で弾を撃ち続ける。撃つ少し前に口が光る。\n当たるとやられる。プレイヤーの建築と「弾で壊れる」印のピースは何発かで壊れる"));
    if (ImGui::Button("No Build Zone", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::NoBuild); }
    ImGui::SetItemTooltip("%s", U8(u8"建築禁止の範囲。近道・抜け道を塞ぐ"));
    ImGui::SeparatorText("UI");
    if (ImGui::Button("Text UI", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Text); }
    ImGui::SetItemTooltip("%s", U8(u8"ゲーム画面に重ねる文字。表示する範囲に入ると出て、時間か範囲外で消える"));
    ImGui::SeparatorText("Guide");
    if (ImGui::Button("Guide Point", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Guide); }
    ImGui::SetItemTooltip("%s", U8(u8"行動誘導の矢印が順に指す中継地点"));
    if (ImGui::Button("Camera Cue", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::CamCue); }
    ImGui::SetItemTooltip("%s", U8(u8"範囲に入るとカメラを向けて戻す演出(ズーム付き)"));
    if (ImGui::Button("Marker", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Marker); }
    ImGui::SetItemTooltip("%s", U8(u8"「ここを見て！」の矢印と光の柱。ゴールなどの上に浮かべ、カメラ演出の間に弾ませる"));
    ImGui::SeparatorText("Lesson");
    if (ImGui::Button(U8(u8"Lesson (やることリスト)"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Lesson); }
    ImGui::SetItemTooltip("%s", U8(u8"練習のやることリスト。範囲に入ると左上に出て、行の条件を満たすと順に ✓ が付く"));
    if (ImGui::Button(U8(u8"Lesson Ghost (置く所・開ける所の目印)"), ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddObject(ObjKind::Ghost); }
    ImGui::SetItemTooltip("%s", U8(u8"黄色の半透明の目印。決めた行の間だけ出る。壁・床・階段を置く所、または壁・床の開けるマス"));
}

// =============================================================
//  Hierarchy
// =============================================================

void StageEditorController::DrawObjectHierarchy()
{
    StageObjectSet& s = m_owner.m_stageObjects;
    const auto row = [&](ObjKind kind, int index, const std::string& label) {
        ImGui::PushID(static_cast<int>(kind) * 1000 + index);
        const bool sel = (m_objKind == kind && m_objIndex == index);
        if (ImGui::Selectable(label.c_str(), sel)) {
            SelectObject(kind, index);
        }
        if (ImGui::BeginPopupContextItem("##ocx")) {
            if (!IsObjectSelected() || m_objKind != kind || m_objIndex != index) {
                SelectObject(kind, index);
            }
            if (kind != ObjKind::Guide && kind != ObjKind::Step && ImGui::MenuItem(U8(u8"名前を変える"))) {
                std::snprintf(m_objRenameBuffer, sizeof(m_objRenameBuffer), "%s", ObjectDisplayName(kind, index).c_str());
                m_objRenameOpen = true;
            }
            if (ImGui::MenuItem(U8(u8"複製"))) { DuplicateSelectedObject(); }
            if (ImGui::MenuItem(U8(u8"削除"))) { DeleteSelectedObject(); }
            ImGui::EndPopup();
        }
        ImGui::PopID();
    };

    const bool anyGimmick = !s.crushers.empty() || !s.spikes.empty() || !s.turrets.empty() || !s.noBuilds.empty();
    if (ImGui::TreeNodeEx("Gimmicks##hObjGim", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(s.crushers.size()); ++i) {
            row(ObjKind::Crusher, i, s.crushers[i].name + (s.crushers[i].mode == CrusherMode::Trap ? U8(u8"  (動く壁(わな))") : U8(u8"  (動く壁)")));
        }
        for (int i = 0; i < static_cast<int>(s.spikes.size()); ++i) row(ObjKind::Spikes, i, s.spikes[i].name + (s.spikes[i].rise ? U8(u8"  (上がるとげ)") : U8(u8"  (とげ)")));
        for (int i = 0; i < static_cast<int>(s.turrets.size()); ++i) row(ObjKind::Turret, i, s.turrets[i].name + U8(u8"  (砲台)"));
        for (int i = 0; i < static_cast<int>(s.noBuilds.size()); ++i) row(ObjKind::NoBuild, i, s.noBuilds[i].name + U8(u8"  (建築禁止)"));
        if (!anyGimmick) ImGui::TextDisabled("%s", U8(u8"(なし)"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("UI##hObjUi", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(s.texts.size()); ++i) row(ObjKind::Text, i, s.texts[i].name + U8(u8"  (テキスト)"));
        if (s.texts.empty()) ImGui::TextDisabled("%s", U8(u8"(なし)"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Guide##hObjGuide", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        for (int i = 0; i < static_cast<int>(s.guides.size()); ++i) row(ObjKind::Guide, i, "G" + std::to_string(s.guides[i].order) + U8(u8"  (矢印の中継地点)"));
        for (int i = 0; i < static_cast<int>(s.camCues.size()); ++i) row(ObjKind::CamCue, i, s.camCues[i].name + U8(u8"  (カメラ演出)"));
        for (int i = 0; i < static_cast<int>(s.markers.size()); ++i) row(ObjKind::Marker, i, s.markers[i].name + U8(u8"  (目印)"));
        if (s.guides.empty() && s.camCues.empty() && s.markers.empty()) ImGui::TextDisabled("%s", U8(u8"(なし)"));
        ImGui::TreePop();
    }
    if (ImGui::TreeNodeEx("Lesson##hObjLesson", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth)) {
        // リストの下に、その行を番号の順に並べる。
        const auto stepRows = [&](const std::string& lessonName) {
            std::vector<int> order;
            for (int k = 0; k < static_cast<int>(s.steps.size()); ++k) if (s.steps[k].lesson == lessonName) order.push_back(k);
            std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return s.steps[a].order < s.steps[b].order; });
            for (int k : order) {
                row(ObjKind::Step, k, "    " + std::to_string(s.steps[k].order) + ". " + s.steps[k].text);
            }
        };
        for (int i = 0; i < static_cast<int>(s.lessons.size()); ++i) {
            row(ObjKind::Lesson, i, s.lessons[i].name + U8(u8"  (やることリスト)"));
            stepRows(s.lessons[i].name);
        }
        // リストが見つからない行(名前を書き間違えた時など)。
        for (int k = 0; k < static_cast<int>(s.steps.size()); ++k) {
            const bool known = std::any_of(s.lessons.begin(), s.lessons.end(), [&](const LessonDef& l) { return l.name == s.steps[k].lesson; });
            if (!known) row(ObjKind::Step, k, StepKey(s.steps[k]) + U8(u8"  (リストが無い行)"));
        }
        for (int i = 0; i < static_cast<int>(s.ghosts.size()); ++i) row(ObjKind::Ghost, i, s.ghosts[i].name + U8(u8"  (練習の目印)"));
        if (s.lessons.empty() && s.steps.empty() && s.ghosts.empty()) ImGui::TextDisabled("%s", U8(u8"(なし)"));
        ImGui::TreePop();
    }

    // 名前の変更(右クリック → 名前を変える)。
    if (m_objRenameOpen) {
        ImGui::OpenPopup(U8(u8"名前を変える###ObjRename"));
        m_objRenameOpen = false;
    }
    if (ImGui::BeginPopupModal(U8(u8"名前を変える###ObjRename"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::SetNextItemWidth(240.0f);
        const bool enter = ImGui::InputText("##objname", m_objRenameBuffer, sizeof(m_objRenameBuffer), ImGuiInputTextFlags_EnterReturnsTrue);
        if ((enter || ImGui::Button("OK")) && m_objRenameBuffer[0] != '\0' && IsObjectSelected()) {
            PushUndo();
            const std::string name = m_objRenameBuffer;
            switch (m_objKind) {
            case ObjKind::Crusher: s.crushers[m_objIndex].name = name; break;
            case ObjKind::Spikes:  s.spikes[m_objIndex].name = name; break;
            case ObjKind::Turret:  s.turrets[m_objIndex].name = name; break;
            case ObjKind::NoBuild: s.noBuilds[m_objIndex].name = name; break;
            case ObjKind::CamCue:  s.camCues[m_objIndex].name = name; break;
            case ObjKind::Text:    s.texts[m_objIndex].name = name; break;
            case ObjKind::Marker:  s.markers[m_objIndex].name = name; break;
            case ObjKind::Lesson: {
                const std::string from = s.lessons[m_objIndex].name;
                s.lessons[m_objIndex].name = name;
                StageObjectsIO::MakeNamesUnique(s);
                RenameLessonRefs(s, from, s.lessons[m_objIndex].name);
                break;
            }
            case ObjKind::Ghost: {
                const std::string from = s.ghosts[m_objIndex].name;
                s.ghosts[m_objIndex].name = name;
                StageObjectsIO::MakeNamesUnique(s);
                RenameGhostRefs(s, from, s.ghosts[m_objIndex].name);
                break;
            }
            default: break;
            }
            StageObjectsIO::MakeNamesUnique(s);
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button(U8(u8"キャンセル"))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// =============================================================
//  Inspector(数値は全て「スライダー」と「直接入力」の2段。ラベルは英語、説明は日本語のツールチップ)
// =============================================================

void StageEditorController::DrawObjectInspector()
{
    StageObjectSet& s = m_owner.m_stageObjects;
    bool changed = false;

    const auto floatField = [&](const char* label, const char8_t* tip, float& v, float lo, float hi, const char* fmt) {
        ImGui::TextUnformatted(label);
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        ImGui::PushID(label);
        ImGui::SetNextItemWidth(-1.0f);
        bool c = ImGui::SliderFloat("##slider", &v, lo, hi, fmt);
        if (ImGui::IsItemActivated()) PushObjectEditUndo();
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        ImGui::SetNextItemWidth(-1.0f);
        c |= ImGui::InputFloat("##input", &v, 0.0f, 0.0f, fmt);
        if (ImGui::IsItemActivated()) PushObjectEditUndo();
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        ImGui::PopID();
        if (c) {
            v = std::clamp(v, lo, hi);
            changed = true;
        }
    };
    const auto vecField = [&](const char* label, const char8_t* tip, Vector3& v, float lo, float hi) {
        std::string base(label);
        floatField((base + " X").c_str(), tip, v.x, lo, hi, "%.0f");
        floatField((base + " Y").c_str(), tip, v.y, -500.0f, 2000.0f, "%.0f");
        floatField((base + " Z").c_str(), tip, v.z, lo, hi, "%.0f");
    };
    const auto boolField = [&](const char* label, const char8_t* tip, bool& v) {
        bool before = v;
        if (ImGui::Checkbox(label, &v)) {
            const bool now = v;
            v = before;
            PushObjectEditUndo();
            v = now;
            changed = true;
        }
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
    };
    const auto nameField = [&](std::string& name) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "%s", name.c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText("Name##objname", buf, sizeof(buf), ImGuiInputTextFlags_EnterReturnsTrue) && buf[0] != '\0') {
            PushObjectEditUndo();
            name = buf;
            StageObjectsIO::MakeNamesUnique(s);
        }
        ImGui::SetItemTooltip("%s", U8(u8"名前(Enter で確定)。objects ファイルでこの名前を使う"));
    };
    // 見出し(「##」より前)を上の行に出し、入力欄は幅いっぱいにする(ほかの欄と同じ並び)。
    const auto labelAbove = [](const char* label) {
        const std::string s(label);
        const std::size_t p = s.find("##");
        ImGui::TextUnformatted((p == std::string::npos ? s : s.substr(0, p)).c_str());
        return std::string("##") + s;
    };
    const auto textField = [&](const char* label, const char8_t* tip, std::string& v) {
        char buf[512];
        std::snprintf(buf, sizeof(buf), "%s", v.c_str());
        const std::string id = labelAbove(label);
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        ImGui::SetNextItemWidth(-1.0f);
        const bool edited = ImGui::InputText(id.c_str(), buf, sizeof(buf));
        if (ImGui::IsItemActivated()) PushObjectEditUndo();
        if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        if (edited && v != buf) {
            v = buf;
            changed = true;
        }
    };

    ImGui::Checkbox(U8(u8"Keep changes on Stop"), &m_keepObjectChangesOnStop);
    ImGui::SetItemTooltip("%s", U8(u8"ON: Play 中(Pause 中)に変えた値を Stop しても残す。OFF: Stop で Play 開始時の値へ戻す"));
    ImGui::SameLine();
    if (ImGui::SmallButton(U8(u8"複製"))) { DuplicateSelectedObject(); ImGui::TextUnformatted(""); return; }
    ImGui::SameLine();
    if (ImGui::SmallButton(U8(u8"削除"))) { DeleteSelectedObject(); return; }
    ImGui::Separator();

    const int i = m_objIndex;
    switch (m_objKind) {
    case ObjKind::Crusher: {
        CrusherDef& d = s.crushers[i];
        ImGui::Text("%s", (d.mode == CrusherMode::Trap ? U8(u8"種類 : 動く壁(わな)") : U8(u8"種類 : 動く壁")));
        nameField(d.name);
        int mode = (d.mode == CrusherMode::Trap) ? 1 : 0;
        const char* modes[] = { "Cycle", "Trap" };
        if (ImGui::Combo("Mode", &mode, modes, 2)) { PushObjectEditUndo(); d.mode = mode ? CrusherMode::Trap : CrusherMode::Cycle; changed = true; }
        ImGui::SetItemTooltip("%s", U8(u8"Cycle=開き切り→閉じる→閉じ切り→開く を繰り返す / Trap=範囲に入った瞬間に閉じる"));
        int axis = (d.axis == CrusherAxis::Z) ? 1 : 0;
        const char* axes[] = { "X", "Z" };
        if (ImGui::Combo("Axis", &axis, axes, 2)) { PushObjectEditUndo(); d.axis = axis ? CrusherAxis::Z : CrusherAxis::X; changed = true; }
        ImGui::SetItemTooltip("%s", U8(u8"板が動く向き。X なら左右の板が ±X から中心へ迫る"));
        int plates = (d.plates >= 2) ? 1 : 0;
        const char* plateNames[] = { "1", "2" };
        if (ImGui::Combo("Plates", &plates, plateNames, 2)) { PushObjectEditUndo(); d.plates = plates ? 2 : 1; changed = true; }
        ImGui::SetItemTooltip("%s", U8(u8"板の枚数。2=左右から挟む / 1=片側の板だけがレーンの反対の端まで進む。板1枚につき、向かい合う壁1枚で止まる"));
        if (d.plates == 1) {
            int side = d.fromB ? 1 : 0;
            const char* sides[] = { "A (- side)", "B (+ side)" };
            if (ImGui::Combo("Side", &side, sides, 2)) { PushObjectEditUndo(); d.fromB = (side == 1); changed = true; }
            ImGui::SetItemTooltip("%s", U8(u8"1枚の時、板がどちらから来るか。A=座標の小さい側から+向きへ / B=大きい側から-向きへ"));
        }
        vecField("Center", u8"レーンの中心(床の高さ)", d.center, -1000.0f, 5000.0f);
        floatField("Lane", u8"開いた時の左右の面の間隔", d.lane, 90.0f, 900.0f, "%.0f");
        floatField("Length", u8"レーンの長さ(板の長さ)", d.length, 90.0f, 1800.0f, "%.0f");
        floatField("Height", u8"板の高さ", d.height, 45.0f, 360.0f, "%.0f");
        floatField("Thickness", u8"板の厚み(開いた時は壁の外側へこの厚みの分だけ引っ込む。閉じる時は奥の面は動かず前へ伸びるので、最後まで閉じても板の後ろに隙間はできない)", d.thickness, 10.0f, 360.0f, "%.0f");
        ImGui::SeparatorText(U8(u8"動き(左右共通)"));
        floatField("Close Speed", u8"閉じる速さ(1秒あたり)", d.closeSpeed, 10.0f, 600.0f, "%.0f");
        floatField("Open Speed", u8"開く速さ(1秒あたり)", d.openSpeed, 10.0f, 600.0f, "%.0f");
        floatField("Closed Hold", u8"閉じ切ってから開き始めるまでの秒数", d.closedHold, 0.0f, 10.0f, "%.2f");
        if (d.mode == CrusherMode::Cycle) {
            floatField("Open Hold", u8"開き切ってから閉じ始めるまでの秒数", d.openHold, 0.0f, 10.0f, "%.2f");
            floatField("Start Delay", u8"最初に閉じ始めるまでの待ち(秒)。開始時の演出中に閉じないように", d.startDelay, 0.0f, 30.0f, "%.2f");
        }
        boolField("Kill", u8"ON: やられる動く壁(このレーンの中ではチェックポイントを更新しない)。\n逃げ場が無くなるほど挟まれたら、ON/OFF に関係なく圧死になる(OFF でも押し出してステージの外へは出さない)", d.kill);
        vecField("Respawn", u8"やられた時の復活地点(通過したリスポーンゾーンがあればそちらが優先)", d.respawn, -1000.0f, 5000.0f);
        if (d.mode == CrusherMode::Trap) {
            ImGui::SeparatorText(U8(u8"わなの範囲"));
            vecField("Trigger Min", u8"この箱に入った瞬間に閉じる(最小の角)", d.triggerMin, -1000.0f, 5000.0f);
            vecField("Trigger Max", u8"この箱に入った瞬間に閉じる(最大の角)", d.triggerMax, -1000.0f, 5000.0f);
        }
        // 調整の目安(読み取り専用)。
        ImGui::SeparatorText(U8(u8"目安(読み取り専用)"));
        const float radius = m_owner.GetPlayerBodyRadius();
        // 2枚は左右から半分ずつ、1枚は片側からレーンの幅ぶん進んで潰す。
        const float crushTravel = (d.plates >= 2) ? (d.lane * 0.5f - radius) : (d.lane - radius * 2.0f);
        const float crushTime = std::max(0.0f, crushTravel) / std::max(1.0f, d.closeSpeed);
        ImGui::Text(U8(u8"閉じ始めてから潰れるまで : %.2f 秒"), crushTime);
        ImGui::Text(U8(u8"長さを歩いて抜ける : %.2f 秒"), d.length / std::max(1.0f, m_owner.m_playerMoveSpeed));
        ImGui::Text(U8(u8"長さをダッシュで抜ける : %.2f 秒"), d.length / std::max(1.0f, m_owner.m_playerSprintSpeed));
        if (i < static_cast<int>(m_owner.m_crusherRuntime.size())) {
            float a = 0.0f, b = 0.0f;
            m_owner.GetCrusherFaces(static_cast<std::size_t>(i), a, b);
            static const char* kPhase[] = { "StartDelay", "OpenHold", "Closing", "ClosedHold", "Opening", "Armed" };
            ImGui::Text(U8(u8"今の段階 : %s   面の間隔 : %.0f"), kPhase[static_cast<int>(m_owner.m_crusherRuntime[i].phase)], b - a);
        }
        break;
    }
    case ObjKind::Spikes: {
        SpikeDef& d = s.spikes[i];
        ImGui::Text("%s", d.rise ? U8(u8"種類 : 上がるとげ") : U8(u8"種類 : とげの範囲"));
        nameField(d.name);
        floatField("Min X", u8"範囲の最小 X", d.minX, -1000.0f, 5000.0f, "%.0f");
        floatField("Min Z", u8"範囲の最小 Z", d.minZ, -1000.0f, 5000.0f, "%.0f");
        floatField("Max X", u8"範囲の最大 X", d.maxX, -1000.0f, 5000.0f, "%.0f");
        floatField("Max Z", u8"範囲の最大 Z", d.maxZ, -1000.0f, 5000.0f, "%.0f");
        boolField(U8(u8"上がる (Rise)"), u8"オンにすると、ふだんは床の下に隠れていて決まった間隔で上がる。床はステージのピースで作っておく", d.rise);
        if (d.rise) {
            floatField("Base Y", u8"床の上面の高さ(とげはここから上がる)", d.baseY, -500.0f, 2000.0f, "%.0f");
            floatField("Down Hold", u8"下がって待つ秒数", d.downHold, 0.0f, 10.0f, "%.2f");
            floatField("Warn", u8"予告の秒数(先が少し出て揺れる・音)。この間はまだやられない", d.warn, 0.0f, 3.0f, "%.2f");
            floatField("Rise Time", u8"上がりきるまでの秒数", d.riseTime, 0.01f, 2.0f, "%.2f");
            floatField("Up Hold", u8"上がって待つ秒数", d.upHold, 0.0f, 10.0f, "%.2f");
            floatField("Lower Time", u8"下がりきるまでの秒数", d.lowerTime, 0.01f, 3.0f, "%.2f");
            floatField("Start Delay", u8"始まりをずらす秒数(並べた時に順番に上がるように)", d.startDelay, 0.0f, 10.0f, "%.2f");
            if (static_cast<std::size_t>(i) < m_owner.m_spikeRuntime.size()) {
                static const char* kSpikePhase[] = { "Down", "Warn", "Rising", "Up", "Lowering" };
                ImGui::Text(U8(u8"今の段階 : %s"), kSpikePhase[std::clamp(m_owner.m_spikeRuntime[i].phase, 0, 4)]);
            }
        }
        else {
            floatField("Base Y", u8"とげの根元の高さ", d.baseY, -500.0f, 2000.0f, "%.0f");
            floatField("Kill Y", u8"範囲内でこれより下に来たらやられる", d.killY, -500.0f, 2000.0f, "%.0f");
        }
        floatField("Radius", u8"とげ1本の太さ(半径)", d.radius, 2.0f, 60.0f, "%.0f");
        floatField("Height", u8"とげ1本の高さ", d.height, 5.0f, 200.0f, "%.0f");
        floatField("Spacing", u8"とげの間隔(広いと本数が減って軽くなる)", d.spacing, 10.0f, 200.0f, "%.0f");
        if (d.minX > d.maxX) std::swap(d.minX, d.maxX);
        if (d.minZ > d.maxZ) std::swap(d.minZ, d.maxZ);
        break;
    }
    case ObjKind::Turret: {
        TurretDef& d = s.turrets[i];
        ImGui::Text("%s", U8(u8"種類 : 砲台"));
        nameField(d.name);
        vecField("Pos", u8"砲台の台の中心", d.pos, -1000.0f, 5000.0f);
        static const char* kDirLabels[] = { "North (+Z)", "South (-Z)", "East (+X)", "West (-X)", "Up", "Down" };
        int dir = static_cast<int>(d.dir);
        if (ImGui::Combo("Dir", &dir, kDirLabels, IM_ARRAYSIZE(kDirLabels))) {
            PushObjectEditUndo();
            d.dir = static_cast<TurretDir>(std::clamp(dir, 0, 5));
            changed = true;
        }
        ImGui::SetItemTooltip("%s", U8(u8"撃つ向き(キャラは狙わない)。床の下から上へ撃つ時は Up"));
        floatField("Interval", u8"撃つ間隔(秒)", d.interval, 0.1f, 10.0f, "%.2f");
        floatField("Start Delay", u8"最初に撃つまでをずらす秒数(並べた時に順番に撃つように)", d.startDelay, 0.0f, 10.0f, "%.2f");
        floatField("Speed", u8"弾の速さ(1秒に進む距離。90 = 1マス)", d.speed, 30.0f, 2000.0f, "%.0f");
        floatField("Range", u8"弾が飛ぶ距離(何にも当たらなければここで消える。90 = 1マス)", d.range, 90.0f, 9000.0f, "%.0f");
        float hits = static_cast<float>(d.hits);
        floatField("Hits", u8"プレイヤーの建築・「弾で壊れる」印のピースが、何発で壊れるか", hits, 1.0f, 10.0f, "%.0f");
        d.hits = std::max(1, static_cast<int>(std::lround(hits)));
        d.interval = std::max(0.1f, d.interval);
        d.speed = std::max(1.0f, d.speed);
        d.range = std::max(1.0f, d.range);
        break;
    }
    case ObjKind::NoBuild: {
        NoBuildDef& d = s.noBuilds[i];
        ImGui::Text("%s", U8(u8"種類 : 建築禁止の範囲"));
        nameField(d.name);
        vecField("Min", u8"箱の最小の角", d.min, -1000.0f, 5000.0f);
        vecField("Max", u8"箱の最大の角", d.max, -1000.0f, 5000.0f);
        break;
    }
    case ObjKind::Guide: {
        GuideDef& d = s.guides[i];
        ImGui::Text("%s", U8(u8"種類 : 矢印の中継地点(order の順に指す。全部通るとゴール)"));
        float order = static_cast<float>(d.order);
        floatField("Order", u8"指す順番", order, 1.0f, 50.0f, "%.0f");
        d.order = static_cast<int>(std::lround(order));
        vecField("Position", u8"中継地点の位置(床の高さ)", d.pos, -1000.0f, 5000.0f);
        floatField("Radius", u8"この半径に入るか、手前の区間の進行方向で縁を越えたら通過", d.radius, 10.0f, 600.0f, "%.0f");
        break;
    }
    case ObjKind::CamCue: {
        CamCueDef& d = s.camCues[i];
        ImGui::Text("%s", U8(u8"種類 : カメラ演出(向けて・止めて・戻す + ズーム)"));
        nameField(d.name);
        boolField("Start On Spawn", u8"ON: ステージ開始時に再生 / OFF: 範囲に入った時に再生", d.startOnSpawn);
        if (!d.startOnSpawn) {
            vecField("Trigger Min", u8"この箱に入ったら再生(最小の角)", d.triggerMin, -1000.0f, 5000.0f);
            vecField("Trigger Max", u8"この箱に入ったら再生(最大の角)", d.triggerMax, -1000.0f, 5000.0f);
        }
        vecField("Look", u8"カメラを向ける先", d.look, -1000.0f, 5000.0f);
        floatField("Turn", u8"向けるまでの秒数", d.turn, 0.05f, 5.0f, "%.2f");
        floatField("Hold", u8"向けたまま止める秒数", d.hold, 0.0f, 10.0f, "%.2f");
        floatField("Return", u8"元の向きへ戻す秒数", d.ret, 0.05f, 5.0f, "%.2f");
        floatField("Zoom Fov", u8"ズームした時の縦の視野角(度)。50 ならズームしない。小さいほど寄る", d.zoomFov, 5.0f, 50.0f, "%.1f");
        floatField("Zoom In", u8"視野角を狭め切るまでの秒数(徐々にドアップ)", d.zoomIn, 0.05f, 10.0f, "%.2f");
        boolField("Lock Input", u8"再生中はプレイヤーの移動・視点操作を止める", d.lock);
        boolField("Once", u8"1回の挑戦で1度だけ再生する", d.once);
        // ---- 演出カメラ(docs/ゴールのアピール演出_仕様書.md §3)----
        ImGui::SeparatorText(U8(u8"演出カメラ"));
        int style = static_cast<int>(d.style);
        const char* styles[] = { "Turn", "Flyover", "Overhead" };
        if (ImGui::Combo("Style", &style, styles, 3)) { PushObjectEditUndo(); d.style = static_cast<CamCueStyle>(style); changed = true; }
        ImGui::SetItemTooltip("%s", U8(u8"Turn=キャラの位置のまま向きを回して寄る(今まで) / Flyover=上がって俯瞰で注目先へ飛び、斜め上から見せる / Overhead=キャラの真上へ上がって見下ろす"));
        if (d.style != CamCueStyle::Turn) {
            floatField("Height", u8"俯瞰の高さ(キャラの足元から)", d.height, 100.0f, 2000.0f, "%.0f");
            floatField("Dist", u8"③で注目先からどれだけ離れて見るか(Flyover)", d.dist, 50.0f, 1500.0f, "%.0f");
            floatField("Rise", u8"① 上がるまでの秒数", d.rise, 0.05f, 5.0f, "%.2f");
            if (d.style == CamCueStyle::Flyover) {
                floatField("Travel", u8"② 注目先の上空へ進む秒数", d.travel, 0.05f, 8.0f, "%.2f");
            }
            boolField("Skip", u8"Space / 左クリックで飛ばせる", d.skip);
        }
        {
            // ③の間に演出を入れる目印(MARKER)。
            std::vector<std::string> names{ "" };
            for (const MarkerDef& m : s.markers) names.push_back(m.name);
            int current = 0;
            for (int k = 1; k < static_cast<int>(names.size()); ++k) if (names[k] == d.marker) current = k;
            if (ImGui::BeginCombo("Marker", current == 0 ? U8(u8"(なし)") : names[current].c_str())) {
                for (int k = 0; k < static_cast<int>(names.size()); ++k) {
                    if (ImGui::Selectable(k == 0 ? U8(u8"(なし)") : names[k].c_str(), k == current) && k != current) {
                        PushObjectEditUndo();
                        d.marker = names[k];
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"③(注目先で止まっている間)にポンと出して弾ませる目印"));
        }
        {
            // 演出に合わせる迫る壁(CRUSHER)。docs/迫る壁の見本と1枚化_仕様書.md §2.2
            std::vector<std::string> names{ "" };
            for (const CrusherDef& c : s.crushers) names.push_back(c.name);
            int current = 0;
            for (int k = 1; k < static_cast<int>(names.size()); ++k) if (names[k] == d.crusher) current = k;
            if (ImGui::BeginCombo("Crusher", current == 0 ? U8(u8"(なし)") : names[current].c_str())) {
                for (int k = 0; k < static_cast<int>(names.size()); ++k) {
                    if (ImGui::Selectable(k == 0 ? U8(u8"(なし)") : names[k].c_str(), k == current) && k != current) {
                        PushObjectEditUndo();
                        d.crusher = names[k];
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"演出に合わせる動く壁。演出が始まったら開いた状態に戻し、カメラが着いた瞬間に閉じ始める"));
        }
        if (m_playing && i < static_cast<int>(s.camCues.size())) {
            if (ImGui::Button(U8(u8"この演出を再生する"), ImVec2(-1, 0))) {
                m_owner.StopStageCamCue();
                m_owner.StartStageCamCue(i);
            }
        }
        break;
    }
    case ObjKind::Text: {
        TextUiDef& d = s.texts[i];
        ImGui::Text("%s", U8(u8"種類 : テキストUI(ゲーム画面に重ねる2D文字)"));
        nameField(d.name);
        char buf[512];
        std::snprintf(buf, sizeof(buf), "%s", d.text.c_str());
        if (ImGui::InputTextMultiline("Text##objtext", buf, sizeof(buf), ImVec2(-1.0f, 60.0f))) {
            if (d.text == buf) {
                // 変化なし
            }
            else {
                // 1文字目の入力で Undo を積む(以降は同じ編集として扱う)。
                if (ImGui::IsItemActivated() || m_objectsBeforeEdit.texts.size() == s.texts.size()) {
                    PushObjectEditUndo();
                }
                d.text = buf;
                changed = true;
            }
        }
        ImGui::SetItemTooltip("%s", U8(u8"表示する文字(改行可)。新しい字は自動でフォントへ焼き直す"));
        floatField("Pos X", u8"画面の横位置(0=左端 1=右端。文字の中心)。Pause 中の GameView でドラッグでも動かせる", d.posX, 0.0f, 1.0f, "%.3f");
        floatField("Pos Y", u8"画面の縦位置(0=上端 1=下端。文字の中心)", d.posY, 0.0f, 1.0f, "%.3f");
        floatField("Size", u8"文字の大きさ(高さ 720 の画面での px)", d.size, 8.0f, 200.0f, "%.0f");
        floatField("Scale", u8"倍率。GameView の四隅のハンドルでも変えられる", d.scale, 0.1f, 8.0f, "%.2f");
        floatField("Rotation", u8"回転(度)。GameView の上の丸をドラッグ(Shift で 15° 刻み)", d.rot, -180.0f, 180.0f, "%.1f");
        float col[4] = { d.color.x, d.color.y, d.color.z, d.color.w };
        if (ImGui::ColorEdit4("Color##objcolor", col)) {
            if (ImGui::IsItemActivated()) PushObjectEditUndo();
            d.color = Color(col[0], col[1], col[2], col[3]);
            changed = true;
        }
        ImGui::SetItemTooltip("%s", U8(u8"文字の色と不透明度"));
        boolField("Shadow", u8"文字の右下に黒い影を付ける", d.shadow);
        boolField("Plate", u8"文字の後ろに帯を敷く(クリア画面と同じ紺色・黄色の差し色)", d.plate);
        ImGui::SeparatorText(U8(u8"表示する範囲と時間"));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", U8(u8"ヒント: SceneView: 箱の面の四角(赤=X 緑=Y 青=Z)をドラッグでその面だけ動かす。中心の丸で箱ごと移動。Shift で吸着なし"));
        ImGui::PopTextWrapPos();
        vecField("Area Min", u8"プレイヤーがこの箱に入ると表示(最小の角)。大きさ0なら常に表示", d.areaMin, -1000.0f, 5000.0f);
        vecField("Area Max", u8"プレイヤーがこの箱に入ると表示(最大の角)。範囲を出ると消える", d.areaMax, -1000.0f, 5000.0f);
        floatField("Seconds", u8"範囲に入ってから消えるまでの秒数(0=範囲にいる間ずっと)", d.seconds, 0.0f, 30.0f, "%.2f");
        floatField("Fade In", u8"出てくる時のフェード(秒)", d.fadeIn, 0.0f, 3.0f, "%.2f");
        floatField("Fade Out", u8"消える時のフェード(秒)", d.fadeOut, 0.0f, 3.0f, "%.2f");
        boolField("Once", u8"1回の挑戦で1度だけ出す(やり直すとまた出る)", d.once);
        {
            // カメラ演出と一緒に出す(範囲の代わり)。
            std::vector<std::string> names{ "" };
            for (const CamCueDef& c : s.camCues) names.push_back(c.name);
            int current = 0;
            for (int k = 1; k < static_cast<int>(names.size()); ++k) if (names[k] == d.cue) current = k;
            if (ImGui::BeginCombo("Cue", current == 0 ? U8(u8"(なし: 範囲で出す)") : names[current].c_str())) {
                for (int k = 0; k < static_cast<int>(names.size()); ++k) {
                    if (ImGui::Selectable(k == 0 ? U8(u8"(なし: 範囲で出す)") : names[k].c_str(), k == current) && k != current) {
                        PushObjectEditUndo();
                        d.cue = names[k];
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"選ぶと、範囲の代わりに、そのカメラ演出が注目先で止まっている間(③)だけ出す"));
        }
        if (m_playing) {
            if (ImGui::Button(U8(u8"今すぐ表示して確かめる"), ImVec2(-1, 0)) && i < static_cast<int>(m_owner.m_textUiRuntime.size())) {
                auto& r = m_owner.m_textUiRuntime[i];
                r.state = 1;
                r.sinceEnter = 0.0f;
                r.alpha = 0.0f;
                r.shown = true;
            }
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", U8(u8"ヒント: Pause 中は GameView で文字を直接ドラッグ(移動・四隅で拡大縮小・上の丸で回転)"));
        ImGui::PopTextWrapPos();
        break;
    }
    case ObjKind::Marker: {
        MarkerDef& d = s.markers[i];
        ImGui::Text("%s", U8(u8"種類 : 目印(「ここを見て！」の矢印と光の柱)"));
        nameField(d.name);
        int target = d.targetGoal ? 0 : 1;
        const char* targets[] = { "Goal", "Pos" };
        if (ImGui::Combo("Target", &target, targets, 2)) { PushObjectEditUndo(); d.targetGoal = (target == 0); changed = true; }
        ImGui::SetItemTooltip("%s", U8(u8"Goal=ゴールの上に出す(ゴールを動かすと付いていく) / Pos=下の Pos の上に出す"));
        if (!d.targetGoal) {
            vecField("Pos", u8"目印を出す所(足元)", d.pos, -1000.0f, 5000.0f);
        }
        float col[4] = { d.color.x, d.color.y, d.color.z, d.color.w };
        if (ImGui::ColorEdit4("Color##markercolor", col)) {
            if (ImGui::IsItemActivated()) PushObjectEditUndo();
            d.color = Color(col[0], col[1], col[2], col[3]);
            changed = true;
        }
        ImGui::SetItemTooltip("%s", U8(u8"矢印と光の柱の色"));
        floatField("Size", u8"矢印の大きさ(倍率)", d.size, 0.2f, 5.0f, "%.2f");
        floatField("Height", u8"足元から矢印の先までの高さ", d.height, 0.0f, 1500.0f, "%.0f");
        boolField("Bob", u8"上下に弾む", d.bob);
        boolField("Spin", u8"ゆっくり回る", d.spin);
        boolField("Beam", u8"足元から空へ伸びる光の柱(遠くからでも行き先が分かる)", d.beam);
        ImGui::SeparatorText(U8(u8"いつ見せるか"));
        boolField("Show On Cue", u8"この目印を使うカメラ演出の③(注目先で止まっている間)にポンと出す", d.showCue);
        boolField("Show Always", u8"演出の後も浮かべ続ける(初級だけ。中級・上級では演出の間だけ)", d.showAlways);
        boolField("Hide Near", u8"キャラが近く(2マス以内)に来たら消す", d.hideNear);
        break;
    }
    case ObjKind::Lesson: {
        LessonDef& d = s.lessons[i];
        ImGui::Text("%s", U8(u8"種類 : やることリスト(練習)"));
        const std::string oldName = d.name;
        nameField(d.name);
        RenameLessonRefs(s, oldName, d.name);
        textField("Title##lessontitle", u8"欄の見出し(例: 建築の練習)", d.title);
        textField("Done Text##lessondone", u8"全部終わった時に 3 秒出す文", d.doneText);
        ImGui::SeparatorText(U8(u8"出し始める範囲"));
        vecField("Area Min", u8"キャラがこの箱に入るとリストを出し始める(最小の角)。大きさ0ならいつも", d.areaMin, -1000.0f, 5000.0f);
        vecField("Area Max", u8"キャラがこの箱に入るとリストを出し始める(最大の角)", d.areaMax, -1000.0f, 5000.0f);
        // 進めない所(2026-12-07 依頼者「練習の所に気づかず先へ行く人がほとんど」)。
        ImGui::SeparatorText(U8(u8"進めない所(練習を終えるまで)"));
        vecField("Block Min", u8"この箱には、Block Until 行目ができるまで入れない(最小の角)。大きさ0なら無し", d.blockMin, -1000.0f, 5000.0f);
        vecField("Block Max", u8"この箱には、Block Until 行目ができるまで入れない(最大の角)", d.blockMax, -1000.0f, 5000.0f);
        {
            int until = d.blockUntil;
            if (ImGui::InputInt(U8(u8"Block Until##lessonblockuntil"), &until)) {
                PushObjectEditUndo();
                d.blockUntil = std::clamp(until, 0, 99);
                changed = true;
            }
            ImGui::SetItemTooltip("%s", U8(u8"何行目ができたら通れるか(0 = 全部終わったら)"));
        }
        textField("Block Text##lessonblocktext", u8"入ろうとした時に出す文(空なら「やることをしよう！」)", d.blockText);
        ImGui::SeparatorText(U8(u8"行(番号の順に ✓ が付く)"));
        std::vector<int> rows;
        for (int k = 0; k < static_cast<int>(s.steps.size()); ++k) if (s.steps[k].lesson == d.name) rows.push_back(k);
        std::stable_sort(rows.begin(), rows.end(), [&](int a, int b) { return s.steps[a].order < s.steps[b].order; });
        for (int k : rows) {
            ImGui::PushID(k);
            if (ImGui::Selectable((std::to_string(s.steps[k].order) + ". " + s.steps[k].text).c_str(), false)) {
                SelectObject(ObjKind::Step, k);
            }
            ImGui::SetItemTooltip("%s", (std::string(U8(u8"条件: ")) + s.steps[k].done + (s.steps[k].key.empty() ? "" : std::string(U8(u8"  札: ")) + s.steps[k].key)).c_str());
            ImGui::PopID();
        }
        if (ImGui::Button(U8(u8"行を足す"), ImVec2(-1, 0))) {
            PushObjectEditUndo();
            StepDef step;
            step.lesson = d.name;
            int maxOrder = 0;
            for (int k : rows) maxOrder = std::max(maxOrder, s.steps[k].order);
            step.order = maxOrder + 1;
            step.text = U8(u8"やること");
            step.done = "build:wall";
            s.steps.push_back(step);
            changed = true;
        }
        if (m_playing && i < static_cast<int>(m_owner.m_lessonRuntime.size())) {
            const auto& r = m_owner.m_lessonRuntime[i];
            ImGui::TextDisabled("%s", (std::string(U8(u8"Play 中: ✓ ")) + std::to_string(r.doneCount) + " / " + std::to_string(rows.size())
                + (r.finished ? U8(u8"(終わり)") : "")).c_str());
        }
        break;
    }
    case ObjKind::Step: {
        StepDef& d = s.steps[i];
        ImGui::Text("%s", U8(u8"種類 : やることリストの行"));
        {
            // どのリストの行か。
            int current = -1;
            for (int k = 0; k < static_cast<int>(s.lessons.size()); ++k) if (s.lessons[k].name == d.lesson) current = k;
            if (ImGui::BeginCombo("Lesson", current < 0 ? (d.lesson + U8(u8"(無い)")).c_str() : d.lesson.c_str())) {
                for (int k = 0; k < static_cast<int>(s.lessons.size()); ++k) {
                    if (ImGui::Selectable(s.lessons[k].name.c_str(), k == current) && k != current) {
                        PushObjectEditUndo();
                        d.lesson = s.lessons[k].name;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"どのやることリストの行か"));
        }
        int order = d.order;
        const std::string orderId = labelAbove("Order##steporder");
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputInt(orderId.c_str(), &order)) {
            PushObjectEditUndo();
            // この行を指している目印も一緒に付け替える。
            const std::string from = StepKey(d);
            d.order = std::clamp(order, 1, 99);
            for (GhostDef& ghost : s.ghosts) if (ghost.step == from) ghost.step = StepKey(d);
            changed = true;
        }
        ImGui::SetItemTooltip("%s", U8(u8"何行目か(小さい順に ✓ が付く)。目印の step も一緒に付け替える"));
        textField("Text##steptext", u8"キーボードで遊んでいる時に出す文(例: T を押して、壁の建築モードにしよう)", d.text);
        // コントローラーで遊んでいる時の文(padtext)。キーボードの文だけ直すと、コントローラーでは前の文のままになる(2026-11-11 依頼者指摘)。
        textField("Pad Text##steppadtext", u8"コントローラーで遊んでいる時に出す文。空ならキーボードの文。{BuildWall} {BuildFloor} {BuildStair} {Edit} {ConfirmEdit} などは、その時のボタンの名前に置き換わる。キーボードの文を直したら、こちらも直す", d.padText);
        if (!d.padText.empty()) {
            ImGui::TextDisabled("%s", U8(u8"※ キーボードの文を直したら、コントローラーの文も直してください"));
        }
        // 説明の札と、入力を絞る(2026-11-26。第2回審査会の指摘「1つずつフォーカスし、決定で次へ。その間は入力を絞る」)。
        textField("Intro##stepintro", u8"この行になった時、画面の真ん中に出す説明(空なら出さない)。出ている間はゲームが止まり、決定で閉じる。{Jump} {Sprint} {BuildWall} などはキー/ボタンの名前に置き換わる", d.intro);
        textField("Pad Intro##steppadintro", u8"コントローラーで遊んでいる時の説明。空なら Intro。Intro を直したら、こちらも直す", d.padIntro);
        textField("Allow##stepallow", u8"説明を閉じた後、この行の間だけ使える操作(カンマで): move 移動 / jump ジャンプ / dash ダッシュ / build 建築を持つ・切り替え / place 置く / edit 編集 / destroy 壊す。空なら全部使える。カメラとポーズはいつも使える", d.allow);
        // この行を出す時(2026-12-07 依頼者「次をすぐ出すと切羽詰まって感じる・ジャンプはとげの所まで来たら」)。
        floatField("Delay##stepdelay", u8"前の行ができてから、この行(札と欄の行)を出すまで待つ秒数。0 ならすぐ", d.delay, 0.0f, 10.0f, "%.1f");
        textField("Start##stepstart", u8"この条件を満たすまで、この行を出さない(Done と同じ書き方。例: area:0,0,900..270,400,990 = その範囲に入ったら)。空ならすぐ", d.start);
        textField("Setup##stepsetup", u8"札を出す前にそろえる状態(カンマで): build:wall|floor|stairs その建築を持たせる / focus:preview カメラをプレビューへ向ける / focus:lastbuilt カメラを最後に建てた物へ向けて黄色く光らせる", d.setup);
        textField("Done##stepdone", u8"✓ が付く条件。build:wall|floor|stairs / ghost:目印の名前 / open:開ける目印の名前(通れる穴なら形は問わない) / area:x,y,z..x,y,z / move:距離(この行を出してから歩いた距離。1マス=90) / camera:角度(この行を出してからカメラを動かした角度) / edit:start|pattern|applied / destroy:any(X で壊した)。「A|B」でどちらか", d.done);
        {
            // よく使う条件をそのまま入れる。
            std::vector<std::string> presets = { "build:wall", "build:floor", "build:stairs", "edit:start", "edit:pattern|edit:applied", "edit:applied", "destroy:any" };
            for (const GhostDef& ghost : s.ghosts) presets.push_back("ghost:" + ghost.name);
            for (const GhostDef& ghost : s.ghosts) {
                if (ghost.kind == GhostKind::EditWall || ghost.kind == GhostKind::EditFloor) presets.push_back("open:" + ghost.name);
            }
            if (ImGui::BeginCombo(U8(u8"条件を選ぶ"), U8(u8"(選ぶと上へ入る)"))) {
                for (const std::string& p : presets) {
                    if (ImGui::Selectable(p.c_str(), p == d.done) && p != d.done) {
                        PushObjectEditUndo();
                        d.done = p;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"area: は範囲の数を Done へ直接書く(例 area:0,0,300..270,400,450)"));
        }
        {
            static const char* const kKeys[] = { "", "wall", "floor", "stairs", "wheel", "place", "edit", "confirm", "drag" };
            int current = 0;
            for (int k = 0; k < 9; ++k) if (d.key == kKeys[k]) current = k;
            if (ImGui::BeginCombo("Key", current == 0 ? U8(u8"(なし)") : kKeys[current])) {
                for (int k = 0; k < 9; ++k) {
                    if (ImGui::Selectable(k == 0 ? U8(u8"(なし)") : kKeys[k], k == current) && k != current) {
                        PushObjectEditUndo();
                        d.key = kKeys[k];
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"この行の間、黄色い枠で点滅させる札。wall/floor/stairs=建築バー / wheel=ホイール / place=置く / edit=F 編集 / confirm=F 決定・やめる"));
        }
        break;
    }
    case ObjKind::Ghost: {
        GhostDef& d = s.ghosts[i];
        ImGui::Text("%s", U8(u8"種類 : 練習の目印(黄色の半透明)"));
        const std::string oldName = d.name;
        nameField(d.name);
        RenameGhostRefs(s, oldName, d.name);
        {
            static const char* const kKinds[] = { "wall", "floor", "stairs", "editwall", "editfloor" };
            int kind = static_cast<int>(d.kind);
            if (ImGui::Combo("Kind", &kind, kKinds, 5)) { PushObjectEditUndo(); d.kind = static_cast<GhostKind>(kind); changed = true; }
            ImGui::SetItemTooltip("%s", U8(u8"wall/floor/stairs = そこに置く物の目印 / editwall/editfloor = その壁・床の開けるマスを黄色くする"));
        }
        const auto intField = [&](const char* label, const char8_t* tip, int& v, int lo, int hi) {
            int value = v;
            const std::string id = labelAbove(label);
            if (tip) ImGui::SetItemTooltip("%s", U8(tip));
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputInt(id.c_str(), &value)) {
                PushObjectEditUndo();
                v = std::clamp(value, lo, hi);
                changed = true;
            }
            if (tip) ImGui::SetItemTooltip("%s", U8(tip));
        };
        intField("Grid X##ghostx", u8"建築のマスの番号(X)。SceneView の丸をドラッグでも1マスずつ動く", d.gridX, -200, 200);
        intField("Grid Y##ghosty", u8"段(0 = 地面の高さ)", d.gridY, -20, 40);
        intField("Grid Z##ghostz", u8"建築のマスの番号(Z)", d.gridZ, -200, 200);
        {
            const char* yaws[] = { "0", "1 (90)", "2 (180)", "3 (270)" };
            int yaw = d.yaw;
            if (ImGui::Combo("Yaw", &yaw, yaws, 4)) { PushObjectEditUndo(); d.yaw = yaw; changed = true; }
            ImGui::SetItemTooltip("%s", U8(u8"向き。壁は 0/2 = 面が Z 向き、1/3 = 面が X 向き。階段は登る向き"));
        }
        if (d.kind == GhostKind::EditWall || d.kind == GhostKind::EditFloor) {
            // 開けるマス(押すと 残す ⇔ 開ける)。壁は上の段から、ピースの向きのまま。
            const bool isFloor = (d.kind == GhostKind::EditFloor);
            const EditPatterns::Kind kind = isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall;
            std::uint16_t mask = 0;
            if (!EditPatterns::Catalog::ParseShape(kind, d.cells, mask)) mask = 0;
            const int columns = isFloor ? 2 : 3;
            const int rows = isFloor ? 2 : 3;
            ImGui::TextUnformatted(U8(u8"開けるマス(黄 = 開ける)"));
            for (int r = 0; r < rows; ++r) {
                for (int c = 0; c < columns; ++c) {
                    const int bit = r * columns + c;
                    const bool open = ((mask >> bit) & 1u) != 0;
                    ImGui::PushID(bit);
                    ImGui::PushStyleColor(ImGuiCol_Button, open ? ImVec4(0.95f, 0.80f, 0.15f, 1.0f) : ImVec4(0.35f, 0.35f, 0.38f, 1.0f));
                    if (ImGui::Button(open ? "." : "#", ImVec2(32.0f, 32.0f))) {
                        PushObjectEditUndo();
                        mask = static_cast<std::uint16_t>(mask ^ (1u << bit));
                        d.cells = EditPatterns::Catalog::FormatShape(kind, mask);
                        changed = true;
                    }
                    ImGui::PopStyleColor();
                    ImGui::PopID();
                    if (c + 1 < columns) ImGui::SameLine();
                }
            }
            ImGui::TextDisabled("%s", (std::string("cells=") + (d.cells.empty() ? "-" : d.cells)).c_str());
        }
        {
            // どの行の間だけ出すか。
            std::vector<std::string> keys{ "" };
            for (const StepDef& step : s.steps) keys.push_back(StepKey(step));
            int current = 0;
            for (int k = 1; k < static_cast<int>(keys.size()); ++k) if (keys[k] == d.step) current = k;
            if (ImGui::BeginCombo("Step", current == 0 ? U8(u8"(なし: 出さない)") : keys[current].c_str())) {
                for (int k = 0; k < static_cast<int>(keys.size()); ++k) {
                    if (ImGui::Selectable(k == 0 ? U8(u8"(なし: 出さない)") : keys[k].c_str(), k == current) && k != current) {
                        PushObjectEditUndo();
                        d.step = keys[k];
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::SetItemTooltip("%s", U8(u8"この行が今の行の間だけ出す(リスト名:行の番号)。エディタで止まっている間は全部見える"));
        }
        break;
    }
    default:
        break;
    }

    if (changed) {
        OnObjectsEdited();
    }
}

// =============================================================
//  SceneView
// =============================================================

void StageEditorController::DrawSceneViewObjects() const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    const auto sel = [this](ObjKind k, int i) { return m_objKind == k && m_objIndex == i; };
    for (int i = 0; i < static_cast<int>(s.crushers.size()); ++i) {
        const CrusherDef& d = s.crushers[i];
        const bool on = sel(ObjKind::Crusher, i);
        const Color c = KindColor(1, on);
        Vector3 lo, hi;
        CrusherBounds(d, lo, hi);
        DrawWireBox3D(lo, hi, c, on ? 3.0f : 1.5f);
        if (d.mode == CrusherMode::Trap) {
            DrawWireBox3D(d.triggerMin, d.triggerMax, Color(c.x, c.y * 0.6f, c.z, c.w), on ? 2.5f : 1.2f);
        }
        DrawLine3D(d.respawn, d.respawn + Vector3(0.0f, 120.0f, 0.0f), Color(0.25f, 1.0f, 0.4f, 1.0f), on ? 5.0f : 3.0f);
    }
    for (int i = 0; i < static_cast<int>(s.spikes.size()); ++i) {
        const SpikeDef& d = s.spikes[i];
        const bool on = sel(ObjKind::Spikes, i);
        // 上がるとげは、床の上面から上がりきった時の先までの箱を描く。
        const float topY = d.rise ? d.baseY + d.height : d.killY;
        DrawWireBox3D(Vector3(d.minX, d.baseY, d.minZ), Vector3(d.maxX, topY, d.maxZ), KindColor(3, on), on ? 3.0f : 1.5f);
    }
    for (int i = 0; i < static_cast<int>(s.turrets.size()); ++i) {
        // 砲台: 台の枠と、弾が飛ぶ線(range まで)。
        const TurretDef& d = s.turrets[i];
        const bool on = sel(ObjKind::Turret, i);
        const Vector3 half(32.0f, 32.0f, 32.0f);
        DrawWireBox3D(d.pos - half, d.pos + half, KindColor(3, on), on ? 3.0f : 1.5f);
        DrawLine3D(d.pos, d.pos + StageObjectsIO::TurretDirVector(d.dir) * d.range, KindColor(3, on), on ? 2.5f : 1.0f);
    }
    for (int i = 0; i < static_cast<int>(s.noBuilds.size()); ++i) {
        const NoBuildDef& d = s.noBuilds[i];
        const bool on = sel(ObjKind::NoBuild, i);
        DrawWireBox3D(d.min, d.max, KindColor(4, on), on ? 3.0f : 1.2f);
        // 上面に斜線を入れて「禁止」と分かるようにする。
        const float step = 90.0f;
        for (float t = step; t < (d.max.x - d.min.x) + (d.max.z - d.min.z); t += step) {
            const Vector3 a(d.min.x + std::min(t, d.max.x - d.min.x), d.max.y, d.min.z + std::max(0.0f, t - (d.max.x - d.min.x)));
            const Vector3 b(d.min.x + std::max(0.0f, t - (d.max.z - d.min.z)), d.max.y, d.min.z + std::min(t, d.max.z - d.min.z));
            DrawLine3D(a, b, KindColor(4, on), 1.0f);
        }
    }
    for (int i = 0; i < static_cast<int>(s.guides.size()); ++i) {
        const GuideDef& d = s.guides[i];
        const bool on = sel(ObjKind::Guide, i);
        DrawCircle3D(d.pos + Vector3(0.0f, 3.0f, 0.0f), d.radius, KindColor(5, on), on ? 3.0f : 1.5f);
        DrawLine3D(d.pos, d.pos + Vector3(0.0f, 150.0f, 0.0f), KindColor(5, on), on ? 5.0f : 3.0f);
        if (i + 1 < static_cast<int>(s.guides.size())) {
            DrawLine3D(d.pos + Vector3(0.0f, 5.0f, 0.0f), s.guides[i + 1].pos + Vector3(0.0f, 5.0f, 0.0f), KindColor(5, false), 1.0f);
        }
    }
    for (int i = 0; i < static_cast<int>(s.camCues.size()); ++i) {
        const CamCueDef& d = s.camCues[i];
        const bool on = sel(ObjKind::CamCue, i);
        Vector3 from = m_owner.m_stageSpawnPosition + Vector3(0.0f, 60.0f, 0.0f);
        if (!d.startOnSpawn) {
            DrawWireBox3D(d.triggerMin, d.triggerMax, KindColor(6, on), on ? 3.0f : 1.5f);
            from = (d.triggerMin + d.triggerMax) * 0.5f;
        }
        if (d.style == CamCueStyle::Turn) {
            DrawLine3D(from, d.look, KindColor(6, on), on ? 3.0f : 1.5f);
        }
        else {
            // 演出カメラの通り道のおおよそ(① 上がる → ② 上空を進む → ③ 注目先の斜め上 → 注目先)。
            Vector3 dir = d.look - from;
            dir.y = 0.0f;
            if (dir.LengthSquared() < 1.0f) dir = Vector3(0.0f, 0.0f, 1.0f);
            dir.Normalize();
            const Vector3 up(0.0f, std::max(100.0f, d.height), 0.0f);
            const Vector3 p1 = from - dir * 120.0f + up;
            const Vector3 p2 = (d.style == CamCueStyle::Flyover)
                ? d.look - dir * d.dist + Vector3(0.0f, d.dist * 0.75f, 0.0f) : p1;
            const Color c = KindColor(6, on);
            DrawLine3D(from, p1, c, on ? 3.0f : 1.5f);
            DrawLine3D(p1, p2, c, on ? 3.0f : 1.5f);
            DrawLine3D(p2, d.look, Color(c.x, c.y, c.z, c.w * 0.6f), on ? 2.0f : 1.0f);
        }
    }
    for (int i = 0; i < static_cast<int>(s.texts.size()); ++i) {
        const TextUiDef& d = s.texts[i];
        const bool on = sel(ObjKind::Text, i);
        DrawWireBox3D(d.areaMin, d.areaMax, KindColor(7, on), on ? 3.0f : 1.2f);
    }
    for (int i = 0; i < static_cast<int>(s.markers.size()); ++i) {
        // 目印: 足元から矢印の先までの線と、先の小さな箱。
        const MarkerDef& d = s.markers[i];
        const bool on = sel(ObjKind::Marker, i);
        const Vector3 base = MarkerBase(m_owner, d);
        const Vector3 tip = base + Vector3(0.0f, d.height, 0.0f);
        const Color c(d.color.x, d.color.y, d.color.z, 1.0f);
        DrawLine3D(base, tip, c, on ? 4.0f : 2.0f);
        const float r = 20.0f * std::max(0.2f, d.size);
        DrawWireBox3D(tip - Vector3(r, 0.0f, r), tip + Vector3(r, r * 2.0f, r), c, on ? 3.0f : 1.5f);
    }
    for (int i = 0; i < static_cast<int>(s.lessons.size()); ++i) {
        // やることリストを出し始める範囲。
        const LessonDef& d = s.lessons[i];
        bool on = sel(ObjKind::Lesson, i);
        // 行を選んでいる時も、そのリストの範囲を明るくする。
        if (m_objKind == ObjKind::Step && m_objIndex >= 0 && m_objIndex < static_cast<int>(s.steps.size())) {
            on = on || s.steps[m_objIndex].lesson == d.name;
        }
        DrawWireBox3D(d.areaMin, d.areaMax, KindColor(9, on), on ? 3.0f : 1.2f);
    }
    for (int i = 0; i < static_cast<int>(s.ghosts.size()); ++i) {
        // 目印の箱(見た目の黄色の半透明はゲーム側で描く)。
        const bool on = sel(ObjKind::Ghost, i);
        const BuildingPiecePlacement p = m_owner.MakeLessonGhostPlacement(s.ghosts[i]);
        Vector3 half = p.size * 0.5f;
        if ((p.yawQuarterTurns % 2) != 0) std::swap(half.x, half.z);
        if (p.type == BuildingType::Stairs) half.y = p.size.x * 0.5f;
        DrawWireBox3D(p.position - half, p.position + half, KindColor(11, on), on ? 3.0f : 1.2f);
    }
}

// =============================================================
//  範囲の箱の面ハンドル(SceneView)
// =============================================================

bool StageEditorController::GetObjectBox(ObjKind kind, int index, Vector3& lo, Vector3& hi) const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    switch (kind) {
    case ObjKind::Text:
        if (index < 0 || index >= static_cast<int>(s.texts.size())) return false;
        lo = s.texts[index].areaMin;
        hi = s.texts[index].areaMax;
        return true;
    case ObjKind::NoBuild:
        if (index < 0 || index >= static_cast<int>(s.noBuilds.size())) return false;
        lo = s.noBuilds[index].min;
        hi = s.noBuilds[index].max;
        return true;
    case ObjKind::CamCue:
        if (index < 0 || index >= static_cast<int>(s.camCues.size()) || s.camCues[index].startOnSpawn) return false;
        lo = s.camCues[index].triggerMin;
        hi = s.camCues[index].triggerMax;
        return true;
    case ObjKind::Lesson:
        if (index < 0 || index >= static_cast<int>(s.lessons.size())) return false;
        lo = s.lessons[index].areaMin;
        hi = s.lessons[index].areaMax;
        return true;
    default:
        return false;
    }
}

void StageEditorController::SetObjectBoxFace(ObjKind kind, int index, int face, float value)
{
    Vector3* lo = nullptr;
    Vector3* hi = nullptr;
    StageObjectSet& s = m_owner.m_stageObjects;
    switch (kind) {
    case ObjKind::Text:
        if (index < 0 || index >= static_cast<int>(s.texts.size())) return;
        lo = &s.texts[index].areaMin; hi = &s.texts[index].areaMax;
        break;
    case ObjKind::NoBuild:
        if (index < 0 || index >= static_cast<int>(s.noBuilds.size())) return;
        lo = &s.noBuilds[index].min; hi = &s.noBuilds[index].max;
        break;
    case ObjKind::CamCue:
        if (index < 0 || index >= static_cast<int>(s.camCues.size())) return;
        lo = &s.camCues[index].triggerMin; hi = &s.camCues[index].triggerMax;
        break;
    case ObjKind::Lesson:
        if (index < 0 || index >= static_cast<int>(s.lessons.size())) return;
        lo = &s.lessons[index].areaMin; hi = &s.lessons[index].areaMax;
        break;
    default:
        return;
    }
    // 反対側の面を越えない(最低 10 の厚みを残す)。
    constexpr float kMinSize = 10.0f;
    float* loV[3] = { &lo->x, &lo->y, &lo->z };
    float* hiV[3] = { &hi->x, &hi->y, &hi->z };
    const int axis = std::clamp(face / 2, 0, 2);
    if ((face % 2) == 0) {
        *loV[axis] = std::min(value, *hiV[axis] - kMinSize);
    }
    else {
        *hiV[axis] = std::max(value, *loV[axis] + kMinSize);
    }
}

bool StageEditorController::GetBoxFaceScreen(ObjKind kind, int index, int face, ImVec2& center, ImVec2& axisPixels) const
{
    Vector3 lo, hi;
    if (!m_lastSceneValid || face < 0 || face > 5 || !GetObjectBox(kind, index, lo, hi)) {
        return false;
    }
    const int axis = face / 2;
    Vector3 c = (lo + hi) * 0.5f;
    Vector3 dir(0.0f, 0.0f, 0.0f);
    const float v = (face % 2 == 0) ? (axis == 0 ? lo.x : axis == 1 ? lo.y : lo.z) : (axis == 0 ? hi.x : axis == 1 ? hi.y : hi.z);
    if (axis == 0) { c.x = v; dir.x = 100.0f; }
    else if (axis == 1) { c.y = v; dir.y = 100.0f; }
    else { c.z = v; dir.z = 100.0f; }
    ImVec2 a, b;
    if (!WorldToPanel(c, m_lastSceneView, m_lastSceneProjection, m_lastSceneImageW, m_lastSceneImageH, ImVec2(m_lastSceneImageMinX, m_lastSceneImageMinY), a)
        || !WorldToPanel(c + dir, m_lastSceneView, m_lastSceneProjection, m_lastSceneImageW, m_lastSceneImageH, ImVec2(m_lastSceneImageMinX, m_lastSceneImageMinY), b)) {
        return false;
    }
    center = a;
    axisPixels = ImVec2(b.x - a.x, b.y - a.y);
    return true;
}

void StageEditorController::ApplyBoxFaceDrag(int face, float dxPixels, float dyPixels, bool snap)
{
    // マウスの移動を「軸の画面上の向き」へ射影して、ワールドの移動量(100 あたり何 px か)に直す。
    const float ax = m_boxDrag.axisPixelsX;
    const float ay = m_boxDrag.axisPixelsY;
    const float len2 = ax * ax + ay * ay;
    if (len2 < 4.0f) {
        return;   // 軸がほぼ画面の奥向き: 動かせない
    }
    const float world = (dxPixels * ax + dyPixels * ay) / len2 * 100.0f;
    float value = m_boxDrag.startValue + world;
    if (snap) {
        const float step = std::max(1.0f, m_owner.m_buildGridSpacing) * 0.5f;
        value = std::round(value / step) * step;
    }
    SetObjectBoxFace(m_objKind, m_objIndex, face, value);
    OnObjectsEdited();
}

bool StageEditorController::HandleSceneViewObjectInput(const Matrix4x4& view, const Matrix4x4& projection,
    const ImVec2& imageMin, float imageW, float imageH, float localX, float localY, bool hovered)
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    m_lastSceneView = view;
    m_lastSceneProjection = projection;
    m_lastSceneImageMinX = imageMin.x;
    m_lastSceneImageMinY = imageMin.y;
    m_lastSceneImageW = imageW;
    m_lastSceneImageH = imageH;
    m_lastSceneValid = true;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->PushClipRect(imageMin, ImVec2(imageMin.x + imageW, imageMin.y + imageH), true);
    const ImVec2 mouseNow(imageMin.x + localX, imageMin.y + localY);

    // 選択中の箱の6面に四角いハンドルを出す(掴むとその面だけ動く。Shift で吸着なし)。
    int hoverFace = -1;
    {
        Vector3 lo, hi;
        if (IsObjectSelected() && GetObjectBox(m_objKind, m_objIndex, lo, hi)) {
            float bestFace = kObjHandlePixels * kObjHandlePixels;
            for (int f = 0; f < 6; ++f) {
                ImVec2 c, axisPx;
                if (!GetBoxFaceScreen(m_objKind, m_objIndex, f, c, axisPx)) continue;
                const float dx = c.x - mouseNow.x;
                const float dy = c.y - mouseNow.y;
                if (dx * dx + dy * dy <= bestFace && !m_objDragActive) {
                    bestFace = dx * dx + dy * dy;
                    hoverFace = f;
                }
            }
            for (int f = 0; f < 6; ++f) {
                ImVec2 c, axisPx;
                if (!GetBoxFaceScreen(m_objKind, m_objIndex, f, c, axisPx)) continue;
                const bool hot = (f == hoverFace) || (m_boxDrag.active && m_boxDrag.face == f);
                const ImU32 col = (f / 2 == 0) ? IM_COL32(235, 80, 80, 255) : (f / 2 == 1) ? IM_COL32(90, 220, 90, 255) : IM_COL32(90, 140, 255, 255);
                const float r = hot ? 7.0f : 5.0f;
                dl->AddRectFilled(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col);
                dl->AddRect(ImVec2(c.x - r - 1.0f, c.y - r - 1.0f), ImVec2(c.x + r + 1.0f, c.y + r + 1.0f),
                    hot ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 20, 200), 0.0f, 0, 2.0f);
            }
        }
    }

    // 全オブジェクトの基準点に丸いハンドルを出す(クリックで選択、選択中はドラッグで XZ 移動)。
    struct Handle { ObjKind kind; int index; ImVec2 p; };
    std::vector<Handle> handles;
    const auto add = [&](ObjKind kind, std::size_t count) {
        for (int i = 0; i < static_cast<int>(count); ++i) {
            Vector3 a;
            ImVec2 p;
            // 箱を持つ物は移動ハンドルを箱の中心に出す(底面の中心は下の面ハンドルと重なるため)。
            Vector3 lo, hi;
            const bool box = GetObjectBox(kind, i, lo, hi);
            if (GetObjectAnchor(kind, i, a) && WorldToPanel(box ? (lo + hi) * 0.5f : a, view, projection, imageW, imageH, imageMin, p)) {
                handles.push_back({ kind, i, p });
            }
        }
    };
    add(ObjKind::Crusher, s.crushers.size());
    add(ObjKind::Spikes, s.spikes.size());
    add(ObjKind::Turret, s.turrets.size());
    add(ObjKind::NoBuild, s.noBuilds.size());
    add(ObjKind::Guide, s.guides.size());
    add(ObjKind::CamCue, s.camCues.size());
    add(ObjKind::Text, s.texts.size());
    add(ObjKind::Marker, s.markers.size());
    add(ObjKind::Lesson, s.lessons.size());
    add(ObjKind::Ghost, s.ghosts.size());

    const ImVec2 mouse(imageMin.x + localX, imageMin.y + localY);
    int hoverIndex = -1;
    float best = kObjHandlePixels * kObjHandlePixels;
    for (int h = 0; h < static_cast<int>(handles.size()); ++h) {
        const float dx = handles[h].p.x - mouse.x;
        const float dy = handles[h].p.y - mouse.y;
        const float d2 = dx * dx + dy * dy;
        if (d2 <= best) {
            best = d2;
            hoverIndex = h;
        }
    }
    for (int h = 0; h < static_cast<int>(handles.size()); ++h) {
        const bool on = (handles[h].kind == m_objKind && handles[h].index == m_objIndex);
        const Color c = KindColor(static_cast<int>(handles[h].kind), on);
        const ImU32 col = IM_COL32(static_cast<int>(c.x * 255), static_cast<int>(c.y * 255), static_cast<int>(c.z * 255), 255);
        const float r = on ? 8.0f : 5.5f;
        dl->AddCircleFilled(handles[h].p, r, col);
        dl->AddCircle(handles[h].p, r + 1.5f, (h == hoverIndex) ? IM_COL32(255, 255, 255, 255) : IM_COL32(20, 20, 20, 200), 0, 2.0f);
        if (on) {
            const std::string name = ObjectDisplayName(handles[h].kind, handles[h].index);
            dl->AddText(ImVec2(handles[h].p.x + 10.0f, handles[h].p.y - 8.0f), IM_COL32(255, 255, 255, 255), name.c_str());
        }
    }
    dl->PopClipRect();

    // Delete キー / Ctrl+D(オブジェクト選択中)。
    if (IsObjectSelected() && hovered && !ImGui::GetIO().WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) && CanEditNow()) {
            DeleteSelectedObject();
            return true;
        }
        if (ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false) && CanEditNow()) {
            DuplicateSelectedObject();
            return true;
        }
    }

    // 面ハンドルのドラッグ中。
    if (m_boxDrag.active) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) || !IsObjectSelected()) {
            m_boxDrag.active = false;
            return true;
        }
        ApplyBoxFaceDrag(m_boxDrag.face, mouseNow.x - m_boxDrag.startMouseX, mouseNow.y - m_boxDrag.startMouseY,
            !ImGui::GetIO().KeyShift);
        return true;
    }
    // 面ハンドルを掴む(基準点のハンドルより優先)。
    if (hoverFace >= 0 && hovered && !ImGui::GetIO().KeyAlt && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (CanEditNow()) {
            Vector3 lo, hi;
            ImVec2 c, axisPx;
            if (GetObjectBox(m_objKind, m_objIndex, lo, hi) && GetBoxFaceScreen(m_objKind, m_objIndex, hoverFace, c, axisPx)) {
                PushUndo();
                const int axis = hoverFace / 2;
                const Vector3& v = (hoverFace % 2 == 0) ? lo : hi;
                m_boxDrag.active = true;
                m_boxDrag.face = hoverFace;
                m_boxDrag.startMouseX = mouseNow.x;
                m_boxDrag.startMouseY = mouseNow.y;
                m_boxDrag.axisPixelsX = axisPx.x;
                m_boxDrag.axisPixelsY = axisPx.y;
                m_boxDrag.startValue = (axis == 0) ? v.x : (axis == 1) ? v.y : v.z;
            }
        }
        return true;
    }
    if (hoverFace >= 0 && hovered) {
        return true;   // ハンドルの上ではピースの選択などを拾わない
    }

    // ドラッグ中: 基準点の高さの水平面へマウスを投影して動かす(Shift 無しは半マス単位に吸着)。
    if (m_objDragActive) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_objDragActive = false;
            return true;
        }
        Vector3 hit;
        if (RayToPlane(localX, localY, imageW, imageH, view, projection, m_objDragStartAnchor, Vector3(0.0f, 1.0f, 0.0f), hit)) {
            Vector3 target = m_objDragStartAnchor + (hit - m_objDragStartHit);
            target.y = m_objDragStartAnchor.y;
            if (!ImGui::GetIO().KeyShift) {
                const float step = std::max(1.0f, m_owner.m_buildGridSpacing) * 0.5f;
                target.x = std::round(target.x / step) * step;
                target.z = std::round(target.z / step) * step;
            }
            MoveObjectAnchorTo(m_objKind, m_objIndex, target);
            OnObjectsEdited();
        }
        return true;
    }

    if (hoverIndex < 0 || !hovered || ImGui::GetIO().KeyAlt) {
        return false;
    }
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        const Handle& h = handles[hoverIndex];
        SelectObject(h.kind, h.index);
        if (CanEditNow()) {
            Vector3 anchor;
            Vector3 hit;
            if (GetObjectAnchor(h.kind, h.index, anchor)
                && RayToPlane(localX, localY, imageW, imageH, view, projection, anchor, Vector3(0.0f, 1.0f, 0.0f), hit)) {
                PushUndo();
                m_objDragActive = true;
                m_objDragStartAnchor = anchor;
                m_objDragStartHit = hit;
            }
        }
    }
    return true;
}

// =============================================================
//  GameView(Pause 中)のテキストUIギズモ
// =============================================================

void StageEditorController::ApplyTextUiGizmoDrag(int index, int handle, float startX, float startY, float nowX, float nowY,
    bool snap, const TextUiDef& startDef, float vpX, float vpY, float vpW, float vpH)
{
    if (index < 0 || index >= static_cast<int>(m_owner.m_stageObjects.texts.size()) || vpW < 1.0f || vpH < 1.0f) {
        return;
    }
    TextUiDef& d = m_owner.m_stageObjects.texts[index];
    const float cx = vpX + startDef.posX * vpW;
    const float cy = vpY + startDef.posY * vpH;
    switch (handle) {
    case 1:   // 本体 = 移動
        d.posX = std::clamp(startDef.posX + (nowX - startX) / vpW, 0.0f, 1.0f);
        d.posY = std::clamp(startDef.posY + (nowY - startY) / vpH, 0.0f, 1.0f);
        break;
    case 2: { // 四隅 = 中心からの距離の比で拡大縮小
        const float d0 = std::sqrt((startX - cx) * (startX - cx) + (startY - cy) * (startY - cy));
        const float d1 = std::sqrt((nowX - cx) * (nowX - cx) + (nowY - cy) * (nowY - cy));
        d.scale = std::clamp(startDef.scale * d1 / std::max(1.0f, d0), 0.1f, 8.0f);
        break;
    }
    case 3: { // 上の丸 = 回転(Shift で 15° 刻み)
        const float a0 = std::atan2(startY - cy, startX - cx);
        const float a1 = std::atan2(nowY - cy, nowX - cx);
        float rot = startDef.rot + (a1 - a0) * 180.0f / kPi;
        while (rot > 180.0f) rot -= 360.0f;
        while (rot < -180.0f) rot += 360.0f;
        if (snap) {
            rot = std::round(rot / 15.0f) * 15.0f;
        }
        d.rot = rot;
        break;
    }
    default:
        break;
    }
}

void StageEditorController::HandleTextUiGizmo(const ImVec2& imageMin, const ImVec2& imageSize)
{
    if (!m_playing || !m_editorPaused || m_owner.m_stageObjects.texts.empty()) {
        m_textDrag.active = false;
        return;
    }
    const ImVec2 mouse = ImGui::GetMousePos();
    const bool inImage = mouse.x >= imageMin.x && mouse.x < imageMin.x + imageSize.x
        && mouse.y >= imageMin.y && mouse.y < imageMin.y + imageSize.y;

    if (m_textDrag.active) {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_textDrag.active = false;
            return;
        }
        ApplyTextUiGizmoDrag(m_objIndex, m_textDrag.handle, m_textDrag.startX, m_textDrag.startY, mouse.x, mouse.y,
            ImGui::GetIO().KeyShift, m_textDrag.startDef, imageMin.x, imageMin.y, imageSize.x, imageSize.y);
        return;
    }
    if (!inImage || !ImGui::IsWindowHovered() || !ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        return;
    }

    // 選択中のハンドル(四隅・回転)を先に見る。
    const auto isNearPoint = [&](float x, float y, float r) {
        return (mouse.x - x) * (mouse.x - x) + (mouse.y - y) * (mouse.y - y) <= r * r;
    };
    int handle = 0;
    int index = -1;
    if (m_objKind == ObjKind::Text && m_objIndex >= 0) {
        float q[8], cx = 0.0f, cy = 0.0f, rx = 0.0f, ry = 0.0f;
        if (m_owner.ComputeTextUiQuad(m_objIndex, imageMin.x, imageMin.y, imageSize.x, imageSize.y, q, cx, cy, rx, ry)) {
            if (isNearPoint(rx, ry, 11.0f)) { handle = 3; index = m_objIndex; }
            for (int k = 0; k < 4 && handle == 0; ++k) {
                if (isNearPoint(q[k * 2], q[k * 2 + 1], 9.0f)) { handle = 2; index = m_objIndex; }
            }
        }
    }
    // 次に文字の矩形(上に描いた物=後ろの番号から)。
    if (handle == 0) {
        for (int t = static_cast<int>(m_owner.m_stageObjects.texts.size()) - 1; t >= 0; --t) {
            float q[8], cx = 0.0f, cy = 0.0f, rx = 0.0f, ry = 0.0f;
            if (!m_owner.ComputeTextUiQuad(t, imageMin.x, imageMin.y, imageSize.x, imageSize.y, q, cx, cy, rx, ry)) continue;
            // 凸四角形の内側判定。
            bool inside = true;
            float sign = 0.0f;
            for (int k = 0; k < 4; ++k) {
                const float ax = q[k * 2], ay = q[k * 2 + 1];
                const float bx = q[((k + 1) % 4) * 2], by = q[((k + 1) % 4) * 2 + 1];
                const float cross = (bx - ax) * (mouse.y - ay) - (by - ay) * (mouse.x - ax);
                const float sgn = (cross >= 0.0f) ? 1.0f : -1.0f;
                if (sign == 0.0f) sign = sgn;
                else if (sgn != sign) { inside = false; break; }
            }
            if (inside) { handle = 1; index = t; break; }
        }
    }
    if (handle == 0 || index < 0) {
        return;
    }
    SelectObject(ObjKind::Text, index);
    PushUndo();
    m_textDrag.active = true;
    m_textDrag.handle = handle;
    m_textDrag.startX = mouse.x;
    m_textDrag.startY = mouse.y;
    m_textDrag.startDef = m_owner.m_stageObjects.texts[index];
}

// =============================================================
//  スタート / ゴールのマーカー(objects ファイルの SPAWN / GOAL と同期)
// =============================================================

void StageEditorController::EnsureObjectMarkersCreated()
{
    if (m_objectMarkersCreated) {
        return;
    }
    m_objectMarkersCreated = true;
    if (!m_owner.UsesStageObjects()) {
        return;
    }
    const StageObjectSet& s = m_owner.m_stageObjects;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const auto create = [&](MarkerKind kind, const Vector3& top) {
        BuildingPiecePlacement p;
        p.type = BuildingType::Floor;
        p.isEditable = false;
        p.isFixedGeometry = true;
        p.isMarker = true;
        p.gridSize = g;
        p.size = Vector3(g * 0.5f, 12.0f, g * 0.5f);
        p.wallThickness = 12.0f;
        // マーカーの上面 = スタート/ゴールの足元(PushMarkerOverridesToGame と同じ基準)。
        p.position = Vector3(top.x, top.y - p.size.y * 0.5f, top.z);
        if (BuildingPieceComponent* created = m_owner.CreateStagePiece(p)) {
            const int id = m_nextPieceId++;
            m_pieceIds[created] = id;
            m_pieceMarkers[id] = kind;
            // ファイルから作った目印なので baseline に入れる(入れないと Reset で「追加」扱いになり消える)。
            if (!m_baselineCaptured) {
                m_baseline[id] = created->GetPlacement();
            }
        }
    };
    if (s.hasSpawn) create(MarkerKind::PlayerSpawn, s.spawnPos);
    if (s.hasGoal) create(MarkerKind::Goal, s.goalPos);
}

// =============================================================
//  Apply
// =============================================================

int StageEditorController::CountPersistableEditablePieces() const
{
    int n = 0;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && r.placement.isEditable && r.placement.isFixedGeometry && !r.placement.isMarker) ++n;
    }
    return n;
}

void StageEditorController::AppendEditablePiecesForApply(std::vector<BuildingPiecePlacement>& list) const
{
    // ステージの編集できるピース(isFixedGeometry)だけ。Play 中に建てた壁は含めない。穴は保存しない。
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component || !r.placement.isEditable || !r.placement.isFixedGeometry || r.placement.isMarker) {
            continue;
        }
        list.push_back(r.placement);
    }
}

bool StageEditorController::IsObjectsDirty() const
{
    return m_owner.m_stageObjects != m_objectsBaseline;
}

std::vector<std::string> StageEditorController::GetUnsavedObjectLines() const
{
    if (!m_owner.UsesStageObjects() || !IsObjectsDirty()) {
        return {};
    }
    // 数はファイルと同じ「グリッド 90」の数で出す(ステージの倍率。2026-11-22)。
    StageObjectSet before = m_objectsBaseline;
    StageObjectSet after = m_owner.m_stageObjects;
    const StageScale::Factor toFile = m_owner.m_stageScale.Inverse();
    StageScale::ScaleObjects(before, toFile);
    StageScale::ScaleObjects(after, toFile);
    return StageObjectsIO::DescribeChanges(before, after);
}

void StageEditorController::WriteObjectsForApply()
{
    // PlayerSpawn / Goal マーカーの位置を SPAWN / GOAL へ書き戻す。
    StageObjectSet& s = m_owner.m_stageObjects;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component) continue;
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit == m_pieceMarkers.end()) continue;
        const Vector3 top(r.placement.position.x, r.placement.position.y + r.placement.size.y * 0.5f, r.placement.position.z);
        if (mit->second == MarkerKind::PlayerSpawn) { s.hasSpawn = true; s.spawnPos = top; }
        else if (mit->second == MarkerKind::Goal) { s.hasGoal = true; s.goalPos = top; }
    }
    if (m_owner.SaveStageObjectsFile()) {
        m_objectsBaseline = s;
        AddLog(std::string("[StageEditer] Objects saved: ") + m_owner.GetActiveStageObjectsFileName());
    }
    else {
        AddLog(StageIssue::Level::Error, std::string("[StageEditer] Objects save failed: ") + m_owner.GetActiveStageObjectsFileName());
    }
    m_owner.ApplyStageObjectSpawnGoal();
}

// =============================================================
//  ステージチェック
// =============================================================

void StageEditorController::AppendObjectStageIssues(std::vector<StageIssue>& issues) const
{
    const StageObjectSet& s = m_owner.m_stageObjects;
    const auto issue = [&](StageIssue::Level level, const char* code, const std::string& msg, const Vector3& focus) {
        StageIssue is;
        is.level = level;
        is.code = code;
        is.message = msg;
        is.focus = focus;
        issues.push_back(is);
    };
    // 復活地点が迫る壁の板の動く範囲に入っていないか。
    std::vector<std::pair<std::string, Vector3>> points;
    for (const CrusherDef& d : s.crushers) points.emplace_back(d.name + " respawn", d.respawn);
    if (s.hasSpawn) points.emplace_back("SPAWN", s.spawnPos);
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isRespawnZone) points.emplace_back("RespawnZone", r.placement.respawnPoint);
    }
    for (const CrusherDef& d : s.crushers) {
        Vector3 lo, hi;
        CrusherBounds(d, lo, hi);
        lo.y -= 5.0f;
        for (const auto& pt : points) {
            if (InsideBoxXZ(pt.second, lo, hi, 0.0f)) {
                issue(StageIssue::Level::Error, "OBJ_RESPAWN_IN_CRUSHER", pt.first + U8(u8" が動く壁 ") + d.name + U8(u8" の動く範囲にあります"), pt.second);
            }
        }
        if (d.mode == CrusherMode::Trap) {
            const Vector3 size = d.triggerMax - d.triggerMin;
            if (size.x <= 0.0f || size.y <= 0.0f || size.z <= 0.0f) {
                issue(StageIssue::Level::Warning, "OBJ_TRAP_EMPTY", d.name + U8(u8" のわなの範囲が空です"), d.center);
            }
        }
        const float crushTravel = (d.plates >= 2) ? (d.lane * 0.5f - m_owner.GetPlayerBodyRadius())
                                                   : (d.lane - m_owner.GetPlayerBodyRadius() * 2.0f);
        const float crushTime = std::max(0.0f, crushTravel) / std::max(1.0f, d.closeSpeed);
        char buf[256];
        std::snprintf(buf, sizeof(buf), "%s: %.2fs / walk %.2fs / dash %.2fs", d.name.c_str(), crushTime,
            d.length / std::max(1.0f, m_owner.m_playerMoveSpeed), d.length / std::max(1.0f, m_owner.m_playerSprintSpeed));
        issue(StageIssue::Level::Info, "OBJ_CRUSHER_TIMING", std::string(U8(u8"動く壁の目安 ")) + buf, d.center);
    }
    for (const TextUiDef& t : s.texts) {
        if (t.text.empty()) {
            issue(StageIssue::Level::Error, "OBJ_TEXT_EMPTY", t.name + U8(u8" の文字が空です"), (t.areaMin + t.areaMax) * 0.5f);
        }
    }
    // 練習のやることリスト: 行・目印の指す先が無い時(名前の書き間違いなど)。
    for (const StepDef& step : s.steps) {
        const auto lesson = std::find_if(s.lessons.begin(), s.lessons.end(), [&](const LessonDef& l) { return l.name == step.lesson; });
        const Vector3 focus = (lesson != s.lessons.end()) ? (lesson->areaMin + lesson->areaMax) * 0.5f : m_owner.m_stageSpawnPosition;
        if (lesson == s.lessons.end()) {
            issue(StageIssue::Level::Error, "OBJ_STEP_NO_LESSON", StepKey(step) + U8(u8" のやることリストがありません"), focus);
        }
        std::stringstream parts(step.done);
        std::string part;
        while (std::getline(parts, part, '|')) {
            const bool isGhostCond = part.rfind("ghost:", 0) == 0;
            if (!isGhostCond && part.rfind("open:", 0) != 0) continue;
            const std::string name = part.substr(isGhostCond ? 6 : 5);
            if (std::none_of(s.ghosts.begin(), s.ghosts.end(), [&](const GhostDef& g) { return g.name == name; })) {
                issue(StageIssue::Level::Error, "OBJ_STEP_NO_GHOST", StepKey(step) + U8(u8" の条件の目印 ") + name + U8(u8" がありません"), focus);
            }
        }
    }
    for (const GhostDef& ghost : s.ghosts) {
        if (std::none_of(s.steps.begin(), s.steps.end(), [&](const StepDef& step) { return StepKey(step) == ghost.step; })) {
            issue(StageIssue::Level::Warning, "OBJ_GHOST_NO_STEP", ghost.name + U8(u8" を出す行(") + ghost.step + U8(u8")がありません(出ません)"),
                m_owner.MakeLessonGhostPlacement(ghost).position);
        }
    }
    if (m_owner.UsesStageObjects() && s.guides.empty()) {
        issue(StageIssue::Level::Warning, "OBJ_NO_GUIDE", U8(u8"矢印の中継地点がありません(矢印はゴールだけを指します)"), m_owner.m_stageSpawnPosition);
    }
    if (s.hasGoal) {
        float top = 0.0f;
        if (!m_owner.TryGetFloorTopBelow(s.goalPos + Vector3(0.0f, 5.0f, 0.0f), top) || std::abs(top - s.goalPos.y) > 10.0f) {
            issue(StageIssue::Level::Warning, "OBJ_GOAL_NO_FLOOR", U8(u8"ゴールの真下に床がありません"), s.goalPos);
        }
    }
}

// =============================================================
//  スクリプト
// =============================================================

bool StageEditorController::ExecuteObjectScriptCommand(const std::string& command, std::istringstream& args, std::string& error)
{
    const auto kindFromName = [](const std::string& n) -> ObjKind {
        if (n == "Crusher") return ObjKind::Crusher;
        if (n == "CrusherTrap") return ObjKind::CrusherTrap;
        if (n == "SpikeField" || n == "Spikes") return ObjKind::Spikes;
        if (n == "RisingSpikes") return ObjKind::RisingSpikes;
        if (n == "Turret") return ObjKind::Turret;
        if (n == "NoBuildZone" || n == "NoBuild") return ObjKind::NoBuild;
        if (n == "TextUI" || n == "Text") return ObjKind::Text;
        if (n == "GuidePoint" || n == "Guide") return ObjKind::Guide;
        if (n == "CameraCue" || n == "CamCue") return ObjKind::CamCue;
        if (n == "Marker") return ObjKind::Marker;
        if (n == "Lesson") return ObjKind::Lesson;
        if (n == "LessonGhost" || n == "Ghost") return ObjKind::Ghost;
        return ObjKind::None;
    };
    const auto findByName = [this](const std::string& name, ObjKind& kind, int& index) {
        const StageObjectSet& s = m_owner.m_stageObjects;
        for (int i = 0; i < static_cast<int>(s.crushers.size()); ++i) if (s.crushers[i].name == name) { kind = ObjKind::Crusher; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.spikes.size()); ++i) if (s.spikes[i].name == name) { kind = ObjKind::Spikes; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.turrets.size()); ++i) if (s.turrets[i].name == name) { kind = ObjKind::Turret; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.noBuilds.size()); ++i) if (s.noBuilds[i].name == name) { kind = ObjKind::NoBuild; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.camCues.size()); ++i) if (s.camCues[i].name == name) { kind = ObjKind::CamCue; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.texts.size()); ++i) if (s.texts[i].name == name) { kind = ObjKind::Text; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.guides.size()); ++i) if ("G" + std::to_string(s.guides[i].order) == name) { kind = ObjKind::Guide; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.markers.size()); ++i) if (s.markers[i].name == name) { kind = ObjKind::Marker; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.lessons.size()); ++i) if (s.lessons[i].name == name) { kind = ObjKind::Lesson; index = i; return true; }
        for (int i = 0; i < static_cast<int>(s.ghosts.size()); ++i) if (s.ghosts[i].name == name) { kind = ObjKind::Ghost; index = i; return true; }
        // 行は「リスト名:行の番号」。
        for (int i = 0; i < static_cast<int>(s.steps.size()); ++i) if (StepKey(s.steps[i]) == name) { kind = ObjKind::Step; index = i; return true; }
        return false;
    };

    if (command == "EDITOR_PALETTE_ADD") {
        // 既存のピース用(Plain Wall 等)は元の処理へ回す。オブジェクトの名前だけここで受ける。
        const std::streampos pos = args.tellg();
        std::string name;
        args >> name;
        const ObjKind kind = kindFromName(name);
        if (kind == ObjKind::None) {
            args.clear();
            args.seekg(pos);
            return false;
        }
        if (!GuardEditDuringPlay()) { error = command + ": not editable now"; return true; }
        PaletteAddObject(kind);
        return true;
    }
    if (command == "EDITOR_OBJ_SELECT") {
        std::string name;
        args >> name;
        ObjKind kind = ObjKind::None;
        int index = -1;
        if (!findByName(name, kind, index)) { error = command + ": no object " + name; return true; }
        SelectObject(kind, index);
        return true;
    }
    if (command == "EDITOR_OBJ_MOVE_TO") {
        Vector3 p;
        if (!(args >> p.x >> p.y >> p.z) || !IsObjectSelected()) { error = command + ": bad args or no selection"; return true; }
        PushUndo();
        MoveObjectAnchorTo(m_objKind, m_objIndex, p);
        OnObjectsEdited();
        return true;
    }
    if (command == "EDITOR_OBJ_DELETE") { DeleteSelectedObject(); return true; }
    if (command == "EDITOR_OBJ_DUPLICATE") { DuplicateSelectedObject(); return true; }
    if (command == "EDITOR_OBJ_SET") {
        // EDITOR_OBJ_SET key value(選択中のオブジェクトへ。Undo を積む = Inspector と同じ扱い)
        std::string key, value;
        args >> key;
        std::getline(args, value);
        const std::size_t st = value.find_first_not_of(" \t");
        value = (st == std::string::npos) ? std::string() : value.substr(st);
        if (!IsObjectSelected()) { error = command + ": no selection"; return true; }
        std::string line;
        StageObjectSet& s = m_owner.m_stageObjects;
        const int i = m_objIndex;
        switch (m_objKind) {
        case ObjKind::Crusher: line = StageObjectsIO::FormatCrusher(s.crushers[i]); break;
        case ObjKind::Spikes:  line = StageObjectsIO::FormatSpike(s.spikes[i]); break;
        case ObjKind::Turret:  line = StageObjectsIO::FormatTurret(s.turrets[i]); break;
        case ObjKind::NoBuild: line = StageObjectsIO::FormatNoBuild(s.noBuilds[i]); break;
        case ObjKind::Guide:   line = StageObjectsIO::FormatGuide(s.guides[i]); break;
        case ObjKind::CamCue:  line = StageObjectsIO::FormatCamCue(s.camCues[i]); break;
        case ObjKind::Text:    line = StageObjectsIO::FormatText(s.texts[i]); break;
        case ObjKind::Marker:  line = StageObjectsIO::FormatMarker(s.markers[i]); break;
        case ObjKind::Lesson:  line = StageObjectsIO::FormatLesson(s.lessons[i]); break;
        case ObjKind::Step:    line = StageObjectsIO::FormatStep(s.steps[i]); break;
        case ObjKind::Ghost:   line = StageObjectsIO::FormatGhost(s.ghosts[i]); break;
        default: break;
        }
        StageObjectSet temp;
        std::string parseError;
        if (!StageObjectsIO::ParseLine(line + " " + key + "=" + value, temp, parseError)) { error = command + ": " + parseError; return true; }
        PushUndo();
        switch (m_objKind) {
        case ObjKind::Crusher: s.crushers[i] = temp.crushers.front(); break;
        case ObjKind::Spikes:  s.spikes[i] = temp.spikes.front(); break;
        case ObjKind::Turret:  s.turrets[i] = temp.turrets.front(); break;
        case ObjKind::NoBuild: s.noBuilds[i] = temp.noBuilds.front(); break;
        case ObjKind::Guide:   s.guides[i] = temp.guides.front(); break;
        case ObjKind::CamCue:  s.camCues[i] = temp.camCues.front(); break;
        case ObjKind::Text:    s.texts[i] = temp.texts.front(); break;
        case ObjKind::Marker:  s.markers[i] = temp.markers.front(); break;
        case ObjKind::Lesson: {
            const std::string from = s.lessons[i].name;
            s.lessons[i] = temp.lessons.front();
            RenameLessonRefs(s, from, s.lessons[i].name);
            break;
        }
        case ObjKind::Step:    s.steps[i] = temp.steps.front(); break;
        case ObjKind::Ghost: {
            const std::string from = s.ghosts[i].name;
            s.ghosts[i] = temp.ghosts.front();
            RenameGhostRefs(s, from, s.ghosts[i].name);
            break;
        }
        default: break;
        }
        OnObjectsEdited();
        return true;
    }
    if (command == "EDITOR_KEEP_OBJ_CHANGES") {
        int on = 1;
        args >> on;
        m_keepObjectChangesOnStop = (on != 0);
        return true;
    }
    if (command == "EDITOR_TEXTUI_SELECT") {
        std::string name;
        args >> name;
        ObjKind kind = ObjKind::None;
        int index = -1;
        if (!findByName(name, kind, index) || kind != ObjKind::Text) { error = command + ": no text " + name; return true; }
        SelectObject(kind, index);
        return true;
    }
    if (command == "EDITOR_TEXTUI_DRAG") {
        // EDITOR_TEXTUI_DRAG body|corner|rotate dx dy [shift]。GameView のマウス操作と同じ関数で動かす。
        // Pause していない時はマウスと同じく何もしない。
        std::string handleName, shift;
        float dx = 0.0f, dy = 0.0f;
        if (!(args >> handleName >> dx >> dy)) { error = command + ": bad args"; return true; }
        args >> shift;
        if (m_objKind != ObjKind::Text || m_objIndex < 0) { error = command + ": no text selected"; return true; }
        if (!m_playing || !m_editorPaused) {
            return true;
        }
        const float vpX = m_owner.m_gameUiViewportX, vpY = m_owner.m_gameUiViewportY;
        const float vpW = m_owner.m_gameUiViewportW, vpH = m_owner.m_gameUiViewportH;
        float q[8], cx = 0.0f, cy = 0.0f, rx = 0.0f, ry = 0.0f;
        if (!m_owner.ComputeTextUiQuad(m_objIndex, vpX, vpY, vpW, vpH, q, cx, cy, rx, ry)) { error = command + ": no quad"; return true; }
        int handle = 1;
        float sx = cx, sy = cy;
        if (handleName == "corner") { handle = 2; sx = q[4]; sy = q[5]; }
        else if (handleName == "rotate") { handle = 3; sx = rx; sy = ry; }
        const TextUiDef startDef = m_owner.m_stageObjects.texts[m_objIndex];
        PushUndo();
        ApplyTextUiGizmoDrag(m_objIndex, handle, sx, sy, sx + dx, sy + dy, shift == "shift", startDef, vpX, vpY, vpW, vpH);
        return true;
    }
    if (command == "EDITOR_OBJ_BOX_DRAG") {
        // EDITOR_OBJ_BOX_DRAG face amount [shift]: SceneView の面ハンドルを、その軸の向きへ amount(ワールド単位)ぶん
        // 画面上でドラッグする(画面の px に直してからマウスと同じ関数に通す)。
        // face: -x +x -y +y -z +z。編集できない時(Play 中で Pause していない)はマウスと同じく何もしない。
        std::string faceName, shift;
        float amount = 0.0f;
        if (!(args >> faceName >> amount)) { error = command + ": bad args"; return true; }
        args >> shift;
        const char* names[6] = { "-x", "+x", "-y", "+y", "-z", "+z" };
        int face = -1;
        for (int f = 0; f < 6; ++f) if (faceName == names[f]) face = f;
        Vector3 lo, hi;
        if (face < 0 || !IsObjectSelected() || !GetObjectBox(m_objKind, m_objIndex, lo, hi)) { error = command + ": no box selected"; return true; }
        if (!CanEditNow()) {
            return true;
        }
        ImVec2 c, axisPx;
        if (!GetBoxFaceScreen(m_objKind, m_objIndex, face, c, axisPx)) { error = command + ": face not on screen"; return true; }
        PushUndo();
        const int axis = face / 2;
        const Vector3& v = (face % 2 == 0) ? lo : hi;
        m_boxDrag.face = face;
        m_boxDrag.startMouseX = c.x;
        m_boxDrag.startMouseY = c.y;
        m_boxDrag.axisPixelsX = axisPx.x;
        m_boxDrag.axisPixelsY = axisPx.y;
        m_boxDrag.startValue = (axis == 0) ? v.x : (axis == 1) ? v.y : v.z;
        ApplyBoxFaceDrag(face, axisPx.x * amount / 100.0f, axisPx.y * amount / 100.0f, shift != "shift");
        return true;
    }
    if (command == "EDITOR_ASSERT_OBJ_BOX") {
        // EDITOR_ASSERT_OBJ_BOX min|max x|y|z value [tol]: 選択中の箱の面の値。
        std::string side, axisName;
        float value = 0.0f, tol = 0.5f;
        if (!(args >> side >> axisName >> value)) { error = command + ": bad args"; return true; }
        args >> tol;
        Vector3 lo, hi;
        if (!IsObjectSelected() || !GetObjectBox(m_objKind, m_objIndex, lo, hi)) { error = command + ": no box selected"; return true; }
        const Vector3& v = (side == "min") ? lo : hi;
        const float got = (axisName == "x") ? v.x : (axisName == "y") ? v.y : v.z;
        if (std::fabs(got - value) > tol) {
            error = command + ": " + side + "." + axisName + " want " + std::to_string(value) + " got " + std::to_string(got);
        }
        return true;
    }
    if (command == "EDITOR_ASSERT_ORBIT_DISTANCE_MAX") {
        // F フォーカスの後、オービットカメラの距離がこの値以下か(寄ったか)。
        float maxDistance = 0.0f;
        if (!(args >> maxDistance)) { error = command + ": bad args"; return true; }
        if (m_camera.distance > maxDistance) {
            error = command + ": distance " + std::to_string(m_camera.distance);
        }
        return true;
    }
    if (command == "EDITOR_ASSERT_OBJECTS_FILE") {
        // 書き出した objects ファイルを読み直して、今の値と一致するか(保存の往復)。
        StageObjectSet loaded;
        std::vector<std::string> log;
        if (!StageObjectsIO::Load(m_owner.GetActiveStageObjectsFileName(), loaded, log)) { error = command + ": file not found"; return true; }
        StageObjectSet current = m_owner.m_stageObjects;
        StageScale::ScaleObjects(current, m_owner.m_stageScale.Inverse());   // ファイルはグリッド 90 の数(ステージの倍率)
        std::stable_sort(current.guides.begin(), current.guides.end(), [](const GuideDef& a, const GuideDef& b) { return a.order < b.order; });
        // 書き出しは %.4f なので、比較も同じ精度へ丸めてから行う(読み直した値どうしを比べる)。
        const std::string tmp = m_owner.GetActiveStageObjectsFileName() + ".cmp";
        StageObjectsIO::Save(tmp, current);
        StageObjectSet roundTrip;
        StageObjectsIO::Load(tmp, roundTrip, log);
        std::remove(tmp.c_str());
        if (!(roundTrip == loaded)) { error = command + ": objects file differs from current values"; return true; }
        return true;
    }
    if (command == "EDITOR_ASSERT_LAYOUT_EDITABLE") {
        // EDITOR_ASSERT_LAYOUT_EDITABLE x y z expected(1=その位置の EDITABLE 行がある)
        Vector3 p;
        int expected = 1;
        if (!(args >> p.x >> p.y >> p.z >> expected)) { error = command + ": bad args"; return true; }
        std::ifstream file(m_owner.GetActiveStageLayoutFileName());
        std::string line;
        bool found = false;
        while (std::getline(file, line)) {
            if (line.find("EDITABLE") == std::string::npos) continue;
            std::istringstream ls(line);
            int type = 0;
            Vector3 q;
            if (ls >> type >> q.x >> q.y >> q.z && (q - p).Length() < 1.0f) { found = true; break; }
        }
        if ((found ? 1 : 0) != expected) { error = command + ": expected " + std::to_string(expected); }
        return true;
    }
    if (command == "EDITOR_ASSERT_OBJ_SELECTED") {
        std::string name;
        args >> name;
        const std::string actual = IsObjectSelected() ? ObjectDisplayName(m_objKind, m_objIndex) : std::string("none");
        if (actual != name) error = command + ": want " + name + " got " + actual;
        return true;
    }
    if (command == "EDITOR_ASSERT_STAGE_ERRORS") {
        // EDITOR_ASSERT_STAGE_ERRORS n: 直近のステージチェック(EDITOR_STAGE_CHECK)の Error の数。
        int want = 0;
        args >> want;
        int n = 0;
        std::string first;
        for (const StageIssue& is : m_lastIssues) {
            if (is.level == StageIssue::Level::Error) {
                if (first.empty()) first = is.code + " " + is.message;
                ++n;
            }
        }
        if (n != want) error = command + ": want " + std::to_string(want) + " got " + std::to_string(n) + " (" + first + ")";
        return true;
    }
    if (command == "EDITOR_ASSERT_MARKER_AT") {
        // EDITOR_ASSERT_MARKER_AT spawn|goal x y z tol(マーカーの上面の位置)
        std::string which;
        Vector3 p;
        float tol = 1.0f;
        args >> which >> p.x >> p.y >> p.z >> tol;
        const MarkerKind want = (which == "goal") ? MarkerKind::Goal : MarkerKind::PlayerSpawn;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.component) continue;
            const auto mit = m_pieceMarkers.find(PieceId(r.component));
            if (mit == m_pieceMarkers.end() || mit->second != want) continue;
            const Vector3 top(r.placement.position.x, r.placement.position.y + r.placement.size.y * 0.5f, r.placement.position.z);
            if ((top - p).Length() > tol) error = command + ": marker at (" + std::to_string(top.x) + "," + std::to_string(top.y) + "," + std::to_string(top.z) + ")";
            return true;
        }
        error = command + ": no marker";
        return true;
    }
    return false;
}
