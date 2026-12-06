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
constexpr float kRestitution = 0.38f;     // 岩に当たって跳ねる時の戻り(0〜1)
constexpr float kFriction = 0.55f;        // 岩に当たった時の横の速さの残り
constexpr float kGoneY = -900.0f;         // ここより下(雲の下)で消す

// ばね(はまった後の揺れ)。
constexpr float kSpringDamping = 7.0f;
constexpr float kSpringFrequency = 19.0f;
constexpr float kSpringAmplitude = 9.0f;  // 行き過ぎる量(ワールドの単位)

// 道の並び。手前の列(z のマス 8)を左から右へ、右で奥(板の方)へ曲がって、ゴールの島へ。
constexpr int kRowZ = 10;
constexpr int kStartLevel = 2;   // スタートの島の段(ゴールはタイトルの板の土台と同じ 4 段)
// 下の岩(崩れたピースが当たって跳ねる)。床の上面の高さと範囲。
constexpr int kLedgeLevel = 0;
constexpr float kLedgeTopY = kLedgeLevel * kRise;
constexpr float kLedgeMinX = -8.0f * kGrid;
constexpr float kLedgeMaxX = -4.0f * kGrid;
constexpr float kLedgeMinZ = 9.0f * kGrid;
constexpr float kLedgeMaxZ = 12.0f * kGrid;

// 階段の向き(BuildingPieceComponent は斜面をローカルの +z へ上げてから yaw で回す。yaw 1 = +x へ登る)。
constexpr int kStairsYawPlusX = 1;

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
    outComponent = comp;
    return obj;
}

void TitleBuildShow::Init(const SpawnFunction& spawn)
{
    m_path.clear();
    m_stage.clear();
    m_route.clear();

    // キャラの走る道(足元)。スタートの島 → 床2枚 → 階段2枚で2段登る → 右で奥へ曲がる → 扉 → ゴール(タイトルの板の土台)。
    const int L = kStartLevel;
    const float pathX = CellCenter(1);
    const float rowZ = CellCenter(kRowZ);
    const float baseY = static_cast<float>(L) * kRise;
    m_route = {
        Vector3(CellCenter(-7), baseY, rowZ),
        Vector3(-3.0f * kGrid, baseY, rowZ),
        Vector3(-1.0f * kGrid, baseY + 2.0f * kRise, rowZ),
        Vector3(pathX, baseY + 2.0f * kRise, rowZ),
        Vector3(pathX, baseY + 2.0f * kRise, CellCenter(14)),
    };

    // スタートの島(3×3)・下の岩(崩れたピースが当たる)・ゴールの島(タイトルの板の土台の手前)。石で崩れない。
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
    for (int x = -8; x <= -5; ++x) {
        for (int z = kRowZ - 1; z <= kRowZ + 1; ++z) {
            addStage(x, kLedgeLevel, z);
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
        { MakeStairs(-3, L, kRowZ, kStairsYawPlusX), -2.0f * kGrid, rowZ, false },
        { MakeStairs(-2, L + 1, kRowZ, kStairsYawPlusX), -1.0f * kGrid, rowZ, false },
        { MakeFloor(-1, L + 2, kRowZ, false), 0.0f, rowZ, false },
        { MakeFloor(0, L + 2, kRowZ, false), 1.0f * kGrid, rowZ, false },
        { MakeFloor(1, L + 2, kRowZ, false), pathX, 11.0f * kGrid, false },
        { MakeWall(2, L + 2, kRowZ, 1), pathX, 11.0f * kGrid, false },       // 曲がり角の右の手すりの壁
        { MakeFloor(1, L + 2, 11, false), pathX, 12.0f * kGrid, false },
        { MakeWall(1, L + 2, 12, 0), pathX, 12.0f * kGrid, true },          // 道をふさぐ壁(編集で扉を開ける)
        { MakeFloor(1, L + 2, 12, false), pathX, 13.0f * kGrid, false },
        { MakeFloor(1, L + 2, 13, false), pathX, CellCenter(14), false },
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
    m_doorDistance = PathDistanceOf(pathX, 12.0f * kGrid);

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

    // キャラはスタートの島で、道の方(右)を向いて少しカメラへ振り向いて待つ。
    m_runnerDistance = 0.0f;
    m_runnerArrivedTime = -1.0f;
    m_runnerYaw = std::atan2(0.7f, -0.7f) + kRunnerVisualYawOffset;
    if (m_runner) {
        m_runner->GetTransform().SetPosition(PathPoint(0.0f));
        m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
    }
    if (m_runnerAnimation) {
        m_runnerAnimation->SetScriptedState(PlayerAnimationState::Idle);
    }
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
    return m_time >= lastFall + kFinishAfterLastFall;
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
    if (!m_running) {
        // ① 〜 ③ の間: キャラはスタートの島で立って待つ。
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
    const float turn = std::clamp(dt * 10.0f, 0.0f, 1.0f);
    m_runnerYaw += WrapAngle(targetYaw - m_runnerYaw) * turn;
    m_runner->GetTransform().SetPosition(PathPoint(m_runnerDistance));
    m_runner->GetTransform().SetRotation(Vector3(0.0f, m_runnerYaw, 0.0f));
    if (m_runnerAnimation) {
        m_runnerAnimation->SetScriptedState(moving ? PlayerAnimationState::Dash : PlayerAnimationState::Idle);
    }
}

void TitleBuildShow::UpdateFalling(Piece& piece, float dt, TitleParticles& particles, uint32_t& randomState)
{
    // 重力で速さが増え、その速さで進む(物体の運動)。
    piece.velocity.y -= kGravity * dt;
    piece.position += piece.velocity * dt;
    piece.rotation += piece.angularVelocity * dt;

    // 下の岩の上面に当たったら跳ね返る(衝突)。岩の範囲の上にいる時だけ。
    constexpr float kHalfThickness = 14.0f;
    const bool overLedge = piece.position.x > kLedgeMinX && piece.position.x < kLedgeMaxX
        && piece.position.z > kLedgeMinZ && piece.position.z < kLedgeMaxZ;
    if (overLedge && piece.velocity.y < 0.0f && piece.position.y - kHalfThickness < kLedgeTopY
        && piece.position.y > kLedgeTopY - 40.0f) {
        piece.position.y = kLedgeTopY + kHalfThickness;
        piece.velocity.y = -piece.velocity.y * kRestitution;
        piece.velocity.x *= kFriction;
        piece.velocity.z *= kFriction;
        piece.angularVelocity *= 0.6f;
        // 岩から外へ転がり落ちるよう、少し手前へ押し出す。
        piece.velocity.z -= 70.0f;
        ++piece.bounces;
        TitleParticles::Emit dust;
        dust.position = Vector3(piece.position.x, kLedgeTopY + 2.0f, piece.position.z);
        dust.spreadSpeed = 180.0f;
        dust.velocity = Vector3(0.0f, 60.0f, 0.0f);
        dust.life = 0.7f;
        dust.size = 3.5f;
        dust.gravity = 200.0f;
        dust.color = IM_COL32(235, 225, 205, 200);
        dust.additiveGlow = false;
        particles.Spawn(dust, 10, true, randomState);
    }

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
    // タイトルの板の正面の上から(道の床と階段が見えるよう、少し見下ろす)、板と手前の道をまとめて見る。ゆっくり揺れる。
    const float t = m_clock;
    position = Vector3(std::sin(t * 0.07f) * 40.0f,
                       1000.0f + std::sin(t * 0.09f) * 15.0f,
                       -600.0f + std::sin(t * 0.13f) * 30.0f);
    lookat = Vector3(0.0f, 330.0f, 1200.0f);
}

Vector3 TitleBuildShow::GetShadowFocus() const
{
    return Vector3(-100.0f, 250.0f, 1000.0f);
}
