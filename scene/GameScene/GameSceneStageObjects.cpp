// -----------------------------
//  GameScene のうち、ステージオブジェクト(迫る壁・とげ・建築禁止・矢印の中継地点・
//  カメラ演出・テキストUI)に関わる処理をまとめたファイル。
//  仕様: docs/チュートリアルステージ_実装仕様書.md §3.2 / §4 / §7
// -----------------------------
#pragma region インクルード

#include "GameScene.h"

#include <algorithm>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "system/C3DShape.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GoalFlagRenderComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Renderer/SpikeFieldRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/GameSettings.h"
#include "scene/StageEditor/StageEditorController.h"

#if GAME_ENABLE_IMGUI
#include "system/ImGuiSystem.h"
#include "system/imgui/imgui.h"
#endif

#pragma endregion

namespace
{

constexpr float kPi = 3.14159265358979f;
float DegToRad(float d) { return d * kPi / 180.0f; }

// スタート/ゴールの目印の厚み(GameScene.cpp の kStageMarkerHeight と同じ)。
constexpr float kMarkerHeight = 6.0f;

// 迫る壁の板の見た目。石の素材に危険色を混ぜ、レーン側の上端に注意色の帯を付ける。
const Color kCrusherTint(0.85f, 0.30f, 0.15f, 0.55f);
const Color kCrusherStripeTint(0.98f, 0.55f, 0.08f, 0.92f);
constexpr float kCrusherStripeHeight = 14.0f;
constexpr float kCrusherStripeDepth = 3.0f;
// 挟まれてやられる隙間 = 体の直径 + この余裕。
constexpr float kCrushMargin = 2.0f;
// 板が止まる壁として扱う、高さ方向の重なりの最小量(床・天井の板を誤って拾わない)。
constexpr float kCrusherMinVerticalOverlap = 10.0f;

// とげの見た目(旧チュートリアルと同じ色)。
const Color kSpikeFloorColor(0.16f, 0.13f, 0.12f, 1.0f);
const Color kSpikeColor(0.82f, 0.84f, 0.88f, 1.0f);
constexpr float kSpikeFloorThickness = 6.0f;

// 迫る壁の座標系。axis = 板が動く向きの座標、lat = もう一方の水平座標。
struct CrusherFrame
{
    bool axisX = true;
    float c = 0.0f;       // レーン中心(軸方向)
    float lat = 0.0f;     // レーン中心(横方向)
    float halfLen = 0.0f;
    float y0 = 0.0f;      // 板の下面
    float y1 = 0.0f;      // 板の上面
    float open = 0.0f;    // 開いた時の中心から面までの距離
};

CrusherFrame FrameOf(const CrusherDef& d)
{
    CrusherFrame f;
    f.axisX = (d.axis == CrusherAxis::X);
    f.c = f.axisX ? d.center.x : d.center.z;
    f.lat = f.axisX ? d.center.z : d.center.x;
    f.halfLen = std::max(1.0f, d.length) * 0.5f;
    f.y0 = d.center.y + 1.0f;
    f.y1 = f.y0 + std::max(1.0f, d.height);
    f.open = std::max(0.0f, d.lane) * 0.5f;
    return f;
}

float AxisOf(const Vector3& p, bool axisX) { return axisX ? p.x : p.z; }
float LatOf(const Vector3& p, bool axisX) { return axisX ? p.z : p.x; }
Vector3 MakePoint(bool axisX, float a, float y, float l) { return axisX ? Vector3(a, y, l) : Vector3(l, y, a); }

// 建築ピースの AABB(向きが90°/270°なら横幅と奥行きを入れ替える。UpdateRespawnZones と同じ扱い)。
void PieceAabb(const BuildingPiecePlacement& p, Vector3& lo, Vector3& hi)
{
    Vector3 half = p.size * 0.5f;
    if (p.type == BuildingType::Stairs) {
        // 階段は footprint(1マス)× 高さ1マスの箱として扱う。
        half = Vector3(p.size.x * 0.5f, std::max(p.size.x, p.size.z) * 0.5f, p.size.z * 0.5f);
    }
    if ((std::abs(p.yawQuarterTurns) % 2) != 0) {
        std::swap(half.x, half.z);
    }
    lo = p.position - half;
    hi = p.position + half;
}

bool Overlaps(const Vector3& aLo, const Vector3& aHi, const Vector3& bLo, const Vector3& bHi, float minPenetration)
{
    return std::min(aHi.x, bHi.x) - std::max(aLo.x, bLo.x) > minPenetration
        && std::min(aHi.y, bHi.y) - std::max(aLo.y, bLo.y) > minPenetration
        && std::min(aHi.z, bHi.z) - std::max(aLo.z, bLo.z) > minPenetration;
}

bool InsideBox(const Vector3& p, const Vector3& lo, const Vector3& hi)
{
    return p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y && p.z >= lo.z && p.z <= hi.z;
}

float SmoothStep01(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

const char* PhaseName(int phase)
{
    static const char* kNames[] = { "StartDelay", "OpenHold", "Closing", "ClosedHold", "Opening", "Armed" };
    return (phase >= 0 && phase < 6) ? kNames[phase] : "?";
}

}

// =============================================================
//  読み込み・保存
// =============================================================

bool GameScene::PersistsEditablePieces() const
{
    if (m_forcePersistEditablePieces) {
        return true;
    }
    // 旧テストレイアウト・プロトタイプ(編集壁はコードで置く)では保存しない。
    return m_stageObjectsActive && !m_useLegacyTestStage;
}

std::string GameScene::GetActiveStageObjectsFileName() const
{
    return StageObjectsIO::ObjectsFileNameFor(GetActiveStageLayoutFileName());
}

void GameScene::LoadStageObjects()
{
    m_stageObjectsLog.clear();
    StageObjectSet loaded;
    if (!StageObjectsIO::Load(GetActiveStageObjectsFileName(), loaded, m_stageObjectsLog)) {
        m_stageObjectsLog.push_back("objects file not found: " + GetActiveStageObjectsFileName());
        return;
    }
    m_stageObjects = loaded;
}

bool GameScene::SaveStageObjectsFile() const
{
    return StageObjectsIO::Save(GetActiveStageObjectsFileName(), m_stageObjects);
}

void GameScene::ApplyStageObjectSpawnGoal()
{
    if (!m_stageObjectsActive) {
        return;
    }
    if (m_stageObjects.hasSpawn) {
        m_stageSpawnPosition = m_stageObjects.spawnPos;
        if (m_startMarkerObject) {
            m_startMarkerObject->GetTransform().SetPosition(
                Vector3(m_stageSpawnPosition.x, m_stageSpawnPosition.y + kMarkerHeight * 0.5f, m_stageSpawnPosition.z));
        }
    }
    if (m_stageObjects.hasGoal) {
        m_stageGoalPosition = m_stageObjects.goalPos;
        if (!m_hasEditorSpawnOverride) {
            m_goalPosition = m_stageGoalPosition;
        }
        m_goalReachRadius = std::max(1.0f, m_stageObjects.goalRadius);
        if (m_goalMarkerObject) {
            m_goalMarkerObject->GetTransform().SetPosition(
                Vector3(m_goalPosition.x, m_goalPosition.y + kMarkerHeight * 0.5f, m_goalPosition.z));
            if (auto* flag = m_goalMarkerObject->GetComponent<GoalFlagRenderComponent>()) {
                flag->SetPoleHeight(std::max(10.0f, m_stageObjects.goalPole));
                flag->SetFacingYaw(DegToRad(m_stageObjects.goalClothYaw));
            }
        }
    }
    if (m_stageObjects.hasFallDeathY) {
        m_stageFallDeathY = m_stageObjects.fallDeathY;
    }
}

// =============================================================
//  動く物・描く物の作り直し
// =============================================================

void GameScene::DestroyStageObjectRuntime()
{
    for (GameObject* obj : m_stageObjectGameObjects) {
        if (obj) {
            obj->Destroy();
        }
    }
    m_stageObjectGameObjects.clear();
    m_crusherRuntime.clear();
}

void GameScene::RebuildStageObjectRuntime()
{
    // 迫る壁の段階・テキストの表示状態は、数が変わらなければ引き継ぐ(Inspector で値を変えても止まらない)。
    const std::vector<CrusherRuntime> oldCrushers = m_crusherRuntime;
    DestroyStageObjectRuntime();
    if (!m_stageObjectsActive) {
        m_textUiRuntime.clear();
        return;
    }

    // ---- 迫る壁 ----
    auto makeSlabPiece = [this](const char* name, const Color& tint) -> GameObject* {
        GameObject* obj = CreateGameObject(name);
        if (!obj) {
            return nullptr;
        }
        auto* comp = obj->AddComponent<BuildingPieceComponent>();
        if (!comp) {
            obj->Destroy();
            return nullptr;
        }
        comp->SetPreview(false);
        comp->SetMaterialKind(BuildingMaterialKind::Stage);
        comp->SetTint(tint);
        comp->SetColor(Color(tint.x, tint.y, tint.z, 1.0f));
        m_stageObjectGameObjects.push_back(obj);
        return obj;
    };
    m_crusherRuntime.resize(m_stageObjects.crushers.size());
    for (std::size_t i = 0; i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        if (oldCrushers.size() == m_stageObjects.crushers.size()) {
            r = oldCrushers[i];
            r.offA = std::clamp(r.offA, 0.0f, f.open);
            r.offB = std::clamp(r.offB, 0.0f, f.open);
            if (r.phase == CrusherPhase::Armed && d.mode == CrusherMode::Cycle) r.phase = CrusherPhase::OpenHold;
            if (r.phase == CrusherPhase::StartDelay && d.mode == CrusherMode::Trap) r.phase = CrusherPhase::Armed;
            if (r.phase == CrusherPhase::OpenHold && d.mode == CrusherMode::Trap) r.phase = CrusherPhase::Armed;
        }
        else {
            r = CrusherRuntime();
            r.offA = f.open;
            r.offB = f.open;
            r.phase = (d.mode == CrusherMode::Trap) ? CrusherPhase::Armed : CrusherPhase::StartDelay;
        }
        r.slabA = makeSlabPiece("CrusherSlab", kCrusherTint);
        r.slabB = makeSlabPiece("CrusherSlab", kCrusherTint);
        r.stripeA = makeSlabPiece("CrusherStripe", kCrusherStripeTint);
        r.stripeB = makeSlabPiece("CrusherStripe", kCrusherStripeTint);
        UpdateCrusherSlabTransforms(i);
    }

    // ---- とげ ----
    for (const SpikeDef& s : m_stageObjects.spikes) {
        const float cx = (s.minX + s.maxX) * 0.5f;
        const float cz = (s.minZ + s.maxZ) * 0.5f;
        const float w = std::max(1.0f, s.maxX - s.minX);
        const float dz = std::max(1.0f, s.maxZ - s.minZ);
        if (GameObject* plate = CreateGameObject("SpikeFieldFloor")) {
            plate->GetTransform().SetPosition(Vector3(cx, s.baseY, cz));
            if (auto* render = plate->AddComponent<GroundRenderComponent>()) {
                render->SetSize(Vector3(w, kSpikeFloorThickness, dz));
                render->SetColor(kSpikeFloorColor);
            }
            m_stageObjectGameObjects.push_back(plate);
        }
        if (GameObject* spikes = CreateGameObject("SpikeField")) {
            spikes->GetTransform().SetPosition(Vector3(cx, s.baseY + kSpikeFloorThickness * 0.5f, cz));
            if (auto* render = spikes->AddComponent<SpikeFieldRenderComponent>()) {
                render->SetAreaSize(w, dz);
                render->SetSpikeSize(std::max(1.0f, s.radius), std::max(1.0f, s.height));
                render->SetSpacing(std::max(10.0f, s.spacing));
                render->SetColor(kSpikeColor);
            }
            m_stageObjectGameObjects.push_back(spikes);
        }
    }

    // ---- テキストUI・カメラ演出の状態の数を合わせる ----
    m_textUiRuntime.resize(m_stageObjects.texts.size());
    m_stageCuePlayed.resize(m_stageObjects.camCues.size(), false);
    if (m_stageCueActive >= static_cast<int>(m_stageObjects.camCues.size())) {
        StopStageCamCue();
    }
    std::stable_sort(m_stageObjects.guides.begin(), m_stageObjects.guides.end(),
        [](const GuideDef& a, const GuideDef& b) { return a.order < b.order; });
    RequestTextUiGlyphs();
}

void GameScene::UpdateCrusherSlabTransforms(std::size_t index)
{
    if (index >= m_crusherRuntime.size() || index >= m_stageObjects.crushers.size()) {
        return;
    }
    const CrusherDef& d = m_stageObjects.crushers[index];
    const CrusherRuntime& r = m_crusherRuntime[index];
    const CrusherFrame f = FrameOf(d);
    const float t = std::max(1.0f, d.thickness);
    const float h = f.y1 - f.y0;
    const float length = f.halfLen * 2.0f;

    auto place = [&](GameObject* obj, float axisCenter, float y, float sizeY, float depth) {
        if (!obj) return;
        auto* comp = obj->GetComponent<BuildingPieceComponent>();
        if (!comp) return;
        BuildingPiecePlacement p;
        p.type = BuildingType::Wall;
        p.isEditable = false;
        p.isFixedGeometry = true;
        p.size = Vector3(length, sizeY, depth);
        // 箱のローカル Z(厚み)を板が動く向きへ合わせる。軸 Z なら向き0、軸 X なら向き1。
        p.yawQuarterTurns = f.axisX ? 1 : 0;
        p.position = MakePoint(f.axisX, axisCenter, y, f.lat);
        comp->SetPlacement(p);
    };
    const float faceA = f.c - r.offA;
    const float faceB = f.c + r.offB;
    place(r.slabA, faceA - t * 0.5f, f.y0 + h * 0.5f, h, t);
    place(r.slabB, faceB + t * 0.5f, f.y0 + h * 0.5f, h, t);
    const float stripeY = f.y1 - kCrusherStripeHeight * 0.5f - 2.0f;
    place(r.stripeA, faceA + kCrusherStripeDepth * 0.5f - 0.5f, stripeY, kCrusherStripeHeight, kCrusherStripeDepth);
    place(r.stripeB, faceB - kCrusherStripeDepth * 0.5f + 0.5f, stripeY, kCrusherStripeHeight, kCrusherStripeDepth);
}

void GameScene::GetCrusherFaces(std::size_t index, float& faceA, float& faceB) const
{
    faceA = faceB = 0.0f;
    if (index >= m_crusherRuntime.size() || index >= m_stageObjects.crushers.size()) {
        return;
    }
    const CrusherFrame f = FrameOf(m_stageObjects.crushers[index]);
    faceA = f.c - m_crusherRuntime[index].offA;
    faceB = f.c + m_crusherRuntime[index].offB;
}

void GameScene::ResetStageObjectState()
{
    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        r.offA = f.open;
        r.offB = f.open;
        r.timer = 0.0f;
        r.stoppedA = r.stoppedB = false;
        r.phase = (d.mode == CrusherMode::Trap) ? CrusherPhase::Armed : CrusherPhase::StartDelay;
        UpdateCrusherSlabTransforms(i);
    }
    for (TextUiRuntime& t : m_textUiRuntime) {
        t = TextUiRuntime();
    }
    StopStageCamCue();
    m_stageCuePlayed.assign(m_stageObjects.camCues.size(), false);
    m_stageCueSpawnPending = true;
    m_hasDiedSinceRestart = false;
}

// =============================================================
//  迫る壁
// =============================================================

void GameScene::UpdateCrushers(float deltaSeconds)
{
    if (!m_stageObjectsActive || m_crusherRuntime.empty()) {
        return;
    }
    const float dt = std::max(0.0f, deltaSeconds);
    const Vector3 playerPos = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, -99999.0f, 0.0f);

    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        bool moved = false;

        switch (r.phase) {
        case CrusherPhase::StartDelay:
            r.timer += dt;
            if (r.timer >= d.startDelay) {
                r.phase = CrusherPhase::OpenHold;
                r.timer = 0.0f;
            }
            break;
        case CrusherPhase::OpenHold:
            r.timer += dt;
            if (r.timer >= d.openHold) {
                r.phase = CrusherPhase::Closing;
                r.timer = 0.0f;
                r.stoppedA = r.stoppedB = false;
            }
            break;
        case CrusherPhase::Armed: {
            const bool inside = !m_isDying && m_gameState == GameState::Playing
                && InsideBox(playerPos, d.triggerMin, d.triggerMax);
            if (inside) {
                r.phase = CrusherPhase::Closing;
                r.timer = 0.0f;
                r.stoppedA = r.stoppedB = false;
            }
            break;
        }
        case CrusherPhase::Closing: {
            // 各板を中心へ動かす。今回動く範囲に「壁」があれば、その手前で止める。
            const float step = std::max(0.0f, d.closeSpeed) * dt;
            auto limitByWalls = [&](bool sideA, float currentOff, float wantedOff) {
                float limitOff = wantedOff;
                const float currentFace = sideA ? (f.c - currentOff) : (f.c + currentOff);
                for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
                    const BuildingPiecePlacement& p = rec.placement;
                    // 壁・床・階段で止まる(9/19 依頼者指定: 床と階段も壁と同じく突っかい棒になる)。
                    if (p.isMarker || p.isRespawnZone || !rec.component) {
                        continue;
                    }
                    if (p.type == BuildingType::Wall) {
                        if (!std::any_of(p.wallCells.begin(), p.wallCells.end(), [](bool on) { return on; })) {
                            continue;
                        }
                    }
                    else if (p.type == BuildingType::Floor) {
                        if (!std::any_of(p.floorCells.begin(), p.floorCells.end(), [](bool on) { return on; })) {
                            continue;
                        }
                    }
                    else if (p.type != BuildingType::Stairs) {
                        continue;
                    }
                    Vector3 lo, hi;
                    PieceAabb(p, lo, hi);
                    if (p.type == BuildingType::Floor) {
                        // 床は薄い板なので、板の高さの中(下端・上端から 10 以上内側)にある時だけ止まる。
                        // 足元の床(板の下端と同じ高さ)では止めない。
                        const float midY = (lo.y + hi.y) * 0.5f;
                        if (midY < f.y0 + kCrusherMinVerticalOverlap || midY > f.y1 - kCrusherMinVerticalOverlap) continue;
                    }
                    else if (std::min(hi.y, f.y1) - std::max(lo.y, f.y0) < kCrusherMinVerticalOverlap) {
                        continue;
                    }
                    const float latLo = f.axisX ? lo.z : lo.x;
                    const float latHi = f.axisX ? hi.z : hi.x;
                    if (std::min(latHi, f.lat + f.halfLen) - std::max(latLo, f.lat - f.halfLen) <= 0.5f) continue;
                    const float aLo = f.axisX ? lo.x : lo.z;
                    const float aHi = f.axisX ? hi.x : hi.z;
                    if (sideA) {
                        // マイナス側の板は +方向へ動く。面より前(+側)にある壁の手前(aLo)で止まる。
                        if (aLo < currentFace - 0.5f) continue;
                        const float faceLimit = aLo - 0.5f;
                        limitOff = std::max(limitOff, f.c - faceLimit);
                    }
                    else {
                        if (aHi > currentFace + 0.5f) continue;
                        const float faceLimit = aHi + 0.5f;
                        limitOff = std::max(limitOff, faceLimit - f.c);
                    }
                }
                return limitOff;
            };
            if (!r.stoppedA) {
                float next = std::max(0.0f, r.offA - step);
                const float limited = limitByWalls(true, r.offA, next);
                if (limited > next) { next = std::min(limited, r.offA); r.stoppedA = true; }
                if (next <= 0.0f) { next = 0.0f; r.stoppedA = true; }
                r.offA = next;
                moved = true;
            }
            if (!r.stoppedB) {
                float next = std::max(0.0f, r.offB - step);
                const float limited = limitByWalls(false, r.offB, next);
                if (limited > next) { next = std::min(limited, r.offB); r.stoppedB = true; }
                if (next <= 0.0f) { next = 0.0f; r.stoppedB = true; }
                r.offB = next;
                moved = true;
            }
            if (r.stoppedA && r.stoppedB) {
                r.phase = CrusherPhase::ClosedHold;
                r.timer = 0.0f;
            }
            break;
        }
        case CrusherPhase::ClosedHold:
            r.timer += dt;
            if (r.timer >= d.closedHold) {
                r.phase = CrusherPhase::Opening;
                r.timer = 0.0f;
            }
            break;
        case CrusherPhase::Opening: {
            const float step = std::max(0.0f, d.openSpeed) * dt;
            r.offA = std::min(f.open, r.offA + step);
            r.offB = std::min(f.open, r.offB + step);
            moved = true;
            if (r.offA >= f.open && r.offB >= f.open) {
                r.phase = (d.mode == CrusherMode::Trap) ? CrusherPhase::Armed : CrusherPhase::OpenHold;
                r.timer = 0.0f;
            }
            break;
        }
        }
        if (moved) {
            UpdateCrusherSlabTransforms(i);
        }
    }
}

// -----------------------------
//  カメラの遮蔽掃査に、迫る壁の板(左右2枚)を加える。建築ピースと同じく、板に当たる手前でカメラを止める。
//  板を半径ぶん膨らませた箱と線分の交差で求める(角だけ少し早めに当たるが、カメラを板へ入れない側なので問題ない)。
// -----------------------------
bool GameScene::FindNearestCrusherHitDistance(const Vector3& origin, const Vector3& direction, float maxDistance,
    float radius, float& outDistance) const
{
    if (!m_stageObjectsActive || m_crusherRuntime.empty()) {
        return false;
    }

    bool hit = false;
    float best = maxDistance;
    const auto testBox = [&](const Vector3& lo, const Vector3& hi) {
        float tMin = 0.0f;
        float tMax = best;
        const float o[3] = { origin.x, origin.y, origin.z };
        const float d[3] = { direction.x, direction.y, direction.z };
        const float bl[3] = { lo.x, lo.y, lo.z };
        const float bh[3] = { hi.x, hi.y, hi.z };
        for (int axis = 0; axis < 3; ++axis) {
            if (std::abs(d[axis]) < 1e-6f) {
                if (o[axis] < bl[axis] || o[axis] > bh[axis]) {
                    return;   // この軸で箱の外を平行に通る
                }
                continue;
            }
            float t0 = (bl[axis] - o[axis]) / d[axis];
            float t1 = (bh[axis] - o[axis]) / d[axis];
            if (t0 > t1) {
                std::swap(t0, t1);
            }
            tMin = std::max(tMin, t0);
            tMax = std::min(tMax, t1);
            if (tMin > tMax) {
                return;
            }
        }
        best = tMin;
        hit = true;
    };

    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        const CrusherFrame f = FrameOf(d);
        const float t = std::max(1.0f, d.thickness);
        float faceA = 0.0f;
        float faceB = 0.0f;
        GetCrusherFaces(i, faceA, faceB);
        const float latMin = f.lat - f.halfLen - radius;
        const float latMax = f.lat + f.halfLen + radius;
        const float yMin = f.y0 - radius;
        const float yMax = f.y1 + radius;
        const auto slab = [&](float a0, float a1) {
            const Vector3 lo = MakePoint(f.axisX, a0 - radius, yMin, latMin);
            const Vector3 hi = MakePoint(f.axisX, a1 + radius, yMax, latMax);
            testBox(lo, hi);
        };
        slab(faceA - t, faceA);
        slab(faceB, faceB + t);
    }

    if (hit) {
        outDistance = best;
    }
    return hit;
}

// -----------------------------
//  体(円柱)と板の当たり。動く板に押された時は一緒に押し出し、左右の面の間隔が
//  体の直径より狭くなったら押しつぶされてやられる(直前の復活地点へ)。
//  ※ CLAUDE.md の「押し出しは採用しない」は床の板と頭の当たりの話。動く物は押し出す。
// -----------------------------
void GameScene::ResolvePlayerVsCrushers()
{
    if (!m_stageObjectsActive || m_crusherRuntime.empty() || !m_playerObject
        || m_isDying || m_gameState != GameState::Playing) {
        return;
    }
    Vector3 pos = m_playerObject->GetTransform().GetPosition();
    // 迫る壁の板は体の高さをまるごと覆うので、体(脚・胴)のいちばん太い段で見る。
    const float radius = std::max(1.0f, GetPlayerBodyRadius());
    const float height = std::max(1.0f, m_playerCollisionHeight);
    bool changed = false;

    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        const CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        if (pos.y >= f.y1 || pos.y + height <= f.y0) {
            continue;   // 高さが重ならない
        }
        const float t = std::max(1.0f, d.thickness);
        const float faceA = f.c - r.offA;
        const float faceB = f.c + r.offB;
        const float latMin = f.lat - f.halfLen;
        const float latMax = f.lat + f.halfLen;

        auto pushOut = [&](float a0, float a1) {
            float a = AxisOf(pos, f.axisX);
            float l = LatOf(pos, f.axisX);
            const float ca = std::clamp(a, a0, a1);
            const float cl = std::clamp(l, latMin, latMax);
            float da = a - ca;
            float dl = l - cl;
            const float dist2 = da * da + dl * dl;
            if (dist2 >= radius * radius) {
                return;
            }
            if (dist2 > 1e-6f) {
                const float dist = std::sqrt(dist2);
                const float push = radius - dist;
                a += da / dist * push;
                l += dl / dist * push;
            }
            else {
                // 中心が板の中: 一番浅い面の方へ出す。
                const float toA0 = a - a0 + radius;
                const float toA1 = a1 - a + radius;
                const float toL0 = l - latMin + radius;
                const float toL1 = latMax - l + radius;
                const float m = std::min(std::min(toA0, toA1), std::min(toL0, toL1));
                if (m == toA0) a = a0 - radius;
                else if (m == toA1) a = a1 + radius;
                else if (m == toL0) l = latMin - radius;
                else l = latMax + radius;
            }
            const Vector3 np = MakePoint(f.axisX, a, pos.y, l);
            pos.x = np.x;
            pos.z = np.z;
            changed = true;
        };
        pushOut(faceA - t, faceA);
        pushOut(faceB, faceB + t);

        // やられる判定: レーンの長さの内側で、左右の面の間隔が体の直径より狭い。
        const float a = AxisOf(pos, f.axisX);
        const float l = LatOf(pos, f.axisX);
        const bool inLane = l >= latMin && l <= latMax && a >= faceA - t && a <= faceB + t;
        if (d.kill && inLane && (faceB - faceA) < radius * 2.0f + kCrushMargin) {
            if (changed) {
                m_playerObject->GetTransform().SetPosition(pos);
            }
            KillPlayer(DeathCause::Crush, d.respawn);
            return;
        }
    }
    if (changed) {
        m_playerObject->GetTransform().SetPosition(pos);
    }
}

// =============================================================
//  とげ・建築禁止
// =============================================================

void GameScene::UpdateSpikeFields()
{
    if (!m_stageObjectsActive || !m_playerObject || m_isDying || m_gameState != GameState::Playing) {
        return;
    }
    const Vector3 p = m_playerObject->GetTransform().GetPosition();
    for (const SpikeDef& s : m_stageObjects.spikes) {
        if (p.x >= s.minX && p.x <= s.maxX && p.z >= s.minZ && p.z <= s.maxZ && p.y < s.killY) {
            KillPlayer(DeathCause::Spike, GetStageSpawnPosition());
            return;
        }
    }
}

bool GameScene::IsPlacementBlockedByStageObjects(const BuildingPiecePlacement& placement) const
{
    return GetStagePlacementBlock(placement) != StagePlacementBlock::None;
}

GameScene::StagePlacementBlock GameScene::GetStagePlacementBlock(const BuildingPiecePlacement& placement) const
{
    if (!m_stageObjectsActive) {
        return StagePlacementBlock::None;
    }
    Vector3 lo, hi;
    PieceAabb(placement, lo, hi);

    // ステージの範囲の外には置けない。床・階段はマスが全部範囲の中、
    // グリッド線上の壁は線の両側のマスのどちらかが範囲の中なら置ける(外周の線の上も可)。
    if (IsStageBoundsEnabled() && !m_stageBounds.IsEmpty()) {
        bool inside = false;
        if (placement.type == BuildingType::Wall) {
            // 長い向きは縁を少し削り(隣のマスに触れない)、薄い向きは少し膨らませる(線の両側を見る)。
            constexpr float kThin = 10.0f;
            const auto adjust = [](float& a, float& b) {
                if (b - a < kThin) { a -= 2.0f; b += 2.0f; }
                else { a += 2.0f; b -= 2.0f; }
            };
            float x0 = lo.x, x1 = hi.x, z0 = lo.z, z1 = hi.z;
            adjust(x0, x1);
            adjust(z0, z1);
            inside = m_stageBounds.TouchesRect(x0, z0, x1, z1);
        }
        else {
            inside = m_stageBounds.IsRectInside(lo.x, lo.z, hi.x, hi.z);
        }
        if (!inside) {
            return StagePlacementBlock::OutsideStage;
        }
    }

    for (const NoBuildDef& n : m_stageObjects.noBuilds) {
        if (Overlaps(lo, hi, n.min, n.max, 0.5f)) {
            return StagePlacementBlock::NoBuildZone;
        }
    }
    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        const CrusherFrame f = FrameOf(d);
        const float t = std::max(1.0f, d.thickness);
        float faceA = 0.0f, faceB = 0.0f;
        GetCrusherFaces(i, faceA, faceB);
        const float slabs[2][2] = { { faceA - t, faceA }, { faceB, faceB + t } };
        for (const auto& s : slabs) {
            const Vector3 sLo = MakePoint(f.axisX, s[0], f.y0, f.lat - f.halfLen);
            const Vector3 sHi = MakePoint(f.axisX, s[1], f.y1, f.lat + f.halfLen);
            const Vector3 boxLo(std::min(sLo.x, sHi.x), f.y0, std::min(sLo.z, sHi.z));
            const Vector3 boxHi(std::max(sLo.x, sHi.x), f.y1, std::max(sLo.z, sHi.z));
            if (Overlaps(lo, hi, boxLo, boxHi, 0.5f)) {
                return StagePlacementBlock::Crusher;
            }
        }
    }
    return StagePlacementBlock::None;
}

// =============================================================
//  ステージの範囲(外へ出られない・外に建築できない)
// =============================================================

bool GameScene::IsStageBoundsEnabled() const
{
    return m_stageObjectsActive && !m_isCreateStageMode && m_gameState == GameState::Playing;
}

void GameScene::RebuildStageBoundsIfNeeded()
{
    // 範囲 = ステージの床・階段のマス + とげ床の範囲。ステージの壁は外周の線の上に立つので含めない。
    // ピースの数や位置が変わった時(エディタで直した等)だけ作り直す。見分けは足し合わせた値で行う。
    const bool enabled = IsStageBoundsEnabled();
    double signature = enabled ? 1.0 : 0.0;
    const float cellSize = std::max(1.0f, m_buildGridSpacing);
    if (enabled) {
        signature += static_cast<double>(cellSize) * 7.0;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            const BuildingPiecePlacement& p = record.placement;
            if (!record.component || record.component->IsPlayerPlaced()
                || p.type == BuildingType::Wall || p.isMarker || p.isRespawnZone) {
                continue;
            }
            signature += 1.0 + static_cast<double>(p.position.x) * 0.013 + static_cast<double>(p.position.z) * 0.029
                + static_cast<double>(p.size.x) * 0.0017 + static_cast<double>(p.size.z) * 0.0031
                + static_cast<double>(p.yawQuarterTurns) * 0.37;
        }
        for (const SpikeDef& s : m_stageObjects.spikes) {
            signature += 1000.0 + static_cast<double>(s.minX + s.maxX) * 0.011 + static_cast<double>(s.minZ + s.maxZ) * 0.023;
        }
    }
    if (signature == m_stageBoundsSignature) {
        return;
    }
    m_stageBoundsSignature = signature;
    m_stageBounds.Clear();
    m_stageBounds.SetCellSize(cellSize);
    if (!enabled) {
        return;
    }
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        const BuildingPiecePlacement& p = record.placement;
        if (!record.component || record.component->IsPlayerPlaced()
            || p.type == BuildingType::Wall || p.isMarker || p.isRespawnZone) {
            continue;
        }
        Vector3 lo, hi;
        PieceAabb(p, lo, hi);
        m_stageBounds.AddRect(lo.x, lo.z, hi.x, hi.z);
    }
    for (const SpikeDef& s : m_stageObjects.spikes) {
        m_stageBounds.AddRect(s.minX, s.minZ, s.maxX, s.maxZ);
    }
}

// =============================================================
//  矢印の中継地点(旧チュートリアルの UpdateTutorialGuide と同じ判定を、objects の GUIDE で行う)
// =============================================================

void GameScene::UpdateStageGuide()
{
    if (!m_stageObjectsActive || !m_playerObject || m_stageObjects.guides.empty()) {
        return;
    }
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    for (std::size_t index = m_guideWaypointIndex; index < m_stageObjects.guides.size(); ++index) {
        const GuideDef& g = m_stageObjects.guides[index];
        const float reach = std::max(1.0f, g.radius);
        Vector3 offset = playerPosition - g.pos;
        const float offsetY = offset.y;
        offset.y = 0.0f;
        if (std::abs(offsetY) > gridSize) {
            continue;   // 別の高さにいる間は通過扱いにしない
        }
        const Vector3 previous = (index == 0) ? m_stageSpawnPosition : m_stageObjects.guides[index - 1].pos;
        Vector3 incoming = g.pos - previous;
        incoming.y = 0.0f;
        const float incomingLength = incoming.Length();
        const float along = (incomingLength > 0.0001f) ? offset.Dot(incoming) / incomingLength : -reach * 2.0f;
        // 「手前の縁を越えた」は、来る道の近く(横に 半径の2倍 以内)にいる時だけ。
        // ステージ1 のようにルートがスタートの近くへ戻ってくる形だと、遠く離れた所でも越えた扱いになるため。
        const float lateralSq = offset.LengthSquared() - along * along;
        const bool nearIncomingLine = lateralSq <= (reach * 2.0f) * (reach * 2.0f);
        if (offset.LengthSquared() <= reach * reach || (along >= -reach && nearIncomingLine)) {
            m_guideWaypointIndex = index + 1;
        }
    }
}

// =============================================================
//  カメラ演出(汎用版。向けて・止めて・戻す + 視野角のズーム)
// =============================================================

void GameScene::UpdateStageCamCues(float deltaSeconds)
{
    if (!m_stageObjectsActive || !m_tpsCamera || !m_playerObject) {
        return;
    }
    if (m_stageCueActive < 0) {
        if (m_gameState != GameState::Playing || m_isDying) {
            return;
        }
        // カメラ演出 OFF(資料の Before 撮影用)の時は新しく始めない。
        if (!m_cameraCueEnabled) {
            m_stageCueSpawnPending = false;
            return;
        }
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        for (int i = 0; i < static_cast<int>(m_stageObjects.camCues.size()); ++i) {
            const CamCueDef& q = m_stageObjects.camCues[i];
            const bool played = (i < static_cast<int>(m_stageCuePlayed.size())) && m_stageCuePlayed[i];
            if (q.once && played) {
                continue;
            }
            const bool fire = q.startOnSpawn ? m_stageCueSpawnPending : InsideBox(p, q.triggerMin, q.triggerMax);
            if (fire && !(q.startOnSpawn == false && played)) {
                StartStageCamCue(i);
                break;
            }
        }
        m_stageCueSpawnPending = false;
        if (m_stageCueActive < 0) {
            return;
        }
    }

    const CamCueDef& q = m_stageObjects.camCues[m_stageCueActive];
    m_stageCueElapsed += std::max(0.0f, deltaSeconds);
    const float turn = std::max(0.01f, q.turn);
    const float hold = std::max(0.0f, q.hold);
    const float ret = std::max(0.01f, q.ret);
    const float t = m_stageCueElapsed;
    if (t >= turn + hold + ret) {
        StopStageCamCue();
        return;
    }
    float blend = 1.0f;
    float zoom = SmoothStep01(t / std::max(0.01f, q.zoomIn));
    if (t < turn) {
        blend = SmoothStep01(t / turn);
    }
    else if (t >= turn + hold) {
        blend = 1.0f - SmoothStep01((t - turn - hold) / ret);
        zoom = std::min(zoom, blend);
    }
    const float yawDelta = std::atan2(std::sin(m_stageCueTargetYaw - m_stageCueStartYaw),
                                      std::cos(m_stageCueTargetYaw - m_stageCueStartYaw));
    m_tpsCamera->SetYaw(m_stageCueStartYaw + yawDelta * blend);
    m_tpsCamera->SetPitch(m_stageCueStartPitch + (m_stageCueTargetPitch - m_stageCueStartPitch) * blend);
    m_tpsCamera->SetMouseLookEnabled(false);
    CameraFov::SetDegrees(CameraFov::kDefaultDegrees + (q.zoomFov - CameraFov::kDefaultDegrees) * zoom);
    if (q.lock) {
        GameSettings::GetInstance().SetInputSuppressed(true);
        m_stageCueSuppressingInput = true;
    }
}

void GameScene::StartStageCamCue(int index)
{
    // ゲームモード(難易度)でカメラ演出を行わないことがある。
    if (!IsHintEnabled(HintKind::CameraCue)) {
        return;
    }
    if (!m_tpsCamera || index < 0 || index >= static_cast<int>(m_stageObjects.camCues.size())) {
        return;
    }
    if (static_cast<int>(m_stageCuePlayed.size()) <= index) {
        m_stageCuePlayed.resize(m_stageObjects.camCues.size(), false);
    }
    m_stageCuePlayed[index] = true;
    m_stageCueActive = index;
    m_stageCueElapsed = 0.0f;
    m_stageCueStartYaw = m_tpsCamera->GetYaw();
    m_stageCueStartPitch = m_tpsCamera->GetPitch();
    const Vector3 toTarget = m_stageObjects.camCues[index].look - m_tpsCamera->GetPivotPosition();
    const float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    m_stageCueTargetYaw = (horizontal > 0.001f) ? std::atan2(toTarget.x, toTarget.z) : m_stageCueStartYaw;
    m_stageCueTargetPitch = std::clamp(std::atan2(toTarget.y, std::max(horizontal, 0.001f)), -1.3f, 1.3f);
}

void GameScene::StopStageCamCue()
{
    if (m_stageCueActive >= 0 && m_tpsCamera) {
        m_tpsCamera->SetYaw(m_stageCueStartYaw);
        m_tpsCamera->SetPitch(m_stageCueStartPitch);
    }
    m_stageCueActive = -1;
    m_stageCueElapsed = 0.0f;
    CameraFov::Reset();
    if (m_stageCueSuppressingInput) {
        GameSettings::GetInstance().SetInputSuppressed(false);
        m_stageCueSuppressingInput = false;
    }
}

// =============================================================
//  テキストUI
// =============================================================

void GameScene::UpdateTextUi(float deltaSeconds)
{
    if (!m_stageObjectsActive || !m_playerObject) {
        return;
    }
    const float dt = std::max(0.0f, deltaSeconds);
    const Vector3 p = m_playerObject->GetTransform().GetPosition();
    if (m_textUiRuntime.size() != m_stageObjects.texts.size()) {
        m_textUiRuntime.resize(m_stageObjects.texts.size());
    }
    for (std::size_t i = 0; i < m_stageObjects.texts.size(); ++i) {
        const TextUiDef& d = m_stageObjects.texts[i];
        TextUiRuntime& r = m_textUiRuntime[i];
        const Vector3 size = d.areaMax - d.areaMin;
        const bool alwaysInArea = size.x <= 0.0f || size.y <= 0.0f || size.z <= 0.0f;
        const bool inArea = alwaysInArea || InsideBox(p, d.areaMin, d.areaMax);
        if (!inArea) {
            r.armed = true;
        }
        switch (r.state) {
        case 0:   // 待ち
            if (inArea && r.armed && !(d.once && r.shown)) {
                r.state = 1;
                r.sinceEnter = 0.0f;
                r.shown = true;
                r.armed = false;
            }
            break;
        case 1:   // フェードイン
            r.sinceEnter += dt;
            r.alpha = (d.fadeIn > 0.0f) ? std::min(1.0f, r.alpha + dt / d.fadeIn) : 1.0f;
            if (!inArea || (d.seconds > 0.0f && r.sinceEnter >= d.seconds)) {
                r.state = 3;
            }
            else if (r.alpha >= 1.0f) {
                r.state = 2;
            }
            break;
        case 2:   // 表示中
            r.sinceEnter += dt;
            r.alpha = 1.0f;
            if (!inArea || (d.seconds > 0.0f && r.sinceEnter >= d.seconds)) {
                r.state = 3;
            }
            break;
        case 3:   // フェードアウト
            r.alpha = (d.fadeOut > 0.0f) ? std::max(0.0f, r.alpha - dt / d.fadeOut) : 0.0f;
            if (r.alpha <= 0.0f) {
                r.alpha = 0.0f;
                r.state = d.once ? 4 : 0;
            }
            break;
        default:
            break;
        }
    }
}

void GameScene::RequestTextUiGlyphs() const
{
#if GAME_ENABLE_IMGUI
    for (const TextUiDef& d : m_stageObjects.texts) {
        ImGuiSystem::RequestHudGlyphs(d.text.c_str());
    }
#endif
}

bool GameScene::ComputeTextUiQuad(int index, float vpX, float vpY, float vpW, float vpH,
                                  float outCorners[8], float& centerX, float& centerY,
                                  float& rotHandleX, float& rotHandleY) const
{
#if GAME_ENABLE_IMGUI
    if (index < 0 || index >= static_cast<int>(m_stageObjects.texts.size()) || vpW < 1.0f || vpH < 1.0f) {
        return false;
    }
    const TextUiDef& d = m_stageObjects.texts[index];
    ImFont* font = ImGuiSystem::GetHudFont(ImGuiSystem::HudFont::Display);
    if (!font) font = ImGui::GetFont();
    if (!font) return false;
    const float fontPx = std::max(1.0f, d.size * d.scale * (vpH / 720.0f));
    const ImVec2 ts = font->CalcTextSizeA(fontPx, FLT_MAX, 0.0f, d.text.empty() ? " " : d.text.c_str());
    centerX = vpX + d.posX * vpW;
    centerY = vpY + d.posY * vpH;
    constexpr float kPad = 6.0f;
    const float hw = ts.x * 0.5f + kPad;
    const float hh = ts.y * 0.5f + kPad;
    const float rad = DegToRad(d.rot);
    const float c = std::cos(rad);
    const float s = std::sin(rad);
    const float local[4][2] = { { -hw, -hh }, { hw, -hh }, { hw, hh }, { -hw, hh } };
    for (int k = 0; k < 4; ++k) {
        outCorners[k * 2 + 0] = centerX + local[k][0] * c - local[k][1] * s;
        outCorners[k * 2 + 1] = centerY + local[k][0] * s + local[k][1] * c;
    }
    // 回転のハンドルは上辺の中央から、さらに上へ 28px。
    const float up = hh + 28.0f;
    rotHandleX = centerX + up * s;
    rotHandleY = centerY - up * c;
    return true;
#else
    (void)index; (void)vpX; (void)vpY; (void)vpW; (void)vpH; (void)outCorners;
    (void)centerX; (void)centerY; (void)rotHandleX; (void)rotHandleY;
    return false;
#endif
}

#if GAME_ENABLE_GAME_UI
void GameScene::DrawStageTextUi()
{
    // ゲームモード(難易度)でステージのテキスト演出を出さないことがある。
    if (!IsHintEnabled(HintKind::StageText)) {
        return;
    }
    if (!m_stageObjectsActive || m_stageObjects.texts.empty()) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    GetGameUiViewport(vpX, vpY, vpW, vpH);
    const bool editorPaused = m_isStageEditorEditor && m_editor && m_editor->IsPlaying() && m_editor->IsEditorFrozenByPause();

    ImFont* font = ImGuiSystem::GetHudFont(ImGuiSystem::HudFont::Display);
    if (!font) font = ImGui::GetFont();
    if (!font) return;
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), true);

    for (int i = 0; i < static_cast<int>(m_stageObjects.texts.size()); ++i) {
        const TextUiDef& d = m_stageObjects.texts[i];
        float alpha = (i < static_cast<int>(m_textUiRuntime.size())) ? m_textUiRuntime[i].alpha : 0.0f;
        if (editorPaused) {
            // Pause 中は範囲・時間に関係なく全て出す(選んでいない物は薄く)。
            alpha = (i == m_textUiGizmoSelected) ? 1.0f : 0.5f;
        }
        if (alpha <= 0.001f || d.text.empty()) {
            continue;
        }
        const float fontPx = std::max(1.0f, d.size * d.scale * (vpH / 720.0f));
        const ImVec2 ts = font->CalcTextSizeA(fontPx, FLT_MAX, 0.0f, d.text.c_str());
        const ImVec2 center(vpX + d.posX * vpW, vpY + d.posY * vpH);
        const ImVec2 topLeft(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f);
        const int vtxStart = drawList->VtxBuffer.Size;
        if (d.shadow) {
            const float off = std::max(1.0f, fontPx * 0.04f);
            drawList->AddText(font, fontPx, ImVec2(topLeft.x + off, topLeft.y + off),
                IM_COL32(0, 0, 0, static_cast<int>(153.0f * alpha * d.color.w)), d.text.c_str());
        }
        const ImU32 col = IM_COL32(
            static_cast<int>(std::clamp(d.color.x, 0.0f, 1.0f) * 255.0f),
            static_cast<int>(std::clamp(d.color.y, 0.0f, 1.0f) * 255.0f),
            static_cast<int>(std::clamp(d.color.z, 0.0f, 1.0f) * 255.0f),
            static_cast<int>(std::clamp(d.color.w * alpha, 0.0f, 1.0f) * 255.0f));
        drawList->AddText(font, fontPx, topLeft, col, d.text.c_str());
        // 回転: 今描いた頂点を文字の中心で回す。
        if (std::abs(d.rot) > 0.001f) {
            const float rad = DegToRad(d.rot);
            const float c = std::cos(rad);
            const float s = std::sin(rad);
            for (int v = vtxStart; v < drawList->VtxBuffer.Size; ++v) {
                ImVec2& pt = drawList->VtxBuffer[v].pos;
                const float x = pt.x - center.x;
                const float y = pt.y - center.y;
                pt = ImVec2(center.x + x * c - y * s, center.y + x * s + y * c);
            }
        }
    }

    // Pause 中の GameView ギズモ(選んでいるテキストの枠・四隅の拡大縮小・上の丸で回転)。
    if (editorPaused && m_textUiGizmoSelected >= 0) {
        float corners[8];
        float cx = 0.0f, cy = 0.0f, rx = 0.0f, ry = 0.0f;
        if (ComputeTextUiQuad(m_textUiGizmoSelected, vpX, vpY, vpW, vpH, corners, cx, cy, rx, ry)) {
            const ImU32 lineCol = IM_COL32(90, 200, 255, 255);
            for (int k = 0; k < 4; ++k) {
                const int n = (k + 1) % 4;
                drawList->AddLine(ImVec2(corners[k * 2], corners[k * 2 + 1]),
                    ImVec2(corners[n * 2], corners[n * 2 + 1]), lineCol, 2.0f);
            }
            for (int k = 0; k < 4; ++k) {
                const ImVec2 cp(corners[k * 2], corners[k * 2 + 1]);
                drawList->AddRectFilled(ImVec2(cp.x - 6.0f, cp.y - 6.0f), ImVec2(cp.x + 6.0f, cp.y + 6.0f), IM_COL32(255, 255, 255, 255));
                drawList->AddRect(ImVec2(cp.x - 6.0f, cp.y - 6.0f), ImVec2(cp.x + 6.0f, cp.y + 6.0f), lineCol, 0.0f, 0, 2.0f);
            }
            const ImVec2 topMid((corners[0] + corners[2]) * 0.5f, (corners[1] + corners[3]) * 0.5f);
            drawList->AddLine(topMid, ImVec2(rx, ry), lineCol, 2.0f);
            drawList->AddCircleFilled(ImVec2(rx, ry), 8.0f, IM_COL32(255, 255, 255, 255));
            drawList->AddCircle(ImVec2(rx, ry), 8.0f, lineCol, 0, 2.0f);
        }
    }
    drawList->PopClipRect();
}
#endif

// =============================================================
//  自走検証用コマンド
// =============================================================
#if GAME_ENABLE_DEBUG_UI
bool GameScene::ExecuteStageObjectScriptCommand(const std::string& command, std::istringstream& args)
{
    const auto fail = [this](const std::string& message) {
        m_debugScriptStatus = message;
        m_debugScriptActive = false;
    };
    const auto ok = [this](const std::string& command) {
        m_debugScriptStatus = command + ": OK";
    };
    const auto restOfLine = [&args]() {
        std::string rest;
        std::getline(args, rest);
        const std::size_t start = rest.find_first_not_of(" \t");
        return (start == std::string::npos) ? std::string() : rest.substr(start);
    };
    const auto findCrusher = [this](const std::string& name) -> int {
        for (int i = 0; i < static_cast<int>(m_stageObjects.crushers.size()); ++i) {
            if (m_stageObjects.crushers[i].name == name) return i;
        }
        return -1;
    };
    const auto findText = [this](const std::string& name) -> int {
        for (int i = 0; i < static_cast<int>(m_stageObjects.texts.size()); ++i) {
            if (m_stageObjects.texts[i].name == name) return i;
        }
        return -1;
    };

    if (command == "EXPECT_FAIL") {
        // EXPECT_FAIL <コマンド>: そのコマンドが失敗することを確かめる(期待値を逆にした時に FAIL するかの確認用)。
        // 失敗すれば OK で先へ進み、成功してしまったらスクリプトを止める。
        const std::string inner = restOfLine();
        ExecuteDebugScriptLine(inner);
        if (!m_debugScriptActive) {
            m_debugScriptActive = true;
            m_debugScriptStatus = "EXPECT_FAIL: OK (" + m_debugScriptStatus + ")";
        }
        else {
            fail("EXPECT_FAIL: command passed unexpectedly: " + inner);
        }
        return true;
    }
    if (command == "ASSERT_STAGE_BOUNDS") {
        // ASSERT_STAGE_BOUNDS <x> <z> <0|1>: その点がステージの範囲の中(1)か外(0)か。
        float x = 0.0f, z = 0.0f;
        int expected = 0;
        if (!(args >> x >> z >> expected)) {
            fail("ASSERT_STAGE_BOUNDS: bad args");
            return true;
        }
        const int actual = m_stageBounds.ContainsPoint(x, z) ? 1 : 0;
        const std::string detail = " (cells=" + std::to_string(m_stageBounds.GetCellCount())
            + " enabled=" + std::to_string(IsStageBoundsEnabled() ? 1 : 0) + ")";
        if (actual != expected) {
            fail("ASSERT_STAGE_BOUNDS: expected " + std::to_string(expected) + " actual " + std::to_string(actual) + detail);
        }
        else {
            m_debugScriptStatus = "ASSERT_STAGE_BOUNDS: OK" + detail;
        }
        return true;
    }
    if (command == "OBJ_PARSE_EXPECT_FAIL") {
        // 壊れた行・未知の種類の行を読み飛ばせるか(F-6)。ParseLine が false を返せば OK。
        const std::string line = restOfLine();
        StageObjectSet temp;
        std::string error;
        if (StageObjectsIO::ParseLine(line, temp, error)) fail(command + ": parsed unexpectedly: " + line);
        else ok(command);
        return true;
    }
    if (command == "OBJ_ADD") {
        const std::string line = restOfLine();
        std::string error;
        if (!StageObjectsIO::ParseLine(line, m_stageObjects, error)) {
            fail("OBJ_ADD: " + error);
            return true;
        }
        StageObjectsIO::MakeNamesUnique(m_stageObjects);
        m_stageObjectsActive = true;
        RebuildStageObjectRuntime();
        ApplyStageObjectSpawnGoal();
        ok(command);
        return true;
    }
    if (command == "OBJ_CLEAR") {
        m_stageObjects = StageObjectSet();
        RebuildStageObjectRuntime();
        ok(command);
        return true;
    }
    if (command == "OBJ_SET") {
        std::string name, key;
        args >> name >> key;
        const std::string value = restOfLine();
        // 対象を今の値で1行に書き、その後ろに「key=value」を足して読み直す(後のキーが勝つ)。
        std::string line;
        int kind = -1, index = -1;
        for (int i = 0; i < static_cast<int>(m_stageObjects.crushers.size()); ++i) if (m_stageObjects.crushers[i].name == name) { kind = 0; index = i; line = StageObjectsIO::FormatCrusher(m_stageObjects.crushers[i]); }
        for (int i = 0; i < static_cast<int>(m_stageObjects.spikes.size()); ++i) if (m_stageObjects.spikes[i].name == name) { kind = 1; index = i; line = StageObjectsIO::FormatSpike(m_stageObjects.spikes[i]); }
        for (int i = 0; i < static_cast<int>(m_stageObjects.noBuilds.size()); ++i) if (m_stageObjects.noBuilds[i].name == name) { kind = 2; index = i; line = StageObjectsIO::FormatNoBuild(m_stageObjects.noBuilds[i]); }
        for (int i = 0; i < static_cast<int>(m_stageObjects.camCues.size()); ++i) if (m_stageObjects.camCues[i].name == name) { kind = 3; index = i; line = StageObjectsIO::FormatCamCue(m_stageObjects.camCues[i]); }
        for (int i = 0; i < static_cast<int>(m_stageObjects.texts.size()); ++i) if (m_stageObjects.texts[i].name == name) { kind = 4; index = i; line = StageObjectsIO::FormatText(m_stageObjects.texts[i]); }
        if (kind < 0) {
            fail("OBJ_SET: no object " + name);
            return true;
        }
        StageObjectSet temp;
        std::string error;
        if (!StageObjectsIO::ParseLine(line + " " + key + "=" + value, temp, error)) {
            fail("OBJ_SET: " + error);
            return true;
        }
        switch (kind) {
        case 0: m_stageObjects.crushers[index] = temp.crushers.front(); break;
        case 1: m_stageObjects.spikes[index] = temp.spikes.front(); break;
        case 2: m_stageObjects.noBuilds[index] = temp.noBuilds.front(); break;
        case 3: m_stageObjects.camCues[index] = temp.camCues.front(); break;
        case 4: m_stageObjects.texts[index] = temp.texts.front(); break;
        }
        RebuildStageObjectRuntime();
        ok(command);
        return true;
    }
    if (command == "ASSERT_OBJ_COUNT") {
        std::string type;
        std::size_t expected = 0;
        args >> type >> expected;
        std::size_t actual = 0;
        if (type == "crusher") actual = m_stageObjects.crushers.size();
        else if (type == "spikes") actual = m_stageObjects.spikes.size();
        else if (type == "nobuild") actual = m_stageObjects.noBuilds.size();
        else if (type == "guide") actual = m_stageObjects.guides.size();
        else if (type == "camcue") actual = m_stageObjects.camCues.size();
        else if (type == "textui") actual = m_stageObjects.texts.size();
        else { fail("ASSERT_OBJ_COUNT: unknown type " + type); return true; }
        if (actual != expected) {
            fail("ASSERT_OBJ_COUNT: " + type + " want " + std::to_string(expected) + " got " + std::to_string(actual));
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CRUSHER_PHASE" || command == "CRUSHER_FORCE_PHASE") {
        std::string name, phase;
        args >> name >> phase;
        const int i = findCrusher(name);
        if (i < 0 || i >= static_cast<int>(m_crusherRuntime.size())) { fail(command + ": no crusher " + name); return true; }
        int want = -1;
        for (int k = 0; k < 6; ++k) if (phase == PhaseName(k)) want = k;
        if (want < 0) { fail(command + ": unknown phase " + phase); return true; }
        CrusherRuntime& r = m_crusherRuntime[i];
        if (command == "CRUSHER_FORCE_PHASE") {
            r.phase = static_cast<CrusherPhase>(want);
            r.timer = 0.0f;
            r.stoppedA = r.stoppedB = false;
            if (r.phase == CrusherPhase::OpenHold || r.phase == CrusherPhase::Armed || r.phase == CrusherPhase::StartDelay) {
                const CrusherFrame f = FrameOf(m_stageObjects.crushers[i]);
                r.offA = r.offB = f.open;
                UpdateCrusherSlabTransforms(i);
            }
            ok(command);
        }
        else if (static_cast<int>(r.phase) != want) {
            fail(command + ": " + name + " want " + phase + " got " + PhaseName(static_cast<int>(r.phase)));
        }
        else ok(command);
        return true;
    }
    if (command == "WAIT_CRUSHER") {
        // WAIT_CRUSHER name phase timeoutMs: 指定の段階になるまで待つ(時間の揺れで落ちないように)。
        std::string name, phase;
        float timeoutMs = 5000.0f;
        args >> name >> phase >> timeoutMs;
        const int i = findCrusher(name);
        int want = -1;
        for (int k = 0; k < 6; ++k) if (phase == PhaseName(k)) want = k;
        if (i < 0 || want < 0 || i >= static_cast<int>(m_crusherRuntime.size())) { fail(command + ": bad args"); return true; }
        static std::size_t s_waitLine = static_cast<std::size_t>(-1);
        static std::chrono::steady_clock::time_point s_waitStart;
        const auto now = std::chrono::steady_clock::now();
        if (s_waitLine != m_debugScriptIndex) {
            s_waitLine = m_debugScriptIndex;
            s_waitStart = now;
        }
        if (static_cast<int>(m_crusherRuntime[i].phase) == want) {
            s_waitLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        const float elapsedMs = std::chrono::duration<float, std::milli>(now - s_waitStart).count();
        if (elapsedMs > timeoutMs) {
            s_waitLine = static_cast<std::size_t>(-1);
            fail(command + ": " + name + " did not reach " + phase + " (now " + PhaseName(static_cast<int>(m_crusherRuntime[i].phase)) + ")");
            return true;
        }
        // 同じ行を次のフレームでもう一度実行する。
        --m_debugScriptIndex;
        m_debugScriptYield = true;   // 次のフレームでこの行をもう一度実行する
        m_debugScriptStatus = command + ": waiting";
        return true;
    }
    if (command == "WAIT_POS") {
        // WAIT_POS x|y|z >=|<= value timeoutMs: キャラの座標が条件を満たすまで待つ(通しプレイの自走用)。
        std::string axis, op;
        float value = 0.0f, timeoutMs = 10000.0f;
        if (!(args >> axis >> op >> value >> timeoutMs)) { fail(command + ": bad args"); return true; }
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        const float v = (axis == "x") ? p.x : (axis == "y") ? p.y : p.z;
        const bool reached = (op == ">=") ? (v >= value) : (v <= value);
        static std::size_t s_waitLine = static_cast<std::size_t>(-1);
        static std::chrono::steady_clock::time_point s_waitStart;
        const auto now = std::chrono::steady_clock::now();
        if (s_waitLine != m_debugScriptIndex) {
            s_waitLine = m_debugScriptIndex;
            s_waitStart = now;
        }
        if (reached) {
            s_waitLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        if (std::chrono::duration<float, std::milli>(now - s_waitStart).count() > timeoutMs) {
            s_waitLine = static_cast<std::size_t>(-1);
            fail(command + ": " + axis + "=" + std::to_string(v) + " did not reach " + op + " " + std::to_string(value)
                + " pos=(" + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(p.z) + ")");
            return true;
        }
        --m_debugScriptIndex;
        m_debugScriptYield = true;   // 次のフレームでこの行をもう一度実行する
        m_debugScriptStatus = command + ": waiting";
        return true;
    }
    if (command == "WAIT_GAME_STATE") {
        // WAIT_GAME_STATE playing|clear|gameover timeoutMs: その状態になった瞬間に次へ進む。
        // 通常プレイではクリアすると次のフレームでクリア画面へ切り替わるため、WAIT の後では確かめられない。
        std::string want;
        float timeoutMs = 5000.0f;
        args >> want >> timeoutMs;
        const char* actual = (m_gameState == GameState::Playing) ? "playing"
            : (m_gameState == GameState::Clear) ? "clear" : "gameover";
        static std::size_t s_waitLine = static_cast<std::size_t>(-1);
        static std::chrono::steady_clock::time_point s_waitStart;
        const auto now = std::chrono::steady_clock::now();
        if (s_waitLine != m_debugScriptIndex) {
            s_waitLine = m_debugScriptIndex;
            s_waitStart = now;
        }
        if (want == actual) {
            s_waitLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        if (std::chrono::duration<float, std::milli>(now - s_waitStart).count() > timeoutMs) {
            s_waitLine = static_cast<std::size_t>(-1);
            fail(command + ": want " + want + " got " + actual);
            return true;
        }
        --m_debugScriptIndex;
        m_debugScriptYield = true;   // 次のフレームでこの行をもう一度実行する
        m_debugScriptStatus = command + ": waiting";
        return true;
    }
    if (command == "ASSERT_CRUSHER_GAP") {
        std::string name;
        float lo = 0.0f, hi = 0.0f;
        args >> name >> lo >> hi;
        const int i = findCrusher(name);
        if (i < 0) { fail(command + ": no crusher " + name); return true; }
        float a = 0.0f, b = 0.0f;
        GetCrusherFaces(i, a, b);
        const float gap = b - a;
        if (gap < lo || gap > hi) {
            fail(command + ": " + name + " gap " + std::to_string(gap) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_CAUSE") {
        std::string want;
        args >> want;
        std::string actual = "none";
        if (m_hasDiedSinceRestart) {
            actual = (m_lastDeathCause == DeathCause::Spike) ? "spike"
                : (m_lastDeathCause == DeathCause::Fall) ? "fall" : "crush";
        }
        if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    if (command == "CLEAR_DEATH_CAUSE") {
        m_hasDiedSinceRestart = false;
        ok(command);
        return true;
    }
    if (command == "ASSERT_TEXTUI_VISIBLE" || command == "ASSERT_TEXTUI_ALPHA") {
        std::string name;
        args >> name;
        const int i = findText(name);
        if (i < 0 || i >= static_cast<int>(m_textUiRuntime.size())) { fail(command + ": no text " + name); return true; }
        const float alpha = m_textUiRuntime[i].alpha;
        if (command == "ASSERT_TEXTUI_VISIBLE") {
            int want = 0;
            args >> want;
            const int actual = alpha > 0.001f ? 1 : 0;
            if (actual != want) fail(command + ": " + name + " want " + std::to_string(want) + " alpha " + std::to_string(alpha));
            else ok(command);
        }
        else {
            float lo = 0.0f, hi = 1.0f;
            args >> lo >> hi;
            if (alpha < lo || alpha > hi) fail(command + ": " + name + " alpha " + std::to_string(alpha));
            else ok(command);
        }
        return true;
    }
    if (command == "ASSERT_TEXTUI_PARAM") {
        std::string name, key;
        float lo = 0.0f, hi = 0.0f;
        args >> name >> key >> lo >> hi;
        const int i = findText(name);
        if (i < 0) { fail(command + ": no text " + name); return true; }
        const TextUiDef& d = m_stageObjects.texts[i];
        float v = 0.0f;
        if (key == "posX") v = d.posX;
        else if (key == "posY") v = d.posY;
        else if (key == "scale") v = d.scale;
        else if (key == "rot") v = d.rot;
        else if (key == "size") v = d.size;
        else if (key == "absRot") v = std::abs(d.rot);
        else if (key == "rotMod15") v = std::fmod(std::abs(d.rot) + 0.0001f, 15.0f);
        else { fail(command + ": unknown key " + key); return true; }
        if (v < lo || v > hi) fail(command + ": " + name + "." + key + " = " + std::to_string(v));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_OBJ_LINE_CONTAINS") {
        // ASSERT_OBJ_LINE_CONTAINS name text: そのオブジェクトを objects ファイルの書式で書いた1行に text が含まれるか。
        std::string name;
        args >> name;
        const std::string want = restOfLine();
        std::string line;
        for (const auto& d : m_stageObjects.crushers) if (d.name == name) line = StageObjectsIO::FormatCrusher(d);
        for (const auto& d : m_stageObjects.spikes) if (d.name == name) line = StageObjectsIO::FormatSpike(d);
        for (const auto& d : m_stageObjects.noBuilds) if (d.name == name) line = StageObjectsIO::FormatNoBuild(d);
        for (const auto& d : m_stageObjects.camCues) if (d.name == name) line = StageObjectsIO::FormatCamCue(d);
        for (const auto& d : m_stageObjects.texts) if (d.name == name) line = StageObjectsIO::FormatText(d);
        if (line.empty()) fail(command + ": no object " + name);
        else if (line.find(want) == std::string::npos) fail(command + ": '" + want + "' not in " + line);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_GAME_FPS") {
        // ASSERT_GAME_FPS min: ImGui の平均フレームレート。Debug は最適化無しなので基準を 0.5 倍に緩める
        // (性能を見たいのは Develop / Release。エディタの ASSERT_MIN_FPS と同じ考え方)。
        float want = 60.0f;
        args >> want;
#if !defined(NDEBUG)
        want *= 0.5f;
#endif
#if GAME_ENABLE_IMGUI
        const float fps = ImGui::GetIO().Framerate;
#else
        const float fps = 0.0f;
#endif
        if (fps + 1.0f < want) fail(command + ": got " + std::to_string(fps) + " want " + std::to_string(want));
        else m_debugScriptStatus = command + ": OK " + std::to_string(fps);
        return true;
    }
    if (command == "ASSERT_CAMERA_FOV") {
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        const float v = CameraFov::GetDegrees();
        if (v < lo || v > hi) fail(command + ": fov " + std::to_string(v));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CAMCUE_ACTIVE") {
        std::string want;
        args >> want;
        const std::string actual = (m_stageCueActive >= 0 && m_stageCueActive < static_cast<int>(m_stageObjects.camCues.size()))
            ? m_stageObjects.camCues[m_stageCueActive].name : std::string("none");
        if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_GUIDE_TARGET") {
        Vector3 want;
        float tol = 1.0f;
        args >> want.x >> want.y >> want.z >> tol;
        const Vector3 actual = GetGuideTargetPosition();
        if ((actual - want).Length() > tol) {
            fail(command + ": got (" + std::to_string(actual.x) + "," + std::to_string(actual.y) + "," + std::to_string(actual.z) + ")");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_POS") {
        Vector3 want;
        float tol = 1.0f;
        args >> want.x >> want.y >> want.z >> tol;
        const Vector3 actual = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        if ((actual - want).Length() > tol) {
            fail(command + ": got (" + std::to_string(actual.x) + "," + std::to_string(actual.y) + "," + std::to_string(actual.z) + ")");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_POS_RANGE") {
        // ASSERT_POS_RANGE axis min max(axis = x / y / z)
        std::string axis;
        float lo = 0.0f, hi = 0.0f;
        args >> axis >> lo >> hi;
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        const float v = (axis == "x") ? p.x : (axis == "y") ? p.y : p.z;
        if (v < lo || v > hi) fail(command + ": " + axis + "=" + std::to_string(v) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        else ok(command);
        return true;
    }
    if (command == "ASSERT_STAGE_ID") {
        std::string want;
        args >> want;
        const std::string actual = GetCurrentStageDebugName();
        if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    // チュートリアルの記録(PlayerProgress)。自走検証では debug_output/PlayerProgress.txt を使う。
    if (command == "PROGRESS_RESET") {
        PlayerProgress::Reset();
        ok(command);
        return true;
    }
    if (command == "PROGRESS_RELOAD") {
        PlayerProgress::Reload();
        ok(command);
        return true;
    }
    if (command == "ASSERT_STAGE_UNLOCKED") {
        // ASSERT_STAGE_UNLOCKED <ステージ名> <0|1>  … ステージセレクトで選べるか
        std::string name;
        int want = 0;
        args >> name >> want;
        StageId stageId = StageId::Tutorial;
        if (!TryParseStageDebugName(name, stageId)) {
            fail(command + ": unknown stage " + name);
            return true;
        }
        const bool actual = IsStageUnlocked(stageId);
        if (actual != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_NEXT_STAGE") {
        // ASSERT_NEXT_STAGE <クリアしたステージ> <次のステージ|none>  … クリア画面の「次のステージへ」の行き先
        std::string clearedName, want;
        args >> clearedName >> want;
        StageId cleared = StageId::Tutorial;
        if (!TryParseStageDebugName(clearedName, cleared)) {
            fail(command + ": unknown stage " + clearedName);
            return true;
        }
        StageId next = StageId::Tutorial;
        const std::string actual = TryGetNextStageId(cleared, next) ? GetStageDebugName(next) : "none";
        if (actual != want) fail(command + ": " + clearedName + " want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_LAYOUT_LINES" || command == "ASSERT_EDITABLE_LINES") {
        std::size_t want = 0;
        args >> want;
        std::ifstream file(GetActiveStageLayoutFileName());
        std::size_t lines = 0, editable = 0;
        std::string line;
        while (std::getline(file, line)) {
            if (line.find_first_not_of(" \t\r") == std::string::npos) continue;
            ++lines;
            if (line.find("EDITABLE") != std::string::npos) ++editable;
        }
        const std::size_t actual = (command == "ASSERT_LAYOUT_LINES") ? lines : editable;
        if (actual != want) fail(command + ": want " + std::to_string(want) + " got " + std::to_string(actual));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_AIMED") {
        // ASSERT_AIMED Wall|Floor|Stairs x y z 0|1: そのマスのピースが「狙われて赤い」か。
        // 赤いプレビュー(置けない)が出ている時は 0 になる。
        std::string typeName;
        BuildingGridCoord coord;
        int want = 1;
        if (!(args >> typeName >> coord.x >> coord.y >> coord.z >> want)) { fail(command + ": bad args"); return true; }
        const BuildingType type = (typeName == "Floor") ? BuildingType::Floor
            : (typeName == "Stairs") ? BuildingType::Stairs : BuildingType::Wall;
        RefreshWallPreview();
        UpdateAimedPieceHighlight();
        const BuildingPieceRecord* rec = m_buildingManager.FindPieceAtGrid(type, coord);
        if (!rec || !rec->component) { fail(command + ": no piece"); return true; }
        const bool aimed = rec->component->IsAimed();
        const bool previewShown = m_wallPreviewObject && m_wallPreviewObject->IsActive();
        if (aimed != (want != 0)) {
            fail(command + ": aimed=" + std::to_string(aimed) + " previewShown=" + std::to_string(previewShown));
            return true;
        }
        ok(command);
        return true;
    }
    if (command == "ASSERT_STAGE_BLOCKED") {
        // ASSERT_STAGE_BLOCKED type gx gy gz yaw expected(1=迫る壁/建築禁止で置けない)
        std::string typeName;
        BuildingGridCoord g;
        int yaw = 0, expected = 0;
        if (!(args >> typeName >> g.x >> g.y >> g.z >> yaw >> expected)) { fail(command + ": bad args"); return true; }
        BuildingPiecePlacement p;
        if (typeName == "Wall") p = CreateWallPlacementAtGrid(g, yaw);
        else p = CreateFloorOrStairsPlacementAtGrid(typeName == "Stairs" ? BuildingType::Stairs : BuildingType::Floor, g, yaw);
        const int actual = IsPlacementBlockedByStageObjects(p) ? 1 : 0;
        if (actual != expected) fail(command + ": " + typeName + " want " + std::to_string(expected) + " got " + std::to_string(actual));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_EDITABLE_PIECES") {
        // 今ステージにある編集できるピース(壁・床)の数。
        std::size_t want = 0;
        args >> want;
        std::size_t actual = 0;
        for (const BuildingPieceRecord& r : m_buildingManager.GetPieces()) {
            if (r.placement.isEditable && r.component) ++actual;
        }
        if (actual != want) fail(command + ": want " + std::to_string(want) + " got " + std::to_string(actual));
        else ok(command);
        return true;
    }
    if (command == "LOG_POS") {
        // 調査用: 今の位置と状態を debug_output/script_log.txt へ追記する。
        const std::string label = restOfLine();
        std::error_code ec;
        std::filesystem::create_directories("debug_output", ec);
        std::ofstream log("debug_output/script_log.txt", std::ios::app);
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        log << label << " pos=(" << p.x << "," << p.y << "," << p.z << ") dying=" << (m_isDying ? 1 : 0)
            << " lives=" << m_livesRemaining << " grounded="
            << ((m_playerGroundCollisionComponent && m_playerGroundCollisionComponent->IsGrounded()) ? 1 : 0)
            << " lastGroundY=" << (m_playerGroundCollisionComponent ? m_playerGroundCollisionComponent->GetLastGroundedY() : 0.0f)
            << " build=" << (m_isBuildingMode ? 1 : 0) << " dt=" << m_cameraFrameSeconds
            << " previewUs=" << m_debugPreviewMicros;
        for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
            float a = 0.0f, b = 0.0f;
            GetCrusherFaces(i, a, b);
            log << ' ' << m_stageObjects.crushers[i].name << '=' << PhaseName(static_cast<int>(m_crusherRuntime[i].phase))
                << '/' << (b - a);
        }
        log << '\n';
        ok(command);
        return true;
    }
    if (command == "STAGE_PERSIST_EDITABLE") {
        int on = 0;
        args >> on;
        m_forcePersistEditablePieces = (on != 0);
        ok(command);
        return true;
    }
    return false;
}
#endif
