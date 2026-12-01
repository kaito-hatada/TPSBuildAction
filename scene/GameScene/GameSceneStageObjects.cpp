// -----------------------------
//  GameScene のうち、ステージオブジェクト(迫る壁・とげ・建築禁止・矢印の中継地点・
//  カメラ演出・テキストUI)に関わる処理をまとめたファイル。
//  仕様: docs/チュートリアルステージ_実装仕様書.md §3.2 / §4 / §7
// -----------------------------
#pragma region インクルード

#include "GameScene.h"
#include "system/DebugOutputPath.h"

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
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GoalFlagRenderComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Renderer/SpikeFieldRenderComponent.h"
#include "Component/Renderer/TurretRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/GameSettings.h"
#include "system/Sound/SoundManager.h"
#include "system/Camera/CueCamera.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"
#include "Component/Renderer/StageMarkerRenderComponent.h"
#include "scene/StageEditor/StageEditorController.h"

#if GAME_ENABLE_IMGUI
#include "system/ImGuiSystem.h"
#include "system/SceneBackground.h"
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
// 板と帯の両端を見た目だけ縮める量。端の面が他の面と同じ平面に重なるチラつきを防ぐ。
// 帯は板より内側に収める(閉じた時に、帯の端がもう一方の板の横の面と重ならないように)。
// 板はレーン脇の壁の厚みの半分(0.5)より少し多く縮め、壁の端の面と重ならないようにする。
constexpr float kCrusherSlabEndInset = 0.6f;
constexpr float kCrusherStripeEndInset = 1.0f;
// 挟まれてやられる隙間 = 体の直径 + この余裕。
constexpr float kCrushMargin = 2.0f;
// 板が止まる壁として扱う、高さ方向の重なりの最小量(床・天井の板を誤って拾わない)。
constexpr float kCrusherMinVerticalOverlap = 10.0f;

// とげの見た目(旧チュートリアルと同じ色)。
const Color kSpikeFloorColor(0.16f, 0.13f, 0.12f, 1.0f);
const Color kSpikeColor(0.82f, 0.84f, 0.88f, 1.0f);
constexpr float kSpikeFloorThickness = 6.0f;

// 上がるとげ(docs/動く壁と上がるとげ_仕様書.md §2)。
constexpr float kRisingSpikeWarnPeek = 0.15f;       // 予告の間に床から出ている割合
constexpr float kRisingSpikeShake = 2.5f;           // 予告の揺れの幅
constexpr float kRisingSpikeShakeHz = 14.0f;        // 予告の揺れの速さ(1秒に何回)
constexpr float kRisingSpikeKillExposure = 15.0f;   // とげがこれ以上出ている時だけやられる
constexpr float kRisingSpikeKillMargin = 4.0f;      // 足元がとげの先よりこれだけ下ならやられる
constexpr float kRisingSpikeKillBelow = 40.0f;      // 床よりずっと下にいる時(落ちている時)は数えない
constexpr float kRisingSpikeHearCells = 6.0f;       // 予告の音が聞こえる距離(マス)

// 板の上面に載る物とみなす、下の面の高さのずれ(床は厚みの分だけ上面より下に下の面がある)。
constexpr float kCrusherTopPlaceTolerance = 6.0f;

// 砲台(docs/砲台_仕様書.md)。
constexpr float kTurretBulletRadius = 9.0f;         // 弾の半径
constexpr float kTurretWarnSeconds = 0.3f;          // 撃つ前に口が光る秒数
constexpr float kTurretSubStep = 10.0f;             // キャラとの当たりを調べる刻み(速い弾がすり抜けないように)
constexpr float kTurretHearCells = 8.0f;            // 撃つ音が聞こえる距離(マス)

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

// 板の奥行き。板の奥の面は開いた時の位置のまま動かず、閉じるほど今の面まで伸びる(ピストンのように)。
// 最後まで閉じても板の後ろに空間ができず、そこへ入り込めないように(どのステージの迫る壁も同じ)。
float PlateDepth(const CrusherDef& d, const CrusherFrame& f, float off)
{
    return std::max(1.0f, d.thickness) + std::max(0.0f, f.open - off);
}

// その側の板があるか。2枚なら両方、1枚なら side で決めた方だけ。
bool IsCrusherPlateActive(const CrusherDef& d, bool sideA)
{
    if (d.plates >= 2) {
        return true;
    }
    return sideA ? !d.fromB : d.fromB;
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
    // ファイルの数(グリッド 90・1段 90)に今の倍率を掛ける(2026-11-22。docs/第3回審査会/ステージの倍率.md)。
    StageScale::ScaleObjects(loaded, m_stageScale);
    m_stageObjects = loaded;
}

bool GameScene::SaveStageObjectsFile() const
{
    // 書く数は、いつもグリッド 90・1段 90 の時の数(今の倍率で割って戻す)。
    StageObjectSet toFile = m_stageObjects;
    StageScale::ScaleObjects(toFile, m_stageScale.Inverse());
    return StageObjectsIO::Save(GetActiveStageObjectsFileName(), toFile);
}

// -----------------------------
//  今のステージオブジェクトを倍率で割って戻した物が、ファイルと同じか(合わない行の数。台本の ASSERT_STAGE_MATCHES_FILE)。
//  どちらも同じ書き方(StageObjectsIO::Save)で文字にして、行ごとに比べる(小さな誤差は書く時の桁で消える)。
// -----------------------------
int GameScene::CountStageObjectsMismatchingFile(std::string* firstMismatch) const
{
    if (!m_stageObjectsActive) {
        return 0;
    }
    std::vector<std::string> log;
    StageObjectSet fromFile;
    if (!StageObjectsIO::Load(GetActiveStageObjectsFileName(), fromFile, log)) {
        if (firstMismatch) *firstMismatch = "objects file not found";
        return -1;
    }
    StageObjectSet currentInFileUnits = m_stageObjects;
    StageScale::ScaleObjects(currentInFileUnits, m_stageScale.Inverse());
    const std::string pathA = DebugOutput::Path("stage_scale_objects_file.txt");
    const std::string pathB = DebugOutput::Path("stage_scale_objects_current.txt");
    StageObjectsIO::Save(pathA, fromFile);
    StageObjectsIO::Save(pathB, currentInFileUnits);
    const auto readLines = [](const std::string& path) {
        std::vector<std::string> lines;
        std::ifstream file(path);
        std::string line;
        while (std::getline(file, line)) {
            lines.push_back(line);
        }
        return lines;
    };
    const std::vector<std::string> a = readLines(pathA);
    const std::vector<std::string> b = readLines(pathB);
    int mismatches = static_cast<int>(a.size() > b.size() ? a.size() - b.size() : b.size() - a.size());
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        if (a[i] != b[i]) {
            ++mismatches;
            if (firstMismatch && firstMismatch->empty()) {
                *firstMismatch = "file: " + a[i] + " / now: " + b[i];
            }
        }
    }
    return mismatches;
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
    m_spikeRuntime.clear();
    m_turretRuntime.clear();
    m_markerComponents.clear();
    m_markerObjects.clear();
    // 練習の目印(見た目は上で消した)。開ける目印の黄色いマスも外す。
    m_lessonGhostObjects.clear();
    for (BuildingPieceComponent* target : m_lessonHintTargets) {
        if (m_buildingManager.FindRecordByComponent(target)) {
            target->SetHintCells({}, false);
        }
    }
    m_lessonHintTargets.clear();
}

void GameScene::RebuildStageObjectRuntime()
{
    // 迫る壁の段階・テキストの表示状態は、数が変わらなければ引き継ぐ(Inspector で値を変えても止まらない)。
    const std::vector<CrusherRuntime> oldCrushers = m_crusherRuntime;
    const std::vector<TurretRuntime> oldTurrets = m_turretRuntime;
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
        // 1枚の迫る壁は、動く側の板だけ作る(反対の端は見えない受けの面として扱う)。
        r.stopperA.clear();
        r.stopperB.clear();
        const bool activeA = IsCrusherPlateActive(d, true);
        const bool activeB = IsCrusherPlateActive(d, false);
        r.slabA = activeA ? makeSlabPiece("CrusherSlab", kCrusherTint) : nullptr;
        r.slabB = activeB ? makeSlabPiece("CrusherSlab", kCrusherTint) : nullptr;
        r.stripeA = activeA ? makeSlabPiece("CrusherStripe", kCrusherStripeTint) : nullptr;
        r.stripeB = activeB ? makeSlabPiece("CrusherStripe", kCrusherStripeTint) : nullptr;
        if (!activeA) r.offA = f.open;
        if (!activeB) r.offB = f.open;
        // 閉じている途中で作り直した時は、受けを数え直すためにもう一度進ませる(すぐ同じ所で止まる)。
        if (r.phase == CrusherPhase::Closing) r.stoppedA = r.stoppedB = false;
        UpdateCrusherSlabTransforms(i);
    }

    // ---- とげ ----
    m_spikeRuntime.assign(m_stageObjects.spikes.size(), SpikeRuntime());
    for (std::size_t spikeIndex = 0; spikeIndex < m_stageObjects.spikes.size(); ++spikeIndex) {
        const SpikeDef& s = m_stageObjects.spikes[spikeIndex];
        const float cx = (s.minX + s.maxX) * 0.5f;
        const float cz = (s.minZ + s.maxZ) * 0.5f;
        const float w = std::max(1.0f, s.maxX - s.minX);
        const float dz = std::max(1.0f, s.maxZ - s.minZ);
        if (s.rise) {
            // 上がるとげ: 床はステージのピースで作ってある。とげの根元を床の上面に置き、ふだんは床の下へ隠す。
            if (GameObject* spikes = CreateGameObject("RisingSpikeField")) {
                spikes->GetTransform().SetPosition(Vector3(cx, s.baseY, cz));
                if (auto* render = spikes->AddComponent<SpikeFieldRenderComponent>()) {
                    render->SetAreaSize(w, dz);
                    render->SetSpikeSize(std::max(1.0f, s.radius), std::max(1.0f, s.height));
                    render->SetSpacing(std::max(10.0f, s.spacing));
                    render->SetColor(kSpikeColor);
                    render->SetRiseOffset(-std::max(1.0f, s.height));
                    render->SetTipCap([this, spikeIndex](float x, float z) { return GetRisingSpikeTipCap(spikeIndex, x, z); });
                    m_spikeRuntime[spikeIndex].render = render;
                }
                m_stageObjectGameObjects.push_back(spikes);
            }
            continue;
        }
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

    // ---- 砲台。撃った数は作り直しても引き継ぐ(Inspector で値を変えても、時計から撃つ数を求め直すだけ) ----
    {
        m_turretRuntime.assign(m_stageObjects.turrets.size(), TurretRuntime());
        for (std::size_t i = 0; i < m_stageObjects.turrets.size(); ++i) {
            const TurretDef& d = m_stageObjects.turrets[i];
            if (oldTurrets.size() == m_turretRuntime.size()) {
                m_turretRuntime[i].shotsFired = oldTurrets[i].shotsFired;
                m_turretRuntime[i].bullets = oldTurrets[i].bullets;
            }
            if (GameObject* obj = CreateGameObject("Turret")) {
                obj->GetTransform().SetPosition(d.pos);
                if (auto* render = obj->AddComponent<TurretRenderComponent>()) {
                    render->SetDirection(StageObjectsIO::TurretDirVector(d.dir));
                    render->SetBulletRadius(kTurretBulletRadius);
                    m_turretRuntime[i].render = render;
                }
                m_stageObjectGameObjects.push_back(obj);
            }
        }
    }

    // ---- 目印(MARKER)。位置と出し入れは UpdateStageMarkers が毎フレーム決める ----
    for (std::size_t markerIndex = 0; markerIndex < m_stageObjects.markers.size(); ++markerIndex) {
        GameObject* obj = CreateGameObject("StageMarker");
        StageMarkerRenderComponent* comp = obj ? obj->AddComponent<StageMarkerRenderComponent>() : nullptr;
        if (obj) {
            m_stageObjectGameObjects.push_back(obj);
        }
        m_markerObjects.push_back(obj);
        m_markerComponents.push_back(comp);
    }
    m_markerRevealed.resize(m_stageObjects.markers.size(), false);

    // ---- 練習の目印(GHOST)。出し入れは UpdateLessons が毎フレーム決める ----
    RebuildLessonGhosts();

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
    const float h = f.y1 - f.y0;
    const float length = f.halfLen * 2.0f;

    // endInset: 両端を見た目だけ短くする量。端の面がレーン脇の壁の端や、もう一方の板の横の面と
    // 同じ平面に重なるとチラつくため(当たり判定は板の箱ではなく FrameOf の値で決めている)。
    auto place = [&](GameObject* obj, float axisCenter, float y, float sizeY, float depth, float endInset) {
        if (!obj) return;
        auto* comp = obj->GetComponent<BuildingPieceComponent>();
        if (!comp) return;
        BuildingPiecePlacement p;
        p.type = BuildingType::Wall;
        p.isEditable = false;
        p.isFixedGeometry = true;
        p.size = Vector3(std::max(1.0f, length - endInset * 2.0f), sizeY, depth);
        // 箱のローカル Z(厚み)を板が動く向きへ合わせる。軸 Z なら向き0、軸 X なら向き1。
        p.yawQuarterTurns = f.axisX ? 1 : 0;
        p.position = MakePoint(f.axisX, axisCenter, y, f.lat);
        comp->SetPlacement(p);
    };
    const float faceA = f.c - r.offA;
    const float faceB = f.c + r.offB;
    const float tA = PlateDepth(d, f, r.offA);
    const float tB = PlateDepth(d, f, r.offB);
    place(r.slabA, faceA - tA * 0.5f, f.y0 + h * 0.5f, h, tA, kCrusherSlabEndInset);
    place(r.slabB, faceB + tB * 0.5f, f.y0 + h * 0.5f, h, tB, kCrusherSlabEndInset);
    const float stripeY = f.y1 - kCrusherStripeHeight * 0.5f - 2.0f;
    place(r.stripeA, faceA + kCrusherStripeDepth * 0.5f - 0.5f, stripeY, kCrusherStripeHeight, kCrusherStripeDepth, kCrusherStripeEndInset);
    place(r.stripeB, faceB - kCrusherStripeDepth * 0.5f + 0.5f, stripeY, kCrusherStripeHeight, kCrusherStripeDepth, kCrusherStripeEndInset);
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
        r.stopperA.clear();
        r.stopperB.clear();
        r.phase = (d.mode == CrusherMode::Trap) ? CrusherPhase::Armed : CrusherPhase::StartDelay;
        UpdateCrusherSlabTransforms(i);
    }
    for (TextUiRuntime& t : m_textUiRuntime) {
        t = TextUiRuntime();
    }
    m_forcedTextUiIndices.clear();
    // 上がるとげは時計を 0 に戻す(やり直すたびに同じ動きから始まる)。
    m_spikeTime = 0.0f;
    for (SpikeRuntime& r : m_spikeRuntime) {
        r.phase = 0;
        r.fraction = 0.0f;
        r.caps.clear();
    }
    UpdateRisingSpikes(0.0f);
    // 砲台も時計を 0 に戻し、飛んでいる弾を消す。
    m_turretTime = 0.0f;
    m_turretShotsTotal = 0;
    m_turretPieceHitsTotal = 0;
    m_turretPlayerHitsTotal = 0;
    for (TurretRuntime& r : m_turretRuntime) {
        r.shotsFired = 0;
        r.bullets.clear();
    }
    UpdateTurrets(0.0f);
    StopStageCamCue();
    m_stageCuePlayed.assign(m_stageObjects.camCues.size(), false);
    m_stageCueSpawnPending = true;
    m_hasDiedSinceRestart = false;
    m_markerRevealed.assign(m_stageObjects.markers.size(), false);
    ResetLessonState();
    for (StageMarkerRenderComponent* comp : m_markerComponents) {
        if (comp) {
            comp->SetShown(false);
        }
    }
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

    // 受けの壁がまだ残っているか(壊れて消えたら、その板はまた進み始める)。
    const auto stoppersAlive = [this](const std::vector<const BuildingPieceComponent*>& stoppers) {
        for (const BuildingPieceComponent* stopper : stoppers) {
            bool found = false;
            for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
                if (rec.component == stopper && rec.gameObject && !rec.gameObject->IsDestroyRequested()) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                return false;
            }
        }
        return true;
    };

    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        // やった動く壁は、復活する(またはやり直す)までその場で止める(D1 案B)。
        if (static_cast<int>(i) == m_deathCrusherIndex) {
            continue;
        }
        const CrusherDef& d = m_stageObjects.crushers[i];
        CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        const bool activeA = IsCrusherPlateActive(d, true);
        const bool activeB = IsCrusherPlateActive(d, false);
        bool moved = false;

        const auto beginClosing = [&r]() {
            r.phase = CrusherPhase::Closing;
            r.timer = 0.0f;
            r.stoppedA = r.stoppedB = false;
            r.stopperA.clear();
            r.stopperB.clear();
        };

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
                beginClosing();
            }
            break;
        case CrusherPhase::Armed: {
            const bool inside = !m_isDying && m_gameState == GameState::Playing
                && InsideBox(playerPos, d.triggerMin, d.triggerMax);
            if (inside) {
                beginClosing();
            }
            break;
        }
        case CrusherPhase::Closing: {
            // 板1枚につき、向かい合う(板と平行な)壁1枚でだけ止まる(仕様: docs/迫る壁_止め方_仕様書.md)。
            //  - ステージのピースは壊れず、向きに関係なく板を止める(どの板でも)。
            //  - プレイヤーの向かい合う壁は、最初に当たった板の「受け」になって止める。
            //    もう一方の板の受けになっている壁に当たったら、その壁は壊れる(両側から押されて壊れる)。
            //  - プレイヤーの沿った壁(板と垂直)・床・階段は、当たったら壊れる。板は止まらない。
            // 受けの壁が壊れて無くなった板は、また進み始める。
            if (r.stoppedA && !r.stopperA.empty() && !stoppersAlive(r.stopperA)) {
                r.stoppedA = false;
                r.stopperA.clear();
            }
            if (r.stoppedB && !r.stopperB.empty() && !stoppersAlive(r.stopperB)) {
                r.stoppedB = false;
                r.stopperB.clear();
            }

            const float step = std::max(0.0f, d.closeSpeed) * dt;
            std::vector<BuildingPieceComponent*> toBreak;

            // 片側の板を今回の分だけ進め、止まった・壊した物を決める。
            // minOff = 何も無い時に進める所。2枚はもう一方の板の面まで(真ん中で決め打ちにしない:
            // 片方が壁で止まっていても、もう一方はその壁まで進んで壁を壊せるように)、1枚はレーンの反対の端まで。
            const auto sweep = [&](bool sideA, float& off, bool& stopped, float minOff,
                                   std::vector<const BuildingPieceComponent*>& myStoppers,
                                   const std::vector<const BuildingPieceComponent*>& otherStoppers) {
                const float wantedOff = std::max(minOff, off - step);
                // 面の位置。A は + 向き、B は - 向きへ進む。
                const float curFace = sideA ? (f.c - off) : (f.c + off);
                const float wantFace = sideA ? (f.c - wantedOff) : (f.c + wantedOff);
                float stopFace = wantFace;
                bool hitBlocker = false;
                struct Contact { BuildingPieceComponent* comp; float face; bool facingPlayerWall; };
                std::vector<Contact> blockers;
                std::vector<Contact> breaks;

                for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
                    const BuildingPiecePlacement& p = rec.placement;
                    if (p.isMarker || p.isRespawnZone || !rec.component || !rec.gameObject || rec.gameObject->IsDestroyRequested()) {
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
                        // 床は薄い板なので、板の高さの中(下端・上端から 10 以上内側)にある時だけ当たる。
                        // 足元の床(板の下端と同じ高さ)には当たらない。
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

                    const bool playerPiece = rec.component->IsPlayerPlaced();
                    // 向かい合う壁: 軸 X の迫る壁なら向き1/3(面が X 向き)、軸 Z なら向き0/2。
                    const bool facing = (p.type == BuildingType::Wall)
                        && (((std::abs(p.yawQuarterTurns) % 2) != 0) == f.axisX);
                    const bool claimedByOther = facing && playerPiece
                        && std::find(otherStoppers.begin(), otherStoppers.end(), rec.component) != otherStoppers.end();
                    const bool breakable = playerPiece && (!facing || claimedByOther);

                    if (breakable) {
                        // 板(厚みを含む)が今回通る範囲に掛かったら壊す。当たる面の位置も控える。
                        const float t = PlateDepth(d, f, off);
                        const bool overlapsSweep = sideA
                            ? (aLo < wantFace + 0.5f && aHi > curFace - t)
                            : (aHi > wantFace - 0.5f && aLo < curFace + t);
                        if (overlapsSweep) {
                            breaks.push_back({ rec.component, sideA ? (aLo - 0.5f) : (aHi + 0.5f), false });
                        }
                        continue;
                    }
                    // 止める物: 面より前にある物の手前で止まる。
                    if (sideA) {
                        if (aLo < curFace - 0.5f) continue;
                        const float faceLimit = aLo - 0.5f;
                        blockers.push_back({ rec.component, faceLimit, facing && playerPiece });
                        if (faceLimit < stopFace) { stopFace = faceLimit; hitBlocker = true; }
                    }
                    else {
                        if (aHi > curFace + 0.5f) continue;
                        const float faceLimit = aHi + 0.5f;
                        blockers.push_back({ rec.component, faceLimit, facing && playerPiece });
                        if (faceLimit > stopFace) { stopFace = faceLimit; hitBlocker = true; }
                    }
                }

                // 止まる所までに当たった壊れる物を壊す。板の面がその物の端を越えた時だけ当たる
                // (止めた壁のすぐ隣の床など、止まった面と端が 1 だけ離れている物は壊さない。フレームの進み方で壊れたり残ったりしないように)。
                for (const Contact& c : breaks) {
                    const bool reached = sideA ? (c.face <= stopFace - 0.25f) : (c.face >= stopFace + 0.25f);
                    if (reached) {
                        toBreak.push_back(c.comp);
                    }
                }
                // 新しい面の位置(後ろへは戻らない)。
                const float newOff = sideA ? (f.c - stopFace) : (stopFace - f.c);
                off = std::min(off, std::max(minOff, newOff));
                if (hitBlocker) {
                    stopped = true;
                    // 止まった面に触れているプレイヤーの向かい合う壁を、全部この板の受けにする
                    // (同じ線に積んだ壁も、この1枚の板の受けになる)。
                    // 止めた物(ステージの物もプレイヤーの物も)は黄色く光らせる(docs/迫る壁の見本と1枚化_仕様書.md §2.3)。
                    for (const Contact& c : blockers) {
                        if (std::abs(c.face - stopFace) > 1.0f) {
                            continue;
                        }
                        // 「壊せる」印のステージのピースも受けとして控える(壊したら板がまた進む。docs/動く壁に乗る_仕様書.md §3)。
                        const BuildingPieceRecord* stopperRecord = c.comp ? m_buildingManager.FindRecordByComponent(c.comp) : nullptr;
                        const bool breakableStage = stopperRecord && stopperRecord->placement.isBreakable && !c.comp->IsPlayerPlaced();
                        if (c.facingPlayerWall || breakableStage) {
                            myStoppers.push_back(c.comp);
                        }
                        if (c.comp) {
                            c.comp->FlashStopHighlight();
                        }
                    }
                }
                if (off <= minOff) {
                    off = minOff;
                    stopped = true;
                }
            };

            if (!activeA) {
                r.stoppedA = true;
            }
            else if (!r.stoppedA) {
                sweep(true, r.offA, r.stoppedA, (d.plates >= 2) ? -r.offB : -f.open, r.stopperA, r.stopperB);
                moved = true;
            }
            if (!activeB) {
                r.stoppedB = true;
            }
            else if (!r.stoppedB) {
                sweep(false, r.offB, r.stoppedB, (d.plates >= 2) ? -r.offA : -f.open, r.stopperB, r.stopperA);
                moved = true;
            }

            // 壊す(ピースの一覧を回している間には消さない)。上に載っていた物は支えが無くなれば崩れる。
            if (!toBreak.empty()) {
                bool broken = false;
                for (BuildingPieceComponent* comp : toBreak) {
                    if (comp == m_editTargetWallComponent) {
                        CancelWallEdit();
                    }
                    if (m_buildingManager.RemovePiece(comp)) {
                        broken = true;
                    }
                }
                if (broken) {
                    m_buildingManager.CollapseUnsupportedPieces();
                    RefreshWallPreview();
                    SoundManager::PlaySE(SeId::Destroy);
                }
            }

            if (r.stoppedA && r.stoppedB) {
                r.phase = CrusherPhase::ClosedHold;
                r.timer = 0.0f;
            }
            break;
        }
        case CrusherPhase::ClosedHold:
            // 閉じて待つ間に受け(プレイヤーの壁・壊せるステージの壁)が壊れて無くなったら、その板はまた進む
            // (docs/動く壁に乗る_仕様書.md §3: 止めている壁を壊すと板が伸びて橋になる)。
            if ((!r.stopperA.empty() && !stoppersAlive(r.stopperA)) || (!r.stopperB.empty() && !stoppersAlive(r.stopperB))) {
                if (!r.stopperA.empty() && !stoppersAlive(r.stopperA)) {
                    r.stoppedA = false;
                    r.stopperA.clear();
                }
                if (!r.stopperB.empty() && !stoppersAlive(r.stopperB)) {
                    r.stoppedB = false;
                    r.stopperB.clear();
                }
                r.phase = CrusherPhase::Closing;
                r.timer = 0.0f;
                break;
            }
            r.timer += dt;
            if (r.timer >= d.closedHold) {
                r.phase = CrusherPhase::Opening;
                r.timer = 0.0f;
                r.stopperA.clear();
                r.stopperB.clear();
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
        const float tA = PlateDepth(d, f, m_crusherRuntime[i].offA);
        const float tB = PlateDepth(d, f, m_crusherRuntime[i].offB);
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
        // 1枚の迫る壁は、動く側の板だけ(反対の端の受けは見えない面なので、カメラを止めない)。
        if (IsCrusherPlateActive(d, true)) slab(faceA - tA, faceA);
        if (IsCrusherPlateActive(d, false)) slab(faceB, faceB + tB);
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
// =============================================================
//  動く壁に乗る(docs/動く壁に乗る_仕様書.md §2)
// =============================================================

namespace {
// 板の上面へ乗れる、前の位置の足元の下限(上面からの下がり)。ジャンプの着地の救済(上面の20下まで)と同じ。
constexpr float kCrusherTopLandTolerance = 20.0f;
}

bool GameScene::TryGetCrusherSupportTopY(const Vector3& previousPosition, const Vector3& position, float footMargin, float& outTopY) const
{
    if (!m_stageObjectsActive || m_crusherRuntime.empty()) {
        return false;
    }
    bool found = false;
    const float margin = std::max(0.0f, footMargin);
    for (std::size_t i = 0; i < m_crusherRuntime.size() && i < m_stageObjects.crushers.size(); ++i) {
        const CrusherDef& d = m_stageObjects.crushers[i];
        const CrusherRuntime& r = m_crusherRuntime[i];
        const CrusherFrame f = FrameOf(d);
        // 下から板の中へ吸い上げない(前の位置の足元が上面の少し下より上にある時だけ)。
        if (previousPosition.y < f.y1 - kCrusherTopLandTolerance || position.y > f.y1 + kCrusherTopLandTolerance * 4.0f) {
            continue;
        }
        const float a = AxisOf(position, f.axisX);
        const float l = LatOf(position, f.axisX);
        const float latMin = f.lat - f.halfLen;
        const float latMax = f.lat + f.halfLen;
        // 足元の円が板の上面(四角)に掛かるか。
        auto touches = [&](float a0, float a1) {
            const float da = a - std::clamp(a, a0, a1);
            const float dl = l - std::clamp(l, latMin, latMax);
            return da * da + dl * dl <= margin * margin;
        };
        const float faceA = f.c - r.offA;
        const float faceB = f.c + r.offB;
        const bool onA = IsCrusherPlateActive(d, true) && touches(faceA - PlateDepth(d, f, r.offA), faceA);
        const bool onB = IsCrusherPlateActive(d, false) && touches(faceB, faceB + PlateDepth(d, f, r.offB));
        if ((onA || onB) && (!found || f.y1 > outTopY)) {
            outTopY = f.y1;
            found = true;
        }
    }
    return found;
}

bool GameScene::IsOnCrusherTop(const Vector3& position, float footMargin, float tolerance) const
{
    float top = 0.0f;
    const Vector3 above(position.x, position.y + tolerance, position.z);
    return TryGetCrusherSupportTopY(above, position, footMargin, top) && std::abs(position.y - top) <= tolerance;
}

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
        // 板の上に立っている時(足元が上面)は、押さない・やられない(docs/動く壁に乗る_仕様書.md §2.2)。
        if (pos.y >= f.y1 - 1.0f || pos.y + height <= f.y0) {
            continue;   // 高さが重ならない
        }
        const float tA = PlateDepth(d, f, r.offA);
        const float tB = PlateDepth(d, f, r.offB);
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
        // 1枚の迫る壁は動く側の板だけ押す。反対の端(板の無い側)は見えない受けの面としてやられる判定にだけ使う。
        const bool activeA = IsCrusherPlateActive(d, true);
        const bool activeB = IsCrusherPlateActive(d, false);
        if (activeA) pushOut(faceA - tA, faceA);
        if (activeB) pushOut(faceB, faceB + tB);

        // やられる判定: レーンの長さの内側で、左右の面の間隔が体の直径より狭い。
        // kill=0(押されるだけ)の動く壁でも、逃げ場が無くなるほど挟まれたら圧死にする
        // (押し続けると反対の面やステージの壁を越えて外へ出され、落下でやられていた。2026-11-09 依頼者指摘)。
        const float a = AxisOf(pos, f.axisX);
        const float l = LatOf(pos, f.axisX);
        const bool inLane = l >= latMin && l <= latMax
            && a >= faceA - (activeA ? tA : 0.0f) && a <= faceB + (activeB ? tB : 0.0f);
        const bool narrow = (faceB - faceA) < radius * 2.0f + kCrushMargin;
        // 圧死にするのは、板が閉じてくる時と閉じて止まっている時だけ。開いていく途中・開いて待つ間に、
        // まだ体より狭い隙間へ入ろうとした時は、入ってきたレーンの端の外へ押し返す(入れない。2026-11-09 依頼者指摘:
        // 開いた瞬間にジャンプで進むと、開いているのに圧死していた)。
        const bool crushingPhase = r.phase == CrusherPhase::Closing || r.phase == CrusherPhase::ClosedHold;
        if (inLane && narrow && !crushingPhase) {
            const float outLat = (l - latMin < latMax - l) ? latMin - radius : latMax + radius;
            const Vector3 np = MakePoint(f.axisX, a, pos.y, outLat);
            pos.x = np.x;
            pos.z = np.z;
            changed = true;
            continue;
        }
        // 板とキャラの向こうの壁(ステージの物もプレイヤーの物も)の間で挟まれても圧死にする。
        // レーンの端だけで見ると、途中の壁で板が止まっても隙間が残ったままになり、
        // 押されたキャラが薄い壁を越えて向こうへ出ていた(2026-11-11 依頼者指摘)。編集で開けたマスは数えない(穴からは抜けられる)。
        bool squeezedByWall = false;
        if (inLane && crushingPhase && !narrow) {
            const bool touchingA = activeA && a - faceA <= radius + 1.0f;
            const bool touchingB = activeB && faceB - a <= radius + 1.0f;
            if (touchingA || touchingB) {
                float lower = faceA;
                float upper = faceB;
                std::vector<Vector3> boxLo, boxHi;
                for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
                    const BuildingPiecePlacement& p = rec.placement;
                    if (p.isMarker || p.isRespawnZone || !rec.component || rec.component->IsPreview()
                        || !rec.gameObject || rec.gameObject->IsDestroyRequested()
                        || (p.type != BuildingType::Wall && p.type != BuildingType::Floor)) {
                        continue;
                    }
                    boxLo.clear();
                    boxHi.clear();
                    BuildingManager::AppendActiveCollisionBoxes(p, boxLo, boxHi);
                    for (std::size_t b = 0; b < boxLo.size(); ++b) {
                        const Vector3& lo = boxLo[b];
                        const Vector3& hi = boxHi[b];
                        // 足元の床(上面が足元の高さ)と、頭より上の物は数えない。
                        if (hi.y <= pos.y + kCrusherMinVerticalOverlap || lo.y >= pos.y + height) continue;
                        const float bLatLo = f.axisX ? lo.z : lo.x;
                        const float bLatHi = f.axisX ? hi.z : hi.x;
                        if (bLatHi <= l - radius * 0.5f || bLatLo >= l + radius * 0.5f) continue;
                        const float bLo = f.axisX ? lo.x : lo.z;
                        const float bHi = f.axisX ? hi.x : hi.z;
                        if ((bLo + bHi) * 0.5f < a) lower = std::max(lower, bHi);
                        else upper = std::min(upper, bLo);
                    }
                }
                squeezedByWall = (upper - lower) < radius * 2.0f + kCrushMargin;
            }
        }
        // 復活した所そのものが動く壁の中の時だけ、復活した直後(無敵の間)は挟まれてもやられず、
        // レーンの近い方の端の外へ押し出す(やられ続けてハートが尽きないように。2026-11-12 依頼者指摘)。
        // 復活してから歩いて入った時は今までどおりやられる(無敵の間に閉じかけの動く壁を抜けられないように。DebugScript C-9)。
        const float fromRespawnX = pos.x - m_pendingRespawnPosition.x;
        const float fromRespawnZ = pos.z - m_pendingRespawnPosition.z;
        const bool atRespawnPoint = fromRespawnX * fromRespawnX + fromRespawnZ * fromRespawnZ < 45.0f * 45.0f;
        if (inLane && (narrow || squeezedByWall) && IsRespawnInvincible() && atRespawnPoint) {
            const float outLat = (l - latMin < latMax - l) ? latMin - radius : latMax + radius;
            const Vector3 np = MakePoint(f.axisX, a, pos.y, outLat);
            pos.x = np.x;
            pos.z = np.z;
            changed = true;
            continue;
        }
        if (inLane && (narrow || squeezedByWall)) {
            if (changed) {
                m_playerObject->GetTransform().SetPosition(pos);
            }
            // やった動く壁は、復活するまでその場で止める(板がキャラとカメラを通り過ぎないように。D1 案B)。
            m_deathCrusherIndex = static_cast<int>(i);
            KillPlayer(DeathCause::Crush, d.respawn);
            if (!m_isDying && m_gameState == GameState::Playing) {
                m_deathCrusherIndex = -1;   // やられなかった(無敵など)
            }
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

bool GameScene::IsInsideKillCrusherLane(const Vector3& position) const
{
    if (!m_stageObjectsActive) {
        return false;
    }
    for (const CrusherDef& d : m_stageObjects.crushers) {
        if (!d.kill) {
            continue;
        }
        const CrusherFrame f = FrameOf(d);
        const float a = AxisOf(position, f.axisX);
        const float l = LatOf(position, f.axisX);
        if (std::abs(a - f.c) <= f.open && std::abs(l - f.lat) <= f.halfLen
            && position.y < f.y1 && position.y + std::max(1.0f, m_playerCollisionHeight) > f.y0) {
            return true;
        }
    }
    return false;
}

void GameScene::UpdateSpikeFields()
{
    if (!m_stageObjectsActive || !m_playerObject || m_isDying || m_gameState != GameState::Playing) {
        return;
    }
    const Vector3 p = m_playerObject->GetTransform().GetPosition();
    for (std::size_t i = 0; i < m_stageObjects.spikes.size(); ++i) {
        const SpikeDef& s = m_stageObjects.spikes[i];
        if (p.x < s.minX || p.x > s.maxX || p.z < s.minZ || p.z > s.maxZ) {
            continue;
        }
        if (!s.rise) {
            if (p.y < s.killY) {
                KillPlayer(DeathCause::Spike, GetStageSpawnPosition());
                return;
            }
            continue;
        }
        // 上がるとげ: 上がり始めてから下がりきるまでの間、足元がとげの先より下ならやられる(予告の間はやられない)。
        if (i >= m_spikeRuntime.size() || m_spikeRuntime[i].phase < 2) {
            continue;
        }
        const float tip = std::min(s.baseY + m_spikeRuntime[i].fraction * std::max(1.0f, s.height),
            GetRisingSpikeTipCap(i, p.x, p.z));
        if (tip - s.baseY >= kRisingSpikeKillExposure && p.y < tip - kRisingSpikeKillMargin && p.y > s.baseY - kRisingSpikeKillBelow) {
            KillPlayer(DeathCause::Spike, GetStageSpawnPosition());
            return;
        }
    }
}

// =============================================================
//  上がるとげ(docs/動く壁と上がるとげ_仕様書.md §2)
// =============================================================

void GameScene::EvaluateRisingSpike(const SpikeDef& d, float time, int& phase, float& fraction)
{
    const float downHold = std::max(0.0f, d.downHold);
    const float warn = std::max(0.0f, d.warn);
    const float riseTime = std::max(0.01f, d.riseTime);
    const float upHold = std::max(0.0f, d.upHold);
    const float lowerTime = std::max(0.01f, d.lowerTime);
    const float local = time - std::max(0.0f, d.startDelay);
    phase = 0;
    fraction = 0.0f;
    if (local < 0.0f) {
        return;
    }
    float u = std::fmod(local, downHold + warn + riseTime + upHold + lowerTime);
    if (u < downHold) { return; }
    u -= downHold;
    if (u < warn) { phase = 1; fraction = kRisingSpikeWarnPeek; return; }
    u -= warn;
    if (u < riseTime) { phase = 2; fraction = kRisingSpikeWarnPeek + (1.0f - kRisingSpikeWarnPeek) * (u / riseTime); return; }
    u -= riseTime;
    if (u < upHold) { phase = 3; fraction = 1.0f; return; }
    u -= upHold;
    phase = 4;
    fraction = std::clamp(1.0f - u / lowerTime, 0.0f, 1.0f);
}

float GameScene::GetRisingSpikeTipCap(std::size_t index, float x, float z) const
{
    if (index >= m_spikeRuntime.size() || index >= m_stageObjects.spikes.size()) {
        return 1.0e9f;
    }
    float cap = 1.0e9f;
    for (const SpikeCapRect& c : m_spikeRuntime[index].caps) {
        if (x >= c.minX && x <= c.maxX && z >= c.minZ && z <= c.maxZ) {
            cap = std::min(cap, c.bottom);
        }
    }
    return std::max(cap, m_stageObjects.spikes[index].baseY);
}

void GameScene::UpdateRisingSpikes(float deltaSeconds)
{
    if (m_spikeRuntime.empty()) {
        return;
    }
    m_spikeTime += std::max(0.0f, deltaSeconds);
    const Vector3 playerPos = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, -1.0e6f, 0.0f);
    const float hearRange = std::max(1.0f, m_buildGridSpacing) * kRisingSpikeHearCells;
    std::vector<Vector3> boxLo, boxHi;
    for (std::size_t i = 0; i < m_spikeRuntime.size() && i < m_stageObjects.spikes.size(); ++i) {
        const SpikeDef& s = m_stageObjects.spikes[i];
        SpikeRuntime& r = m_spikeRuntime[i];
        if (!s.rise) {
            continue;
        }
        const int oldPhase = r.phase;
        EvaluateRisingSpike(s, m_spikeTime, r.phase, r.fraction);

        // とげを止める床・階段の箱。下がっている間(と予告の間)は今の形で数え直す。上がっている間は
        // 「増えるだけ」にする(床を置けばすぐ止まり、穴を開けても次に上がる時までは止まったまま)。
        if (r.phase <= 1) {
            r.caps.clear();
        }
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            const BuildingPiecePlacement& p = record.placement;
            if (!record.component || p.isMarker || p.isRespawnZone
                || (p.type != BuildingType::Floor && p.type != BuildingType::Stairs)) {
                continue;
            }
            boxLo.clear();
            boxHi.clear();
            if (p.type == BuildingType::Stairs) {
                // 階段は斜めの面なので、1マスの箱の一番下で止める(低い所に立っていてもとげが届かない)。
                Vector3 lo, hi;
                PieceAabb(p, lo, hi);
                boxLo.push_back(lo);
                boxHi.push_back(hi);
            }
            else {
                // 床は編集で開けたマスを除いた箱ごと(穴のマスからはとげが上がる)。
                BuildingManager::AppendActiveCollisionBoxes(p, boxLo, boxHi);
            }
            for (std::size_t b = 0; b < boxLo.size(); ++b) {
                const Vector3& lo = boxLo[b];
                const Vector3& hi = boxHi[b];
                // 範囲と重ならない箱・とげの床そのもの(上面が床の高さ以下)は数えない。
                if (std::min(hi.x, s.maxX) - std::max(lo.x, s.minX) <= 1.0f
                    || std::min(hi.z, s.maxZ) - std::max(lo.z, s.minZ) <= 1.0f
                    || hi.y <= s.baseY + 1.0f) {
                    continue;
                }
                SpikeCapRect c{ lo.x, hi.x, lo.z, hi.z, std::max(lo.y, s.baseY) };
                bool same = false;
                for (const SpikeCapRect& e : r.caps) {
                    if (std::abs(e.minX - c.minX) < 0.5f && std::abs(e.maxX - c.maxX) < 0.5f
                        && std::abs(e.minZ - c.minZ) < 0.5f && std::abs(e.maxZ - c.maxZ) < 0.5f
                        && std::abs(e.bottom - c.bottom) < 0.5f) {
                        same = true;
                        break;
                    }
                }
                if (!same) {
                    r.caps.push_back(c);
                }
            }
        }

        if (r.render) {
            r.render->SetRiseOffset(-std::max(1.0f, s.height) * (1.0f - r.fraction));
            // 予告の間だけ、カタカタと横に揺らす。
            r.render->SetShake(r.phase == 1 ? kRisingSpikeShake * (std::sin(m_spikeTime * kRisingSpikeShakeHz * 6.2831853f) >= 0.0f ? 1.0f : -1.0f) : 0.0f);
        }
        // 予告の音: 近くにいる時だけ、予告に入った瞬間に1回鳴らす。
        if (r.phase == 1 && oldPhase != 1 && deltaSeconds > 0.0f && m_gameState == GameState::Playing) {
            const float dx = std::max({ s.minX - playerPos.x, 0.0f, playerPos.x - s.maxX });
            const float dz = std::max({ s.minZ - playerPos.z, 0.0f, playerPos.z - s.maxZ });
            if (dx * dx + dz * dz <= hearRange * hearRange) {
                SoundManager::PlaySE(SeId::SpikeWarn);
            }
        }
    }
}

// =============================================================
//  砲台(docs/砲台_仕様書.md)
// =============================================================

Vector3 GameScene::GetTurretMuzzlePosition(const TurretDef& d) const
{
    return d.pos + StageObjectsIO::TurretDirVector(d.dir)
        * (TurretRenderComponent::kBaseSize * 0.5f + TurretRenderComponent::kBarrelLength + kTurretBulletRadius);
}

void GameScene::UpdateTurrets(float deltaSeconds)
{
    if (m_turretRuntime.empty()) {
        return;
    }
    m_turretTime += std::max(0.0f, deltaSeconds);
    const bool canHitPlayer = m_playerObject && !m_isDying && m_gameState == GameState::Playing;
    const Vector3 playerPos = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, -1.0e6f, 0.0f);
    const float playerReach = GetPlayerBodyRadius() + kTurretBulletRadius;
    const float playerTop = std::max(m_playerHeadTopHeight, m_playerCollisionHeight);
    const float hearRange = std::max(1.0f, m_buildGridSpacing) * kTurretHearCells;
    bool playerShot = false;

    for (std::size_t i = 0; i < m_turretRuntime.size() && i < m_stageObjects.turrets.size(); ++i) {
        const TurretDef& d = m_stageObjects.turrets[i];
        TurretRuntime& r = m_turretRuntime[i];
        const Vector3 dir = StageObjectsIO::TurretDirVector(d.dir);
        const float interval = std::max(0.1f, d.interval);

        // ---- 撃つ。1発目は startDelay + interval(撃つ前に必ず口が光るように) ----
        const float local = m_turretTime - std::max(0.0f, d.startDelay);
        const int due = (local > 0.0f) ? static_cast<int>(std::floor(local / interval)) : 0;
        if (due > r.shotsFired + 1) {
            r.shotsFired = due - 1;   // 作り直しなどで遅れた分はまとめて撃たない
        }
        while (r.shotsFired < due) {
            ++r.shotsFired;
            TurretBullet b;
            b.pos = GetTurretMuzzlePosition(d);
            r.bullets.push_back(b);
            ++m_turretShotsTotal;
            if (deltaSeconds > 0.0f) {
                const Vector3 toPlayer = playerPos - d.pos;
                if (toPlayer.x * toPlayer.x + toPlayer.y * toPlayer.y + toPlayer.z * toPlayer.z <= hearRange * hearRange) {
                    SoundManager::PlaySE(SeId::TurretFire);
                }
            }
        }
        // 予告: 次に撃つ kTurretWarnSeconds 秒前から口が光る。
        const float nextShot = static_cast<float>(r.shotsFired + 1) * interval;
        const float untilNext = nextShot - local;
        const float glow = (untilNext <= kTurretWarnSeconds) ? 1.0f - std::max(0.0f, untilNext) / kTurretWarnSeconds : 0.0f;

        // ---- 弾を進める ----
        const float stepLength = std::max(1.0f, d.speed) * std::max(0.0f, deltaSeconds);
        for (std::size_t b = 0; b < r.bullets.size();) {
            TurretBullet& bullet = r.bullets[b];
            float move = std::min(stepLength, std::max(0.0f, d.range - bullet.traveled));
            bool remove = (bullet.traveled >= d.range);
            // 先にピース・動く壁の板に当たるか。
            float pieceDistance = move;
            BuildingPieceComponent* hitPiece = (move > 0.0f)
                ? m_buildingManager.FindBulletHit(bullet.pos, dir, move, kTurretBulletRadius, pieceDistance) : nullptr;
            float crusherDistance = move;
            const bool hitCrusher = (move > 0.0f)
                && FindNearestCrusherHitDistance(bullet.pos, dir, move, kTurretBulletRadius, crusherDistance)
                && (!hitPiece || crusherDistance < pieceDistance);
            const float blockDistance = hitCrusher ? crusherDistance : (hitPiece ? pieceDistance : move);
            // キャラに当たるか(速い弾がすり抜けないよう刻んで調べる)。
            bool hitPlayer = false;
            if (canHitPlayer && !playerShot && blockDistance > 0.0f) {
                const int steps = std::max(1, static_cast<int>(std::ceil(blockDistance / kTurretSubStep)));
                for (int s = 1; s <= steps && !hitPlayer; ++s) {
                    const Vector3 p = bullet.pos + dir * (blockDistance * static_cast<float>(s) / static_cast<float>(steps));
                    const float dx = p.x - playerPos.x;
                    const float dz = p.z - playerPos.z;
                    if (dx * dx + dz * dz <= playerReach * playerReach
                        && p.y >= playerPos.y - kTurretBulletRadius && p.y <= playerPos.y + playerTop + kTurretBulletRadius) {
                        hitPlayer = true;
                    }
                }
            }
            if (hitPlayer) {
                playerShot = true;
                remove = true;
                ++m_turretPlayerHitsTotal;
            }
            else if (hitCrusher) {
                remove = true;
                SoundManager::PlaySE(SeId::TurretHit);
            }
            else if (hitPiece) {
                remove = true;
                OnBulletHitPiece(hitPiece, d.hits);
            }
            else {
                bullet.pos += dir * move;
                bullet.traveled += move;
                if (bullet.traveled >= d.range) {
                    remove = true;
                }
            }
            if (remove) {
                r.bullets.erase(r.bullets.begin() + static_cast<std::ptrdiff_t>(b));
            }
            else {
                ++b;
            }
        }

        if (r.render) {
            r.render->SetGlow(glow);
            std::vector<Vector3> positions;
            positions.reserve(r.bullets.size());
            for (const TurretBullet& bullet : r.bullets) {
                positions.push_back(bullet.pos);
            }
            r.render->SetBullets(positions);
        }
    }

    if (playerShot) {
        KillPlayer(DeathCause::Shot, GetStageSpawnPosition());
    }
}

void GameScene::OnBulletHitPiece(BuildingPieceComponent* piece, int hitsToBreak)
{
    const BuildingPieceRecord* record = m_buildingManager.FindRecordByComponent(piece);
    if (!record) {
        return;
    }
    ++m_turretPieceHitsTotal;
    const bool breakable = piece->IsPlayerPlaced() || record->placement.isBreakable;
    if (!breakable) {
        SoundManager::PlaySE(SeId::TurretHit);
        return;
    }
    if (piece->AddShotHit() < std::max(1, hitsToBreak)) {
        SoundManager::PlaySE(SeId::TurretHit);
        return;
    }
    // 壊れる。編集できないステージのピースは、やり直し・エディタの Stop で作り直せるよう控えておく
    // (編集できるピースは RestoreEditablePiecesTo が作り直す)。
    if (!piece->IsPlayerPlaced() && !record->placement.isEditable) {
        BrokenStagePiece broken;
        broken.placement = record->placement;
        if (m_editor) {
            broken.editorId = m_editor->ForgetPieceForBreak(piece);
        }
        m_brokenStagePieces.push_back(broken);
    }
    if (piece == m_editTargetWallComponent) {
        CancelWallEdit();
    }
    if (m_buildingManager.RemovePiece(piece)) {
        m_buildingManager.CollapseUnsupportedPieces();
        RefreshWallPreview();
        SoundManager::PlaySE(SeId::Destroy);
    }
}

void GameScene::RestoreBrokenStagePieces()
{
    for (const BrokenStagePiece& broken : m_brokenStagePieces) {
        BuildingPieceComponent* created = CreateStagePiece(broken.placement, broken.placement.isEditable);
        if (created && m_editor && broken.editorId != 0) {
            m_editor->AdoptRestoredPiece(created, broken.editorId);
        }
    }
    m_brokenStagePieces.clear();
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
        const float tA = PlateDepth(d, f, m_crusherRuntime[i].offA);
        const float tB = PlateDepth(d, f, m_crusherRuntime[i].offB);
        float faceA = 0.0f, faceB = 0.0f;
        GetCrusherFaces(i, faceA, faceB);
        const float slabs[2][2] = { { faceA - tA, faceA }, { faceB, faceB + tB } };
        for (const auto& s : slabs) {
            const Vector3 sLo = MakePoint(f.axisX, s[0], f.y0, f.lat - f.halfLen);
            const Vector3 sHi = MakePoint(f.axisX, s[1], f.y1, f.lat + f.halfLen);
            const Vector3 boxLo(std::min(sLo.x, sHi.x), f.y0, std::min(sLo.z, sHi.z));
            const Vector3 boxHi(std::max(sLo.x, sHi.x), f.y1, std::max(sLo.z, sHi.z));
            // 板の上面に載る物(下の面が上面の近く)は「動く壁の上には置けない」(docs/動く壁に乗る_仕様書.md §1)。
            const bool overlapXZ = std::min(hi.x, boxHi.x) - std::max(lo.x, boxLo.x) > 0.5f
                && std::min(hi.z, boxHi.z) - std::max(lo.z, boxLo.z) > 0.5f;
            if (overlapXZ && lo.y >= f.y1 - kCrusherTopPlaceTolerance && lo.y <= f.y1 + kCrusherTopPlaceTolerance) {
                return StagePlacementBlock::CrusherTop;
            }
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

    if (m_stageCueUsesCamera) {
        // ---- 演出カメラ(flyover / overhead) ----
        // Space / 左クリックで④(戻る)へ飛ばす(自走検証では本物の入力を読まないので、台本の SKIP_CUE で確かめる)。
        if (q.skip && m_stageCueElapsed < m_stageCueHoldEnd) {
            auto& input = CDirectInput::GetInstance();
            if (input.CheckKeyBufferTrigger(DIK_SPACE) || input.GetMouseLButtonTrigger() || GamepadInput::GetInstance().IsTriggered(PadButton::A)) {
                SkipStageCamCue();
            }
        }
        if (m_stageCueElapsed >= m_stageCueDuration) {
            StopStageCamCue();
            return;
        }
        if (m_cueCamera) {
            m_cueCamera->Evaluate(m_stageCueElapsed);
        }
        // ③の間だけ zoomFov へ寄せる(50 なら寄せない)。
        float zoom = 0.0f;
        const float t = m_stageCueElapsed;
        if (t >= m_stageCueHoldStart) {
            zoom = SmoothStep01((t - m_stageCueHoldStart) / std::max(0.01f, q.zoomIn));
            if (t >= m_stageCueHoldEnd) {
                zoom = std::min(zoom, 1.0f - SmoothStep01((t - m_stageCueHoldEnd) / std::max(0.01f, q.ret)));
            }
        }
        CameraFov::SetDegrees(CameraFov::kDefaultDegrees + (q.zoomFov - CameraFov::kDefaultDegrees) * zoom);
        m_tpsCamera->SetMouseLookEnabled(false);
        if (q.lock) {
            GameSettings::GetInstance().SetInputSuppressed(true);
            m_stageCueSuppressingInput = true;
        }
        return;
    }

    // ---- 今までの動き(turn): キャラの位置のまま、TPSカメラの向きを回して寄る ----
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
    const CamCueDef& q = m_stageObjects.camCues[index];
    const Vector3 toTarget = q.look - m_tpsCamera->GetPivotPosition();
    const float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    m_stageCueTargetYaw = (horizontal > 0.001f) ? std::atan2(toTarget.x, toTarget.z) : m_stageCueStartYaw;
    m_stageCueTargetPitch = std::clamp(std::atan2(toTarget.y, std::max(horizontal, 0.001f)), -1.3f, 1.3f);

    // flyover / overhead は演出カメラへ切り替える(TPSカメラはそのまま。戻る時に元の絵へつながる)。
    m_stageCueUsesCamera = (q.style != CamCueStyle::Turn) && m_cueCamera && m_playerObject;
    if (m_stageCueUsesCamera) {
        BuildStageCueCameraKeys(q);
        m_cueCamera->Evaluate(0.0f);
        CameraManager::SetActiveCamera("CueCamera");
    }
    else {
        m_stageCueHoldStart = std::max(0.01f, q.turn);
        m_stageCueHoldEnd = m_stageCueHoldStart + std::max(0.0f, q.hold);
        m_stageCueDuration = m_stageCueHoldEnd + std::max(0.01f, q.ret);
    }

    // 演出に合わせる迫る壁: 開いた状態へ戻し、カメラが着いた瞬間(③の始め)に閉じ始める
    // (docs/迫る壁の見本と1枚化_仕様書.md §2.2)。演出が始まった時はカメラがまだキャラの所なので、戻す瞬間は映らない。
    if (!q.crusher.empty()) {
        for (std::size_t i = 0; i < m_stageObjects.crushers.size() && i < m_crusherRuntime.size(); ++i) {
            const CrusherDef& d = m_stageObjects.crushers[i];
            if (d.name != q.crusher || d.mode != CrusherMode::Cycle) {
                continue;
            }
            CrusherRuntime& r = m_crusherRuntime[i];
            const CrusherFrame f = FrameOf(d);
            r.offA = f.open;
            r.offB = f.open;
            r.stoppedA = r.stoppedB = false;
            r.stopperA.clear();
            r.stopperB.clear();
            r.phase = CrusherPhase::OpenHold;
            r.timer = std::max(0.0f, d.openHold - m_stageCueHoldStart);
            UpdateCrusherSlabTransforms(i);
        }
    }
}

// -----------------------------
//  演出カメラのキーの並びを作る(docs/ゴールのアピール演出_仕様書.md §2・§3)。
//  flyover: ①キャラの後ろから上がる → ②俯瞰で注目先の上空へ → ③注目先を斜め上から見て止まる → ④元のカメラへ戻る。
//  overhead: ①キャラの真上へ上がり、注目先を画面に入れて止まる(③) → ④戻る。
// -----------------------------
void GameScene::BuildStageCueCameraKeys(const CamCueDef& q)
{
    if (!m_cueCamera || !m_playerObject) {
        return;
    }
    const Vector3 startPos = m_tpsCamera ? m_tpsCamera->GetPosition() : CameraManager::GetActiveCameraPosition();
    const Vector3 startLook = m_tpsCamera ? m_tpsCamera->GetLookat() : CameraManager::GetActiveCameraLookat();
    const Vector3 player = m_playerObject->GetTransform().GetPosition();
    const Vector3 target = q.look;
    Vector3 dir = target - player;
    dir.y = 0.0f;
    float length = dir.Length();
    if (length < 1.0f) {
        // 注目先が真上・真下の時は、今のカメラの前を向きにする。
        dir = startLook - startPos;
        dir.y = 0.0f;
        length = std::max(1.0f, dir.Length());
    }
    dir /= std::max(0.001f, dir.Length());
    const float height = std::max(100.0f, q.height);
    const float dist = std::max(50.0f, q.dist);
    const float rise = std::max(0.05f, q.rise);
    const float travel = std::max(0.05f, q.travel);
    const float hold = std::max(0.0f, q.hold);
    const float ret = std::max(0.05f, q.ret);

    std::vector<CueCamera::Key> keys;
    keys.push_back({ startPos, startLook, 0.0f });
    if (q.style == CamCueStyle::Flyover) {
        // ① キャラの少し後ろの上空。ステージを前へ見下ろす。
        const Vector3 risePos = player - dir * 120.0f + Vector3(0.0f, height, 0.0f);
        const Vector3 riseLook = player + dir * std::min(length * 0.5f, 900.0f);
        // ③ 注目先の手前・斜め上。目印を使う時は、足元から矢印まで画面に入るよう、矢印の先の高さの9割の所を見る。
        float lookUp = 40.0f;
        for (const MarkerDef& m : m_stageObjects.markers) {
            if (!q.marker.empty() && m.name == q.marker) {
                lookUp = std::max(lookUp, m.height * 0.9f);
            }
        }
        const Vector3 holdLook = target + Vector3(0.0f, lookUp, 0.0f);
        const Vector3 holdPos = holdLook - dir * dist + Vector3(0.0f, dist * 0.35f, 0.0f);
        m_stageCueHoldStart = rise + travel;
        keys.push_back({ risePos, riseLook, rise });
        keys.push_back({ holdPos, holdLook, m_stageCueHoldStart });
    }
    else {
        // overhead: キャラの真上(少し後ろ)から、キャラと注目先の間を見下ろす。
        const Vector3 risePos = player - dir * 60.0f + Vector3(0.0f, height, 0.0f);
        const Vector3 riseLook = (player + target) * 0.5f;
        m_stageCueHoldStart = rise;
        keys.push_back({ risePos, riseLook, rise });
    }
    m_stageCueHoldEnd = m_stageCueHoldStart + hold;
    keys.push_back({ keys.back().position, keys.back().lookat, m_stageCueHoldEnd });
    m_stageCueDuration = m_stageCueHoldEnd + ret;
    keys.push_back({ startPos, startLook, m_stageCueDuration });
    m_cueCamera->SetKeys(keys);
}

bool GameScene::IsStageCueHolding(const std::string& name) const
{
    if (m_stageCueActive < 0 || m_stageCueActive >= static_cast<int>(m_stageObjects.camCues.size())) {
        return false;
    }
    if (m_stageObjects.camCues[m_stageCueActive].name != name) {
        return false;
    }
    return m_stageCueElapsed >= m_stageCueHoldStart && m_stageCueElapsed < m_stageCueHoldEnd;
}

void GameScene::SkipStageCamCue()
{
    if (m_stageCueActive < 0) {
        return;
    }
    if (m_stageCueElapsed < m_stageCueHoldEnd) {
        m_stageCueElapsed = m_stageCueHoldEnd;
    }
}

void GameScene::StopStageCamCue()
{
    if (m_stageCueActive >= 0 && m_tpsCamera) {
        m_tpsCamera->SetYaw(m_stageCueStartYaw);
        m_tpsCamera->SetPitch(m_stageCueStartPitch);
    }
    if (m_stageCueUsesCamera) {
        CameraManager::SetActiveCamera("TPSCamera");
        m_stageCueUsesCamera = false;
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
//  目印(MARKER)
// =============================================================

void GameScene::UpdateStageMarkers()
{
    if (!m_stageObjectsActive) {
        return;
    }
    const std::size_t count = std::min({ m_stageObjects.markers.size(), m_markerComponents.size(), m_markerObjects.size() });
    if (m_markerRevealed.size() != count) {
        m_markerRevealed.assign(count, false);
    }
    const Vector3 playerPos = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, -99999.0f, 0.0f);
    const float grid = std::max(1.0f, m_buildGridSpacing);
    const bool cueActive = m_stageCueActive >= 0 && m_stageCueActive < static_cast<int>(m_stageObjects.camCues.size());

    for (std::size_t i = 0; i < count; ++i) {
        const MarkerDef& d = m_stageObjects.markers[i];
        StageMarkerRenderComponent* comp = m_markerComponents[i];
        GameObject* obj = m_markerObjects[i];
        if (!comp || !obj) {
            continue;
        }
        const Vector3 target = d.targetGoal ? m_goalPosition : d.pos;
        obj->GetTransform().SetPosition(target);
        comp->SetColor(d.color);
        comp->SetSize(d.size);
        comp->SetHeight(d.height);
        comp->SetBob(d.bob);
        comp->SetSpin(d.spin);
        comp->SetBeam(d.beam);

        // この目印を使う演出が③(注目先で止まっている)か。
        bool holding = false;
        if (cueActive) {
            const CamCueDef& q = m_stageObjects.camCues[m_stageCueActive];
            holding = (q.marker == d.name) && IsStageCueHolding(q.name);
        }
        // 演出の③が来たら(または、この目印を使う演出が無ければ最初から)「見せてよい」にする。
        bool usedByCue = false;
        for (const CamCueDef& q : m_stageObjects.camCues) {
            if (q.marker == d.name) {
                usedByCue = true;
                break;
            }
        }
        if (holding || !usedByCue) {
            m_markerRevealed[i] = true;
        }

        bool shown = d.showCue && holding;
        // いつも見せるのは初級だけ(矢印のヒントと同じ扱い)。中級・上級では演出の間だけ。
        if (d.showAlways && m_markerRevealed[i] && IsHintEnabled(HintKind::GuideArrow)) {
            shown = true;
        }
        if (d.hideNear && !holding) {
            Vector3 toTarget = target - playerPos;
            const float dy = std::abs(toTarget.y);
            toTarget.y = 0.0f;
            if (toTarget.LengthSquared() <= (grid * 2.0f) * (grid * 2.0f) && dy <= grid * 2.0f) {
                shown = false;
            }
        }
        comp->SetShown(shown);
        comp->SetEmphasis(holding);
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
    // 範囲に入った時に出す文は、範囲で始まった演出(見本を見せる演出など)の間は出し始めを待つ
    // (演出の文と重ならないように。docs/迫る壁の見本と1枚化_仕様書.md §6-3)。ステージ開始の演出は今までどおり待たない。
    const bool triggerCuePlaying = m_stageCueActive >= 0
        && m_stageCueActive < static_cast<int>(m_stageObjects.camCues.size())
        && !m_stageObjects.camCues[m_stageCueActive].startOnSpawn;
    for (std::size_t i = 0; i < m_stageObjects.texts.size(); ++i) {
        const TextUiDef& d = m_stageObjects.texts[i];
        TextUiRuntime& r = m_textUiRuntime[i];
        const Vector3 size = d.areaMax - d.areaMin;
        const bool alwaysInArea = size.x <= 0.0f || size.y <= 0.0f || size.z <= 0.0f;
        // 審査会パネルの「文をもう一度」で選んだ文は、範囲に関係なく出す(表示の秒数が無い文は 4 秒で消す)。
        const bool forced = std::find(m_forcedTextUiIndices.begin(), m_forcedTextUiIndices.end(), static_cast<int>(i)) != m_forcedTextUiIndices.end();
        constexpr float kForcedTextSeconds = 4.0f;
        // cue= があれば、範囲の代わりに「その演出が注目先で止まっている間(③)」だけ出す。
        const bool inArea = forced || (!d.cue.empty() ? IsStageCueHolding(d.cue)
            : (alwaysInArea || InsideBox(p, d.areaMin, d.areaMax)));
        if (!inArea) {
            r.armed = true;
        }
        const auto timedOut = [&]() {
            const float limit = d.seconds > 0.0f ? d.seconds : (forced ? kForcedTextSeconds : 0.0f);
            return limit > 0.0f && r.sinceEnter >= limit;
        };
        switch (r.state) {
        case 0:   // 待ち
            if (inArea && r.armed && !(d.once && r.shown) && !(d.cue.empty() && triggerCuePlaying)) {
                r.state = 1;
                r.sinceEnter = 0.0f;
                r.shown = true;
                r.armed = false;
            }
            break;
        case 1:   // フェードイン
            r.sinceEnter += dt;
            r.alpha = (d.fadeIn > 0.0f) ? std::min(1.0f, r.alpha + dt / d.fadeIn) : 1.0f;
            if (!inArea || timedOut()) {
                r.state = 3;
            }
            else if (r.alpha >= 1.0f) {
                r.state = 2;
            }
            break;
        case 2:   // 表示中
            r.sinceEnter += dt;
            r.alpha = 1.0f;
            if (!inArea || timedOut()) {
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
        // 出し直した文が消え始めたら、範囲で出す普段の動きに戻す。
        if (forced && r.state >= 3) {
            m_forcedTextUiIndices.erase(std::remove(m_forcedTextUiIndices.begin(), m_forcedTextUiIndices.end(), static_cast<int>(i)), m_forcedTextUiIndices.end());
        }
    }
}

// コントローラー版の練習の文(GameSceneDraw.cpp)。字を焼くために使う。
std::string GetStepPadTemplate(const StepDef& step);
std::string GetStepDisplayText(const StepDef& step);

void GameScene::RequestTextUiGlyphs() const
{
#if GAME_ENABLE_IMGUI
    for (const TextUiDef& d : m_stageObjects.texts) {
        ImGuiSystem::RequestHudGlyphs(d.text.c_str());
    }
    // 練習のやることリストの文(欄の見出し・行・全部終わった時の文)。
    for (const LessonDef& d : m_stageObjects.lessons) {
        ImGuiSystem::RequestHudGlyphs(d.title.c_str());
        ImGuiSystem::RequestHudGlyphs(d.doneText.c_str());
    }
    for (const StepDef& d : m_stageObjects.steps) {
        ImGuiSystem::RequestHudGlyphs(d.text.c_str());
        ImGuiSystem::RequestHudGlyphs(GetStepPadTemplate(d).c_str());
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
    const float fontPx = std::max(1.0f, d.size * d.scale * (vpH / 720.0f) * ImGuiSystem::GetUiScale());   // UIの大きさも掛ける(2026-11-24)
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
bool GameScene::IsEditorPausedForTextUi() const
{
    return m_isStageEditorEditor && m_editor && m_editor->IsPlaying() && m_editor->IsEditorFrozenByPause();
}

float GameScene::GetTextUiDrawAlpha(int index) const
{
    // Pause 中は画面が見えるようテキストを隠す。Inspector で選んで調整中の物だけ、範囲・時間に関係なく出す。
    if (IsEditorPausedForTextUi()) {
        return (index == m_textUiGizmoSelected) ? 1.0f : 0.0f;
    }
    return (index >= 0 && index < static_cast<int>(m_textUiRuntime.size())) ? m_textUiRuntime[static_cast<std::size_t>(index)].alpha : 0.0f;
}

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
    const bool editorPaused = IsEditorPausedForTextUi();

    ImFont* font = ImGuiSystem::GetHudFont(ImGuiSystem::HudFont::Display);
    if (!font) font = ImGui::GetFont();
    if (!font) return;
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), true);

    for (int i = 0; i < static_cast<int>(m_stageObjects.texts.size()); ++i) {
        const TextUiDef& d = m_stageObjects.texts[i];
        const float alpha = GetTextUiDrawAlpha(i);
        if (alpha <= 0.001f || d.text.empty()) {
            continue;
        }
        const float fontPx = std::max(1.0f, d.size * d.scale * (vpH / 720.0f) * ImGuiSystem::GetUiScale());   // UIの大きさも掛ける(2026-11-24)
        const ImVec2 ts = font->CalcTextSizeA(fontPx, FLT_MAX, 0.0f, d.text.c_str());
        const ImVec2 center(vpX + d.posX * vpW, vpY + d.posY * vpH);
        const ImVec2 topLeft(center.x - ts.x * 0.5f, center.y - ts.y * 0.5f);
        const int vtxStart = drawList->VtxBuffer.Size;
        if (d.plate) {
            DrawHudTextPlate(drawList, center, ts, fontPx, alpha * d.color.w);
        }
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
    if (command == "OBJ_CLEAR_LESSONS") {
        // ステージにある練習(LESSON・STEP・GHOST)だけを消す(試しのリストを足して確かめる台本用。2026-11-26)。
        m_stageObjects.lessons.clear();
        m_stageObjects.steps.clear();
        m_stageObjects.ghosts.clear();
        RebuildStageObjectRuntime();
        ResetLessonState();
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
        for (int i = 0; i < static_cast<int>(m_stageObjects.markers.size()); ++i) if (m_stageObjects.markers[i].name == name) { kind = 5; index = i; line = StageObjectsIO::FormatMarker(m_stageObjects.markers[i]); }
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
        case 5: m_stageObjects.markers[index] = temp.markers.front(); break;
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
        else if (type == "turrets") actual = m_stageObjects.turrets.size();
        else if (type == "nobuild") actual = m_stageObjects.noBuilds.size();
        else if (type == "guide") actual = m_stageObjects.guides.size();
        else if (type == "camcue") actual = m_stageObjects.camCues.size();
        else if (type == "textui") actual = m_stageObjects.texts.size();
        else if (type == "marker") actual = m_stageObjects.markers.size();
        else if (type == "lesson") actual = m_stageObjects.lessons.size();
        else if (type == "step") actual = m_stageObjects.steps.size();
        else if (type == "ghost") actual = m_stageObjects.ghosts.size();
        else { fail("ASSERT_OBJ_COUNT: unknown type " + type); return true; }
        if (actual != expected) {
            fail("ASSERT_OBJ_COUNT: " + type + " want " + std::to_string(expected) + " got " + std::to_string(actual));
        }
        else ok(command);
        return true;
    }
    // ---- 演出カメラ・目印(docs/ゴールのアピール演出_仕様書.md §8)----
    if (command == "ASSERT_CUE_CAMERA_PLAYING") {
        // ASSERT_CUE_CAMERA_PLAYING 1|0  … 俯瞰カメラの間か(1 の間は操作の UI を描かない。DrawGameUI)
        int want = 0;
        args >> want;
        if (IsStageCueCameraPlaying() != (want != 0)) fail(command + ": want " + std::to_string(want));
        else ok(command);
        return true;
    }
    if (command == "SKIP_CUE") {
        // Space / 左クリックで飛ばしたのと同じ(④へ)。
        SkipStageCamCue();
        ok(command);
        return true;
    }
    if (command == "ASSERT_ACTIVE_CAMERA") {
        std::string want;
        args >> want;
        const std::string actual = CameraManager::GetActiveCameraName();
        if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CUE_CAMERA_NEAR") {
        // ASSERT_CUE_CAMERA_NEAR x y z 誤差  … 今の演出カメラの位置
        Vector3 want;
        float tolerance = 1.0f;
        args >> want.x >> want.y >> want.z >> tolerance;
        if (!m_cueCamera) { fail(command + ": no cue camera"); return true; }
        const Vector3 actual = m_cueCamera->GetPosition();
        const float distance = (actual - want).Length();
        if (distance > tolerance) {
            fail(command + ": at " + std::to_string(actual.x) + "," + std::to_string(actual.y) + "," + std::to_string(actual.z)
                + " dist " + std::to_string(distance));
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CUE_CAMERA_ABOVE_PLAYER") {
        // ASSERT_CUE_CAMERA_ABOVE_PLAYER 高さ  … 演出カメラがキャラの足元よりこれ以上高いか(俯瞰になっているか)
        float minHeight = 0.0f;
        args >> minHeight;
        minHeight *= m_stageScale.v;
        if (!m_cueCamera || !m_playerObject) { fail(command + ": no cue camera"); return true; }
        const float height = m_cueCamera->GetPosition().y - m_playerObject->GetTransform().GetPosition().y;
        if (height < minHeight) fail(command + ": height " + std::to_string(height));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CUE_CAMERA_LOOKS") {
        // ASSERT_CUE_CAMERA_LOOKS x y z 角度  … 演出カメラの向きと「カメラ → その点」の向きの差が角度(度)以内か
        Vector3 point;
        float maxDegrees = 10.0f;
        args >> point.x >> point.y >> point.z >> maxDegrees;
        point = m_stageScale.Point(point);   // 台本の数はグリッド 90 の時の数
        if (!m_cueCamera) { fail(command + ": no cue camera"); return true; }
        Vector3 forward = m_cueCamera->GetLookat() - m_cueCamera->GetPosition();
        Vector3 toPoint = point - m_cueCamera->GetPosition();
        if (forward.LengthSquared() < 1e-6f || toPoint.LengthSquared() < 1e-6f) { fail(command + ": degenerate"); return true; }
        forward.Normalize();
        toPoint.Normalize();
        const float degrees = std::acos(std::clamp(forward.Dot(toPoint), -1.0f, 1.0f)) * 180.0f / kPi;
        if (degrees > maxDegrees) fail(command + ": off by " + std::to_string(degrees) + " deg");
        else ok(command);
        return true;
    }
    if (command == "ASSERT_MARKER_VISIBLE") {
        // ASSERT_MARKER_VISIBLE <名前> 0|1  … 目印が見えているか(出る・消える途中も「見えている」)
        std::string name;
        int want = 0;
        args >> name >> want;
        int index = -1;
        for (int k = 0; k < static_cast<int>(m_stageObjects.markers.size()); ++k) {
            if (m_stageObjects.markers[k].name == name) index = k;
        }
        if (index < 0 || index >= static_cast<int>(m_markerComponents.size()) || !m_markerComponents[index]) {
            fail(command + ": no marker " + name);
            return true;
        }
        const bool visible = m_markerComponents[index]->GetVisibleScale() > 0.001f;
        if (visible != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (visible ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_STOP_FLASH") {
        // ASSERT_STOP_FLASH <Wall|Floor|Stairs> x y z 0|1 … 迫る壁の板を止めて黄色く光っているか(docs/迫る壁の見本と1枚化_仕様書.md §2.3)
        std::string typeName;
        BuildingGridCoord g;
        int want = 0;
        args >> typeName >> g.x >> g.y >> g.z >> want;
        const BuildingType type = (typeName == "Floor") ? BuildingType::Floor
            : (typeName == "Stairs") ? BuildingType::Stairs : BuildingType::Wall;
        const BuildingPieceRecord* rec = m_buildingManager.FindPieceAtGrid(type, g);
        if (!rec || !rec->component) { fail(command + ": no piece"); return true; }
        const bool actual = rec->component->GetStopFlashSeconds() > 0.0f;
        if (actual != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    // ---- 練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3) ----
    if (command == "ASSERT_LESSON") {
        // ASSERT_LESSON <名前> <✓ の数> … 今出しているリストと、✓ が付いた行の数 / ASSERT_LESSON none … 出していない
        std::string name;
        int want = 0;
        args >> name;
        const bool active = m_activeLessonIndex >= 0 && m_activeLessonIndex < static_cast<int>(m_stageObjects.lessons.size())
            && m_activeLessonIndex < static_cast<int>(m_lessonRuntime.size());
        const std::string actualName = active ? m_stageObjects.lessons[static_cast<std::size_t>(m_activeLessonIndex)].name : "none";
        if (name == "none") {
            if (active) fail(command + ": want none got " + actualName);
            else ok(command);
            return true;
        }
        args >> want;
        const int actual = active ? m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)].doneCount : -1;
        if (actualName != name || actual != want) {
            fail(command + ": want " + name + " " + std::to_string(want) + " got " + actualName + " " + std::to_string(actual));
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_STEP_TEXT") {
        // ASSERT_STEP_TEXT <リスト名> <何行目> <含まれるはずの文字> … いま画面に出す文(コントローラーを使っていればコントローラー版)にその文字が入っているか
        std::string name;
        int order = 0;
        args >> name >> order;
        std::string want;
        std::getline(args >> std::ws, want);
        const StepDef* found = nullptr;
        for (const StepDef& s : m_stageObjects.steps) {
            if (s.lesson == name && s.order == order) found = &s;
        }
        if (!found) { fail(command + ": no step"); return true; }
        const std::string text = GetStepDisplayText(*found);
        if (text.find(want) == std::string::npos) fail(command + ": want [" + want + "] got [" + text + "]");
        else ok(command);
        return true;
    }
    if (command == "ASSERT_LESSON_FINISHED") {
        // ASSERT_LESSON_FINISHED <名前> 0|1 … 全部終わったか
        std::string name;
        int want = 0;
        args >> name >> want;
        int index = -1;
        for (int i = 0; i < static_cast<int>(m_stageObjects.lessons.size()); ++i) {
            if (m_stageObjects.lessons[static_cast<std::size_t>(i)].name == name) index = i;
        }
        if (index < 0 || index >= static_cast<int>(m_lessonRuntime.size())) { fail(command + ": no lesson " + name); return true; }
        const bool actual = m_lessonRuntime[static_cast<std::size_t>(index)].finished;
        if (actual != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_GHOST") {
        // ASSERT_GHOST <名前> 0|1 … 目印が出ているか(置く目印 = 黄色のピース / 開ける目印 = 対象のマスが黄色)
        std::string name;
        int want = 0;
        args >> name >> want;
        int index = -1;
        for (int i = 0; i < static_cast<int>(m_stageObjects.ghosts.size()); ++i) {
            if (m_stageObjects.ghosts[static_cast<std::size_t>(i)].name == name) index = i;
        }
        if (index < 0) { fail(command + ": no ghost " + name); return true; }
        const GhostDef& ghost = m_stageObjects.ghosts[static_cast<std::size_t>(index)];
        bool actual = false;
        if (ghost.kind == GhostKind::EditWall || ghost.kind == GhostKind::EditFloor) {
            const BuildingPieceComponent* target = FindLessonGhostTarget(ghost);
            actual = target && target->IsHintActive();
        }
        else {
            const GameObject* obj = (static_cast<std::size_t>(index) < m_lessonGhostObjects.size()) ? m_lessonGhostObjects[static_cast<std::size_t>(index)] : nullptr;
            actual = obj && obj->IsActive();
        }
        if (actual != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_GHOST_DONE") {
        // ASSERT_GHOST_DONE <名前> 0|1 … 目印の所に条件どおりの物があるか
        std::string name;
        int want = 0;
        args >> name >> want;
        const GhostDef* found = nullptr;
        for (const GhostDef& ghost : m_stageObjects.ghosts) {
            if (ghost.name == name) found = &ghost;
        }
        if (!found) { fail(command + ": no ghost " + name); return true; }
        const bool actual = IsLessonGhostDone(*found);
        if (actual != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_LESSON_FLASH") {
        // ASSERT_LESSON_FLASH <札|none> … 今の行で点滅させている札
        std::string want;
        args >> want;
        const std::string actual = m_lessonFlashKey.empty() ? "none" : m_lessonFlashKey;
        if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    // ---- 練習の説明の札と、入力を絞る(2026-11-26) ----
    if (command == "LESSON_CARD_AUTO") {
        // LESSON_CARD_AUTO 0|1 … 札をすぐ閉じるか(初めは 1)
        int value = 1;
        args >> value;
        m_debugLessonCardAuto = (value != 0);
        ok(command);
        return true;
    }
    if (command == "LESSON_CARD_CONFIRM" || command == "LESSON_CARD_SKIP") {
        // 札の「次へ」(決定) / 「練習を飛ばす」と同じ。札が出ていなければ FAIL。
        if (!m_lessonCardOpen) { fail(command + ": card is not open"); return true; }
        if (command == "LESSON_CARD_SKIP") SkipActiveLesson();
        else CloseLessonCard();
        ok(command);
        return true;
    }
    if (command == "ASSERT_LESSON_CARD") {
        // ASSERT_LESSON_CARD 0|1 … 説明の札が出ているか
        int want = 0;
        args >> want;
        if (m_lessonCardOpen != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (m_lessonCardOpen ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_ACTION_BLOCKED") {
        // ASSERT_ACTION_BLOCKED <操作名(GameSettings の名前)> 0|1 … 練習で今その操作を絞っているか
        std::string name;
        int want = 0;
        args >> name >> want;
        InputAction action = InputAction::Count;
        for (int a = 0; a < static_cast<int>(InputAction::Count); ++a) {
            if (name == GameSettings::GetActionName(static_cast<InputAction>(a))) action = static_cast<InputAction>(a);
        }
        if (action == InputAction::Count) { fail(command + ": no action " + name); return true; }
        const bool actual = GameSettings::GetInstance().IsActionBlocked(action);
        if (actual != (want != 0)) fail(command + ": " + name + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_LESSON_OK") {
        // ASSERT_LESSON_OK 0|1 … 「OK！」を出しているか
        int want = 0;
        args >> want;
        const bool actual = m_lessonOkRemaining > 0.0f;
        if (actual != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_ON_CRUSHER_TOP") {
        // ASSERT_ON_CRUSHER_TOP 0|1: キャラが動く壁の板の上に立っているか(docs/動く壁に乗る_仕様書.md)。
        int want = 0;
        args >> want;
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, -99999.0f, 0.0f);
        const bool actual = IsOnCrusherTop(p, m_playerFootSupportMargin, 3.0f);
        if (actual == (want != 0)) ok(command);
        else fail(command + ": got " + (actual ? "1" : "0") + " at " + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(p.z));
        return true;
    }
    if (command == "ASSERT_CRUSHER_OFFSET" || command == "ASSERT_CRUSHER_STOPPER") {
        // ASSERT_CRUSHER_OFFSET <名前> A|B <最小> <最大>  … 中心からその板の面までの距離(開=lane/2、0=真ん中、マイナス=真ん中を越えた)
        // ASSERT_CRUSHER_STOPPER <名前> A|B <数>          … その板の受けになっているプレイヤーの壁の数(0 = 受け無し)
        std::string name, side;
        args >> name >> side;
        const int i = findCrusher(name);
        if (i < 0 || i >= static_cast<int>(m_crusherRuntime.size())) { fail(command + ": no crusher " + name); return true; }
        if (side != "A" && side != "B") { fail(command + ": side must be A or B"); return true; }
        const CrusherRuntime& r = m_crusherRuntime[i];
        if (command == "ASSERT_CRUSHER_OFFSET") {
            float lo = 0.0f, hi = 0.0f;
            args >> lo >> hi;
            const float off = (side == "A") ? r.offA : r.offB;
            if (off < lo || off > hi) fail(command + ": " + name + " " + side + " off " + std::to_string(off) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
            else ok(command);
        }
        else {
            int want = 0;
            args >> want;
            const int actual = static_cast<int>((side == "A") ? r.stopperA.size() : r.stopperB.size());
            if (actual != want) fail(command + ": " + name + " " + side + " want " + std::to_string(want) + " got " + std::to_string(actual));
            else ok(command);
        }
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
            r.stopperA.clear();
            r.stopperB.clear();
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
    // ---- 砲台(docs/砲台_仕様書.md) ----
    const auto parsePieceType = [](const std::string& n, BuildingType& t) {
        if (n == "Wall") { t = BuildingType::Wall; return true; }
        if (n == "Floor") { t = BuildingType::Floor; return true; }
        if (n == "Stairs") { t = BuildingType::Stairs; return true; }
        return false;
    };
    const auto compare = [](float actual, const std::string& op, float value) {
        return (op == ">=") ? (actual >= value) : (op == "<=") ? (actual <= value) : (std::abs(actual - value) < 0.001f);
    };
    if (command == "ASSERT_TURRET_SHOTS") {
        // ASSERT_TURRET_SHOTS >=|<=|== n: 撃った弾の合計(やり直しで 0)。
        std::string op;
        float value = 0.0f;
        args >> op >> value;
        if (compare(static_cast<float>(m_turretShotsTotal), op, value)) ok(command);
        else fail(command + ": got " + std::to_string(m_turretShotsTotal) + " want " + op + " " + std::to_string(value));
        return true;
    }
    if (command == "ASSERT_TURRET_PIECE_HITS" || command == "ASSERT_TURRET_PLAYER_HITS") {
        // ASSERT_TURRET_PIECE_HITS >=|<=|== n: ピースに当たった弾の合計(やり直しで 0)。
        // ASSERT_TURRET_PLAYER_HITS >=|<=|== n: キャラに当たった弾の合計(無敵で効かなかった分も。やり直しで 0)。
        std::string op;
        float value = 0.0f;
        args >> op >> value;
        const int actual = (command == "ASSERT_TURRET_PIECE_HITS") ? m_turretPieceHitsTotal : m_turretPlayerHitsTotal;
        if (compare(static_cast<float>(actual), op, value)) ok(command);
        else fail(command + ": got " + std::to_string(actual) + " want " + op + " " + std::to_string(value));
        return true;
    }
    if (command == "WAIT_TURRET_SHOTS") {
        // WAIT_TURRET_SHOTS n timeoutMs: 撃った弾の合計が n 以上になるまで待つ。
        int want = 0;
        float timeoutMs = 8000.0f;
        args >> want >> timeoutMs;
        static std::size_t s_waitLine = static_cast<std::size_t>(-1);
        static std::chrono::steady_clock::time_point s_waitStart;
        const auto now = std::chrono::steady_clock::now();
        if (s_waitLine != m_debugScriptIndex) {
            s_waitLine = m_debugScriptIndex;
            s_waitStart = now;
        }
        if (m_turretShotsTotal >= want) {
            s_waitLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        if (std::chrono::duration<float, std::milli>(now - s_waitStart).count() > timeoutMs) {
            s_waitLine = static_cast<std::size_t>(-1);
            fail(command + ": shots " + std::to_string(m_turretShotsTotal) + " < " + std::to_string(want));
            return true;
        }
        --m_debugScriptIndex;
        m_debugScriptYield = true;   // 次のフレームでこの行をもう一度実行する
        m_debugScriptStatus = command + ": waiting";
        return true;
    }
    if (command == "ASSERT_BULLETS" || command == "ASSERT_TURRET_GLOW" || command == "ASSERT_BULLETS_ABOVE") {
        // ASSERT_BULLETS name >=|<=|== n: その砲台の飛んでいる弾の数。
        // ASSERT_TURRET_GLOW name 0|1: 口が光っているか(撃つ前の予告)。
        std::string name;
        args >> name;
        int index = -1;
        for (std::size_t k = 0; k < m_stageObjects.turrets.size(); ++k) {
            if (m_stageObjects.turrets[k].name == name) index = static_cast<int>(k);
        }
        if (index < 0 || index >= static_cast<int>(m_turretRuntime.size())) { fail(command + ": no turret " + name); return true; }
        const TurretRuntime& r = m_turretRuntime[static_cast<std::size_t>(index)];
        if (command == "ASSERT_BULLETS_ABOVE") {
            // ASSERT_BULLETS_ABOVE name y >=|<=|== n: その砲台の弾のうち、高さ y より上にある数(床を抜けたか)。
            float y = 0.0f, value = 0.0f;
            std::string op;
            args >> y >> op >> value;
            int count = 0;
            for (const TurretBullet& b : r.bullets) {
                if (b.pos.y > y) ++count;
            }
            if (compare(static_cast<float>(count), op, value)) ok(command);
            else fail(command + ": " + name + " above " + std::to_string(count) + " want " + op + " " + std::to_string(value));
            return true;
        }
        if (command == "ASSERT_BULLETS") {
            std::string op;
            float value = 0.0f;
            args >> op >> value;
            if (compare(static_cast<float>(r.bullets.size()), op, value)) ok(command);
            else fail(command + ": " + name + " bullets " + std::to_string(r.bullets.size()) + " want " + op + " " + std::to_string(value));
            return true;
        }
        int want = 0;
        args >> want;
        const TurretDef& d = m_stageObjects.turrets[static_cast<std::size_t>(index)];
        const float local = m_turretTime - std::max(0.0f, d.startDelay);
        const float untilNext = static_cast<float>(r.shotsFired + 1) * std::max(0.1f, d.interval) - local;
        const bool glowing = untilNext <= kTurretWarnSeconds;
        if (glowing == (want != 0)) ok(command);
        else fail(command + ": " + name + " glow " + (glowing ? "1" : "0") + " untilNext " + std::to_string(untilNext));
        return true;
    }
    if (command == "ASSERT_PIECE_SHOT_HITS" || command == "SET_PIECE_BREAKABLE") {
        // ASSERT_PIECE_SHOT_HITS type gx gy gz n: そのピースに当たった弾の数。
        // SET_PIECE_BREAKABLE type gx gy gz 0|1: ステージのピースに「弾で壊れる」印を付ける/外す(テスト用)。
        std::string typeName;
        BuildingGridCoord grid;
        int value = 0;
        BuildingType type = BuildingType::Wall;
        if (!(args >> typeName >> grid.x >> grid.y >> grid.z >> value) || !parsePieceType(typeName, type)) {
            fail(command + ": bad args");
            return true;
        }
        const BuildingPieceRecord* record = m_buildingManager.FindPieceAtGrid(type, grid);
        if (!record || !record->component) { fail(command + ": no piece"); return true; }
        if (command == "SET_PIECE_BREAKABLE") {
            BuildingPiecePlacement p = record->placement;
            p.isBreakable = (value != 0);
            m_buildingManager.UpdatePiecePlacement(record->component, p);
            ok(command);
            return true;
        }
        if (record->component->GetShotHits() == value) ok(command);
        else fail(command + ": got " + std::to_string(record->component->GetShotHits()) + " want " + std::to_string(value));
        return true;
    }
    if (command == "ASSERT_BROKEN_STAGE_PIECES") {
        // ASSERT_BROKEN_STAGE_PIECES n: 弾で壊れて、やり直しで作り直す予定のステージのピースの数。
        std::size_t want = 0;
        args >> want;
        if (m_brokenStagePieces.size() == want) ok(command);
        else fail(command + ": got " + std::to_string(m_brokenStagePieces.size()) + " want " + std::to_string(want));
        return true;
    }
    if (command == "WAIT_SPIKE_PHASE" || command == "ASSERT_SPIKE_PHASE" || command == "ASSERT_SPIKE_TIP") {
        // 上がるとげ(docs/動く壁と上がるとげ_仕様書.md §2)。
        //  WAIT_SPIKE_PHASE name down|warn|rising|up|lowering timeoutMs: その段階になるまで待つ。
        //  ASSERT_SPIKE_PHASE name phase: 今の段階を確かめる。
        //  ASSERT_SPIKE_TIP name x z >=|<= value: (x, z) でのとげの先の高さ(床で止めた後)を確かめる。
        static const char* const kSpikePhaseNames[] = { "down", "warn", "rising", "up", "lowering" };
        std::string name;
        args >> name;
        int index = -1;
        for (std::size_t k = 0; k < m_stageObjects.spikes.size(); ++k) {
            if (m_stageObjects.spikes[k].name == name) index = static_cast<int>(k);
        }
        if (index < 0 || index >= static_cast<int>(m_spikeRuntime.size()) || !m_stageObjects.spikes[static_cast<std::size_t>(index)].rise) {
            fail(command + ": no rising spike " + name);
            return true;
        }
        const SpikeRuntime& r = m_spikeRuntime[static_cast<std::size_t>(index)];
        const SpikeDef& s = m_stageObjects.spikes[static_cast<std::size_t>(index)];
        if (command == "ASSERT_SPIKE_TIP") {
            float x = 0.0f, z = 0.0f, value = 0.0f;
            std::string op;
            if (!(args >> x >> z >> op >> value)) { fail(command + ": bad args"); return true; }
            const float tip = std::min(s.baseY + r.fraction * std::max(1.0f, s.height), GetRisingSpikeTipCap(static_cast<std::size_t>(index), x, z));
            const bool pass = (op == ">=") ? (tip >= value) : (tip <= value);
            if (pass) ok(command + " tip=" + std::to_string(tip));
            else fail(command + ": " + name + " tip " + std::to_string(tip) + " " + op + " " + std::to_string(value) + " failed");
            return true;
        }
        std::string phase;
        float timeoutMs = 8000.0f;
        args >> phase >> timeoutMs;
        int want = -1;
        for (int k = 0; k < 5; ++k) if (phase == kSpikePhaseNames[k]) want = k;
        if (want < 0) { fail(command + ": bad phase " + phase); return true; }
        if (command == "ASSERT_SPIKE_PHASE") {
            if (r.phase == want) ok(command);
            else fail(command + ": " + name + " want " + phase + " got " + kSpikePhaseNames[std::clamp(r.phase, 0, 4)]);
            return true;
        }
        static std::size_t s_waitLine = static_cast<std::size_t>(-1);
        static std::chrono::steady_clock::time_point s_waitStart;
        const auto now = std::chrono::steady_clock::now();
        if (s_waitLine != m_debugScriptIndex) {
            s_waitLine = m_debugScriptIndex;
            s_waitStart = now;
        }
        if (r.phase == want) {
            s_waitLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        if (std::chrono::duration<float, std::milli>(now - s_waitStart).count() > timeoutMs) {
            s_waitLine = static_cast<std::size_t>(-1);
            fail(command + ": " + name + " did not reach " + phase + " (now " + kSpikePhaseNames[std::clamp(r.phase, 0, 4)] + ")");
            return true;
        }
        --m_debugScriptIndex;
        m_debugScriptYield = true;   // 次のフレームでこの行をもう一度実行する
        m_debugScriptStatus = command + ": waiting";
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
        value *= (axis == "y") ? m_stageScale.v : m_stageScale.h;   // 台本の数はグリッド 90 の時の数(ステージの倍率)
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
    if (command == "AIM_PREVIEW") {
        // AIM_PREVIEW Wall|Floor|Stairs gx gy gz [yaw] … プレビューがそのマス(置ける状態)に出るまで、視点の上下を今の角度から
        //  0・-1・+1・-2・+2 … ±45 度と1フレームずつ振る(人が狙いを合わせるのと同じ。2026-11-22 ステージの倍率)。
        //  台本の CAMERA_PITCH はグリッド 90 の時の角度なので、グリッドが大きいと同じ角度では1マス手前に出る。
        //  今の角度で出ていれば何もしない(グリッド 90 では今までと同じ)。
        std::string typeName;
        BuildingGridCoord want;
        int wantYaw = -1;
        if (!(args >> typeName >> want.x >> want.y >> want.z)) { fail(command + ": bad args"); return true; }
        args >> wantYaw;
        const BuildingType wantType = (typeName == "Wall") ? BuildingType::Wall
            : (typeName == "Floor") ? BuildingType::Floor : BuildingType::Stairs;
        static std::size_t s_aimLine = static_cast<std::size_t>(-1);
        static float s_aimBasePitch = 0.0f;
        static int s_aimStep = 0;
        if (!m_tpsCamera) { fail(command + ": no camera"); return true; }
        if (s_aimLine != m_debugScriptIndex) {
            s_aimLine = m_debugScriptIndex;
            s_aimBasePitch = m_tpsCamera->GetPitch();
            s_aimStep = 0;
        }
        RefreshWallPreview();
        const BuildingPiecePlacement& actual = m_wallPreviewPlacement;
        const bool match = m_wallPreviewHasTarget && m_isWallPreviewPlaceable && actual.type == wantType
            && actual.gridCoord == want && (wantYaw < 0 || ((actual.yawQuarterTurns % 4 + 4) % 4) == (wantYaw % 4));
        if (match) {
            s_aimLine = static_cast<std::size_t>(-1);
            ok(command);
            return true;
        }
        ++s_aimStep;
        constexpr int kMaxDegrees = 45;
        if (s_aimStep > kMaxDegrees * 2) {
            s_aimLine = static_cast<std::size_t>(-1);
            m_tpsCamera->SetPitch(s_aimBasePitch);
            fail(command + ": not found (last " + (m_wallPreviewHasTarget
                ? (std::to_string(actual.gridCoord.x) + "," + std::to_string(actual.gridCoord.y) + "," + std::to_string(actual.gridCoord.z)
                   + " placeable=" + std::to_string(m_isWallPreviewPlaceable ? 1 : 0))
                : std::string("none")) + ")");
            return true;
        }
        // 0 → -1 → +1 → -2 → +2 …(下を向く方を先に)
        const int degrees = (s_aimStep + 1) / 2 * ((s_aimStep % 2 == 1) ? -1 : 1);
        const float pitch = std::clamp(s_aimBasePitch + static_cast<float>(degrees) * kPi / 180.0f,
            -80.0f * kPi / 180.0f, 80.0f * kPi / 180.0f);
        m_tpsCamera->SetPitch(pitch);
        m_tpsCamera->SnapToTarget();
        --m_debugScriptIndex;
        m_debugScriptYield = true;
        m_debugScriptStatus = command + ": aiming";
        return true;
    }
    if (command == "WAIT_GAME_STATE") {
        // WAIT_GAME_STATE playing|clear|gameover timeoutMs: その状態になった瞬間に次へ進む。
        // 通常プレイではクリアすると次のフレームでクリア画面へ切り替わるため、WAIT の後では確かめられない。
        std::string want;
        float timeoutMs = 5000.0f;
        args >> want >> timeoutMs;
        // dying = やられた演出の間 / alive = 遊んでいてやられていない(復活した後。2026-11-12)。
        const char* actual = (m_gameState == GameState::Playing) ? (m_isDying ? "dying" : "alive")
            : (m_gameState == GameState::Clear) ? "clear" : "gameover";
        if (want == "playing" && m_gameState == GameState::Playing) {
            want = actual;   // playing は今までどおり、やられている間も含める
        }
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
    if (command == "ASSERT_CRUSHER_BACKS_SEALED") {
        // ASSERT_CRUSHER_BACKS_SEALED … どの迫る壁も、板の後ろ(開いた時の板の奥の面より外)へ入れないか。
        // 板の奥の面のすぐ外の点(板の長さに沿って並べる)が、ステージの範囲の外か、
        // 板の前の面(開いた時)からその点までの間にステージのピース(板の高さに掛かる物)があれば ふさがっている。
        // 最後まで伸びた時も板の奥の面は動かない(PlateDepth)ので、開いた時の後ろを見ればよい。
        // 結果は debug_output/crusher_backs.txt に書く(ふさがっていない点・以前の隙間の大きさ)。
        RebuildStageBoundsIfNeeded();
        const float radius = std::max(1.0f, GetPlayerBodyRadius());
        int openCount = 0;
        std::ostringstream report;
        for (std::size_t i = 0; i < m_stageObjects.crushers.size(); ++i) {
            const CrusherDef& d = m_stageObjects.crushers[i];
            const CrusherFrame f = FrameOf(d);
            const float t = std::max(1.0f, d.thickness);
            // 最後まで伸びた時に板が進む量(2枚は真ん中まで、1枚は反対の端まで)。以前の隙間 = 進む量 - 厚み。
            const float travel = (d.plates >= 2) ? f.open : f.open * 2.0f;
            for (int s = 0; s < 2; ++s) {
                const bool sideA = (s == 0);
                if (!IsCrusherPlateActive(d, sideA)) continue;
                const float dir = sideA ? -1.0f : 1.0f;   // 板の後ろの向き
                const float front = f.c + dir * f.open;
                const float back = f.c + dir * (f.open + t);
                const float probe = back + dir * (radius + 5.0f);
                int sideOpen = 0;
                for (float l = f.lat - f.halfLen + radius; l <= f.lat + f.halfLen - radius + 0.01f; l += 15.0f) {
                    const Vector3 pt = MakePoint(f.axisX, probe, f.y0, l);
                    bool sealed = m_stageBounds.IsEmpty() || !m_stageBounds.ContainsPoint(pt.x, pt.z);
                    for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
                        if (sealed) break;
                        const BuildingPiecePlacement& p = rec.placement;
                        if (p.isMarker || p.isRespawnZone || !rec.component || rec.component->IsPlayerPlaced()) continue;
                        if (p.type == BuildingType::Floor) continue;
                        Vector3 lo, hi;
                        PieceAabb(p, lo, hi);
                        if (std::min(hi.y, f.y1) - std::max(lo.y, f.y0) < kCrusherMinVerticalOverlap) continue;
                        const float latLo = f.axisX ? lo.z : lo.x;
                        const float latHi = f.axisX ? hi.z : hi.x;
                        if (l < latLo - radius || l > latHi + radius) continue;
                        const float aLo = f.axisX ? lo.x : lo.z;
                        const float aHi = f.axisX ? hi.x : hi.z;
                        const float segLo = std::min(front, probe);
                        const float segHi = std::max(front, probe);
                        if (aHi > segLo && aLo < segHi) sealed = true;
                    }
                    if (!sealed) {
                        ++sideOpen;
                        report << "  OPEN " << d.name << ' ' << (sideA ? 'A' : 'B') << " at (" << pt.x << ", " << pt.z << ")\n";
                    }
                }
                report << d.name << ' ' << (sideA ? 'A' : 'B') << ": thickness " << t << " travel " << travel
                       << " oldGap " << std::max(0.0f, travel - t) << " back " << back << " open points " << sideOpen << '\n';
                openCount += sideOpen;
            }
        }
        std::filesystem::create_directories(DebugOutput::Dir());
        std::ofstream(DebugOutput::Path("crusher_backs.txt")) << report.str();
        if (openCount > 0) fail(command + ": " + std::to_string(openCount) + " open points (debug_output/crusher_backs.txt)");
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_CAUSE") {
        std::string want;
        args >> want;
        std::string actual = "none";
        if (m_hasDiedSinceRestart) {
            actual = (m_lastDeathCause == DeathCause::Spike) ? "spike"
                : (m_lastDeathCause == DeathCause::Fall) ? "fall"
                : (m_lastDeathCause == DeathCause::Shot) ? "shot" : "crush";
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
    if (command == "FRAME_SLEEP") {
        // FRAME_SLEEP <ミリ秒> … 毎フレームこの時間だけ待って FPS を下げる(0 で戻す)。
        // FPS が低い時(1フレームで大きく進む時)の当たり判定のすり抜けを確かめる調査用(11/09)。
        int ms = 0;
        args >> ms;
        m_debugFrameSleepMs = std::clamp(ms, 0, 200);
        ok(command);
        return true;
    }
    if (command == "LOG_STATE") {
        // LOG_STATE <名前> … 止めずに、キャラの位置・接地・落ちる速さ・直近の接地面・アニメの状態を
        // debug_output/state_log.txt へ1行足す(調査用)。
        std::string label;
        args >> label;
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        std::ofstream log(DebugOutput::Path("state_log.txt"), std::ios::app);
        log << label << " pos " << p.x << ',' << p.y << ',' << p.z;
        if (m_playerGroundCollisionComponent) {
            log << " grounded " << (m_playerGroundCollisionComponent->IsGrounded() ? 1 : 0)
                << " vy " << m_playerGroundCollisionComponent->GetVerticalVelocity()
                << " lastGroundY " << m_playerGroundCollisionComponent->GetLastGroundedY();
        }
        log << " anim " << (m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentStateName() : std::string("none"))
            << '\n';
        ok(command);
        return true;
    }
    if (command == "LOG_PREVIEW") {
        // LOG_PREVIEW <名前> … 止めずに、今の建築のプレビュー(種類・マス・向き・置けるか)を
        // debug_output/state_log.txt へ1行足す(調査用。2026-11-12)。
        std::string label;
        args >> label;
        RefreshWallPreview();
        const BuildingPiecePlacement& pv = m_wallPreviewPlacement;
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        std::ofstream log(DebugOutput::Path("state_log.txt"), std::ios::app);
        log << label << " player " << p.x << ',' << p.y << ',' << p.z
            << " preview " << (m_wallPreviewHasTarget ? 1 : 0)
            << " type " << static_cast<int>(pv.type)
            << " grid " << pv.gridCoord.x << ',' << pv.gridCoord.y << ',' << pv.gridCoord.z
            << " yaw " << pv.yawQuarterTurns
            << " placeable " << (m_isWallPreviewPlaceable ? 1 : 0)
            << " deny " << static_cast<int>(GetPlacementDenyReason(pv));
        if (IsNewPlacementActive()) {
            // 新しい置き方の狙い(当たった物 0=足元の面 1=頭上の面 2=壁 3=階段 4=1マスで止めた・M・上半分・上端あたり・壁の上・斜面の位置)。
            const PlacementFooting footing = ComputePlacementFooting();
            const PlacementAim aim = ComputePlacementAim(footing, pv.type != BuildingType::Wall, pv.type == BuildingType::Floor);
            log << " aim " << static_cast<int>(aim.kind) << " M " << aim.cellX << ',' << aim.cellZ
                << " upper " << aim.upperHalf << " band " << aim.wallTopBand << " over " << aim.overWallTop
                << " slope " << aim.slopeT << " P " << aim.point.x << ',' << aim.point.y << ',' << aim.point.z;
            if (IsAimPlacementActive()) {
                // 照準で選ぶ: 選んだ枠の点数(照準の線を通る所と狙う点の距離。通らない枠は 10 マス足す。-1 = 表に任せた)・候補の数。
                log << " aimScore " << m_aimLastAngle << " slots " << m_aimLastCandidates;
            }
        }
        log << '\n';
        ok(command);
        return true;
    }
    if (command == "LOG_DEATH") {
        // LOG_DEATH <名前> … 止めずに、今までの死因とキャラの位置を debug_output/death_log.txt へ1行足す(調査用)。
        std::string label;
        args >> label;
        std::string cause = "none";
        if (m_hasDiedSinceRestart) {
            cause = (m_lastDeathCause == DeathCause::Spike) ? "spike"
                : (m_lastDeathCause == DeathCause::Fall) ? "fall"
                : (m_lastDeathCause == DeathCause::Shot) ? "shot" : "crush";
        }
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        std::ofstream log(DebugOutput::Path("death_log.txt"), std::ios::app);
        log << GetCurrentStageDebugName() << ' ' << label << ' ' << cause
            << " pos " << p.x << ',' << p.y << ',' << p.z << '\n';
        ok(command);
        return true;
    }
    if (command == "ASSERT_TEXTUI_DRAW_ALPHA") {
        // ASSERT_TEXTUI_DRAW_ALPHA <名前> <最小> <最大> … 実際に描く濃さ(エディタの Pause 中は隠す)
        std::string name;
        float lo = 0.0f, hi = 0.0f;
        args >> name >> lo >> hi;
        const int i = findText(name);
        if (i < 0) { fail(command + ": no text " + name); return true; }
        const float alpha = GetTextUiDrawAlpha(i);
        if (alpha < lo || alpha > hi) fail(command + ": " + name + " " + std::to_string(alpha) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        else ok(command);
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
        for (const auto& d : m_stageObjects.turrets) if (d.name == name) line = StageObjectsIO::FormatTurret(d);
        for (const auto& d : m_stageObjects.noBuilds) if (d.name == name) line = StageObjectsIO::FormatNoBuild(d);
        for (const auto& d : m_stageObjects.camCues) if (d.name == name) line = StageObjectsIO::FormatCamCue(d);
        for (const auto& d : m_stageObjects.texts) if (d.name == name) line = StageObjectsIO::FormatText(d);
        for (const auto& d : m_stageObjects.markers) if (d.name == name) line = StageObjectsIO::FormatMarker(d);
        for (const auto& d : m_stageObjects.lessons) if (d.name == name) line = StageObjectsIO::FormatLesson(d);
        for (const auto& d : m_stageObjects.ghosts) if (d.name == name) line = StageObjectsIO::FormatGhost(d);
        // 行は「リスト名:行の番号」で指す。
        for (const auto& d : m_stageObjects.steps) if (d.lesson + ":" + std::to_string(d.order) == name) line = StageObjectsIO::FormatStep(d);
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
        want = m_stageScale.Point(want);   // 台本の数はグリッド 90 の時の数(ステージの倍率)
        const Vector3 actual = GetGuideTargetPosition();
        if ((actual - want).Length() > tol) {
            fail(command + ": got (" + std::to_string(actual.x) + "," + std::to_string(actual.y) + "," + std::to_string(actual.z) + ")");
        }
        else ok(command);
        return true;
    }
    // ---- ステージの倍率(2026-11-22。docs/第3回審査会/ステージの倍率.md) ----
    if (command == "ASSERT_STAGE_ALIGNED") {
        // ASSERT_STAGE_ALIGNED [<許す数>] … 全部のステージのピースが、今のグリッドの線と段に乗っているか(ずれている数が許す数以下か)。
        // 許す数は、グリッド 90 の時からファイルでずれているピースの数(チュートリアル1 の x -177.395 の壁 18 枚など)。
        //  base … グリッド 90(倍率 1)で初めて流した時の数を覚え、ほかのグリッドでも同じ数か(倍率でずれが増えない)を見る。
        std::string allowedText;
        args >> allowedText;
        std::string first;
        const int misaligned = CountMisalignedStagePieces(&first);
        static int s_alignedBaseline = -1;
        int allowed = 0;
        if (allowedText == "base") {
            if (s_alignedBaseline < 0 && m_stageScale.IsIdentity()) {
                s_alignedBaseline = misaligned;
            }
            allowed = s_alignedBaseline;
            m_debugScriptStatus = command + ": baseline " + std::to_string(s_alignedBaseline);
        }
        else if (!allowedText.empty()) {
            allowed = std::atoi(allowedText.c_str());
        }
        if (misaligned != allowed) fail(command + ": " + std::to_string(misaligned) + " misaligned, first " + first);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_STAGE_MATCHES_FILE") {
        // 置いてあるステージのピースとステージオブジェクトが、ファイルの数に今の倍率を掛けた物と全部同じか。
        std::string firstPiece;
        std::string firstObject;
        const int pieces = CountStagePiecesMismatchingFile(&firstPiece);
        const int objects = CountStageObjectsMismatchingFile(&firstObject);
        if (pieces != 0 || objects != 0) {
            fail(command + ": pieces " + std::to_string(pieces) + " (" + firstPiece + ") objects " + std::to_string(objects)
                + " (" + firstObject + ")");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_STAGE_SCALE") {
        // ASSERT_STAGE_SCALE <横> <縦> … 今のステージの倍率。
        float wantH = 1.0f, wantV = 1.0f;
        args >> wantH >> wantV;
        if (std::abs(m_stageScale.h - wantH) > 0.002f || std::abs(m_stageScale.v - wantV) > 0.002f) {
            fail(command + ": got " + std::to_string(m_stageScale.h) + " " + std::to_string(m_stageScale.v));
        }
        else ok(command);
        return true;
    }
    if (command == "STAGE_GRID") {
        // STAGE_GRID <グリッド> [<壁の高さの割合>] … 遊んでいる途中で大きさの試しをオンにしてグリッドを変える
        // (速さは今のマス/秒のまま)。STAGE_GRID off で外す。
        std::string first;
        args >> first;
        FortniteTrial& trial = GetFortniteTrial();
        if (first == "off") {
            trial.sizeAndSpeed = false;
        }
        else {
            float ratio = 1.0f;
            args >> ratio;
            const float currentGrid = std::max(1.0f, m_buildGridSpacing);
            trial.walkCellsPerSecond = m_playerMoveSpeed / currentGrid;
            trial.dashCellsPerSecond = m_playerSprintSpeed / currentGrid;
            trial.gridSize = static_cast<float>(std::atof(first.c_str()));
            trial.wallHeightRatio = ratio;
            trial.sizeAndSpeed = true;
        }
        ApplyFortniteTrial();
        ok(command);
        return true;
    }
    if (command == "ASSERT_GOAL_POS") {
        // ASSERT_GOAL_POS x y z tol … ゴールの位置(台本の数はグリッド 90 の時の数)。
        Vector3 want;
        float tol = 1.0f;
        args >> want.x >> want.y >> want.z >> tol;
        want = m_stageScale.Point(want);
        if ((m_goalPosition - want).Length() > tol) {
            fail(command + ": got (" + std::to_string(m_goalPosition.x) + "," + std::to_string(m_goalPosition.y) + "," + std::to_string(m_goalPosition.z) + ")");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_POS") {
        Vector3 want;
        float tol = 1.0f;
        args >> want.x >> want.y >> want.z >> tol;
        want = m_stageScale.Point(want);   // 台本の数はグリッド 90 の時の数
        tol *= std::max(m_stageScale.h, m_stageScale.v);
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
        {
            const float axisScale = (axis == "y") ? m_stageScale.v : m_stageScale.h;   // 台本の数はグリッド 90 の時の数
            lo *= axisScale;
            hi *= axisScale;
        }
        const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3(0.0f, 0.0f, 0.0f);
        const float v = (axis == "x") ? p.x : (axis == "y") ? p.y : p.z;
        if (v < lo || v > hi) fail(command + ": " + axis + "=" + std::to_string(v) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        else ok(command);
        return true;
    }
    if (command == "RESULT_CONFIRM") {
        // Clear/GameOver で Enter/Space を押したのと同じ(エディタでチュートリアル1〜3 をクリアした時は次のステージへ)。
        if (m_gameState != GameState::Clear && m_gameState != GameState::GameOver) {
            fail(command + ": not on the result screen");
            return true;
        }
        ConfirmResultScreen();
        ok(command);
        return true;
    }
    if (command == "ASSERT_CLEAR_MENU") {
        // ASSERT_CLEAR_MENU next,retry,select,title … クリア画面のメニュー(上から順)
        std::string want;
        args >> want;
        std::string actual;
        for (const ClearMenuItem item : m_clearMenuItems) {
            if (!actual.empty()) actual += ",";
            actual += (item == ClearMenuItem::NextStage) ? "next" : (item == ClearMenuItem::Retry) ? "retry"
                : (item == ClearMenuItem::StageSelect) ? "select" : "title";
        }
        if (m_gameState != GameState::Clear && m_gameState != GameState::GameOver) fail(command + ": not on the clear screen");
        else if (actual != want) fail(command + ": want " + want + " got " + actual);
        else ok(command);
        return true;
    }
    if (command == "ASSERT_CLEAR_ELAPSED") {
        // ASSERT_CLEAR_ELAPSED <最小> <最大> … クリアしてからの秒数(帯・メニューの出方を決める値)
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        if (m_clearScreenElapsed < lo || m_clearScreenElapsed > hi) {
            fail(command + ": " + std::to_string(m_clearScreenElapsed) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        }
        else ok(command);
        return true;
    }
    if (command == "CLEAR_MENU_SELECT") {
        // CLEAR_MENU_SELECT <番号> … クリア画面のメニューで選ぶ行(0 = 一番上。W/S と同じ)
        int index = 0;
        args >> index;
        if (index < 0 || index >= static_cast<int>(m_clearMenuItems.size())) { fail(command + ": out of range"); return true; }
        m_clearMenuIndex = index;
        ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_GHOST_FRAMES") {
        // ASSERT_DEATH_GHOST_FRAMES <最大> … やられた演出の間にキャラが当たり判定の位置へ描かれたフレーム数(残像)
        //  RESET を付けると数え直す。
        std::string arg;
        args >> arg;
        if (arg == "RESET") { m_debugDeathGhostFrames = 0; ok(command); return true; }
        const int maxFrames = std::atoi(arg.c_str());
        if (m_debugDeathGhostFrames > maxFrames) fail(command + ": " + std::to_string(m_debugDeathGhostFrames) + " frames > " + std::to_string(maxFrames));
        else ok(command);
        return true;
    }
    if (command == "CURSOR_SCALE") {
        // CURSOR_SCALE <倍率> … 照準を大きく描く(資料の撮影用。1 で元の大きさ)
        float scale = 1.0f;
        args >> scale;
        m_debugCursorScale = std::clamp(scale, 0.5f, 8.0f);
        ok(command);
        return true;
    }
    if (command == "ASSERT_CURSOR_PLACEABLE") {
        // ASSERT_CURSOR_PLACEABLE 0|1 … 照準の色(1 = 白・置ける、0 = 赤・置けない)
        int want = 0;
        args >> want;
        const bool actual = IsCurrentCursorPlacementValid();
        if (actual != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_FACING_KEPT") {
        // ASSERT_DEATH_FACING_KEPT … やられた演出のキャラが、やられた時に向いていた向きのまま(カメラの方へ振り向かない。11/09)
        const float facing = m_playerObject ? m_playerObject->GetTransform().GetRotation().y : 0.0f;
        float diff = std::fmod(std::abs(m_deathFacingYaw - facing), 6.2831853f);
        diff = std::min(diff, 6.2831853f - diff);
        if (!m_isDying || diff > 0.01f) fail(command + ": diff " + std::to_string(diff) + (m_isDying ? "" : " (not dying)"));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_CAMERA_RISE") {
        // ASSERT_DEATH_CAMERA_RISE <最小> <最大> … やられた時のカメラの行き先が、始めの位置よりどれだけ上か
        //  (真上に天井がある時は動かない = 0。11/09)
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        if (!m_cueCamera || m_cueCamera->GetKeys().size() < 2 || !m_deathCameraActive) {
            fail(command + ": no death camera");
            return true;
        }
        const auto& keys = m_cueCamera->GetKeys();
        const float rise = keys.back().position.y - keys.front().position.y;
        if (rise < lo || rise > hi) fail(command + ": rise " + std::to_string(rise));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_STYLE") {
        // ASSERT_DEATH_STYLE <0|1|2> … 今のやられた時の ② の形(設定ファイルの DeathHopStyle を読んだ結果を確かめる)
        int want = 0;
        args >> want;
        if (m_deathHopStyle != want) fail(command + ": got " + std::to_string(m_deathHopStyle));
        else ok(command);
        return true;
    }
    if (command == "DEATH_HOP_STYLE") {
        // DEATH_HOP_STYLE 0|1|2 … やられた時の ② の形(0 = 跳ねて落ちる、1 = その場で点滅、2 = 低く短く跳ねる)
        int style = 0;
        args >> style;
        m_deathHopStyle = std::clamp(style, 0, 2);
        ok(command);
        return true;
    }
    if (command == "MOUSE_MOVE") {
        // MOUSE_MOVE <dx> <dy> … マウスを動かしたのと同じ(遠隔検証サーバの MOUSE と同じ。カメラの向きが変わるかの確かめ用)
        int dx = 0, dy = 0;
        args >> dx >> dy;
        CDirectInput::GetInstance().AddRemoteMouseMove(dx, dy);
        ok(command);
        return true;
    }
    if (command == "CAMERA_YAW_MARK" || command == "ASSERT_CAMERA_YAW_CHANGED") {
        // CAMERA_YAW_MARK … 今のカメラの向き(左右)を覚える
        // ASSERT_CAMERA_YAW_CHANGED 0|1 … 覚えた時から向きが変わったか
        static float s_markedYaw = 0.0f;
        const float yaw = m_tpsCamera ? m_tpsCamera->GetYaw() : 0.0f;
        if (command == "CAMERA_YAW_MARK") {
            s_markedYaw = yaw;
            ok(command);
            return true;
        }
        int want = 0;
        args >> want;
        const bool changed = std::abs(yaw - s_markedYaw) > 1.0e-3f;
        if (changed != (want != 0)) fail(command + ": want " + std::to_string(want) + " yaw " + std::to_string(s_markedYaw) + " -> " + std::to_string(yaw));
        else ok(command);
        return true;
    }
    if (command == "ASSERT_DEATH_IRIS") {
        // ASSERT_DEATH_IRIS <最小> <最大> … やられた時の黒い丸の開き具合(1 = 開いている、0 = 閉じて真っ黒)
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        const float v = GetDeathIrisOpenness();
        if (v < lo || v > hi) fail(command + ": " + std::to_string(v) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        else ok(command);
        return true;
    }
    if (command == "ASSERT_PLAYER_DOWN") {
        // ASSERT_PLAYER_DOWN <跳ねている 0|1> <消えている 0|1> … やられた時の演出のキャラ
        //  跳ねている = 見た目の位置を差し替えている(② の間)、消えている = ② の後で復活を待っている
        int wantHop = 0, wantHidden = 0;
        args >> wantHop >> wantHidden;
        const bool hop = m_playerAnimationComponent && m_playerAnimationComponent->HasDrawOverride();
        if (hop != (wantHop != 0) || m_playerDownHidden != (wantHidden != 0)) {
            fail(command + ": want " + std::to_string(wantHop) + " " + std::to_string(wantHidden)
                + " got " + (hop ? "1" : "0") + " " + (m_playerDownHidden ? "1" : "0"));
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_SCREEN_FADE") {
        // ASSERT_SCREEN_FADE <最小> <最大> … 画面の黒いフェードの濃さ(0 = 見える、1 = 真っ黒)
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        if (m_screenFadeAlpha < lo || m_screenFadeAlpha > hi) {
            fail(command + ": " + std::to_string(m_screenFadeAlpha) + " out of [" + std::to_string(lo) + "," + std::to_string(hi) + "]");
        }
        else ok(command);
        return true;
    }
    if (command == "ASSERT_EDITOR_PLAYING") {
        int want = 0;
        args >> want;
        const bool actual = m_isStageEditorEditor && m_editor && m_editor->IsPlaying();
        if (actual != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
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
        std::filesystem::create_directories(DebugOutput::Dir(), ec);
        std::ofstream log(DebugOutput::Path("script_log.txt"), std::ios::app);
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
