#include "scene/Title/TitleWordWall.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include <DirectXMath.h>

#include "system/C3DShape.h"   // BuildingPieceComponent が持つ Box の中身
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Core/GameObject.h"
#include "scene/Title/TitleParticles.h"
#include "system/Sound/SoundManager.h"

namespace {
// 大きさはゲームの今の設定(1マス 90・1段 90)に合わせる。
constexpr float kGrid = 90.0f;
constexpr float kRise = 90.0f;
constexpr float kWallThickness = 4.0f;
constexpr float kFloorThickness = 3.0f;

// 板の置き場所。壁はグリッドの線 z = kBoardLineZ の上に、カメラの方(-z)を向けて並べる。
constexpr int kBoardLineZ = 16;
constexpr int kBoardLeftX = -10;   // 一番広い行の左端の壁のマス(x)
constexpr int kBaseLevel = 4;      // 板の一番下の段(この高さの石の床に立つ)
constexpr int kBoardWalls = 20;    // 一番広い行の壁の数
constexpr int kLineWallRows = 4;   // 1行の壁の段数(上の余白1段+文字3段)

// 文字(横5×縦9のマス。1 = 編集で開ける)。横の線は2マスの太さで壁の段の中に収め、
// O・A・R・B は内側(閉じた所)も外とつながず、ふちを全部開ける(2026-12-07 依頼者「右に残した1マスも編集して。文字が読みにくい」)。
// そのため内側の残ったマスは宙に浮き、ゲームの決まり(宙に浮く形にはできない)には合わない。タイトルの壁は見た目だけなので、そのまま残して見せる。ほかの文字の壁はゲームで決められる形。
struct Glyph
{
    char letter;
    const char* rows[9];
};
constexpr Glyph kGlyphs[] = {
    { 'R', { "11110", "11111", "10001", "10001", "11111", "11110", "10011", "10001", "10001" } },
    { 'E', { "11111", "11111", "10000", "11110", "11110", "10000", "10000", "11111", "11111" } },
    { 'A', { "01110", "11111", "10001", "10001", "11111", "11111", "10001", "10001", "10001" } },
    { 'C', { "11111", "11111", "10000", "10000", "10000", "10000", "10000", "11111", "11111" } },
    { 'H', { "10001", "10001", "10001", "11111", "11111", "10001", "10001", "10001", "10001" } },
    { 'T', { "11111", "11111", "00100", "00100", "00100", "00100", "00100", "00100", "00100" } },
    { 'B', { "11110", "11111", "10001", "10001", "11111", "10001", "10001", "11111", "11110" } },
    { 'U', { "10001", "10001", "10001", "10001", "10001", "10001", "10001", "11111", "11111" } },
    { 'I', { "01110", "01110", "00100", "00100", "00100", "00100", "00100", "01110", "01110" } },
    { 'L', { "10000", "10000", "10000", "10000", "10000", "10000", "10000", "11111", "11111" } },
    { 'Z', { "11111", "11111", "00010", "00010", "00110", "01100", "01000", "11111", "11111" } },
    { 'O', { "01110", "11111", "10001", "10001", "10001", "10001", "10001", "11111", "01110" } },
    { 'N', { "10001", "11001", "11001", "11101", "10101", "10111", "10011", "10011", "10001" } },
};
const char* const kLines[] = { "REACH THE", "BUILZON" };

bool IsGlyphCellOpen(char letter, int row, int column)
{
    for (const Glyph& glyph : kGlyphs) {
        if (glyph.letter == letter) {
            return glyph.rows[row][column] == '1';
        }
    }
    return false;   // 空白
}

// 時刻(① の初めからの秒数)。
constexpr float kBuildSpan = 3.0f;        // 左端から右端まで並べ終わる秒数
constexpr float kDropSeconds = 0.28f;     // 上から降りてくる秒数
constexpr float kDropHeight = 140.0f;
constexpr float kEditStart = 4.0f;        // 編集を始める時刻
constexpr float kEditSpan = 2.6f;         // 左端から右端まで編集し終わる秒数
constexpr float kTraceInterval = 0.06f;   // なぞってマスを1つ選ぶ間隔
constexpr float kConfirmDelay = 0.15f;    // なぞり終えてから決める(穴が開く)まで
constexpr float kCompleteAfterEdit = 0.35f;
constexpr float kCompleteHold = 1.2f;     // ③ の光の後、④ を始めるまで
constexpr float kShineSeconds = 1.4f;
constexpr float kFrameSeconds = 2.2f;

constexpr float kGravity = 900.0f;
constexpr float kGoneY = -900.0f;
constexpr float kCollapseSpan = 1.6f;     // 左端から右端まで崩れ始める秒数
constexpr float kCollapseMaxSeconds = 4.5f;

// 穴の後ろの光の板(壁からの奥行きの間と色)。
constexpr float kGlowGap = 5.0f;   // 離すと壁の影が穴の中に大きく落ちて細い線が読みにくくなる(2026-12-07)
// 字は自分で光る白、ふちに細い水色をにじませる(2026-12-07 依頼者「白の字のふちに、細い水色の光」。黄色は木の茶色に近く読みにくかった)。
const Color kGlowCoreColor(1.0f, 1.0f, 1.0f, 1.0f);
const Color kGlowEdgeColor(0.35f, 0.82f, 1.0f, 1.0f);
constexpr float kGlowEdgeWidth = 0.22f;   // にじむ幅(マスの割合)

constexpr float kSeBuildInterval = 0.10f;
constexpr float kSeEditInterval = 0.12f;
}

Vector3 TitleWordWall::GetBoardCenter()
{
    return Vector3((static_cast<float>(kBoardLeftX) + static_cast<float>(kBoardWalls) * 0.5f) * kGrid,
                   (static_cast<float>(kBaseLevel) + static_cast<float>(kLineWallRows)) * kRise,
                   static_cast<float>(kBoardLineZ) * kGrid);
}

float TitleWordWall::GetBoardWidth()
{
    return static_cast<float>(kBoardWalls) * kGrid;
}

float TitleWordWall::GetBoardHeight()
{
    return static_cast<float>(kLineWallRows * 2) * kRise;
}

void TitleWordWall::Init(const SpawnFunction& spawn)
{
    m_walls.clear();
    m_base.clear();
    if (!spawn) {
        return;
    }

    // 板が立つ石の床(ステージのピース。崩れない)。
    for (int x = kBoardLeftX; x < kBoardLeftX + kBoardWalls; ++x) {
        for (int z = kBoardLineZ - 1; z <= kBoardLineZ; ++z) {
            GameObject* obj = spawn("TitleWordBase");
            if (!obj) {
                continue;
            }
            if (auto* comp = obj->AddComponent<BuildingPieceComponent>()) {
                BuildingPiecePlacement p;
                p.type = BuildingType::Floor;
                p.gridCoord = { x, kBaseLevel, z };
                p.gridSize = kGrid;
                p.size = Vector3(kGrid, kFloorThickness, kGrid);
                p.wallThickness = kFloorThickness;
                p.isEditable = false;
                p.isFixedGeometry = true;
                p.position = Vector3((static_cast<float>(x) + 0.5f) * kGrid,
                                     static_cast<float>(kBaseLevel) * kRise - kFloorThickness * 0.5f,
                                     (static_cast<float>(z) + 0.5f) * kGrid);
                comp->SetPreview(false);
                comp->SetPlacement(p);
            }
            m_base.push_back(obj);
        }
    }

    // 文字の壁。1行 = 上の余白1段 + 文字3段。左右に余白の壁1枚。
    const int boardCells = kBoardWalls * 3;
    const int lineCount = static_cast<int>(sizeof(kLines) / sizeof(kLines[0]));
    float maxOrder = 1.0f;
    for (int line = 0; line < lineCount; ++line) {
        const char* text = kLines[line];
        const int length = static_cast<int>(std::strlen(text));
        const int lineCells = length * 6 + 6;
        const int offsetCells = ((boardCells - lineCells) / 2 / 3) * 3;
        const int lineWalls = lineCells / 3;
        // 上の行ほど高い段。
        const int lineBottomLevel = kBaseLevel + (lineCount - 1 - line) * kLineWallRows;

        // 行の中のマス(左上から)が字の所か。行の外は字ではない。
        const auto isLineCellOpen = [&](int cellX, int cellY) {
            const int letterCell = cellX - 3;        // 左の余白の壁の分
            if (cellY < 3 || cellY >= kLineWallRows * 3 || letterCell < 0 || letterCell >= length * 6) {
                return false;
            }
            const int k = letterCell % 6;
            return k < 5 && IsGlyphCellOpen(text[letterCell / 6], cellY - 3, k);
        };

        for (int wy = 0; wy < kLineWallRows; ++wy) {
            for (int wx = 0; wx < lineWalls; ++wx) {
                Wall wall;
                // 編集で開けるマス(文字の所)。マスの番号は 行×3+列(行0 が上・列0 が左)。
                for (int row = 0; row < 3; ++row) {
                    for (int column = 0; column < 3; ++column) {
                        wall.openCells[row * 3 + column] = isLineCellOpen(wx * 3 + column, wy * 3 + row);
                    }
                }
                // 光る板に渡す、周り1マスまで含めた 5x5 の字のマス(ビット = 行×5+列)。字のふちを水色ににじませるのに使う。
                uint32_t glowMask = 0;
                for (int row = 0; row < 5; ++row) {
                    for (int column = 0; column < 5; ++column) {
                        if (isLineCellOpen(wx * 3 + column - 1, wy * 3 + row - 1)) {
                            glowMask |= 1u << (row * 5 + column);
                        }
                    }
                }
                // なぞる順: 上の行から、行ごとに向きを変えて(ひと筆で)。
                wall.traceOrder.fill(-1);
                for (int row = 0; row < 3; ++row) {
                    for (int step = 0; step < 3; ++step) {
                        const int column = (row % 2 == 0) ? step : 2 - step;
                        const int index = row * 3 + column;
                        if (wall.openCells[index]) {
                            wall.traceOrder[wall.openCount++] = index;
                        }
                    }
                }

                const int gx = kBoardLeftX + offsetCells / 3 + wx;
                const int level = lineBottomLevel + (kLineWallRows - 1 - wy);
                wall.target = Vector3((static_cast<float>(gx) + 0.5f) * kGrid,
                                      (static_cast<float>(level) + 0.5f) * kRise,
                                      static_cast<float>(kBoardLineZ) * kGrid);
                // 左から右へ。下の行は上の行の半分くらいから追いかける。
                wall.order = static_cast<float>(offsetCells / 3 + wx) + static_cast<float>(line) * static_cast<float>(kBoardWalls) * 0.45f;
                maxOrder = std::max(maxOrder, wall.order);
                // 下の段から積む。
                wall.appearTime = static_cast<float>(kLineWallRows - 1 - wy) * 0.06f;

                GameObject* obj = spawn("TitleWordWall");
                if (!obj) {
                    continue;
                }
                auto* comp = obj->AddComponent<BuildingPieceComponent>();
                if (!comp) {
                    obj->Destroy();
                    continue;
                }
                BuildingPiecePlacement p;
                p.type = BuildingType::Wall;
                p.gridCoord = { gx, level, kBoardLineZ };
                p.gridSize = kGrid;
                p.size = Vector3(kGrid, kRise, kWallThickness);
                p.wallThickness = kWallThickness;
                p.yawQuarterTurns = 0;
                p.isEditable = true;
                p.position = wall.target;
                comp->SetPreview(false);
                comp->SetPlacement(p);
                wall.object = obj;
                wall.component = comp;

                // 文字のある壁の後ろに、自分で光る板を置く(開けた穴から白く光って見え、空の色に紛れず文字が読める)。
                if (wall.openCount > 0) {
                    if (GameObject* back = spawn("TitleWordGlow")) {
                        if (auto* backComp = back->AddComponent<BuildingPieceComponent>()) {
                            BuildingPiecePlacement bp;
                            bp.type = BuildingType::Wall;
                            bp.gridCoord = { gx, level, kBoardLineZ };
                            bp.gridSize = kGrid;
                            bp.size = Vector3(kGrid, kRise, kWallThickness);
                            bp.wallThickness = kWallThickness;
                            bp.isEditable = false;
                            bp.isFixedGeometry = true;
                            bp.position = wall.target + Vector3(0.0f, 0.0f, kGlowGap);
                            backComp->SetPreview(false);
                            backComp->SetPlacement(bp);
                            backComp->SetGlowPanel(glowMask, kGlowCoreColor, kGlowEdgeColor, kGlowEdgeWidth);
                        }
                        wall.backing = back;
                    }
                }
                m_walls.push_back(wall);
            }
        }
    }

    // 順を 0〜1 にそろえ、置く時刻・編集する時刻を決める。
    float lastConfirm = kEditStart;
    for (Wall& wall : m_walls) {
        wall.order /= maxOrder;
        wall.appearTime += 0.2f + wall.order * kBuildSpan;
        wall.editStartTime = kEditStart + wall.order * kEditSpan;
        if (wall.openCount > 0) {
            lastConfirm = std::max(lastConfirm,
                wall.editStartTime + static_cast<float>(wall.openCount) * kTraceInterval + kConfirmDelay);
        }
    }
    m_completeAt = lastConfirm + kCompleteAfterEdit;
    Restart();
}

void TitleWordWall::Restart()
{
    m_time = 0.0f;
    m_completeFired = false;
    m_collapsing = false;
    m_collapseTime = 0.0f;
    m_lastBuildSe = -1.0f;
    m_lastEditSe = -1.0f;
    for (Wall& wall : m_walls) {
        wall.state = WallState::Waiting;
        wall.selectedCount = 0;
        wall.edited = false;
        if (wall.component) {
            wall.component->ResetWallCells();
            wall.component->SetEditOverlayVisible(false);
            wall.component->SetAimed(false);
        }
        if (wall.object) {
            wall.object->GetTransform().SetPosition(wall.target);
            wall.object->GetTransform().SetRotation(Vector3(0.0f, 0.0f, 0.0f));
            wall.object->SetActive(false);
        }
        if (wall.backing) {
            wall.backing->SetActive(false);
        }
    }
}

void TitleWordWall::PlaySeThrottled(int kind)
{
    float& last = (kind == 0) ? m_lastBuildSe : m_lastEditSe;
    const float interval = (kind == 0) ? kSeBuildInterval : kSeEditInterval;
    if (last >= 0.0f && m_time - last < interval) {
        return;
    }
    last = m_time;
    SoundManager::PlaySE(kind == 0 ? SeId::Build : SeId::Edit);
}

void TitleWordWall::Update(float dt, TitleParticles& particles, uint32_t& randomState)
{
    m_time += dt;
    if (m_collapsing) {
        m_collapseTime += dt;
    }

    for (Wall& wall : m_walls) {
        if (!wall.object || !wall.component) {
            continue;
        }

        // ① 上から降りてくる(水色に光る半透明のプレビュー)→ 置く。
        const float dropStart = wall.appearTime - kDropSeconds;
        if (wall.state == WallState::Waiting && m_time >= dropStart) {
            wall.state = WallState::Dropping;
            wall.object->SetActive(true);
            wall.component->SetPreview(true);
            wall.component->SetPreviewStyle(BuildingPreviewStyle::Placeable);
        }
        if (wall.state == WallState::Dropping) {
            const float u = std::clamp((m_time - dropStart) / kDropSeconds, 0.0f, 1.0f);
            const float lift = (1.0f - u) * (1.0f - u) * kDropHeight;
            wall.object->GetTransform().SetPosition(wall.target + Vector3(0.0f, lift, 0.0f));
            if (m_time >= wall.appearTime) {
                wall.state = WallState::Placed;
                wall.object->GetTransform().SetPosition(wall.target);
                wall.component->SetPreview(false);
                PlaySeThrottled(0);
                TitleParticles::Emit emit;
                emit.position = wall.target + Vector3(0.0f, -kRise * 0.45f, -6.0f);
                emit.spreadSpeed = 160.0f;
                emit.velocity = Vector3(0.0f, 60.0f, -40.0f);
                emit.life = 0.45f;
                emit.size = 2.6f;
                emit.gravity = 240.0f;
                emit.color = IM_COL32(150, 235, 255, 255);
                particles.Spawn(emit, 3, true, randomState);
            }
        }

        // ② 文字の所の壁を編集する: 編集の見た目(マスの区切りと色)を出し、開けるマスを順になぞって選び、決めると穴が開く。
        if (wall.state == WallState::Placed && wall.openCount > 0 && !wall.edited && m_time >= wall.editStartTime) {
            const int want = std::min(wall.openCount,
                1 + static_cast<int>((m_time - wall.editStartTime) / kTraceInterval));
            if (want != wall.selectedCount || wall.selectedCount == 0) {
                wall.selectedCount = want;
                std::array<bool, 9> selected{};
                for (int i = 0; i < wall.selectedCount; ++i) {
                    selected[wall.traceOrder[i]] = true;
                }
                wall.component->SetEditOverlayVisible(true);
                wall.component->SetSelectedEditCells(selected);
            }
            const float confirmTime = wall.editStartTime + static_cast<float>(wall.openCount) * kTraceInterval + kConfirmDelay;
            if (m_time >= confirmTime) {
                wall.edited = true;
                std::array<bool, 9> cells{};
                for (int i = 0; i < 9; ++i) {
                    cells[i] = !wall.openCells[i];
                }
                wall.component->SetWallCells(cells);
                wall.component->SetEditOverlayVisible(false);
                if (wall.backing) {
                    wall.backing->SetActive(true);
                }
                PlaySeThrottled(1);
                // 開いたマスから白い光がはじける。
                for (int i = 0; i < 9; ++i) {
                    if (!wall.openCells[i]) {
                        continue;
                    }
                    TitleParticles::Emit pop;
                    pop.position = wall.target + Vector3((static_cast<float>(i % 3) - 1.0f) * kGrid / 3.0f,
                                                         (1.0f - static_cast<float>(i / 3)) * kRise / 3.0f, -8.0f);
                    pop.spreadSpeed = 90.0f;
                    pop.velocity = Vector3(0.0f, 20.0f, -70.0f);
                    pop.life = 0.5f;
                    pop.size = 2.4f;
                    pop.gravity = 80.0f;
                    pop.color = IM_COL32(255, 250, 220, 255);
                    particles.Spawn(pop, 1, true, randomState);
                }
            }
        }

        // 崩れる(④ の後)。
        if (m_collapsing && wall.state == WallState::Placed && m_collapseTime >= wall.fallTime) {
            wall.state = WallState::Falling;
            wall.position = wall.target;
            wall.rotation = Vector3(0.0f, 0.0f, 0.0f);
            wall.velocity = Vector3((TitleRandom01(randomState) - 0.5f) * 90.0f, 40.0f, -20.0f - TitleRandom01(randomState) * 60.0f);
            wall.angularVelocity = Vector3((TitleRandom01(randomState) - 0.5f) * 3.0f,
                                           (TitleRandom01(randomState) - 0.5f) * 2.0f,
                                           (TitleRandom01(randomState) - 0.5f) * 3.0f);
            wall.component->SetEditOverlayVisible(false);
            if (wall.backing) {
                wall.backing->SetActive(false);
            }
        }
        if (wall.state == WallState::Falling) {
            wall.velocity.y -= kGravity * dt;
            wall.position += wall.velocity * dt;
            wall.rotation += wall.angularVelocity * dt;
            wall.object->GetTransform().SetPosition(wall.position);
            wall.object->GetTransform().SetRotation(wall.rotation);
            if (wall.position.y < kGoneY) {
                wall.state = WallState::Gone;
                wall.object->SetActive(false);
            }
        }
    }

    // ③ 完成: ファンファーレと金色の光の粒(開けた穴から)。
    if (!m_completeFired && m_time >= m_completeAt) {
        m_completeFired = true;
        SoundManager::PlaySE(SeId::StageClear);
        for (const Wall& wall : m_walls) {
            if (wall.openCount == 0) {
                continue;
            }
            TitleParticles::Emit gold;
            gold.position = wall.target + Vector3(0.0f, 0.0f, -10.0f);
            gold.spreadSpeed = 220.0f;
            gold.velocity = Vector3(0.0f, 90.0f, -60.0f);
            gold.life = 1.1f;
            gold.size = 3.2f;
            gold.gravity = 160.0f;
            gold.color = IM_COL32(255, 214, 90, 255);
            particles.Spawn(gold, 2, true, randomState);
        }
    }
}

void TitleWordWall::DrawOverlay(ImDrawList* drawList, const Matrix4x4& view, const Matrix4x4& projection,
                                float screenWidth, float screenHeight) const
{
    if (!drawList || !m_completeFired || m_collapsing) {
        return;
    }
    const float t = m_time - m_completeAt;
    if (t < 0.0f || t > std::max(kShineSeconds, kFrameSeconds)) {
        return;
    }

    // 板の四隅を画面へ写して、囲む四角を求める。
    const Vector3 center = GetBoardCenter();
    const float halfW = GetBoardWidth() * 0.5f;
    const float halfH = GetBoardHeight() * 0.5f;
    const DirectX::XMMATRIX v = view;
    const DirectX::XMMATRIX p = projection;
    float minX = screenWidth, minY = screenHeight, maxX = 0.0f, maxY = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const DirectX::XMVECTOR world = DirectX::XMVectorSet(center.x + ((i & 1) ? halfW : -halfW),
                                                             center.y + ((i & 2) ? halfH : -halfH), center.z, 1.0f);
        const DirectX::XMVECTOR s = DirectX::XMVector3Project(world, 0.0f, 0.0f, screenWidth, screenHeight, 0.0f, 1.0f,
                                                              p, v, DirectX::XMMatrixIdentity());
        minX = std::min(minX, DirectX::XMVectorGetX(s));
        maxX = std::max(maxX, DirectX::XMVectorGetX(s));
        minY = std::min(minY, DirectX::XMVectorGetY(s));
        maxY = std::max(maxY, DirectX::XMVectorGetY(s));
    }

    // 白い光の帯が左から右へ走る(斜め)。
    if (t < kShineSeconds) {
        const float u = t / kShineSeconds;
        const float bandW = (maxX - minX) * 0.06f;
        const float slant = (maxY - minY) * 0.35f;
        const float x = minX - bandW - slant + u * (maxX - minX + bandW * 2.0f + slant * 2.0f);
        const float alpha = std::sin(u * 3.14159f);
        drawList->PushClipRect(ImVec2(minX, minY), ImVec2(maxX, maxY), true);
        drawList->AddQuadFilled(ImVec2(x + slant, minY), ImVec2(x + slant + bandW, minY),
                                ImVec2(x + bandW, maxY), ImVec2(x, maxY),
                                IM_COL32(255, 255, 255, static_cast<int>(110.0f * alpha)));
        drawList->PopClipRect();
    }
    // 金色の枠が光って消える。
    if (t < kFrameSeconds) {
        const float a = 1.0f - t / kFrameSeconds;
        const float pad = 10.0f + t * 14.0f;
        drawList->AddRect(ImVec2(minX - pad, minY - pad), ImVec2(maxX + pad, maxY + pad),
                          IM_COL32(255, 210, 80, static_cast<int>(230.0f * a)), 6.0f, 0, 5.0f);
    }
}

bool TitleWordWall::IsComplete() const
{
    return m_time >= m_completeAt + kCompleteHold;
}

void TitleWordWall::BeginCollapse(uint32_t& randomState)
{
    if (m_collapsing) {
        return;
    }
    m_collapsing = true;
    m_collapseTime = 0.0f;
    // 左の壁から順に崩れる(少しばらつかせる)。
    for (Wall& wall : m_walls) {
        wall.fallTime = wall.order * kCollapseSpan + TitleRandom01(randomState) * 0.25f
            + static_cast<float>((wall.target.y - kBaseLevel * kRise) / kRise) * 0.02f;
    }
    SoundManager::PlaySE(SeId::Destroy);
}

bool TitleWordWall::IsCollapseFinished() const
{
    if (!m_collapsing) {
        return false;
    }
    if (m_collapseTime >= kCollapseMaxSeconds) {
        return true;
    }
    for (const Wall& wall : m_walls) {
        if (wall.state != WallState::Gone && wall.state != WallState::Waiting) {
            return false;
        }
    }
    return true;
}
