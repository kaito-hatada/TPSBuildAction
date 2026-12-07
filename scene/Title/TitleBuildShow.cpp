#include "scene/Title/TitleBuildShow.h"

#include <algorithm>
#include <array>
#include <cmath>

#include "system/C3DShape.h"   // BuildingPieceComponent が持つ Box の中身
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "scene/Title/TitleParticles.h"
#include "system/Sound/SoundManager.h"

namespace {
// 大きさはゲームの今の設定(1マス 90・1段 90)に合わせる。
constexpr float kGrid = 90.0f;
constexpr float kRise = 90.0f;
constexpr float kWallThickness = 2.0f;
constexpr float kFloorThickness = 3.0f;
constexpr float kPi = 3.14159265358979323846f;

// 時刻(④ の初めからの秒数)。
constexpr float kBuildStart = 0.7f;       // 最初のピースがはまる時刻
constexpr float kBuildInterval = 0.42f;   // ピースがはまる間隔
constexpr float kFlightSeconds = 0.85f;   // 飛んでいる秒数
constexpr float kDoorAfterLast = 0.9f;    // 最後のピースの後、扉を開ける(決める)まで
constexpr float kDoorTraceSeconds = 0.45f;// 扉のマスをなぞっている秒数(決める前)
constexpr float kRunnerStart = 1.3f;      // キャラが走り出す時刻
constexpr float kRunnerSpeed = 300.0f;    // 走る速さ(1秒あたり)
constexpr float kCutWarnAfterArrive = 0.9f;  // ゴールに着いてから、根元が赤く点滅し始めるまで
constexpr float kCutWarnLatest = 7.0f;       // 扉の後、着かなくてもこの秒数で根元を壊す
constexpr float kCutWarnSeconds = 0.7f;   // 点滅している秒数
constexpr float kFallDelayFirst = 0.25f;  // 根元が壊れてから最初のピースが落ちるまで
constexpr float kFallDelayStep = 0.12f;   // 根元から遠いほど遅れて落ちる(ゲームの崩れる順と同じ考え)
constexpr float kFinishAfterLastFall = 1.6f;

constexpr float kGravity = 900.0f;        // 落ちる時の重力(1秒あたりの速さの増え方)
constexpr float kGoneY = -900.0f;         // ここより下(雲の下)で消す

// 左の画面外から歩いてくる・ゴールから右の画面外へ走って出る(2026-12-07 依頼者「始まりから終わりまでがつながっているのを見せる」)。
// 足場の床は、キャラが進みながら自分で建てる(依頼者が選んだ案A)。使い終わった床は崩れて落ちる。
constexpr int kIntroFirstCell = -17;      // 歩き始める所の床(画面の外)
constexpr int kIntroLastCell = -9;        // スタートの島の左隣
constexpr int kIntroPreplaced = 3;        // 初めから置いてある床(画面の外)
constexpr float kIntroDelay = 0.3f;       // ① の初めから歩き出すまで
constexpr float kWalkSpeed = 160.0f;      // 歩く速さ(1秒あたり)
constexpr float kIntroLaunchAhead = 1.6f; // 何マス手前で次の床を建てるか
constexpr float kIntroFlight = 0.30f;
constexpr float kIntroFallAfter = 0.8f;   // 島に着いてから、歩いてきた床が崩れ始めるまで
constexpr int kExitFirstCell = 10;        // 板の土台(マス -10〜9)の右隣から
constexpr int kExitLastCell = 20;
constexpr float kExitRunnerEndX = 19.5f * kGrid;  // ここまで走ったら画面の外
constexpr float kExitLaunchAhead = 2.2f;
constexpr float kExitFlight = 0.25f;
constexpr float kGoalPoseSeconds = 0.8f;  // ゴールでカメラの方を向いてから出ていくまで
constexpr float kExitFallAfter = 0.3f;
constexpr float kLaneFallStep = 0.12f;
constexpr float kBoardBaseRightX = 10.0f * kGrid;  // 板の土台(石の床)の右の端

// ばね(はまった後の揺れ)。
constexpr float kSpringDamping = 7.0f;
constexpr float kSpringFrequency = 19.0f;
constexpr float kSpringAmplitude = 9.0f;  // 行き過ぎる量(ワールドの単位)

// 道の並び。手前の列(z のマス 8)を左から右へ、右で奥(板の方)へ曲がって、ゴールの島へ。
constexpr int kRowZ = 10;
constexpr int kStartLevel = 2;   // スタートの島の段(ゴールはタイトルの板の土台と同じ 4 段)

// 階段の向き(BuildingPieceComponent は斜面をローカルの +z へ上げてから yaw で回す。yaw 0 = +z(板の方)へ登る)。
constexpr int kStairsYawPlusZ = 0;

// キャラの見た目の倍率(ゲームと同じ)。
constexpr float kRunnerScale = 30.0f;
// キャラのモデルは後ろ向きなので、向く向きに半回転を足す(ゲームの kPlayerVisualYawOffset と同じ)。
constexpr float kRunnerVisualYawOffset = kPi;

float EaseOutCubic(float t)
{
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

Vector3 Bezier(const Vector3& a, const Vector3& b, const Vector3& c, float u)
{
    const float iu = 1.0f - u;
    return a * (iu * iu) + b * (2.0f * iu * u) + c * (u * u);
}

float WrapAngle(float a)
{
    while (a > kPi) a -= 2.0f * kPi;
    while (a < -kPi) a += 2.0f * kPi;
    return a;
}

float CellCenter(int cell)
{
    return (static_cast<float>(cell) + 0.5f) * kGrid;
}
}

Vector3 TitleBuildShow::GetSunDirection()
{
    // カメラの左後ろの上に日がある(タイトルの板の正面と道を照らす)。
    Vector3 dir(-0.45f, 0.8f, -0.55f);
    dir.Normalize();
    return dir;
}

BuildingPiecePlacement TitleBuildShow::MakeFloor(int x, int level, int z, bool stage) const
{
    BuildingPiecePlacement p;
    p.type = BuildingType::Floor;
    p.gridCoord = { x, level, z };
    p.gridSize = kGrid;
    p.size = Vector3(kGrid, kFloorThickness, kGrid);
    p.wallThickness = kFloorThickness;
    // ステージの島は石(継ぎ目のない箱)、道はプレイヤーの建築と同じ木目。
    p.isEditable = !stage;
    p.isFixedGeometry = stage;
    // 上面が段の高さ(ゲームの床と同じ)。
    p.position = Vector3(CellCenter(x), static_cast<float>(level) * kRise - kFloorThickness * 0.5f, CellCenter(z));
    return p;
}

BuildingPiecePlacement TitleBuildShow::MakeStairs(int x, int level, int z, int yaw) const
{
    BuildingPiecePlacement p;
    p.type = BuildingType::Stairs;
    p.gridCoord = { x, level, z };
    p.gridSize = kGrid;
    p.size = Vector3(kGrid, kFloorThickness, kGrid);
    p.wallThickness = kFloorThickness;
    p.yawQuarterTurns = (yaw % 4 + 4) % 4;
    // ゲームの階段と同じく「編集できない・固定の形でない」(建築の木目)。編集できる印を付けると、
    // 斜面の長さが床と同じ長さで描かれて短くなり、床との間に隙間が出ていた(2026-12-07 依頼者指摘の隙間の元)。
    p.isEditable = false;
    p.isFixedGeometry = false;
    // 斜面の真ん中が段 + 半段(低い端が下の段の床、高い端が上の段の床にちょうど付く)。
    // 板の厚みの半分だけ下げて、斜面の上面が床の上面とそろうようにする。
    const float halfThicknessUp = kFloorThickness * 0.5f / std::cos(std::atan(p.StairsSlope()));
    p.position = Vector3(CellCenter(x), static_cast<float>(level) * kRise + kRise * 0.5f - halfThicknessUp, CellCenter(z));
    return p;
}

BuildingPiecePlacement TitleBuildShow::MakeWall(int x, int level, int z, int yaw) const
{
    BuildingPiecePlacement p;
    p.type = BuildingType::Wall;
    p.gridCoord = { x, level, z };
    p.gridSize = kGrid;
    p.size = Vector3(kGrid, kRise, kWallThickness);
    p.wallThickness = kWallThickness;
    p.yawQuarterTurns = (yaw % 4 + 4) % 4;
    p.isEditable = true;
    // 壁はグリッドの線の上(ゲームの GridCoordToWallWorldPosition と同じ式)。
    const bool alongZ = (p.yawQuarterTurns % 2) != 0;
    p.position = Vector3(alongZ ? static_cast<float>(x) * kGrid : CellCenter(x),
                         (static_cast<float>(level) + 0.5f) * kRise,
                         alongZ ? CellCenter(z) : static_cast<float>(z) * kGrid);
    return p;
}

GameObject* TitleBuildShow::SpawnPiece(const SpawnFunction& spawn, const BuildingPiecePlacement& placement,
                                       BuildingPieceComponent*& outComponent)
{
    outComponent = nullptr;
    GameObject* obj = spawn ? spawn("TitlePiece") : nullptr;
    if (!obj) {
        return nullptr;
    }
    auto* comp = obj->AddComponent<BuildingPieceComponent>();
    if (!comp) {
        obj->Destroy();
        return nullptr;
    }
    comp->SetPreview(false);
    comp->SetPlacement(placement);
    // 道の床・階段・壁はプレイヤーが建てた物と同じ木目(ゲームの建築と同じく素材を決めて置く。階段は編集できない印なので、
    // 決めないとステージの石の素材になっていた。2026-12-07 依頼者指摘)。島は石のまま。
    comp->SetMaterialKind(placement.isFixedGeometry ? BuildingMaterialKind::Stage : BuildingMaterialKind::Build);
    outComponent = comp;
    return obj;
}

void TitleBuildShow::Init(const SpawnFunction& spawn)
{
    m_path.clear();
    m_stage.clear();
    m_route.clear();

    // キャラの走る道(足元)。スタートの島 → 床を右へ → 奥(板の方)へ曲がって階段2枚で2段登る → 扉 → ゴール(タイトルの板の土台)。
    // 階段は板の方へ登る向きにする(カメラは板の正面なので、横へ登る階段だと斜面が細い線にしか見えない。2026-12-07)。
    const int L = kStartLevel;
    const float pathX = CellCenter(1);
    const float rowZ = CellCenter(kRowZ);
    const float baseY = static_cast<float>(L) * kRise;
    m_route = {
        Vector3(CellCenter(-7), baseY, rowZ),
        Vector3(pathX, baseY, rowZ),
        Vector3(pathX, baseY, 11.0f * kGrid),
        Vector3(pathX, baseY + 2.0f * kRise, 13.0f * kGrid),
        Vector3(pathX, baseY + 2.0f * kRise, CellCenter(14)),
    };

    // スタートの島(3×3)・ゴールの島(タイトルの板の土台の手前)。石で崩れない。
    auto addStage = [&](int x, int level, int z) {
        BuildingPieceComponent* comp = nullptr;
        if (GameObject* obj = SpawnPiece(spawn, MakeFloor(x, level, z, true), comp)) {
            m_stage.push_back(obj);
        }
    };
    for (int x = -8; x <= -6; ++x) {
        for (int z = kRowZ - 1; z <= kRowZ + 1; ++z) {
            addStage(x, L, z);
        }
    }
    for (int x = 0; x <= 2; ++x) {
        addStage(x, L + 2, 14);
    }

    // 道(置く順)。2つ目の値は、はまるとキャラが進める所(道の上の位置。x, z)。
    struct PlanEntry
    {
        BuildingPiecePlacement placement;
        float frontierX;
        float frontierZ;
        bool isDoor;
    };
    const std::vector<PlanEntry> plan = {
        { MakeFloor(-5, L, kRowZ, false), -4.0f * kGrid, rowZ, false },
        { MakeFloor(-4, L, kRowZ, false), -3.0f * kGrid, rowZ, false },
        { MakeFloor(-3, L, kRowZ, false), -2.0f * kGrid, rowZ, false },
        { MakeWall(-3, L, kRowZ + 1, 0), -2.0f * kGrid, rowZ, false },        // 道の奥の手すりの壁
        { MakeFloor(-2, L, kRowZ, false), -1.0f * kGrid, rowZ, false },
        { MakeFloor(-1, L, kRowZ, false), 0.0f, rowZ, false },
        { MakeFloor(0, L, kRowZ, false), 1.0f * kGrid, rowZ, false },
        { MakeFloor(1, L, kRowZ, false), pathX, 11.0f * kGrid, false },
        { MakeStairs(1, L, 11, kStairsYawPlusZ), pathX, 12.0f * kGrid, false },
        { MakeStairs(1, L + 1, 12, kStairsYawPlusZ), pathX, 13.0f * kGrid, false },
        { MakeFloor(1, L + 2, 13, false), pathX, 14.0f * kGrid, false },
        { MakeWall(1, L + 2, 14, 0), pathX, 14.0f * kGrid, true },          // 道をふさぐ壁(編集で扉を開ける)
    };

    float arrive = kBuildStart;
    for (const PlanEntry& entry : plan) {
        Piece piece;
        piece.placement = entry.placement;
        piece.isDoor = entry.isDoor;
        piece.object = SpawnPiece(spawn, piece.placement, piece.component);
        if (!piece.object) {
            continue;
        }
        piece.targetPosition = piece.object->GetTransform().GetPosition();
        piece.targetRotation = piece.object->GetTransform().GetRotation();
        piece.pathFrontier = PathDistanceOf(entry.frontierX, entry.frontierZ);
        piece.arriveTime = arrive;
        arrive += kBuildInterval;
        m_path.push_back(piece);
    }
    m_doorDistance = PathDistanceOf(pathX, 14.0f * kGrid);

    // 歩いてくる床(左の画面外 → スタートの島)・出ていく床(板の土台の右 → 右の画面外)。
    InitLane(m_introLane, spawn, kIntroFirstCell, kIntroLastCell, L, kRowZ, kIntroPreplaced);
    InitLane(m_exitLane, spawn, kExitFirstCell, kExitLastCell, L + 2, 15, 0);

    // キャラ(ゲームと同じモデルとクリップ。操作の部品は付けず、走る・立つを決めて流す)。
    m_runner = spawn ? spawn("TitleRunner") : nullptr;
    if (m_runner) {
        m_runner->GetTransform().SetScale(Vector3(kRunnerScale, kRunnerScale, kRunnerScale));
        m_runnerAnimation = m_runner->AddComponent<PlayerAnimationComponent>(PlayerAnimationSetupDesc{});
    }
    Restart();
}

void TitleBuildShow::Restart()
{
    m_time = 0.0f;
    m_running = false;
    m_doorOpened = false;
    m_doorTracing = false;
    m_cutDone = false;
    m_cutTime = 0.0f;
    for (std::size_t i = 0; i < m_path.size(); ++i) {
        Piece& piece = m_path[i];
        piece.state = PieceState::Waiting;
        piece.bounces = 0;
        piece.flightSeconds = kFlightSeconds;
        // 雲の下から、手前へ膨らむ弧を描いて飛んでくる(左右は交互)。
        const float side = (i % 2 == 0) ? -1.0f : 1.0f;
        piece.startPosition = piece.targetPosition + Vector3(side * 220.0f, -440.0f, -220.0f);
        piece.controlPosition = piece.targetPosition + Vector3(side * 120.0f, 170.0f, -140.0f);
        piece.startRotation = piece.targetRotation + Vector3(1.2f * side, 2.4f, -0.8f * side);
        if (piece.component) {
            piece.component->SetAimed(false);
            piece.component->SetEditOverlayVisible(false);
            if (piece.placement.type == BuildingType::Wall) {
                piece.component->ResetWallCells();
            }
        }
        if (piece.object) {
            piece.object->SetActive(false);
        }
    }

    // キャラは左の画面外から、床を建てながら歩いてくる。
    ResetLane(m_introLane);
    ResetLane(m_exitLane);
    m_introTime = 0.0f;
    m_exitTime = -1.0f;
    m_exitDone = false;
    m_runnerX = CellCenter(kIntroFirstCell);
    m_runnerDistance = 0.0f;
    m_runnerArrivedTime = -1.0f;
    m_runnerYaw = std::atan2(1.0f, 0.0f) + kRunnerVisualYawOffset;
    if (m_runner) {
        m_runner->SetActive(true);
        m_runner->GetTransform().SetPosition(Vector3(m_runnerX, m_introLane.y, m_introLane.z));
        m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
    }
    if (m_runnerAnimation) {
        m_runnerAnimation->SetScriptedState(PlayerAnimationState::Idle);
    }
}

// -----------------------------
//  歩いてくる・出ていく床(キャラが進みながら自分で建てる)。
// -----------------------------
void TitleBuildShow::InitLane(Lane& lane, const SpawnFunction& spawn, int firstCell, int lastCell, int level, int z, int preplaced)
{
    lane.floors.clear();
    lane.cells.clear();
    lane.y = static_cast<float>(level) * kRise;
    lane.z = CellCenter(z);
    lane.preplaced = preplaced;
    for (int x = firstCell; x <= lastCell; ++x) {
        Piece piece;
        piece.placement = MakeFloor(x, level, z, false);
        piece.object = SpawnPiece(spawn, piece.placement, piece.component);
        if (!piece.object) {
            continue;
        }
        piece.targetPosition = piece.object->GetTransform().GetPosition();
        piece.targetRotation = piece.object->GetTransform().GetRotation();
        lane.floors.push_back(piece);
        lane.cells.push_back(x);
    }
}

void TitleBuildShow::ResetLane(Lane& lane)
{
    lane.fallStart = -1.0f;
    for (std::size_t i = 0; i < lane.floors.size(); ++i) {
        Piece& piece = lane.floors[i];
        const bool pre = static_cast<int>(i) < lane.preplaced;
        piece.state = pre ? PieceState::Placed : PieceState::Waiting;
        piece.arriveTime = -10.0f;
        if (piece.component) {
            piece.component->SetPreview(false);
            piece.component->SetAimed(false);
        }
        if (piece.object) {
            piece.object->SetActive(pre);
            ApplyPose(piece, piece.targetPosition, piece.targetRotation);
        }
    }
}

float TitleBuildShow::UpdateLane(Lane& lane, float runnerX, float laneTime, TitleParticles& particles, uint32_t& randomState)
{
    const bool intro = (&lane == &m_introLane);
    const float ahead = (intro ? kIntroLaunchAhead : kExitLaunchAhead) * kGrid;
    const float flight = intro ? kIntroFlight : kExitFlight;
    float reach = -1.0e30f;   // 続けて置けている床の右の端
    bool contiguous = true;
    for (std::size_t i = 0; i < lane.floors.size(); ++i) {
        Piece& piece = lane.floors[i];
        const float cellLeft = static_cast<float>(lane.cells[i]) * kGrid;
        const bool previousLaunched = (i == 0) || lane.floors[i - 1].state != PieceState::Waiting;
        // キャラの前に床を建てる: 体の前から、少し上へ弧を描いて飛んでいき、はまる(水色のプレビュー → 木目)。
        if (piece.state == PieceState::Waiting && previousLaunched && lane.fallStart < 0.0f && runnerX >= cellLeft - ahead) {
            piece.state = PieceState::Flying;
            piece.flightSeconds = flight;
            piece.arriveTime = laneTime + flight;
            piece.startPosition = Vector3(runnerX + 28.0f, lane.y + 55.0f, lane.z - 10.0f);
            piece.controlPosition = (piece.startPosition + piece.targetPosition) * 0.5f + Vector3(0.0f, 60.0f, -20.0f);
            piece.startRotation = piece.targetRotation + Vector3(0.0f, 0.0f, -0.6f);
            if (piece.object) {
                piece.object->SetActive(true);
            }
            if (piece.component) {
                piece.component->SetPreview(true);
                piece.component->SetPreviewStyle(BuildingPreviewStyle::Placeable);
            }
        }
        if (piece.state == PieceState::Flying) {
            const float u = EaseOutCubic((laneTime - (piece.arriveTime - piece.flightSeconds)) / piece.flightSeconds);
            ApplyPose(piece, Bezier(piece.startPosition, piece.controlPosition, piece.targetPosition, u),
                      piece.startRotation + (piece.targetRotation - piece.startRotation) * u);
            if (laneTime >= piece.arriveTime) {
                piece.state = PieceState::Placed;
                ApplyPose(piece, piece.targetPosition, piece.targetRotation);
                if (piece.component) {
                    piece.component->SetPreview(false);
                }
                // 歩いてくる間は ① の建築の音と重なるので、音は出ていく時だけ。
                if (!intro) {
                    SoundManager::PlaySE(SeId::Build);
                }
                TitleParticles::Emit emit;
                emit.position = piece.targetPosition;
                emit.spreadSpeed = 160.0f;
                emit.velocity = Vector3(0.0f, 60.0f, 0.0f);
                emit.life = 0.45f;
                emit.size = 2.6f;
                emit.gravity = 240.0f;
                emit.color = IM_COL32(150, 235, 255, 255);
                particles.Spawn(emit, 6, true, randomState);
            }
        }
        if (contiguous && piece.state == PieceState::Placed) {
            reach = cellLeft + kGrid;
        }
        else {
            contiguous = false;
        }
    }

    // 使い終わった床は、端から順に崩れて落ちる。
    if (lane.fallStart >= 0.0f) {
        for (std::size_t i = 0; i < lane.floors.size(); ++i) {
            Piece& piece = lane.floors[i];
            if (piece.state == PieceState::Placed && laneTime >= lane.fallStart + static_cast<float>(i) * kLaneFallStep) {
                piece.state = PieceState::Falling;
                piece.position = piece.targetPosition;
                piece.rotation = piece.targetRotation;
                piece.velocity = Vector3((TitleRandom01(randomState) - 0.5f) * 60.0f, 20.0f, (TitleRandom01(randomState) - 0.5f) * 60.0f);
                piece.angularVelocity = Vector3((TitleRandom01(randomState) - 0.5f) * 3.0f,
                                                (TitleRandom01(randomState) - 0.5f) * 2.0f,
                                                (TitleRandom01(randomState) - 0.5f) * 3.0f);
            }
        }
    }
    return reach;
}

void TitleBuildShow::UpdateLaneFall(Lane& lane, float dt, TitleParticles& particles, uint32_t& randomState)
{
    for (Piece& piece : lane.floors) {
        if (piece.state == PieceState::Falling) {
            UpdateFalling(piece, dt, particles, randomState);
        }
    }
}

bool TitleBuildShow::IsLaneGone(const Lane& lane) const
{
    for (const Piece& piece : lane.floors) {
        if (piece.state != PieceState::Gone && piece.state != PieceState::Waiting) {
            return false;
        }
    }
    return true;
}

void TitleBuildShow::Begin()
{
    if (m_running) {
        return;
    }
    m_running = true;
    m_time = 0.0f;
}

bool TitleBuildShow::IsFinished() const
{
    if (!m_running || !m_cutDone || m_path.empty()) {
        return false;
    }
    const float lastFall = m_cutTime + kFallDelayFirst + static_cast<float>(m_path.size()) * kFallDelayStep;
    if (m_time < lastFall + kFinishAfterLastFall) {
        return false;
    }
    // 右の画面外へ出て、出ていく床も落ち切るまで待つ(ゴールに着かなかった時は待たない)。
    if (m_exitTime < 0.0f) {
        return m_runnerArrivedTime < 0.0f;
    }
    return m_exitDone && IsLaneGone(m_exitLane);
}

// -----------------------------
//  キャラの走る道(折れ線。距離は水平だけで測る)。
// -----------------------------
float TitleBuildShow::PathLength() const
{
    float length = 0.0f;
    for (std::size_t i = 1; i < m_route.size(); ++i) {
        const float dx = m_route[i].x - m_route[i - 1].x;
        const float dz = m_route[i].z - m_route[i - 1].z;
        length += std::sqrt(dx * dx + dz * dz);
    }
    return length;
}

Vector3 TitleBuildShow::PathPoint(float distance) const
{
    if (m_route.empty()) {
        return Vector3(0.0f, 0.0f, 0.0f);
    }
    float rest = std::max(0.0f, distance);
    for (std::size_t i = 1; i < m_route.size(); ++i) {
        const Vector3& a = m_route[i - 1];
        const Vector3& b = m_route[i];
        const float dx = b.x - a.x;
        const float dz = b.z - a.z;
        const float segment = std::sqrt(dx * dx + dz * dz);
        if (rest <= segment || i + 1 == m_route.size()) {
            const float u = (segment > 0.0f) ? std::clamp(rest / segment, 0.0f, 1.0f) : 1.0f;
            return a + (b - a) * u;
        }
        rest -= segment;
    }
    return m_route.back();
}

Vector3 TitleBuildShow::PathDirection(float distance) const
{
    const Vector3 a = PathPoint(distance);
    const Vector3 b = PathPoint(distance + 4.0f);
    Vector3 dir(b.x - a.x, 0.0f, b.z - a.z);
    if (dir.LengthSquared() < 0.0001f) {
        const Vector3 c = PathPoint(distance - 4.0f);
        dir = Vector3(a.x - c.x, 0.0f, a.z - c.z);
    }
    if (dir.LengthSquared() > 0.0001f) {
        dir.Normalize();
    }
    return dir;
}

float TitleBuildShow::PathDistanceOf(float x, float z) const
{
    // 折れ線の上で一番近い点までの距離(道の初めから)。
    float best = 0.0f;
    float bestGap = 1.0e30f;
    float walked = 0.0f;
    for (std::size_t i = 1; i < m_route.size(); ++i) {
        const Vector3& a = m_route[i - 1];
        const Vector3& b = m_route[i];
        const float dx = b.x - a.x;
        const float dz = b.z - a.z;
        const float segment = std::sqrt(dx * dx + dz * dz);
        float u = 0.0f;
        if (segment > 0.0f) {
            u = std::clamp(((x - a.x) * dx + (z - a.z) * dz) / (segment * segment), 0.0f, 1.0f);
        }
        const float px = a.x + dx * u - x;
        const float pz = a.z + dz * u - z;
        const float gap = px * px + pz * pz;
        if (gap < bestGap) {
            bestGap = gap;
            best = walked + segment * u;
        }
        walked += segment;
    }
    return best;
}

void TitleBuildShow::ApplyPose(Piece& piece, const Vector3& position, const Vector3& rotation)
{
    if (!piece.object) {
        return;
    }
    piece.object->GetTransform().SetPosition(position);
    piece.object->GetTransform().SetRotation(rotation);
}

void TitleBuildShow::Update(float dt, TitleParticles& particles, uint32_t& randomState)
{
    m_clock += dt;
    m_introTime += dt;
    // 歩いてくる床(① の間に建てて、島に着いたら崩れる)と、出ていく床(ゴールの後)。
    m_introReach = UpdateLane(m_introLane, m_runnerX, m_introTime, particles, randomState);
    UpdateLaneFall(m_introLane, dt, particles, randomState);
    if (m_exitTime >= 0.0f) {
        m_exitTime += dt;
        m_exitReach = UpdateLane(m_exitLane, m_runnerX, m_exitTime, particles, randomState);
        UpdateLaneFall(m_exitLane, dt, particles, randomState);
    }
    if (!m_running) {
        // ① 〜 ③ の間: キャラは左の画面外から歩いてきて、スタートの島で待つ。
        UpdateRunner(dt);
        return;
    }
    m_time += dt;
    if (m_path.empty()) {
        return;
    }

    const float lastArrive = m_path.back().arriveTime;
    const float doorTime = lastArrive + kDoorAfterLast;

    for (std::size_t i = 0; i < m_path.size(); ++i) {
        Piece& piece = m_path[i];
        if (!piece.object || !piece.component) {
            continue;
        }
        const float flightStart = piece.arriveTime - piece.flightSeconds;

        if (piece.state == PieceState::Waiting && m_time >= flightStart) {
            piece.state = PieceState::Flying;
            piece.object->SetActive(true);
            // 飛んでいる間はゲームの建築のプレビューと同じ、水色に光る半透明の見た目。
            piece.component->SetPreview(true);
            piece.component->SetPreviewStyle(BuildingPreviewStyle::Placeable);
        }

        if (piece.state == PieceState::Flying) {
            const float u = EaseOutCubic((m_time - flightStart) / piece.flightSeconds);
            const Vector3 pos = Bezier(piece.startPosition, piece.controlPosition, piece.targetPosition, u);
            const Vector3 rot = piece.startRotation + (piece.targetRotation - piece.startRotation) * u;
            ApplyPose(piece, pos, rot);
            if (m_time >= piece.arriveTime) {
                piece.state = PieceState::Placed;
                piece.component->SetPreview(false);
                SoundManager::PlaySE(SeId::Build);
                TitleParticles::Emit emit;
                emit.position = piece.targetPosition;
                emit.spreadSpeed = 260.0f;
                emit.velocity = Vector3(0.0f, 80.0f, 0.0f);
                emit.life = 0.6f;
                emit.size = 3.2f;
                emit.gravity = 260.0f;
                emit.color = IM_COL32(150, 235, 255, 255);
                particles.Spawn(emit, 14, true, randomState);
            }
        }

        if (piece.state == PieceState::Placed) {
            // はまった後: 来た向きへ少し行き過ぎて、ばねのように揺れて止まる(減衰振動)。
            Vector3 travel = piece.targetPosition - piece.controlPosition;
            if (travel.LengthSquared() > 0.0001f) {
                travel.Normalize();
            }
            const float tau = m_time - piece.arriveTime;
            const float wobble = kSpringAmplitude * std::exp(-kSpringDamping * tau) * std::sin(kSpringFrequency * tau);
            ApplyPose(piece, piece.targetPosition + travel * wobble, piece.targetRotation);
        }
    }

    // 編集で扉を開ける: ゲームの編集の見た目を出して、真ん中の列の下2マスを順に選び、決めると穴が開く(通れる形)。
    for (Piece& piece : m_path) {
        if (!piece.isDoor || !piece.component || piece.state != PieceState::Placed || m_doorOpened) {
            continue;
        }
        if (m_time >= doorTime - kDoorTraceSeconds) {
            std::array<bool, 9> selected{};
            selected[4] = true;
            selected[7] = m_time >= doorTime - kDoorTraceSeconds * 0.5f;
            if (!m_doorTracing) {
                SoundManager::PlaySE(SeId::UiSelect);
            }
            m_doorTracing = true;
            piece.component->SetEditOverlayVisible(true);
            piece.component->SetSelectedEditCells(selected);
        }
        if (m_time >= doorTime) {
            m_doorOpened = true;
            std::array<bool, 9> cells = piece.component->GetWallCells();
            cells[4] = false;
            cells[7] = false;
            piece.component->SetWallCells(cells);
            piece.component->SetEditOverlayVisible(false);
            SoundManager::PlaySE(SeId::Edit);
            TitleParticles::Emit emit;
            emit.position = piece.targetPosition + Vector3(0.0f, -kRise * 0.15f, -6.0f);
            emit.spreadSpeed = 220.0f;
            emit.life = 0.7f;
            emit.size = 3.0f;
            emit.color = IM_COL32(255, 230, 140, 255);
            particles.Spawn(emit, 24, true, randomState);
        }
    }

    UpdateRunner(dt);
    // ゴールでカメラの方を向いた後、右の画面外へ走って出ていく。
    if (m_runnerArrivedTime >= 0.0f && m_exitTime < 0.0f && m_time >= m_runnerArrivedTime + kGoalPoseSeconds) {
        m_exitTime = 0.0f;
        m_runnerDistance = 0.0f;
    }

    // 根元(島につながる最初の床)を赤く点滅させる(ゲームで狙った物が赤くなるのと同じ色)。
    // キャラがゴールに着いてから(着かなくても扉の後しばらくしたら)。
    float warnTime = doorTime + kCutWarnLatest;
    if (m_runnerArrivedTime >= 0.0f) {
        warnTime = std::min(warnTime, std::max(doorTime, m_runnerArrivedTime) + kCutWarnAfterArrive);
    }
    const float cutTime = warnTime + kCutWarnSeconds;
    Piece& root = m_path.front();
    if (!m_cutDone && m_time >= warnTime && root.component) {
        root.component->SetAimed(std::fmod(m_time - warnTime, 0.2f) < 0.1f);
    }

    // 根元が壊れる → 支えを失った物が、根元から近い順に崩れ落ちる。
    if (!m_cutDone && m_time >= cutTime) {
        m_cutDone = true;
        m_cutTime = m_time;
        root.state = PieceState::Broken;
        if (root.object) {
            root.object->SetActive(false);
        }
        SoundManager::PlaySE(SeId::Destroy);
        TitleParticles::Emit chips;
        chips.position = root.targetPosition;
        chips.spreadSpeed = 300.0f;
        chips.velocity = Vector3(0.0f, 120.0f, 0.0f);
        chips.life = 1.1f;
        chips.size = 4.0f;
        chips.gravity = 700.0f;
        chips.color = IM_COL32(205, 150, 95, 255);
        chips.additiveGlow = false;
        particles.Spawn(chips, 40, true, randomState);

        for (std::size_t i = 1; i < m_path.size(); ++i) {
            Piece& piece = m_path[i];
            piece.fallTime = m_cutTime + kFallDelayFirst + static_cast<float>(i - 1) * kFallDelayStep;
            if (piece.component) {
                piece.component->SetAimed(true);   // 崩れる物の予告(赤)
            }
        }
    }

    if (m_cutDone) {
        for (std::size_t i = 1; i < m_path.size(); ++i) {
            Piece& piece = m_path[i];
            if (piece.state == PieceState::Placed && m_time >= piece.fallTime) {
                piece.state = PieceState::Falling;
                piece.position = piece.targetPosition;
                piece.rotation = piece.targetRotation;
                piece.velocity = Vector3((TitleRandom01(randomState) - 0.5f) * 80.0f, 30.0f, (TitleRandom01(randomState) - 0.5f) * 80.0f);
                piece.angularVelocity = Vector3((TitleRandom01(randomState) - 0.5f) * 3.0f,
                                                (TitleRandom01(randomState) - 0.5f) * 2.0f,
                                                (TitleRandom01(randomState) - 0.5f) * 3.0f);
                if (piece.component) {
                    piece.component->SetAimed(false);
                }
            }
            if (piece.state == PieceState::Falling) {
                UpdateFalling(piece, dt, particles, randomState);
            }
        }
    }
}

void TitleBuildShow::UpdateRunner(float dt)
{
    if (!m_runner) {
        return;
    }
    const float turn = std::clamp(dt * 10.0f, 0.0f, 1.0f);

    // ① 〜 ③: 左の画面外から、床を建てながらスタートの島まで歩いてくる。
    if (!m_running) {
        const float startX = PathPoint(0.0f).x;
        const float islandLeft = static_cast<float>(kIntroLastCell + 1) * kGrid;
        bool moving = false;
        float targetYaw = std::atan2(1.0f, 0.0f) + kRunnerVisualYawOffset;   // 右を向く
        if (m_introTime >= kIntroDelay && m_runnerX < startX - 0.5f) {
            const float limit = (m_introReach >= islandLeft - 0.5f) ? startX : m_introReach - 20.0f;
            const float remaining = limit - m_runnerX;
            if (remaining > 0.5f) {
                m_runnerX += std::min(remaining, kWalkSpeed * dt * std::clamp(remaining / 40.0f, 0.35f, 1.0f));
                moving = true;
            }
        }
        if (m_runnerX >= startX - 0.5f) {
            // 島に着いた: 道の方(右)を向いて少しカメラへ振り向いて待つ。歩いてきた床は崩れる。
            m_runnerX = startX;
            targetYaw = std::atan2(0.7f, -0.7f) + kRunnerVisualYawOffset;
            if (m_introLane.fallStart < 0.0f) {
                m_introLane.fallStart = m_introTime + kIntroFallAfter;
            }
        }
        m_runnerYaw += WrapAngle(targetYaw - m_runnerYaw) * turn;
        m_runner->GetTransform().SetPosition(Vector3(m_runnerX, m_introLane.y, m_introLane.z));
        m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
        if (m_runnerAnimation) {
            m_runnerAnimation->SetScriptedState(moving ? PlayerAnimationState::Walk : PlayerAnimationState::Idle);
        }
        return;
    }

    // ゴールの後: 板の土台の上を右へ走り、土台の先は床を建てながら右の画面外へ出ていく。
    if (m_exitTime >= 0.0f) {
        if (m_exitDone) {
            return;
        }
        const Vector3 goal = m_route.back();
        const Vector3 corner(CellCenter(2), goal.y, m_exitLane.z);
        const float firstLeg = std::sqrt((corner.x - goal.x) * (corner.x - goal.x) + (corner.z - goal.z) * (corner.z - goal.z));
        bool allPlaced = true;
        for (const Piece& piece : m_exitLane.floors) {
            allPlaced = allPlaced && piece.state == PieceState::Placed;
        }
        const float reachX = allPlaced ? kExitRunnerEndX + kGrid : std::max(kBoardBaseRightX, m_exitReach) - 20.0f;
        const float limit = firstLeg + std::max(0.0f, reachX - corner.x);
        const float remaining = limit - m_runnerDistance;
        bool moving = false;
        if (remaining > 0.5f) {
            m_runnerDistance += std::min(remaining, kRunnerSpeed * dt * std::clamp(remaining / 40.0f, 0.35f, 1.0f));
            moving = true;
        }
        Vector3 position;
        Vector3 dir;
        if (m_runnerDistance < firstLeg) {
            const float u = (firstLeg > 0.0f) ? m_runnerDistance / firstLeg : 1.0f;
            position = goal + (corner - goal) * u;
            dir = Vector3(corner.x - goal.x, 0.0f, corner.z - goal.z);
        }
        else {
            position = Vector3(corner.x + (m_runnerDistance - firstLeg), corner.y, corner.z);
            dir = Vector3(1.0f, 0.0f, 0.0f);
        }
        m_runnerX = position.x;
        m_runnerYaw += WrapAngle(std::atan2(dir.x, dir.z) + kRunnerVisualYawOffset - m_runnerYaw) * turn;
        m_runner->GetTransform().SetPosition(position);
        m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
        if (m_runnerAnimation) {
            m_runnerAnimation->SetScriptedState(moving ? PlayerAnimationState::Dash : PlayerAnimationState::Idle);
        }
        if (m_runnerX >= kExitRunnerEndX) {
            // 画面の外へ出た: キャラを隠し、出ていく床を崩す。
            m_exitDone = true;
            m_runner->SetActive(false);
            m_exitLane.fallStart = m_exitTime + kExitFallAfter;
        }
        return;
    }

    const float length = PathLength();
    float targetYaw = m_runnerYaw;
    bool moving = false;

    if (m_running && m_time >= kRunnerStart) {
        // 進めるのは、はまったピースの所まで(島の端から)。扉が開くまでは扉の手前まで。
        float limit = PathDistanceOf(-5.0f * kGrid, CellCenter(kRowZ));   // スタートの島の右端
        bool allPlaced = true;
        for (const Piece& piece : m_path) {
            if (piece.state == PieceState::Waiting || piece.state == PieceState::Flying) {
                allPlaced = false;
                break;
            }
            limit = std::max(limit, piece.pathFrontier);
        }
        if (allPlaced && !m_path.empty()) {
            limit = length;
        }
        if (!m_doorOpened) {
            limit = std::min(limit, m_doorDistance - 26.0f);
        }
        limit = std::min(limit - (limit < length ? 22.0f : 0.0f), length);

        const float remaining = limit - m_runnerDistance;
        if (remaining > 0.5f) {
            // 速さは止まる手前で落とす(ぴたっと止まって見えないように)。
            const float step = std::min(remaining, kRunnerSpeed * dt * std::clamp(remaining / 40.0f, 0.35f, 1.0f));
            m_runnerDistance += step;
            moving = true;
        }
        if (m_runnerDistance >= length - 0.5f && m_runnerArrivedTime < 0.0f) {
            m_runnerArrivedTime = m_time;
        }
        if (moving) {
            const Vector3 dir = PathDirection(m_runnerDistance);
            targetYaw = std::atan2(dir.x, dir.z) + kRunnerVisualYawOffset;
        }
        else if (m_runnerArrivedTime >= 0.0f) {
            // ゴールに着いたらカメラの方を向く。
            targetYaw = std::atan2(0.0f, -1.0f) + kRunnerVisualYawOffset;
        }
        else {
            const Vector3 dir = PathDirection(m_runnerDistance);
            targetYaw = std::atan2(dir.x, dir.z) + kRunnerVisualYawOffset;
        }
    }

    // 向きはなめらかに回す。
    m_runnerYaw += WrapAngle(targetYaw - m_runnerYaw) * turn;
    m_runner->GetTransform().SetPosition(PathPoint(m_runnerDistance));
    m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
    if (m_runnerAnimation) {
        m_runnerAnimation->SetScriptedState(moving ? PlayerAnimationState::Dash : PlayerAnimationState::Idle);
    }
}

void TitleBuildShow::UpdateFalling(Piece& piece, float dt, TitleParticles& particles, uint32_t& randomState)
{
    (void)particles;
    (void)randomState;
    // 重力で速さが増え、その速さで進む(物体の運動)。
    piece.velocity.y -= kGravity * dt;
    piece.position += piece.velocity * dt;
    piece.rotation += piece.angularVelocity * dt;

    ApplyPose(piece, piece.position, piece.rotation);
    if (piece.position.y < kGoneY) {
        piece.state = PieceState::Gone;
        if (piece.object) {
            piece.object->SetActive(false);
        }
    }
}

void TitleBuildShow::GetCameraPose(Vector3& position, Vector3& lookat) const
{
    // タイトルの板の正面から(タイトル名が正面に見えるよう、見下ろしは 6° ほど。2026-12-07 依頼者「上から見た視点になっている」)、板と手前の道をまとめて見る。ゆっくり揺れる。
    const float t = m_clock;
    position = Vector3(std::sin(t * 0.07f) * 30.0f,
                       600.0f + std::sin(t * 0.09f) * 10.0f,
                       -560.0f + std::sin(t * 0.13f) * 25.0f);
    lookat = Vector3(0.0f, 420.0f, 1200.0f);
}

Vector3 TitleBuildShow::GetShadowFocus() const
{
    return Vector3(-100.0f, 250.0f, 1000.0f);
}
