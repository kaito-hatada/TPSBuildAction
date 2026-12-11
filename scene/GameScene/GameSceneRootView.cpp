// -----------------------------
//  根元判定の見える化(つながりを見せる)と、判定の切り替え。
//  docs/第3回審査会/根元判定_設計.md §6(表示 0・2・3・6)・§7(フリービルドだけ新しい判定)
//   0 ワイヤーフレーム＋点＋線: 建築の形を線で、点(塊)を小さな印で、つながっている点どうしを線で結ぶ。
//      色は 地面 = 灰・残る = 緑・浮く／崩れる = 赤。
//   2 探索のコマ送り: 地面からたどる様子を1歩ずつ(止める・1歩進める・続ける)。点に何歩目かの数字。
//   3 壊したら崩れる物の予告: 照準の先の建築を壊した場合に崩れる物を、壊す前に赤く点滅させる(壊さない)。
//   6 画面の隅に数字: 点の数・線の数・表を作ってたどる時間(ms)。
//  今の判定(Legacy)でも同じ表示を出す(直す前と後の比べる素材。点 = ピース、線 = どのピースから届いたか)。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/LineDrawer.h"

#include <DirectXMath.h>

using namespace GameSceneInternal;

namespace
{
const char* U8(const char8_t* text) { return reinterpret_cast<const char*>(text); }

// 表示の設定(ステージを読み直しても続ける。エディタの Play を止めて始めても消えないように)。
struct RootViewSettings
{
    bool show = false;                 // つながりを見せる
    bool useLinesInFreeBuild = true;   // フリービルドで新しい判定を使う(初めは新しい判定)
    bool stepping = false;             // コマ送り
    bool playing = true;               // コマ送りを自動で進める
    int shownStep = 0;                 // コマ送りで見せている歩数
    float stepTimer = 0.0f;
    float stepSeconds = 0.6f;          // コマ送りの1歩の秒数
    bool collapsePreview = false;      // 壊したら崩れる物の予告
    bool xray = true;                  // 壁の向こうも透かして描く
    const BuildingPieceComponent* highlight = nullptr;   // Hierarchy で選んだ建築(比べるだけで触らない)
};
RootViewSettings g_rootView;

// 毎フレーム作り直す表示のデータ(描く所が const なのでここに置く)。
BuildingManager::RootView g_rootViewData;
std::vector<std::pair<int, std::uint16_t>> g_collapsePreview;
float g_rootViewClock = 0.0f;

const Color kGroundColor(0.62f, 0.64f, 0.68f, 1.0f);
const Color kReachedColor(0.3f, 1.0f, 0.45f, 1.0f);
const Color kFloatingColor(1.0f, 0.25f, 0.2f, 1.0f);
const Color kUnvisitedColor(0.45f, 0.55f, 0.75f, 1.0f);
const Color kHighlightColor(1.0f, 0.9f, 0.2f, 1.0f);

bool IsSearchFinished()
{
    return !g_rootView.stepping || g_rootView.shownStep > g_rootViewData.maxStep;
}

// コマ送りの途中は、まだたどっていない点を薄い青、たどった点を本当の色で出す。浮く(赤)は最後まで行ってから。
Color NodeColor(const BuildingManager::RootViewNode& node)
{
    if (node.isGround) {
        return kGroundColor;
    }
    if (g_rootView.stepping) {
        if (node.step >= 0 && node.step <= g_rootView.shownStep) {
            return kReachedColor;
        }
        return IsSearchFinished() ? kFloatingColor : kUnvisitedColor;
    }
    return (node.step >= 0) ? kReachedColor : kFloatingColor;
}

const char* TypeName(BuildingType type)
{
    switch (type) {
    case BuildingType::Wall: return U8(u8"壁");
    case BuildingType::Floor: return U8(u8"床");
    case BuildingType::Stairs: return U8(u8"階段");
    default: return "?";
    }
}

bool ParseType(const std::string& name, BuildingType& out)
{
    if (name == "Wall") { out = BuildingType::Wall; return true; }
    if (name == "Floor") { out = BuildingType::Floor; return true; }
    if (name == "Stairs") { out = BuildingType::Stairs; return true; }
    return false;
}
}

bool GameScene::IsRootViewOn() const
{
    return g_rootView.show;
}

// -----------------------------
//  判定を選ぶ。全部のステージで新しい判定(2026-11-26 依頼者「ステージにも入れる」。初めは新しい判定)。
//  Hierarchy の「建築」の欄で今の判定に戻せる(前後を撮るため)。
//  高さ0の水平な線を地面にするのは、地面のあるステージ(フリービルド・プロトタイプ・自走検証の古いレイアウト)だけ。
//  雲の上のステージ(objects を使うステージ)は、ステージのピースだけが地面。
// -----------------------------
void GameScene::ApplySupportRuleForStage()
{
    const BuildingManager::SupportRule rule = g_rootView.useLinesInFreeBuild
        ? BuildingManager::SupportRule::Lines
        : BuildingManager::SupportRule::Legacy;
    if (m_buildingManager.GetSupportRule() != rule) {
        m_buildingManager.SetSupportRule(rule);
    }
    m_buildingManager.SetGroundPlaneEnabled(m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesObjectsFile);
    m_buildingManager.SetConnectivityGridSize(m_buildGridSpacing);
    m_buildingManager.SetConnectivityLevelHeight(GetPlacementLevelHeight());
}

void GameScene::UpdateRootView(float deltaSeconds)
{
    ApplySupportRuleForStage();
    // 崩れる途中(見た目だけ残っている)物を、時間が来たら消す。
    m_buildingManager.UpdatePendingCollapse(deltaSeconds);

    g_rootViewClock += std::max(0.0f, deltaSeconds);
    if (!g_rootView.show) {
        g_collapsePreview.clear();
        return;
    }
    m_buildingManager.BuildRootView(g_rootViewData);

    // コマ送り: 続けている間は stepSeconds ごとに1歩進める(最後まで行ったら止まる)。
    if (g_rootView.stepping && g_rootView.playing && g_rootView.shownStep <= g_rootViewData.maxStep) {
        g_rootView.stepTimer += std::max(0.0f, deltaSeconds);
        if (g_rootView.stepTimer >= g_rootView.stepSeconds) {
            g_rootView.stepTimer = 0.0f;
            ++g_rootView.shownStep;
        }
    }

    // 壊したら崩れる物の予告(照準の先の建築。実際には壊さない)。
    g_collapsePreview.clear();
    if (g_rootView.collapsePreview && m_gameState == GameState::Playing) {
        if (const BuildingPieceRecord* target = FindDestructiblePieceUnderCursor()) {
            g_collapsePreview = m_buildingManager.PredictCollapseIfRemoved(target->component);
            // 壊す物そのものも赤く(どれを壊すと、が分かるように)。
            const std::vector<BuildingPieceRecord>& pieces = m_buildingManager.GetPieces();
            for (std::size_t i = 0; i < pieces.size(); ++i) {
                if (pieces[i].component == target->component) {
                    g_collapsePreview.emplace_back(static_cast<int>(i), static_cast<std::uint16_t>(0xFFFFu));
                }
            }
        }
    }
}

// -----------------------------
//  3D の表示。線は全部ためて1回で描く(数百本なので毎フレーム作り直して送る)。
// -----------------------------
void GameScene::DrawRootView3D() const
{
    if (!g_rootView.show) {
        return;
    }
    const std::vector<BuildingPieceRecord>& pieces = m_buildingManager.GetPieces();
    const BuildingManager::RootView& view = g_rootViewData;

    static std::vector<VERTEX_3D> vertices;
    vertices.clear();
    const auto line = [](const Vector3& a, const Vector3& b, const Color& color) {
        VERTEX_3D v{};
        v.Diffuse = color;
        v.Position = a;
        vertices.push_back(v);
        v.Position = b;
        vertices.push_back(v);
    };
    const auto box = [&](const Vector3& center, const Vector3& half, float inset, const Color& color) {
        const auto fit = [inset](float v) { return (v < inset * 4.0f) ? v + inset : v - inset; };
        const Vector3 h(fit(half.x), fit(half.y), fit(half.z));
        Vector3 c[8];
        for (int i = 0; i < 8; ++i) {
            c[i] = center + Vector3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z);
        }
        static const int kEdges[12][2] = { { 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 }, { 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 }, { 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 } };
        for (const auto& e : kEdges) {
            line(c[e[0]], c[e[1]], color);
        }
    };
    // 点の印(小さな箱と、3本の軸)。
    const auto marker = [&](const Vector3& p, float size, const Color& color) {
        box(p, Vector3(size, size, size), 0.0f, color);
        line(p - Vector3(size * 1.8f, 0.0f, 0.0f), p + Vector3(size * 1.8f, 0.0f, 0.0f), color);
        line(p - Vector3(0.0f, size * 1.8f, 0.0f), p + Vector3(0.0f, size * 1.8f, 0.0f), color);
        line(p - Vector3(0.0f, 0.0f, size * 1.8f), p + Vector3(0.0f, 0.0f, size * 1.8f), color);
    };
    // ピースの形(壁・床はマス、階段は斜面の四角)。mask のマスだけ描く。
    const auto shape = [&](const BuildingPiecePlacement& p, std::uint16_t mask, float inset, const Color& color) {
        if (p.type == BuildingType::Wall || p.type == BuildingType::Floor) {
            std::vector<Vector3> centers;
            std::vector<Vector3> halves;
            std::vector<bool> solids;
            BuildingManager::AppendCellBoxes(p, centers, halves, solids);
            for (std::size_t i = 0; i < centers.size(); ++i) {
                if (!solids[i] || ((mask >> i) & 1u) == 0) continue;
                box(centers[i], halves[i], inset, color);
            }
            return;
        }
        if (p.type == BuildingType::Stairs) {
            const float h = std::max(1.0f, p.gridSize) * 0.5f;
            const Vector3 r = BuildingManager::GetWallRight(p.yawQuarterTurns);
            const Vector3 f = BuildingManager::GetWallForward(p.yawQuarterTurns);
            const Vector3 lowL = p.position - f * h - r * h - Vector3(0.0f, h, 0.0f);
            const Vector3 lowR = p.position - f * h + r * h - Vector3(0.0f, h, 0.0f);
            const Vector3 highL = p.position + f * h - r * h + Vector3(0.0f, h, 0.0f);
            const Vector3 highR = p.position + f * h + r * h + Vector3(0.0f, h, 0.0f);
            line(lowL, lowR, color);
            line(highL, highR, color);
            line(lowL, highL, color);
            line(lowR, highR, color);
            line(lowL, highR, color);
        }
    };

    // 今の判定の、編集で浮く塊のマス(2本目の判定)。
    std::vector<std::uint16_t> legacyFloating(pieces.size(), 0);
    for (const auto& f : view.floatingCells) {
        if (f.first >= 0 && static_cast<std::size_t>(f.first) < legacyFloating.size()) legacyFloating[static_cast<std::size_t>(f.first)] |= f.second;
    }

    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float markerSize = std::max(2.0f, gridSize * 0.04f);
    for (const BuildingManager::RootViewNode& node : view.nodes) {
        if (node.pieceIndex < 0 || static_cast<std::size_t>(node.pieceIndex) >= pieces.size()) continue;
        const BuildingPieceRecord& r = pieces[static_cast<std::size_t>(node.pieceIndex)];
        if (r.placement.isMarker || r.placement.isRespawnZone) continue;
        const Color color = NodeColor(node);
        const std::uint16_t legacyMask = legacyFloating[static_cast<std::size_t>(node.pieceIndex)];
        shape(r.placement, static_cast<std::uint16_t>(node.cellMask & ~legacyMask), 1.5f, color);
        if (legacyMask != 0) {
            shape(r.placement, legacyMask, 1.5f, kFloatingColor);
        }
        if (r.component == g_rootView.highlight) {
            shape(r.placement, 0xFFFFu, 4.0f, kHighlightColor);
            shape(r.placement, 0xFFFFu, 6.0f, kHighlightColor);
        }
        marker(node.position, markerSize, color);
        // 地面(高さ0)に乗っている点は、地面までの短い線(新しい判定の1歩目)。
        if (view.rule == BuildingManager::SupportRule::Lines && node.step == 1 && node.parent < 0 && !node.isGround) {
            line(node.position, Vector3(node.position.x, 0.0f, node.position.z), kGroundColor);
        }
    }
    // つながりの線。
    for (const auto& e : view.edges) {
        if (e.first < 0 || e.second < 0 || static_cast<std::size_t>(e.first) >= view.nodes.size() || static_cast<std::size_t>(e.second) >= view.nodes.size()) continue;
        const BuildingManager::RootViewNode& a = view.nodes[static_cast<std::size_t>(e.first)];
        const BuildingManager::RootViewNode& b = view.nodes[static_cast<std::size_t>(e.second)];
        Color color = kReachedColor;
        if (a.isGround && b.isGround) {
            color = kGroundColor;
        }
        else {
            const Color ca = NodeColor(a);
            const Color cb = NodeColor(b);
            // どちらかが浮く・まだたどっていない時はその色、どちらかが地面ならもう一方の色。
            if (a.isGround) color = cb;
            else if (b.isGround) color = ca;
            else if (ca.x == kFloatingColor.x && ca.y == kFloatingColor.y) color = ca;
            else if (cb.x == kFloatingColor.x && cb.y == kFloatingColor.y) color = cb;
            else if (ca.z == kUnvisitedColor.z && ca.x == kUnvisitedColor.x) color = ca;
            else color = cb;
        }
        line(a.position, b.position, color);
    }
    // 壊したら崩れる物の予告(赤の点滅)。
    if (!g_collapsePreview.empty() && std::fmod(g_rootViewClock, 0.5f) < 0.3f) {
        for (const auto& c : g_collapsePreview) {
            if (c.first < 0 || static_cast<std::size_t>(c.first) >= pieces.size()) continue;
            const BuildingPiecePlacement& p = pieces[static_cast<std::size_t>(c.first)].placement;
            shape(p, c.second, 3.0f, kFloatingColor);
            shape(p, c.second, 5.0f, kFloatingColor);
        }
    }

    if (vertices.size() < 2) {
        return;
    }
    SetLineWidth(1.0f);
    if (g_rootView.xray) {
        Renderer::SetDepthEnable(false);
    }
    LineDrawerDrawBatch(vertices.data(), static_cast<unsigned int>(vertices.size()), 0);
    if (g_rootView.xray) {
        Renderer::SetDepthEnable(true);
    }
}

// -----------------------------
//  画面の数字: 点の何歩目か・隅の数字(点・線の数・時間)・色の意味・コマ送りの今の歩。
// -----------------------------
void GameScene::DrawRootViewOverlay()
{
    if (!g_rootView.show) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);
    if (vpW <= 1.0f || vpH <= 1.0f) {
        return;
    }
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    ImFont* font = ImGui::GetFont();
    const float hud = ImGuiSystem::GetHudScale();
    const float fontPx = std::round(16.0f * hud);
    const auto toImColor = [](const Color& c, int alpha = 255) {
        return IM_COL32(static_cast<int>(c.x * 255.0f), static_cast<int>(c.y * 255.0f), static_cast<int>(c.z * 255.0f), alpha);
    };
    const BuildingManager::RootView& data = g_rootViewData;

    // 点の数字(何歩目か)。地面は「地」、浮くは「×」。
    using namespace DirectX;
    const XMMATRIX viewM = view;
    const XMMATRIX projM = projection;
    const XMMATRIX vp = XMMatrixMultiply(viewM, projM);
    for (const BuildingManager::RootViewNode& node : data.nodes) {
        if (node.pieceIndex < 0) continue;
        if (!node.isGround && g_rootView.stepping && !(node.step >= 0 && node.step <= g_rootView.shownStep) && !IsSearchFinished()) {
            continue;   // まだたどっていない点は数字を出さない
        }
        const XMVECTOR w = XMVectorSet(node.position.x, node.position.y, node.position.z, 1.0f);
        if (XMVectorGetW(XMVector4Transform(w, vp)) <= 0.05f) continue;
        const XMVECTOR p = XMVector3Project(w, 0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projM, viewM, XMMatrixIdentity());
        const float sx = vpX + XMVectorGetX(p);
        const float sy = vpY + XMVectorGetY(p);
        if (sx < vpX || sy < vpY || sx > vpX + vpW || sy > vpY + vpH) continue;
        char text[16];
        if (node.isGround) std::snprintf(text, sizeof(text), "%s", U8(u8"地"));
        else if (node.step < 0) std::snprintf(text, sizeof(text), "%s", U8(u8"×"));
        else std::snprintf(text, sizeof(text), "%d", node.step);
        const ImVec2 size = font->CalcTextSizeA(fontPx, 1000.0f, 0.0f, text);
        const ImVec2 at(sx + fontPx * 0.4f, sy - size.y - fontPx * 0.2f);
        drawList->AddRectFilled(ImVec2(at.x - 3.0f, at.y - 1.0f), ImVec2(at.x + size.x + 3.0f, at.y + size.y + 1.0f), IM_COL32(16, 22, 38, 200), 3.0f);
        drawList->AddText(font, fontPx, at, toImColor(NodeColor(node)), text);
    }

    // 隅の数字と色の意味(左の真ん中より少し下。左上はハートとやることリストのため)。
    const float x = vpX + 24.0f * hud;
    float y = vpY + vpH * 0.5f;
    const float lineH = fontPx * 1.45f;
    std::vector<std::pair<std::string, Color>> rows;
    const bool lines = data.rule == BuildingManager::SupportRule::Lines;
    rows.emplace_back(lines ? U8(u8"線でつながる判定") : U8(u8"前の判定（箱の重なり）"), Color(1.0f, 1.0f, 1.0f, 1.0f));
    char buffer[160];
    std::snprintf(buffer, sizeof(buffer), U8(u8"建築 %d 個　かたまり %d 個"), static_cast<int>(data.pieceCount), static_cast<int>(data.nodes.size()));
    rows.emplace_back(buffer, Color(1.0f, 1.0f, 1.0f, 1.0f));
    if (lines) std::snprintf(buffer, sizeof(buffer), U8(u8"線 %d 本"), static_cast<int>(data.lineCount));
    else std::snprintf(buffer, sizeof(buffer), U8(u8"比べた組 %d 回"), static_cast<int>(data.comparisonCount));
    rows.emplace_back(buffer, Color(1.0f, 1.0f, 1.0f, 1.0f));
    std::snprintf(buffer, sizeof(buffer), U8(u8"調べた時間 %.3f ms"), data.milliseconds);
    rows.emplace_back(buffer, Color(1.0f, 1.0f, 1.0f, 1.0f));
    if (g_rootView.stepping) {
        if (IsSearchFinished()) std::snprintf(buffer, sizeof(buffer), U8(u8"コマ送り: 最後まで（地面から %d 番目まで）"), data.maxStep);
        else std::snprintf(buffer, sizeof(buffer), U8(u8"コマ送り: 地面から %d 番目まで / %d"), g_rootView.shownStep, data.maxStep);
        rows.emplace_back(buffer, kHighlightColor);
    }
    rows.emplace_back(U8(u8"灰　地面"), kGroundColor);
    rows.emplace_back(U8(u8"緑　地面までつながっている（数字 = 地面から何番目の建築か）"), kReachedColor);
    rows.emplace_back(U8(u8"赤　地面までつながっていない（浮く・崩れる）"), kFloatingColor);
    if (g_rootView.stepping) rows.emplace_back(U8(u8"青　まだ調べていない"), kUnvisitedColor);
    if (!g_collapsePreview.empty()) {
        std::snprintf(buffer, sizeof(buffer), U8(u8"カーソルの先を壊すと %d 個が崩れる"), static_cast<int>(g_collapsePreview.size()) - 1);
        rows.emplace_back(buffer, kFloatingColor);
    }
    float width = 0.0f;
    for (const auto& row : rows) width = std::max(width, font->CalcTextSizeA(fontPx, 10000.0f, 0.0f, row.first.c_str()).x);
    drawList->AddRectFilled(ImVec2(x - 8.0f, y - 6.0f), ImVec2(x + width + 12.0f, y + lineH * static_cast<float>(rows.size()) + 2.0f), IM_COL32(16, 22, 38, 210), 6.0f);
    for (const auto& row : rows) {
        drawList->AddText(font, fontPx, ImVec2(x, y), toImColor(row.second), row.first.c_str());
        y += lineH;
    }
}

// -----------------------------
//  建築の調整(2026-11-18 依頼者「建築関連はここにまとめる」。2026-12-03 から Hierarchy の「建築」を選んで
//  Inspector に出す。Hierarchy は幅が狭くて調整しにくかったため)。見出し(たためる)で 判定 / 置き方 / 見せる物 /
//  置いた建築 に分ける。
// -----------------------------
void GameScene::DrawBuildingInspector()
{
    ImGui::PushID("BuildingSection");

    // ---- 判定: 根元判定の切り替え(全部のステージ。2026-11-26 から。前後を撮るため)と崩れる間隔 ----
    if (ImGui::CollapsingHeader(U8(u8"判定"), ImGuiTreeNodeFlags_DefaultOpen)) {
        int rule = g_rootView.useLinesInFreeBuild ? 0 : 1;
        ImGui::TextUnformatted(U8(u8"根元判定"));
        ImGui::SameLine();
        bool changed = ImGui::RadioButton(U8(u8"線でつながる判定"), &rule, 0);
        ImGui::SetItemTooltip("%s", U8(u8"線の表で判定する（同じ線を持てばつながる・地面から幅優先探索）。docs/第3回審査会/根元判定_設計.md"));
        ImGui::SameLine();
        changed |= ImGui::RadioButton(U8(u8"前の判定"), &rule, 1);
        ImGui::SetItemTooltip("%s", U8(u8"前からの判定（箱の重なりと決め打ちの幅）。直す前と後を比べる用"));
        if (changed) {
            g_rootView.useLinesInFreeBuild = (rule == 0);
            ApplySupportRuleForStage();
        }
        if (m_buildingManager.GetSupportRule() == BuildingManager::SupportRule::Lines) {
            float seconds = m_buildingManager.GetCollapseStepSeconds();
            if (ImGui::SliderFloat(U8(u8"崩れる時間差（秒）"), &seconds, 0.0f, 1.0f, "%.2f")) {
                m_buildingManager.SetCollapseStepSeconds(seconds);
            }
            ImGui::SetItemTooltip("%s", U8(u8"根元を壊した時、壊れた所から近い順に1つごとにこの秒数ずつ遅れて消える（保存しない）"));
        }
    }
    // ---- 置き方(2026-11-24。docs/第3回審査会/建築の設置_設計.md。フリービルド・チュートリアル・ステージ1(12/07 から)) ----
    if ((IsFreeBuildStage() || UsesStagePlacementRule()) && ImGui::CollapsingHeader(U8(u8"建築の置き場所の決め方"),ImGuiTreeNodeFlags_DefaultOpen)) {
        // 3つの選択肢は縦に並べる(横に並べると Inspector の幅で右端が切れる)。
        // 名前は 2026-12-11 依頼者(審査会で見せるため、何で決まるかが分かる名前に)。並びは見せる物を上に。
        int placeRule = GetPlacementRule();
        bool placeChanged = ImGui::RadioButton(U8(u8"カーソルとカメラの向きで決める"), &placeRule, 2);
        ImGui::SetItemTooltip("%s", U8(u8"カーソルから出る線だけで決める。置くマス = カーソルが指しているマス、高さ = 立っている高さ(立っている階段の続きなら1段上。壁はカーソルの線が辺の面を通る高さ)、壁を立てる辺・階段の登る向き = カメラの向き(4方向)。壁は今いるマスの前の線(左右はカーソルのマス)"));
        if (placeChanged) {
            SetPlacementRule(placeRule);
            m_aimLastValid = false;
        }
        if (GetPlacementRule() == 2) {
            ImGui::Indent();
            bool aimDebug = IsAimDebugVisible();
            if (ImGui::Checkbox(U8(u8"置き場所を見せる"), &aimDebug)) {
                SetAimDebugVisible(aimDebug);
            }
            ImGui::SetItemTooltip("%s", U8(u8"黄 = 置くマス(カーソルからそのマスへ点線)。水色 = 壁を立てる辺。右上の表 = 置くマス・高さ・登る向き・壁を立てる辺と、どの決まりで決まったか・結果。SceneView だけ、カメラからのカーソルの線(赤)も出す"));
            ImGui::Unindent();
        }
        if (ImGui::RadioButton(U8(u8"足場と表で決める（試し）"), &placeRule, 0)) {
            SetPlacementRule(placeRule);
            m_aimLastValid = false;
        }
        ImGui::SetItemTooltip("%s", U8(u8"足場 → 画面の照準で狙う点(1マスで止める) → マス → 当たった物と種類の表。今いるマスの階段は真ん中より手前で上・奥で下"));
        // 上端の幅は表で決める時だけ効く(カーソルとカメラの向きで決める時は表を使わない)。
        if (GetPlacementRule() == 0) {
            ImGui::Indent();
            float band = GetPlacementTopBand();
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::SliderFloat(U8(u8"階段の上端とみなす幅"), &band, 0.05f, 0.45f, "%.2f")) {
                SetPlacementTopBand(band);
            }
            ImGui::SetItemTooltip("%s", U8(u8"階段の斜面・壁の「上端あたり」の幅(高さに対する割合。初め 0.17 = 1/6)。斜面の上端あたりを狙うと床は先のマス、壁の上端あたりを狙うと階段は壁の上。階段の上端あたりに立つと壁は上端の上"));
            ImGui::Unindent();
        }
        if (ImGui::RadioButton(U8(u8"目の前1マス（初期）"), &placeRule, 1)) {
            SetPlacementRule(placeRule);
            m_aimLastValid = false;
        }
        ImGui::SetItemTooltip("%s", U8(u8"前からの置き方(今いるマスの前の辺・1マス以内。種類ごとの別々の決め方)。比べる用"));
    }

    // ---- 見せる物: つながり(根元判定)と、建築ごとの当たり判定 ----
    if (ImGui::CollapsingHeader(U8(u8"見せる物"), ImGuiTreeNodeFlags_DefaultOpen)) {
    ImGui::Checkbox(U8(u8"つながりを見せる"), &g_rootView.show);
    ImGui::SetItemTooltip("%s", U8(u8"建築の形・かたまり・つながりの線を出す。灰 = 地面、緑 = 地面までつながっている、赤 = 地面までつながっていない（浮く）。数字は地面から何番目の建築か"));
    if (g_rootView.show) {
        ImGui::Indent();
        if (ImGui::Checkbox(U8(u8"コマ送り"), &g_rootView.stepping)) {
            g_rootView.shownStep = 0;
            g_rootView.stepTimer = 0.0f;
            g_rootView.playing = false;
        }
        ImGui::SetItemTooltip("%s", U8(u8"地面から順に調べる様子を1つずつ見せる"));
        if (g_rootView.stepping) {
            if (ImGui::SmallButton(U8(u8"止める"))) g_rootView.playing = false;
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"1つ進める"))) { g_rootView.playing = false; ++g_rootView.shownStep; }
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"続ける"))) g_rootView.playing = true;
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"最初から"))) { g_rootView.shownStep = 0; g_rootView.stepTimer = 0.0f; }
            ImGui::SliderFloat(U8(u8"1つ進める秒数"), &g_rootView.stepSeconds, 0.1f, 2.0f, "%.1f");
            g_rootView.stepSeconds = std::clamp(g_rootView.stepSeconds, 0.1f, 2.0f);
        }
        ImGui::Checkbox(U8(u8"壊したら崩れる物の予告"), &g_rootView.collapsePreview);
        ImGui::SetItemTooltip("%s", U8(u8"カーソルの先の建築を壊した場合に崩れる物を、赤く点滅させる（実際には壊さない）"));
        ImGui::Checkbox(U8(u8"透かして描く"), &g_rootView.xray);
        ImGui::Unindent();
    }

    // 建築ごとの当たり判定(前は Inspector の Player > Collision。設定ファイルには保存しない)。
    ImGui::Checkbox(U8(u8"建築の当たり判定（ワイヤー）"), &m_showBuildingCollisionWire);
    ImGui::SetItemTooltip("%s", U8(u8"建築ごとの当たり判定を線で出す（判定のコードが使っている形そのまま）。"
        u8"赤/橙 = 壁のマス、青/水色 = 床のマス、紫/桃 = 階段の斜面、暗い紫 = 階段の天井の判定、緑 = 編集で開けたマス"));
    if (m_showBuildingCollisionWire) {
        ImGui::Indent();
        ImGui::Checkbox(U8(u8"壁の向こうも透かす"), &m_buildingCollisionWireXray);
        ImGui::SliderInt(U8(u8"描く範囲（マス）"), &m_buildingCollisionWireRange, 0, 20);
        ImGui::SetItemTooltip("%s", U8(u8"キャラから何マス以内のピースを描くか。0 = 全部（ピースが多いと重くなる）"));
        ImGui::Unindent();
    }
    }

    // 置いた建築(プレイヤーの物)の一覧。選ぶと黄色く目立たせる(もう一度選ぶと外す)。
    const std::vector<BuildingPieceRecord>& pieces = m_buildingManager.GetPieces();
    BuildingManager::RootView view;
    m_buildingManager.BuildRootView(view);
    int count = 0;
    for (const BuildingPieceRecord& r : pieces) {
        if (!r.placement.isFixedGeometry && !r.placement.isMarker && !r.placement.isRespawnZone) ++count;
    }
    char header[96];
    std::snprintf(header, sizeof(header), U8(u8"置いた建築（%d）###placedBuild"), count);
    if (ImGui::CollapsingHeader(header, ImGuiTreeNodeFlags_DefaultOpen)) {
        if (count == 0) {
            ImGui::TextDisabled("%s", U8(u8"（まだ何も建てていない）"));
        }
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const BuildingPieceRecord& r = pieces[i];
            if (r.placement.isFixedGeometry || r.placement.isMarker || r.placement.isRespawnZone) continue;
            int clumps = 0;
            int bestStep = -1;
            bool floating = false;
            for (const BuildingManager::RootViewNode& node : view.nodes) {
                if (node.pieceIndex != static_cast<int>(i)) continue;
                ++clumps;
                if (node.step < 0) floating = true;
                else bestStep = (bestStep < 0) ? node.step : std::min(bestStep, node.step);
            }
            for (const auto& f : view.floatingCells) {
                if (f.first == static_cast<int>(i)) floating = true;
            }
            const BuildingGridCoord& g = r.placement.gridCoord;
            char label[160];
            if (floating) {
                std::snprintf(label, sizeof(label), U8(u8"%s (%d,%d,%d) 向き%d　かたまり %d　浮く##p%zu"),
                    TypeName(r.placement.type), g.x, g.y, g.z, r.placement.yawQuarterTurns, clumps, i);
            }
            else {
                std::snprintf(label, sizeof(label), U8(u8"%s (%d,%d,%d) 向き%d　かたまり %d　地面から %d 番目##p%zu"),
                    TypeName(r.placement.type), g.x, g.y, g.z, r.placement.yawQuarterTurns, clumps, bestStep, i);
            }
            const Color color = floating ? kFloatingColor : kReachedColor;
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(color.x, color.y, color.z, 1.0f));
            const bool selected = (r.component == g_rootView.highlight);
            if (ImGui::Selectable(label, selected)) {
                g_rootView.highlight = selected ? nullptr : r.component;
                g_rootView.show = true;   // 選んだ物が見えるように
            }
            ImGui::PopStyleColor();
        }
    }
    ImGui::PopID();
}

// 審査会パネル(F2)の行。
void GameScene::DrawRootViewPresentationRows()
{
    ImGui::Checkbox(U8(u8"つながりを見せる"), &g_rootView.show);
    if (g_rootView.show) {
        ImGui::SameLine();
        ImGui::Checkbox(U8(u8"崩れる物の予告"), &g_rootView.collapsePreview);
        if (ImGui::Checkbox(U8(u8"コマ送り"), &g_rootView.stepping)) {
            g_rootView.shownStep = 0;
            g_rootView.playing = false;
        }
        if (g_rootView.stepping) {
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"1つ進める"))) { g_rootView.playing = false; ++g_rootView.shownStep; }
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"続ける"))) g_rootView.playing = true;
            ImGui::SameLine();
            if (ImGui::SmallButton(U8(u8"最初から"))) { g_rootView.shownStep = 0; g_rootView.stepTimer = 0.0f; }
        }
    }
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本のコマンド(根元判定。台本の仕組みと同じく Debug/Develop だけ)。
//   ROOT_RULE lines|legacy                        … フリービルドの判定を選ぶ
//   ROOT_VIEW on|off                              … つながりを見せる
//   ROOT_STEP on|off|next|play|pause|reset        … コマ送り
//   ROOT_PREVIEW on|off                           … 壊したら崩れる物の予告
//   ROOT_DESTROY type gx gy gz yaw                … その建築を壊す(崩れるまで行う。X と同じ流れ)
//   ASSERT_CAN_PLACE type gx gy gz yaw 0|1        … そこに置けるか(根元の判定だけ)
//   ASSERT_ROOTED type gx gy gz yaw 0|1           … その建築の全部の塊が地面に届いているか
//   ASSERT_ROOT_STEP type gx gy gz yaw N          … その建築が地面から何歩目か(塊のうち一番近い物)
//   ASSERT_SHAPE_FLOATING type gx gy gz yaw <形> 0|1 … その形に編集したら、自分か周りが浮くか(形は変えない)
//   ASSERT_COLLAPSE_PREVIEW type gx gy gz yaw N   … その建築を壊したら崩れる建築の数
//   ASSERT_PENDING_COLLAPSE N                     … 崩れる途中(見た目だけ残っている)物の数
//   WAIT_COLLAPSE                                 … 崩れる途中の物が無くなるまで待つ
//  type は Wall|Floor|Stairs、yaw は 0〜3。
// -----------------------------
bool GameScene::ExecuteDebugScriptRootCommand(const std::string& command, std::istringstream& args)
{
    if (command.rfind("ROOT_", 0) != 0 && command != "ASSERT_CAN_PLACE" && command != "ASSERT_ROOTED"
        && command != "ASSERT_ROOT_STEP" && command != "ASSERT_SHAPE_FLOATING" && command != "ASSERT_COLLAPSE_PREVIEW"
        && command != "ASSERT_PENDING_COLLAPSE" && command != "WAIT_COLLAPSE") {
        return false;
    }
    const auto fail = [this](const std::string& text) {
        m_debugScriptStatus = text;
        m_debugScriptActive = false;
    };
    const auto ok = [this, &command]() { m_debugScriptStatus = command + ": OK"; };
    // type gx gy gz yaw を読んで、その建築の番号を探す(無ければ -1)。
    const auto readPiece = [&](BuildingType& type, BuildingGridCoord& grid, int& yaw) -> bool {
        std::string typeName;
        if (!(args >> typeName >> grid.x >> grid.y >> grid.z >> yaw) || !ParseType(typeName, type)) {
            return false;
        }
        yaw = (yaw % 4 + 4) % 4;
        return true;
    };
    const auto findPiece = [this](BuildingType type, const BuildingGridCoord& grid, int yaw) -> int {
        const std::vector<BuildingPieceRecord>& pieces = m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            const BuildingPiecePlacement& p = pieces[i].placement;
            if (p.type == type && p.gridCoord == grid && (p.yawQuarterTurns % 4 + 4) % 4 == yaw
                && pieces[i].gameObject && !pieces[i].gameObject->IsDestroyRequested()) {
                return static_cast<int>(i);
            }
        }
        return -1;
    };

    if (command == "ROOT_RULE") {
        std::string value;
        args >> value;
        g_rootView.useLinesInFreeBuild = (value != "legacy");
        ApplySupportRuleForStage();
        ok();
        return true;
    }
    if (command == "ROOT_VIEW" || command == "ROOT_PREVIEW") {
        std::string value;
        args >> value;
        (command == "ROOT_VIEW" ? g_rootView.show : g_rootView.collapsePreview) = (value == "on" || value == "1");
        UpdateRootView(0.0f);
        ok();
        return true;
    }
    if (command == "ROOT_STEP") {
        std::string value;
        args >> value;
        if (value == "on") { g_rootView.stepping = true; g_rootView.shownStep = 0; g_rootView.playing = false; }
        else if (value == "off") g_rootView.stepping = false;
        else if (value == "next") { g_rootView.playing = false; ++g_rootView.shownStep; }
        else if (value == "play") g_rootView.playing = true;
        else if (value == "pause") g_rootView.playing = false;
        else if (value == "reset") { g_rootView.shownStep = 0; g_rootView.stepTimer = 0.0f; }
        else { fail("ROOT_STEP: bad value " + value); return true; }
        ok();
        return true;
    }
    if (command == "ASSERT_PENDING_COLLAPSE") {
        int want = 0;
        args >> want;
        const int got = static_cast<int>(m_buildingManager.GetPendingCollapseCount());
        if (got != want) fail("ASSERT_PENDING_COLLAPSE: want " + std::to_string(want) + " got " + std::to_string(got));
        else ok();
        return true;
    }
    if (command == "WAIT_COLLAPSE") {
        if (m_buildingManager.GetPendingCollapseCount() > 0) {
            --m_debugScriptIndex;
            m_debugScriptYield = true;   // 次のフレームでもう一度
            return true;
        }
        ok();
        return true;
    }

    BuildingType type = BuildingType::Wall;
    BuildingGridCoord grid;
    int yaw = 0;
    if (!readPiece(type, grid, yaw)) {
        fail(command + ": bad args");
        return true;
    }

    if (command == "ASSERT_CAN_PLACE") {
        int want = 0;
        args >> want;
        BuildingPiecePlacement placement;
        if (type == BuildingType::Wall) {
            placement.type = type;
            placement.gridCoord = grid;
            placement.gridSize = std::max(1.0f, m_buildGridSpacing);
            placement.yawQuarterTurns = yaw;
            placement.size = m_wallSize;
            placement.levelHeight = GetPlacementLevelHeight();
            placement.wallThickness = m_wallThickness;
            placement.position = GridCoordToWallWorldPosition(grid, yaw);
        }
        else {
            placement = CreateFloorOrStairsPlacementAtGrid(type, grid, yaw);
            placement.isFixedGeometry = false;
        }
        const bool got = m_buildingManager.IsGroundOrSupportReachable(placement);
        if (got != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (got ? "1" : "0"));
        else ok();
        return true;
    }

    const int index = findPiece(type, grid, yaw);
    if (index < 0) {
        fail(command + ": no piece");
        return true;
    }
    const BuildingPieceRecord& record = m_buildingManager.GetPieces()[static_cast<std::size_t>(index)];

    if (command == "ROOT_DESTROY") {
        BuildingPieceComponent* component = record.component;
        if (m_editTargetWallComponent == component) {
            m_editTargetWallComponent = nullptr;
        }
        m_buildingManager.RemovePiece(component);
        m_buildingManager.CollapseUnsupportedPieces();
        ok();
        return true;
    }
    if (command == "ASSERT_ROOTED") {
        int want = 0;
        args >> want;
        const bool got = m_buildingManager.IsPieceRooted(static_cast<std::size_t>(index));
        if (got != (want != 0)) fail(command + ": want " + std::to_string(want) + " got " + (got ? "1" : "0"));
        else ok();
        return true;
    }
    if (command == "ASSERT_ROOT_STEP") {
        int want = 0;
        args >> want;
        BuildingManager::RootView view;
        m_buildingManager.BuildRootView(view);
        int got = -1;
        for (const BuildingManager::RootViewNode& node : view.nodes) {
            if (node.pieceIndex == index && node.step >= 0) got = (got < 0) ? node.step : std::min(got, node.step);
        }
        if (got != want) fail(command + ": want " + std::to_string(want) + " got " + std::to_string(got));
        else ok();
        return true;
    }
    if (command == "ASSERT_SHAPE_FLOATING") {
        std::string shape;
        int want = 0;
        args >> shape >> want;
        if (type == BuildingType::Stairs) {
            fail(command + ": stairs can't be edited");
            return true;
        }
        std::uint16_t mask = 0;
        const EditPatterns::Kind kind = (type == BuildingType::Floor) ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall;
        if (!EditPatterns::Catalog::ParseShape(kind, shape, mask)) {
            fail(command + ": bad shape " + shape);
            return true;
        }
        BuildingPiecePlacement placement = record.placement;
        for (std::size_t i = 0; i < placement.wallCells.size(); ++i) placement.wallCells[i] = ((mask >> i) & 1u) == 0;
        for (std::size_t i = 0; i < placement.floorCells.size(); ++i) placement.floorCells[i] = ((mask >> i) & 1u) == 0;
        std::array<bool, 9> floating{};
        std::vector<BuildingManager::FloatingPiece> neighbors;
        const bool self = m_buildingManager.FindFloatingEditCells(record.component, placement, floating);
        const bool around = m_buildingManager.FindNeighborsFloatingAfterEdit(record.component, placement, neighbors);
        const bool got = self || around;
        if (got != (want != 0)) {
            fail(command + ": " + shape + " want " + std::to_string(want) + " got " + (got ? "1" : "0")
                + " (self " + (self ? "1" : "0") + " around " + std::to_string(neighbors.size()) + ")");
        }
        else ok();
        return true;
    }
    if (command == "ASSERT_COLLAPSE_PREVIEW") {
        int want = 0;
        args >> want;
        const auto predicted = m_buildingManager.PredictCollapseIfRemoved(record.component);
        std::vector<int> distinct;
        for (const auto& p : predicted) {
            if (std::find(distinct.begin(), distinct.end(), p.first) == distinct.end()) distinct.push_back(p.first);
        }
        const int got = static_cast<int>(distinct.size());
        if (got != want) fail(command + ": want " + std::to_string(want) + " got " + std::to_string(got));
        else ok();
        return true;
    }
    fail("unknown root command " + command);
    return true;
}
#endif // GAME_ENABLE_DEBUG_UI
