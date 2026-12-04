#include "scene/Title/TitleBuildShow.h"

#include <algorithm>
#include <cmath>

#include "system/C3DShape.h"   // BuildingPieceComponent が持つ Box の中身
#include "Component/Building/BuildingPieceComponent.h"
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

// 時刻(1周の中の秒数)。
constexpr float kBuildStart = 1.0f;       // 最初のピースがはまる時刻
constexpr float kBuildInterval = 0.42f;   // ピースがはまる間隔
constexpr float kFlightSeconds = 0.85f;   // 飛んでいる秒数
constexpr float kDoorAfterLast = 0.9f;    // 最後のピースの後、扉を開けるまで
constexpr float kCutWarnAfterDoor = 1.8f; // 扉の後、根元が赤く点滅し始めるまで
constexpr float kCutWarnSeconds = 0.7f;   // 点滅している秒数
constexpr float kFallDelayFirst = 0.25f;  // 根元が壊れてから最初のピースが落ちるまで
constexpr float kFallDelayStep = 0.12f;   // 根元から遠いほど遅れて落ちる(ゲームの崩れる順と同じ考え)
constexpr float kCycleSeconds = 16.0f;    // 1周
constexpr float kLogoScatterTime = 15.0f; // ロゴがばらける時刻

constexpr float kGravity = 900.0f;        // 落ちる時の重力(1秒あたりの速さの増え方)
constexpr float kRestitution = 0.38f;     // 岩に当たって跳ねる時の戻り(0〜1)
constexpr float kFriction = 0.55f;        // 岩に当たった時の横の速さの残り
constexpr float kGoneY = -900.0f;         // ここより下(雲の下)で消す

// ばね(はまった後の揺れ)。
constexpr float kSpringDamping = 7.0f;
constexpr float kSpringFrequency = 19.0f;
constexpr float kSpringAmplitude = 9.0f;  // 行き過ぎる量(ワールドの単位)

// 下の岩(崩れたピースが当たって跳ねる)。床の上面の高さと範囲。
constexpr float kLedgeTopY = -2.0f * kRise;
constexpr float kLedgeMinX = -1.0f * kGrid;
constexpr float kLedgeMaxX = 2.0f * kGrid;
constexpr float kLedgeMinZ = 3.0f * kGrid;
constexpr float kLedgeMaxZ = 6.0f * kGrid;

// 階段が +z へ登る向き。
constexpr int kStairsYawPlusZ = 0;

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
}

float TitleBuildShow::GetCycleSeconds()
{
    return kCycleSeconds;
}

float TitleBuildShow::GetLogoScatterTime()
{
    return kLogoScatterTime;
}

Vector3 TitleBuildShow::GetSunDirection()
{
    // カメラの正面の奥(道の先の方)の、少し高い所に日がある(影が島に落ちて見えるように)。
    Vector3 dir(-1.0f, 0.75f, 0.45f);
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
    p.position = Vector3((static_cast<float>(x) + 0.5f) * kGrid,
                         static_cast<float>(level) * kRise - kFloorThickness * 0.5f,
                         (static_cast<float>(z) + 0.5f) * kGrid);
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
    p.isEditable = true;
    p.position = Vector3((static_cast<float>(x) + 0.5f) * kGrid,
                         static_cast<float>(level) * kRise + kRise * 0.5f,
                         (static_cast<float>(z) + 0.5f) * kGrid);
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
    p.position = Vector3(alongZ ? static_cast<float>(x) * kGrid : (static_cast<float>(x) + 0.5f) * kGrid,
                         (static_cast<float>(level) + 0.5f) * kRise,
                         alongZ ? (static_cast<float>(z) + 0.5f) * kGrid : static_cast<float>(z) * kGrid);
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

    // スタートの島(3×3)・下の岩(崩れたピースが当たる)・ゴールの島(地平線の方)。石で崩れない。
    auto addStage = [&](int x, int level, int z) {
        BuildingPieceComponent* comp = nullptr;
        if (GameObject* obj = SpawnPiece(spawn, MakeFloor(x, level, z, true), comp)) {
            m_stage.push_back(obj);
        }
    };
    for (int x = -1; x <= 1; ++x) {
        for (int z = -1; z <= 1; ++z) {
            addStage(x, 0, z);
        }
    }
    for (int x = -1; x <= 1; ++x) {
        for (int z = 3; z <= 5; ++z) {
            addStage(x, -2, z);
        }
    }
    for (int x = 1; x <= 3; ++x) {
        for (int z = 12; z <= 14; ++z) {
            addStage(x, 3, z);
        }
    }

    // 道(置く順)。島の端から前へ、階段で登り、右へ曲がって、また登り、扉の壁を抜けてゴールの島へ。
    std::vector<std::pair<BuildingPiecePlacement, bool>> plan = {
        { MakeFloor(0, 0, 2, false), false },
        { MakeFloor(0, 0, 3, false), false },
        { MakeStairs(0, 0, 4, kStairsYawPlusZ), false },
        { MakeStairs(0, 1, 5, kStairsYawPlusZ), false },
        { MakeFloor(0, 2, 6, false), false },
        { MakeWall(0, 2, 6, 1), false },          // 左の手すりの壁
        { MakeFloor(1, 2, 6, false), false },
        { MakeFloor(2, 2, 6, false), false },
        { MakeStairs(2, 2, 7, kStairsYawPlusZ), false },
        { MakeFloor(2, 3, 8, false), false },
        { MakeWall(3, 3, 8, 1), false },          // 右の手すりの壁
        { MakeFloor(2, 3, 9, false), false },
        { MakeWall(2, 3, 10, 0), true },          // 道をふさぐ壁(編集で扉を開ける)
        { MakeFloor(2, 3, 10, false), false },
        { MakeFloor(2, 3, 11, false), false },
    };

    float arrive = kBuildStart;
    for (const auto& entry : plan) {
        Piece piece;
        piece.placement = entry.first;
        piece.isDoor = entry.second;
        piece.object = SpawnPiece(spawn, piece.placement, piece.component);
        if (!piece.object) {
            continue;
        }
        piece.targetPosition = piece.object->GetTransform().GetPosition();
        piece.targetRotation = piece.object->GetTransform().GetRotation();
        piece.arriveTime = arrive;
        arrive += kBuildInterval;
        m_path.push_back(piece);
    }
    Restart();
}

void TitleBuildShow::Restart()
{
    m_time = 0.0f;
    m_doorOpened = false;
    m_cutDone = false;
    for (std::size_t i = 0; i < m_path.size(); ++i) {
        Piece& piece = m_path[i];
        piece.state = PieceState::Waiting;
        piece.bounces = 0;
        piece.flightSeconds = kFlightSeconds;
        // 島の下の方(雲の中)から、カメラから見て左右へ交互に膨らむ弧を描いて飛んでくる。
        const float side = (i % 2 == 0) ? -1.0f : 1.0f;
        piece.startPosition = piece.targetPosition + Vector3(260.0f, -440.0f, side * 200.0f);
        piece.controlPosition = piece.targetPosition + Vector3(120.0f, 170.0f, side * 160.0f);
        piece.startRotation = piece.targetRotation + Vector3(1.2f * side, 2.4f, -0.8f * side);
        if (piece.component) {
            piece.component->SetAimed(false);
            if (piece.placement.type == BuildingType::Wall) {
                piece.component->ResetWallCells();
            }
        }
        if (piece.object) {
            piece.object->SetActive(false);
        }
    }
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
    m_time += dt;
    m_clock += dt;
    if (m_path.empty()) {
        return;
    }

    const float lastArrive = m_path.back().arriveTime;
    const float doorTime = lastArrive + kDoorAfterLast;
    const float warnTime = doorTime + kCutWarnAfterDoor;
    const float cutTime = warnTime + kCutWarnSeconds;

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

    // 編集で扉を開ける(真ん中の列の下2マス。通れる形)。
    if (!m_doorOpened && m_time >= doorTime) {
        m_doorOpened = true;
        for (Piece& piece : m_path) {
            if (piece.isDoor && piece.component) {
                std::array<bool, 9> cells = piece.component->GetWallCells();
                cells[4] = false;
                cells[7] = false;
                piece.component->SetWallCells(cells);
                SoundManager::PlaySE(SeId::Edit);
                TitleParticles::Emit emit;
                emit.position = piece.targetPosition + Vector3(0.0f, -kRise * 0.15f, 0.0f);
                emit.spreadSpeed = 220.0f;
                emit.life = 0.7f;
                emit.size = 3.0f;
                emit.color = IM_COL32(255, 230, 140, 255);
                particles.Spawn(emit, 24, true, randomState);
            }
        }
    }

    // 根元(島につながる最初の床)を赤く点滅させる(ゲームで狙った物が赤くなるのと同じ色)。
    Piece& root = m_path.front();
    if (!m_cutDone && m_time >= warnTime && root.component) {
        root.component->SetAimed(std::fmod(m_time - warnTime, 0.2f) < 0.1f);
    }

    // 根元が壊れる → 支えを失った物が、根元から近い順に崩れ落ちる。
    if (!m_cutDone && m_time >= cutTime) {
        m_cutDone = true;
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
            piece.fallTime = cutTime + kFallDelayFirst + static_cast<float>(i - 1) * kFallDelayStep;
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
        // 岩から外へ転がり落ちるよう、少し横へ押し出す。
        piece.velocity.x += (piece.position.x < (kLedgeMinX + kLedgeMaxX) * 0.5f ? -1.0f : 1.0f) * 70.0f;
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
    // 道の右手前(+x・-z)の上から斜めに見る。道は画面の左(スタートの島)から右(ゴールの島)へ伸びる。ゆっくり揺れる。
    const float t = m_clock;
    position = Vector3(950.0f + std::sin(t * 0.07f) * 40.0f,
                        520.0f + std::sin(t * 0.09f) * 25.0f,
                       -150.0f + std::sin(t * 0.13f) * 70.0f);
    lookat = Vector3(120.0f, 120.0f, 640.0f + std::sin(t * 0.11f) * 30.0f);
}

Vector3 TitleBuildShow::GetShadowFocus() const
{
    return Vector3(120.0f, 0.0f, 500.0f);
}
