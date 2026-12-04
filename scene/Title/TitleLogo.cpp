#include "scene/Title/TitleLogo.h"

#include <algorithm>
#include <cmath>

#include "scene/Title/TitleParticles.h"
#include "system/SceneBackground.h"

namespace {
// 文字の形(5×7 のマス。'1' がピース)。
const char* const kGlyphL[7] = { "10000", "10000", "10000", "10000", "10000", "10000", "11111" };
const char* const kGlyphO[7] = { "01110", "10001", "10001", "10001", "10001", "10001", "01110" };
const char* const kGlyphV[7] = { "10001", "10001", "10001", "10001", "10001", "01010", "00100" };
const char* const kGlyphE[7] = { "11111", "10000", "10000", "11110", "10000", "10000", "11111" };
const char* const kGlyphP[7] = { "11110", "10001", "10001", "11110", "10000", "10000", "10000" };
const char* const kGlyphI[7] = { "11111", "00100", "00100", "00100", "00100", "00100", "11111" };
const char* const kGlyphC[7] = { "01111", "10000", "10000", "10000", "10000", "10000", "01111" };
// 「&」の代わりのハート(7×7)。
const char* const kGlyphHeart[7] = { "0110110", "1111111", "1111111", "1111111", "0111110", "0011100", "0001000" };

// 副題。「―」は字を焼く一覧に足す(TitleScene::OnInit)。
const char* const kSubtitle = reinterpret_cast<const char*>(u8"― Reach the Builzon ―");

constexpr float kFlightSeconds = 0.75f;     // マスが飛んでいる秒数
constexpr float kSpringDamping = 6.5f;      // ばねの揺れが収まる速さ
constexpr float kSpringFrequency = 17.0f;   // ばねの揺れの速さ(ラジアン/秒)
constexpr float kSpringAmplitude = 0.55f;   // はまった時に行き過ぎる量(マスの大きさの単位)
constexpr float kScatterSeconds = 1.3f;     // ばらけて消えるまでの秒数
constexpr float kShineStart = 2.8f;         // 光が走り始める秒数
constexpr float kShinePeriod = 4.5f;        // 光が走る間隔
constexpr float kShineSweep = 1.1f;         // 光が端から端まで走る秒数
constexpr float kSubtitleStart = 2.1f;      // 副題の線が伸び始める秒数

float EaseOutCubic(float t)
{
    const float u = 1.0f - std::clamp(t, 0.0f, 1.0f);
    return 1.0f - u * u * u;
}

// ロゴの大きさ(1マスの間隔 px)と左上の位置。
void GetLayout(int columns, int rows, float screenWidth, float screenHeight, float centerY,
               float& pitch, ImVec2& origin)
{
    pitch = std::min(screenWidth * 0.80f / static_cast<float>(std::max(1, columns)), screenHeight * 0.023f);
    origin = ImVec2(screenWidth * 0.5f - pitch * static_cast<float>(columns) * 0.5f,
                    centerY - pitch * static_cast<float>(rows) * 0.5f);
}

ImU32 WithAlpha(ImU32 rgb, float alpha)
{
    return (rgb & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f) << IM_COL32_A_SHIFT);
}

ImU32 LerpColor(ImU32 a, ImU32 b, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    auto ch = [&](int shift) {
        const float ca = static_cast<float>((a >> shift) & 0xFF);
        const float cb = static_cast<float>((b >> shift) & 0xFF);
        return static_cast<ImU32>(ca + (cb - ca) * t) << shift;
    };
    return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (a & IM_COL32_A_MASK);
}

// 中心・半分の大きさ・回転で四角を描く。
void AddRotatedQuad(ImDrawList* drawList, const ImVec2& c, float half, float angle, ImU32 color, bool filled, float thickness = 1.0f)
{
    const float cs = std::cos(angle) * half;
    const float sn = std::sin(angle) * half;
    const ImVec2 p0(c.x - cs + sn, c.y - sn - cs);
    const ImVec2 p1(c.x + cs + sn, c.y + sn - cs);
    const ImVec2 p2(c.x + cs - sn, c.y + sn + cs);
    const ImVec2 p3(c.x - cs - sn, c.y - sn + cs);
    if (filled) {
        drawList->AddQuadFilled(p0, p1, p2, p3, color);
    }
    else {
        drawList->AddQuad(p0, p1, p2, p3, color, thickness);
    }
}
}

const char* TitleLogo::GetSubtitle()
{
    return kSubtitle;
}

void TitleLogo::Init(uint32_t& randomState)
{
    BuildCells();
    Restart(randomState);
}

void TitleLogo::BuildCells()
{
    m_cells.clear();
    struct Glyph { const char* const* rows; int width; bool heart; };
    const Glyph glyphs[] = {
        { kGlyphL, 5, false }, { kGlyphO, 5, false }, { kGlyphV, 5, false }, { kGlyphE, 5, false },
        { nullptr, 1, false },   // 間を広げる
        { kGlyphHeart, 7, true },
        { nullptr, 1, false },
        { kGlyphP, 5, false }, { kGlyphI, 5, false }, { kGlyphE, 5, false }, { kGlyphC, 5, false }, { kGlyphE, 5, false },
    };
    int col = 0;
    bool first = true;
    for (const Glyph& g : glyphs) {
        if (!first) {
            col += 1;   // 文字の間は1マス空ける
        }
        first = false;
        if (g.rows) {
            for (int r = 0; r < m_rows; ++r) {
                for (int c = 0; c < g.width; ++c) {
                    if (g.rows[r][c] == '1') {
                        Cell cell;
                        cell.col = col + c;
                        cell.row = r;
                        cell.heart = g.heart;
                        m_cells.push_back(cell);
                    }
                }
            }
        }
        col += g.width;
    }
    m_columns = col;
}

void TitleLogo::Restart(uint32_t& randomState)
{
    m_time = 0.0f;
    m_scattering = false;
    m_scatterTime = 0.0f;
    const float halfCols = static_cast<float>(m_columns) * 0.5f;
    for (Cell& cell : m_cells) {
        // 画面の下・左右の外から飛んでくる(はまる所から見たずれ。マスの単位)。
        const float side = (static_cast<float>(cell.col) < halfCols) ? -1.0f : 1.0f;
        const float r0 = TitleRandom01(randomState);
        const float r1 = TitleRandom01(randomState);
        cell.startOffset = Vector3(side * (18.0f + r0 * 26.0f), 22.0f + r1 * 18.0f, 0.0f);
        // 曲線の引っぱり点は、はまる所の上の方に置く(下から弧を描いて入ってくる)。
        cell.controlOffset = Vector3(cell.startOffset.x * 0.35f, -10.0f - TitleRandom01(randomState) * 10.0f, 0.0f);
        // 左から右へ順に、少しばらつかせて飛ばす。ハートは最後にまとめて入る。
        cell.delay = static_cast<float>(cell.col) * 0.022f + TitleRandom01(randomState) * 0.25f + (cell.heart ? 0.35f : 0.0f);
        cell.flight = kFlightSeconds * (0.85f + 0.3f * TitleRandom01(randomState));
        cell.arrived = false;
        cell.angle = 0.0f;
    }
}

void TitleLogo::BeginScatter(uint32_t& randomState)
{
    if (m_scattering) {
        return;
    }
    m_scattering = true;
    m_scatterTime = 0.0f;
    const float halfCols = static_cast<float>(m_columns) * 0.5f;
    for (Cell& cell : m_cells) {
        Vector3 offset;
        float scale = 1.0f;
        float alpha = 1.0f;
        GetCellPose(cell, offset, scale, alpha);
        cell.scatterPos = offset;
        // 真ん中から外へ、少し上に跳ねてから落ちる。
        const float dx = (static_cast<float>(cell.col) - halfCols) / std::max(1.0f, halfCols);
        cell.scatterVel = Vector3(dx * 10.0f + (TitleRandom01(randomState) - 0.5f) * 8.0f,
                                  -8.0f - TitleRandom01(randomState) * 10.0f, 0.0f);
        cell.spin = (TitleRandom01(randomState) - 0.5f) * 14.0f;
    }
}

void TitleLogo::GetCellPose(const Cell& cell, Vector3& offset, float& scale, float& alpha) const
{
    if (m_scattering) {
        offset = cell.scatterPos;
        scale = 1.0f;
        alpha = 1.0f - std::clamp(m_scatterTime / kScatterSeconds, 0.0f, 1.0f);
        return;
    }
    const float t = m_time - cell.delay;
    if (t <= 0.0f) {
        offset = cell.startOffset;
        scale = 0.6f;
        alpha = 0.0f;
        return;
    }
    if (t < cell.flight) {
        // 2次のベジェ曲線: 始め → 引っぱり点 → はまる所(0)。
        const float u = EaseOutCubic(t / cell.flight);
        const float a = (1.0f - u) * (1.0f - u);
        const float b = 2.0f * (1.0f - u) * u;
        offset = cell.startOffset * a + cell.controlOffset * b;
        scale = 0.6f + 0.4f * u;
        alpha = std::clamp(t / 0.15f, 0.0f, 1.0f);
        return;
    }
    // はまった後: 来た向きへ少し行き過ぎて、ばねのように揺れて止まる(減衰振動)。
    const float tau = t - cell.flight;
    Vector3 travel = Vector3(0.0f, 0.0f, 0.0f) - cell.controlOffset;
    if (travel.LengthSquared() > 0.0001f) {
        travel.Normalize();
    }
    const float decay = std::exp(-kSpringDamping * tau);
    offset = travel * (kSpringAmplitude * decay * std::sin(kSpringFrequency * tau));
    scale = 1.0f + 0.3f * decay * std::sin(kSpringFrequency * tau);
    alpha = 1.0f;
}

void TitleLogo::Update(float dt, TitleParticles& particles, uint32_t& randomState,
                       float screenWidth, float screenHeight, float centerY)
{
    float pitch = 0.0f;
    ImVec2 origin;
    GetLayout(m_columns, m_rows, screenWidth, screenHeight, centerY, pitch, origin);

    if (m_scattering) {
        m_scatterTime += dt;
        for (Cell& cell : m_cells) {
            cell.scatterVel.y += 38.0f * dt;   // 画面の下向きの重力(マスの単位)
            cell.scatterPos += cell.scatterVel * dt;
            cell.angle += cell.spin * dt;
        }
        return;
    }

    m_time += dt;
    for (Cell& cell : m_cells) {
        if (!cell.arrived && m_time - cell.delay >= cell.flight) {
            cell.arrived = true;
            // はまった所で小さな光を散らす。
            TitleParticles::Emit emit;
            emit.position = Vector3(origin.x + (static_cast<float>(cell.col) + 0.5f) * pitch,
                                    origin.y + (static_cast<float>(cell.row) + 0.5f) * pitch, 0.0f);
            emit.spreadSpeed = pitch * 7.0f;
            emit.life = 0.45f;
            emit.size = pitch * 0.12f;
            emit.gravity = pitch * 6.0f;
            emit.color = cell.heart ? IM_COL32(255, 170, 200, 255) : IM_COL32(200, 245, 255, 255);
            particles.Spawn(emit, 2, false, randomState);
        }
    }
}

void TitleLogo::Draw(ImDrawList* drawList, float screenWidth, float screenHeight, float centerY) const
{
    if (!drawList || m_cells.empty()) {
        return;
    }
    float pitch = 0.0f;
    ImVec2 origin;
    GetLayout(m_columns, m_rows, screenWidth, screenHeight, centerY, pitch, origin);

    // ロゴの後ろの空が明るくても読めるよう、上下がうすくなる暗い帯を敷く。
    {
        const float bandHalf = pitch * static_cast<float>(m_rows) * 0.5f + pitch * 3.2f;
        const float bandCenter = centerY + pitch * 1.4f;
        constexpr int kBandAlpha = 120;
        drawList->AddRectFilledMultiColor(ImVec2(0.0f, bandCenter - bandHalf), ImVec2(screenWidth, bandCenter),
            IM_COL32(8, 16, 36, 0), IM_COL32(8, 16, 36, 0), IM_COL32(8, 16, 36, kBandAlpha), IM_COL32(8, 16, 36, kBandAlpha));
        drawList->AddRectFilledMultiColor(ImVec2(0.0f, bandCenter), ImVec2(screenWidth, bandCenter + bandHalf),
            IM_COL32(8, 16, 36, kBandAlpha), IM_COL32(8, 16, 36, kBandAlpha), IM_COL32(8, 16, 36, 0), IM_COL32(8, 16, 36, 0));
    }

    // 光が走る位置(列)。走っていない時は遠くに置く。
    float shineCol = -1000.0f;
    if (!m_scattering && m_time >= kShineStart) {
        const float phase = std::fmod(m_time - kShineStart, kShinePeriod);
        if (phase < kShineSweep) {
            shineCol = -8.0f + (static_cast<float>(m_columns) + 16.0f) * (phase / kShineSweep);
        }
    }

    const ImU32 kLetterFill = IM_COL32(70, 190, 255, 255);
    const ImU32 kLetterEdge = IM_COL32(205, 245, 255, 255);
    const ImU32 kHeartFill = IM_COL32(255, 86, 128, 255);
    const ImU32 kHeartEdge = IM_COL32(255, 210, 225, 255);
    const ImU32 kWhite = IM_COL32(255, 255, 255, 255);

    // 1回目: 影(右下へずらした暗いマス。ピースの厚みに見せる)。2回目: マス本体。
    for (int pass = 0; pass < 2; ++pass) {
        for (const Cell& cell : m_cells) {
            Vector3 offset;
            float scale = 1.0f;
            float alpha = 1.0f;
            GetCellPose(cell, offset, scale, alpha);
            if (alpha <= 0.0f) {
                continue;
            }
            const ImVec2 center(origin.x + (static_cast<float>(cell.col) + 0.5f + offset.x) * pitch,
                                origin.y + (static_cast<float>(cell.row) + 0.5f + offset.y) * pitch);
            const float half = pitch * 0.43f * scale;
            if (pass == 0) {
                AddRotatedQuad(drawList, ImVec2(center.x + pitch * 0.16f, center.y + pitch * 0.2f), half, cell.angle,
                    IM_COL32(4, 10, 26, static_cast<int>(150.0f * alpha)), true);
                continue;
            }
            const float shine = std::exp(-((static_cast<float>(cell.col) - shineCol) * (static_cast<float>(cell.col) - shineCol)) / 6.0f);
            const ImU32 fill = LerpColor(cell.heart ? kHeartFill : kLetterFill, kWhite, shine * 0.75f);
            const ImU32 edge = LerpColor(cell.heart ? kHeartEdge : kLetterEdge, kWhite, shine);
            // 半透明の面(後ろの空が少し透ける)・明るい縁・上の照り返し。
            AddRotatedQuad(drawList, center, half, cell.angle, WithAlpha(fill, 0.80f * alpha), true);
            AddRotatedQuad(drawList, ImVec2(center.x, center.y - half * 0.45f), half * 0.5f, cell.angle,
                WithAlpha(kWhite, (0.16f + 0.3f * shine) * alpha), true);
            AddRotatedQuad(drawList, center, half, cell.angle, WithAlpha(edge, alpha), false, std::max(1.0f, pitch * 0.09f));
        }
    }

    // 副題: 真ん中から線が左右へ伸びてから、文字が浮かぶ。
    if (!m_scattering && m_time >= kSubtitleStart) {
        const float lineT = EaseOutCubic((m_time - kSubtitleStart) / 0.6f);
        const float textT = std::clamp((m_time - kSubtitleStart - 0.35f) / 0.5f, 0.0f, 1.0f);
        const float fontSize = std::max(16.0f, screenHeight * 0.036f);
        const float lineY = origin.y + pitch * static_cast<float>(m_rows) + pitch * 2.2f;
        const float lineHalf = pitch * static_cast<float>(m_columns) * 0.5f * lineT;
        const float cx = screenWidth * 0.5f;
        drawList->AddRectFilledMultiColor(ImVec2(cx - lineHalf, lineY - 1.0f), ImVec2(cx, lineY + 1.0f),
            IM_COL32(255, 214, 90, 0), IM_COL32(255, 214, 90, 230), IM_COL32(255, 214, 90, 230), IM_COL32(255, 214, 90, 0));
        drawList->AddRectFilledMultiColor(ImVec2(cx, lineY - 1.0f), ImVec2(cx + lineHalf, lineY + 1.0f),
            IM_COL32(255, 214, 90, 230), IM_COL32(255, 214, 90, 0), IM_COL32(255, 214, 90, 0), IM_COL32(255, 214, 90, 230));
        if (textT > 0.0f) {
            const ImVec2 size = SceneText::Measure(fontSize, kSubtitle);
            const ImVec2 pos(cx - size.x * 0.5f, lineY + fontSize * 0.35f + (1.0f - textT) * fontSize * 0.4f);
            SceneText::Draw(drawList, fontSize, pos, IM_COL32(255, 246, 220, static_cast<int>(255.0f * textT)), kSubtitle,
                static_cast<int>(160.0f * textT));
        }
    }
}
