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
#include "system/CSprite.h"
#include "system/renderer.h"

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
constexpr float kCompleteHold = 2.3f;     // ③ の初めから ④ を始めるまで(ロゴが出て弾み終わるまで待つ)
// ③ 完成: 字が左から順に光る → 板が白く光る → いちばん白い時に板をロゴに入れ替える(2026-12-07 依頼者)。
constexpr float kSparkSpan = 0.55f;       // 字の壁が左端から右端まで光り終わる秒数
constexpr float kFlashRise = 0.30f;       // 白く光り始めてからいちばん白くなるまで
constexpr float kFlashPeak = kSparkSpan + kFlashRise;   // ロゴに入れ替える時刻(③ の初めから)
constexpr float kFlashFall = 0.45f;       // いちばん白い所から消えるまで
constexpr float kLogoFadeSeconds = 0.7f;  // ループの終わりにロゴを消す秒数(依頼者「フェードで消す」)
// ロゴの絵(assets/texture/TitleGameLogo.png。Gemini で作った物の緑を抜いた)の中の板の位置(px)。
// 絵の板の上の段の幅を、ゲームの板の幅にそろえる。
constexpr float kLogoImageWidth = 1376.0f;
constexpr float kLogoImageHeight = 604.0f;
constexpr float kLogoBoardWidthPx = 1192.0f;   // 上の段の幅(紺の縁取りを含む)
constexpr float kLogoBoardCenterXPx = 689.0f;
constexpr float kLogoBoardCenterYPx = 336.5f;
// ロゴを下げる量(負なら上げる)。O の真ん中のくり抜きの下の端(526px)を、④ の道の3段目(階段を3段登った高さ 450)にそろえる(2026-12-07 依頼者「階段を1段足してジャンプせずに通る」。前は O の外の下の端を2段目にそろえて 21 下げていた)。
constexpr float kLogoDropY = -16.0f;
// ロゴの O の真ん中(木の所。絵では x 897〜951・y 417〜525 を透明にくり抜いた)にはめる2枚の正方形の壁(2026-12-07 依頼者「O の真ん中を編集して通る」案1)。
// 真ん中の木の高さ(417〜526 px)をちょうど2枚で埋める。下の壁の下2マスを ④ のキャラが編集で開けてくぐる。
constexpr float kLogoDoorCenterXPx = 924.5f;  // くり抜き(x 897〜951 の画素 = 端 897〜952)の真ん中
constexpr float kLogoDoorTopPx = 416.0f;     // くり抜きより上下左右に 1px ずつ大きく(すき間から空が細く見えないように。はみ出た所はロゴの後ろ)
constexpr float kLogoDoorBottomPx = 527.0f;
constexpr float kLogoDoorFallStep = 0.12f;   // 下の壁が崩れてから上の壁が崩れるまで(④ の道の崩れる間隔と同じ)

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

Vector3 TitleWordWall::LogoPoint(float px, float py, float bounce)
{
    const float worldPerPx = GetBoardWidth() / kLogoBoardWidthPx * bounce;
    const Vector3 c = GetBoardCenter();
    return Vector3(c.x + (px - kLogoBoardCenterXPx) * worldPerPx,
                   c.y + (kLogoBoardCenterYPx - py) * worldPerPx - kLogoDropY,
                   c.z - kWallThickness);
}

float TitleWordWall::LogoBounce() const
{
    // 出た時に少し大きく出て、ばねのように弾んで落ち着く。
    return 1.0f + 0.10f * std::exp(-7.0f * m_logoTime) * std::cos(16.0f * m_logoTime);
}

Vector3 TitleWordWall::GetLogoDoorBottom() const
{
    return LogoPoint(kLogoDoorCenterXPx, kLogoDoorBottomPx, 1.0f);
}

Vector3 TitleWordWall::DoorPosition(int index, float bounce) const
{
    // 壁の前の面をロゴの面のすぐ後ろに置く(ロゴのくり抜いた所から見える)。
    return LogoPoint(kLogoDoorCenterXPx, m_logoDoors[index].centerPy, bounce)
        + Vector3(0.0f, 0.0f, kWallThickness * 0.5f + 0.5f);
}

TitleWordWall::TitleWordWall() = default;
TitleWordWall::~TitleWordWall() = default;

void TitleWordWall::Init(const SpawnFunction& spawn)
{
    // 完成した時に板と入れ替えるロゴ(板と同じ奥行きに置く絵)。uv は上下を返す(3D は上が +y)。
    if (!m_logo) {
        m_logo = std::make_unique<CSprite>(1, 1, "assets/texture/TitleGameLogo.png",
            std::array<Vector2, 4>{ Vector2(0, 1), Vector2(1, 1), Vector2(0, 0), Vector2(1, 0) });
    }
    m_walls.clear();
    if (!spawn) {
        return;
    }

    // 板の下の石の床は外した(ロゴの下の端と重なって見えたため。2026-12-07 依頼者。板は雲の上に浮かせる)。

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

    // ロゴの O の真ん中の壁(ゲームと同じ 3×3 マスの正方形の壁を、O の木の大きさに縮めた物)。0 = 下・1 = 上。
    const float worldPerPx = GetBoardWidth() / kLogoBoardWidthPx;
    const float doorPx = (kLogoDoorBottomPx - kLogoDoorTopPx) * 0.5f;
    const float doorSize = doorPx * worldPerPx;
    for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
        LogoDoor& door = m_logoDoors[i];
        door.centerPy = kLogoDoorBottomPx - doorPx * (static_cast<float>(i) + 0.5f);
        GameObject* obj = spawn("TitleLogoDoor");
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
        p.gridCoord = { 0, kBaseLevel + i, kBoardLineZ };
        p.gridSize = doorSize;
        p.size = Vector3(doorSize, doorSize, kWallThickness);
        p.wallThickness = kWallThickness;
        p.yawQuarterTurns = 0;
        p.isEditable = true;
        p.position = DoorPosition(i, 1.0f);
        comp->SetPreview(false);
        comp->SetPlacement(p);
        door.object = obj;
        door.component = comp;
    }
    Restart();
}

void TitleWordWall::Restart()
{
    m_time = 0.0f;
    m_completeFired = false;
    m_logoShown = false;
    m_logoFading = false;
    m_logoTime = 0.0f;
    m_logoFadeTime = 0.0f;
    m_doorBreakTime = -1.0f;
    m_collapsing = false;
    m_collapseTime = 0.0f;
    m_lastBuildSe = -1.0f;
    m_lastEditSe = -1.0f;
    for (Wall& wall : m_walls) {
        wall.state = WallState::Waiting;
        wall.selectedCount = 0;
        wall.edited = false;
        wall.sparked = false;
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
    for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
        LogoDoor& door = m_logoDoors[i];
        door.falling = false;
        if (door.component) {
            door.component->ResetWallCells();
            door.component->SetEditOverlayVisible(false);
            door.component->SetAimed(false);
        }
        if (door.object) {
            door.object->GetTransform().SetPosition(DoorPosition(i, 1.0f));
            door.object->GetTransform().SetRotation(Vector3(0.0f, 0.0f, 0.0f));
            door.object->SetActive(false);
        }
    }
}

void TitleWordWall::WarnLogoDoors()
{
    if (m_doorBreakTime >= 0.0f) {
        return;
    }
    for (LogoDoor& door : m_logoDoors) {
        if (door.component) {
            door.component->SetAimed(true);   // 崩れる物の予告(赤。④ の道と同じ)
        }
    }
}

void TitleWordWall::BreakLogoDoors(TitleParticles& particles, uint32_t& randomState)
{
    if (m_doorBreakTime >= 0.0f || !m_logoShown) {
        return;
    }
    m_doorBreakTime = 0.0f;
    for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
        LogoDoor& door = m_logoDoors[i];
        door.position = DoorPosition(i, LogoBounce());
        door.rotation = Vector3(0.0f, 0.0f, 0.0f);
        // 下の壁はロゴの奥へ倒れるように落とす(ロゴの面の前へ出ると絵の上に重なって見えるため)。
        door.velocity = Vector3((TitleRandom01(randomState) - 0.5f) * 60.0f, 40.0f, 70.0f);
        door.angularVelocity = Vector3(1.5f + TitleRandom01(randomState) * 1.5f, 0.0f, (TitleRandom01(randomState) - 0.5f) * 3.0f);
    }
    TitleParticles::Emit chips;
    chips.position = GetLogoDoorBottom() + Vector3(0.0f, 30.0f, 10.0f);
    chips.spreadSpeed = 200.0f;
    chips.velocity = Vector3(0.0f, 80.0f, 40.0f);
    chips.life = 1.0f;
    chips.size = 3.5f;
    chips.gravity = 600.0f;
    chips.color = IM_COL32(205, 150, 95, 255);
    chips.additiveGlow = false;
    particles.Spawn(chips, 16, true, randomState);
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

    // ③ 完成: 字の壁が左から順に光る(白い光の粒と編集の音)。
    if (m_time >= m_completeAt) {
        m_completeFired = true;
        const float t = m_time - m_completeAt;
        for (Wall& wall : m_walls) {
            if (wall.openCount == 0 || wall.sparked || t < wall.order * kSparkSpan) {
                continue;
            }
            wall.sparked = true;
            PlaySeThrottled(1);
            TitleParticles::Emit spark;
            spark.position = wall.target + Vector3(0.0f, 0.0f, -10.0f);
            spark.spreadSpeed = 120.0f;
            spark.velocity = Vector3(0.0f, 40.0f, -60.0f);
            spark.life = 0.6f;
            spark.size = 2.8f;
            spark.gravity = 60.0f;
            spark.color = IM_COL32(200, 245, 255, 255);
            particles.Spawn(spark, 2, true, randomState);
        }

        // いちばん白い時に、板(壁と穴の後ろの光る板)を隠してロゴを出す。抜けた木のマスが左右へ飛ぶ。
        if (!m_logoShown && t >= kFlashPeak) {
            m_logoShown = true;
            m_logoTime = 0.0f;
            SoundManager::PlaySE(SeId::StageClear);
            for (Wall& wall : m_walls) {
                wall.state = WallState::Gone;
                if (wall.object) {
                    wall.object->SetActive(false);
                }
                if (wall.backing) {
                    wall.backing->SetActive(false);
                }
            }
            for (LogoDoor& door : m_logoDoors) {
                if (door.object) {
                    door.object->SetActive(true);
                }
            }
            const Vector3 center = GetBoardCenter();
            const float halfW = GetBoardWidth() * 0.5f;
            for (int side = -1; side <= 1; side += 2) {
                TitleParticles::Emit chip;
                chip.position = center + Vector3(static_cast<float>(side) * halfW * 0.9f, 0.0f, -20.0f);
                chip.spreadSpeed = 260.0f;
                chip.velocity = Vector3(static_cast<float>(side) * 320.0f, 220.0f, -80.0f);
                chip.life = 1.2f;
                chip.size = 5.0f;
                chip.gravity = 520.0f;
                chip.color = IM_COL32(150, 98, 52, 255);
                chip.additiveGlow = false;
                particles.Spawn(chip, 10, true, randomState);
                TitleParticles::Emit shine = chip;
                shine.color = IM_COL32(190, 240, 255, 255);
                shine.size = 3.0f;
                shine.life = 0.8f;
                shine.additiveGlow = true;
                particles.Spawn(shine, 8, true, randomState);
            }
        }
    }
    if (m_logoShown) {
        m_logoTime += dt;
    }
    if (m_logoFading) {
        m_logoFadeTime += dt;
    }
    // O の真ん中の壁は、ロゴの弾みに合わせて動かす。④ の道が崩れる時に、下の壁から順に崩れる(ロゴが消えるまでに崩れていなければ、その時に落ちる)。
    if (m_doorBreakTime >= 0.0f) {
        m_doorBreakTime += dt;
        for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
            LogoDoor& door = m_logoDoors[i];
            if (!door.falling && m_doorBreakTime >= static_cast<float>(i) * kLogoDoorFallStep) {
                door.falling = true;
                door.position = DoorPosition(i, LogoBounce());
                if (door.component) {
                    door.component->SetAimed(false);
                }
                if (i == 0) {
                    SoundManager::PlaySE(SeId::Destroy);
                }
            }
        }
    }
    for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
        LogoDoor& door = m_logoDoors[i];
        if (!door.object || !m_logoShown) {
            continue;
        }
        if (!door.falling) {
            door.object->GetTransform().SetPosition(DoorPosition(i, LogoBounce()));
            continue;
        }
        door.velocity.y -= kGravity * dt;
        door.position += door.velocity * dt;
        door.rotation += door.angularVelocity * dt;
        door.object->GetTransform().SetPosition(door.position);
        door.object->GetTransform().SetRotation(door.rotation);
        if (door.position.y < kGoneY) {
            door.object->SetActive(false);
        }
    }
}

void TitleWordWall::DrawLogo()
{
    if (!m_logo || !m_logoShown) {
        return;
    }
    const float alpha = m_logoFading ? std::clamp(1.0f - m_logoFadeTime / kLogoFadeSeconds, 0.0f, 1.0f) : 1.0f;
    if (alpha <= 0.0f) {
        return;
    }
    const float bounce = LogoBounce();
    // 絵の板の上の段の幅 = ゲームの板の幅。絵の真ん中は板の真ん中より上にある(絵の下に板の厚みがあるため)。
    const float worldPerPx = GetBoardWidth() / kLogoBoardWidthPx * bounce;
    const Vector3 boardCenter = GetBoardCenter();
    const Vector3 position(boardCenter.x + (kLogoImageWidth * 0.5f - kLogoBoardCenterXPx) * worldPerPx,
                           boardCenter.y + (kLogoBoardCenterYPx - kLogoImageHeight * 0.5f) * worldPerPx - kLogoDropY,
                           boardCenter.z - kWallThickness);

    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, alpha);
    material.TextureEnable = TRUE;
    m_logo->ModifyMtrl(material);

    // 板の手前の扉・道・キャラが前に見えるよう、奥行きで比べる(奥行きは書かない)。
    Renderer::SetBlendState(BS_ALPHABLEND);
    Renderer::DisableCulling(false);   // 板の絵は裏返しでも出す
    Renderer::SetDepthReadOnly();
    m_logo->Draw(Vector3(kLogoImageWidth * worldPerPx, kLogoImageHeight * worldPerPx, 1.0f), Vector3(0.0f, 0.0f, 0.0f), position);
    Renderer::DisableCulling(true);
    Renderer::SetDepthEnable(true);
}

void TitleWordWall::DrawOverlay(ImDrawList* drawList, const Matrix4x4& view, const Matrix4x4& projection,
                                float screenWidth, float screenHeight) const
{
    if (!drawList || !m_completeFired || m_collapsing) {
        return;
    }
    const float t = m_time - m_completeAt;
    if (t < kSparkSpan || t > kFlashPeak + kFlashFall) {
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

    // 板が白く光る(だんだん白く → いちばん白い時にロゴへ入れ替わる → 消える)。外へうすい光を広げる。
    const float rise = std::clamp((t - kSparkSpan) / kFlashRise, 0.0f, 1.0f);
    const float fall = std::clamp((t - kFlashPeak) / kFlashFall, 0.0f, 1.0f);
    const float strength = (t < kFlashPeak) ? rise * rise : (1.0f - fall) * (1.0f - fall);
    for (int ring = 3; ring >= 0; --ring) {
        const float pad = static_cast<float>(ring) * 18.0f + 6.0f;
        const float ringAlpha = (ring == 0) ? 240.0f : 70.0f / static_cast<float>(ring);
        drawList->AddRectFilled(ImVec2(minX - pad, minY - pad), ImVec2(maxX + pad, maxY + pad),
                                IM_COL32(235, 250, 255, static_cast<int>(ringAlpha * strength)), 10.0f + pad);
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
    // ロゴが出ている時は、ロゴをフェードで消す(板はもう隠れている。2026-12-07 依頼者「フェードで消す」)。
    if (m_logoShown) {
        m_logoFading = true;
        m_logoFadeTime = 0.0f;
        for (int i = 0; i < static_cast<int>(m_logoDoors.size()); ++i) {
            LogoDoor& door = m_logoDoors[i];
            if (m_doorBreakTime >= 0.0f) {
                break;   // もう ④ の道と一緒に崩れている
            }
            door.falling = true;
            door.position = DoorPosition(i, LogoBounce());
            door.rotation = Vector3(0.0f, 0.0f, 0.0f);
            door.velocity = Vector3((TitleRandom01(randomState) - 0.5f) * 60.0f, 60.0f, -40.0f);
            door.angularVelocity = Vector3((TitleRandom01(randomState) - 0.5f) * 3.0f, 0.0f,
                                           (TitleRandom01(randomState) - 0.5f) * 3.0f);
            if (door.component) {
                door.component->SetEditOverlayVisible(false);
            }
        }
        return;
    }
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
    if (m_logoShown) {
        return m_logoFadeTime >= kLogoFadeSeconds;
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
