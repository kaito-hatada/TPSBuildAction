// -----------------------------
//  描画の入口と、ゲーム内 UI(HUD・ポーズ/設定画面・建築バー・ゴール矢印)。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/LineDrawer.h"
#include "system/FrameProfiler.h"

using namespace GameSceneInternal;

// -----------------------------
//  本編用Sceneの描画入口。
// -----------------------------
// -----------------------------
//  ShadowMapの影パスを1回実行する。カメラの行列を送る前(OnDrawの先頭)に呼ぶこと。
//  StageEditer(SceneView/GameView)も同じフレームでこのシャドウマップを共用する。
// -----------------------------
void GameScene::RenderShadowPass()
{
    if (!m_playerObject) {
        return;
    }
    FrameProfiler::CpuScope cpuScope(FrameProfiler::Cpu::DrawShadow);
    FrameProfiler::GpuScope gpuScope(FrameProfiler::Gpu::Shadow);

    const auto& shadow = ShadowMap::GetSettings();
    Vector3 focus = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    focus += forward * (shadow.halfExtent * 0.4f);

    if (!ShadowMap::BeginPass(focus)) {
        return;
    }
    DrawShadowCasters(0);
    ShadowMap::EndPass();
}

void GameScene::OnDraw(uint64_t deltatime)
{
    // 影のパスはカメラの行列を送る前に呼ぶ(以降のCameraManager::Draw/RenderWorldIntoが
    // 通常のView/Projectionを送り直すため、戻す処理は不要)。
    RenderShadowPass();

    // StageEditer(SceneView/GameView 同時表示エディタ)モードでは、通常のフルスクリーン
    // world 描画・ゲームUIは行わず、m_editor が2つのRenderTargetへ描き分けて ImGui パネルへ出す。
    if (m_isStageEditorEditor && m_editor) {
        {
            // エディタは SceneView と GameView の2回、世界を描く(中の物・透ける物・空は、それぞれの部分にも入る)。
            FrameProfiler::CpuScope cpuScope(FrameProfiler::Cpu::DrawEditor);
            FrameProfiler::GpuScope gpuScope(FrameProfiler::Gpu::Editor);
            m_editor->Draw(deltatime);
        }
#if GAME_ENABLE_GAME_UI
        // Play 中は GameView パネル上に本編の HUD(タイマー/照準/操作案内/Clear・GameOver)を重ねる。
        // 描画基準は StageEditorController::DrawGameViewPanel が SetGameUiViewport 済み。
        if (m_editor->IsPlaying()) {
            FrameProfiler::CpuScope uiScope(FrameProfiler::Cpu::DrawGameUi);
            DrawGameUI();
        }
        // ステージを開いた時のフェードイン(エディタの画面全体に掛ける)。
        DrawScreenFade();
#endif
#if GAME_ENABLE_DEBUG_UI
        // ステージエディタでも自作アニメーションの編集ウィンドウを出す(9/24 依頼者指定)。
        // HUD に隠れないよう HUD の後に描く。停止中・一時停止中はキャラの更新が止まっているので、
        // プレビューの姿勢だけ計算し直させる。
        if (m_playerAnimationComponent) {
            const bool frozen = !m_editor->IsPlaying() || m_editor->IsEditorFrozenByPause();
            m_playerAnimationComponent->DrawAnimationEditorWindow(true, frozen);
        }
#endif
        // 審査会パネル(F2)。エディタの Play 中も出せる(2026-12-01 依頼者「エディタにも全部の機能を」)。
        DrawPresentationPanel();
        return;
    }

    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();
    // 空は世界より先に描く(深度を書かないので、この後に描く物が必ず手前に出る)。
    {
        FrameProfiler::CpuScope cpuScope(FrameProfiler::Cpu::DrawSky);
        FrameProfiler::GpuScope gpuScope(FrameProfiler::Gpu::Sky);
        SkyRenderer::Draw(CameraManager::GetViewMatrix(), CameraManager::GetProjectionMatrix());
    }
    DrawPlayerCollisionGizmos();
    (void)deltatime;

#if GAME_ENABLE_GAME_UI
    FrameProfiler::BeginCpu(FrameProfiler::Cpu::DrawGameUi);
    DrawGameUI();
    FrameProfiler::EndCpu(FrameProfiler::Cpu::DrawGameUi);
    // フェードは HUD・クリア画面より上に重ねる。
    DrawScreenFade();
#endif
    // 審査会パネル(F2。審査会モードの時だけ)。
    DrawPresentationPanel();
}

// -----------------------------
//  GameObject を全部描いた後。半透明(ガラス)の壁をまとめて最後に描く。
//  StageEditer は StageEditorController::RenderWorldInto で同じ物を呼ぶ。
// -----------------------------
void GameScene::OnDrawAfterGameObjects(uint64_t deltatime)
{
    (void)deltatime;
    FrameProfiler::CpuScope cpuScope(FrameProfiler::Cpu::DrawAfterObjects);
    FrameProfiler::GpuScope gpuScope(FrameProfiler::Gpu::AfterObjects);
    BuildingPieceComponent::DrawDeferredGlass();
    // 目印の光の柱(半透明)も最後にまとめて描く。
    StageMarkerRenderComponent::DrawDeferredBeams();
    // ゴールの方向を指す足元の矢印(半透明)。
    GuideGroundArrowRenderComponent::DrawDeferredArrows();
    // 落下地点の丸い影(課題用・一時的)。
    DrawDropShadow();
    // 建築のプレビュー(薄い面と縁。後ろの物が透けて見える)。
    BuildingPieceComponent::DrawDeferredPreviews();
    // 審査会で見せる当たり判定。キャラを描いた後に重ねる(先に描くと奥行きでキャラが隠れる)。
    DrawCollisionView3D();
    // 建築ごとの当たり判定の線。壁・床より先に描くと上から塗られて消えるので、全部描いた後に描く。
    DrawBuildingCollisionWire();
    // 根元判定のつながり(点・線・形)。
    DrawRootView3D();
    // 照準で選ぶ置き方の線と点(Hierarchy「建築」の欄)。
    DrawAimDebug3D();
}

// -----------------------------
//  当たり判定の可視化。StageEditer は OnDraw を早期 return するため、
//  ここを SceneView / GameView の描画からも呼ぶ(9/18 依頼者指摘: エディタで
//  Collision の Visible にチェックを入れても何も出なかった)。
// -----------------------------
namespace
{
// 箱の枠だけを細い箱12本で描く(中のキャラや壁が見えるように)。center と half は当たり判定の箱そのまま。
void DrawWireBox(const Vector3& center, const Vector3& half, float thickness, const Color& color)
{
    Box edge(1.0f, 1.0f, 1.0f);
    const float t = thickness;
    for (int a = -1; a <= 1; a += 2) {
        for (int b = -1; b <= 1; b += 2) {
            edge.SetSize(half.x * 2.0f + t, t, t);
            edge.Draw(Matrix4x4::CreateTranslation(center + Vector3(0.0f, a * half.y, b * half.z)), color);
            edge.SetSize(t, half.y * 2.0f + t, t);
            edge.Draw(Matrix4x4::CreateTranslation(center + Vector3(a * half.x, 0.0f, b * half.z)), color);
            edge.SetSize(t, t, half.z * 2.0f + t);
            edge.Draw(Matrix4x4::CreateTranslation(center + Vector3(a * half.x, b * half.y, 0.0f)), color);
        }
    }
}

// 審査会の当たり判定の色(脚・胴・頭)。3D の形と画面の札で同じ色を使う。
const Color kCollisionLegColor(0.35f, 0.95f, 0.35f, 0.3f);
const Color kCollisionTorsoColor(1.0f, 0.82f, 0.1f, 0.3f);
const Color kCollisionHeadColor(0.25f, 0.75f, 1.0f, 0.35f);
}

// -----------------------------
//  審査会で見せる当たり判定(m_showCollisionView。11/09 依頼者が案C に決定)。
//  キャラの体の形(脚・胴・頭)と、周りの壁のマス(当たる=赤・編集で開けた=緑)。
//  床のマスは、編集で開けたマス(緑)と、キャラに接しているマス(赤)だけ(足元が赤い格子だらけにならないように)。
// -----------------------------
void GameScene::DrawCollisionView3D() const
{
    if (!IsCollisionViewOn() || !m_playerObject) {
        return;
    }
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const PlayerBodyShape shape = MakePlayerBodyShape();

    Cylinder legs(shape.legRadius, shape.legTop);
    legs.Draw(Matrix4x4::CreateTranslation(playerPosition), kCollisionLegColor);
    const float torsoHeight = std::max(0.5f, shape.torsoTop - shape.legTop);
    Cylinder torso(shape.torsoRadius, torsoHeight);
    torso.Draw(Matrix4x4::CreateTranslation(playerPosition + Vector3(0.0f, shape.legTop, 0.0f)), kCollisionTorsoColor);
    Sphere head(shape.headRadius);
    head.Draw(Matrix4x4::CreateTranslation(Vector3(playerPosition.x, playerPosition.y + shape.headTop - shape.headRadius, playerPosition.z)),
        kCollisionHeadColor);

    // 周りの壁・床のマスの箱。キャラから水平に 2.5 マス以内の物だけ(画面が箱だらけにならないように)。
    const float range = std::max(1.0f, m_buildGridSpacing) * 2.5f;
    // 床のマスが「キャラに接している」か。体の円(太い方の半径)が上から見てマスに掛かり、
    // 高さが足元の少し下〜頭のてっぺんの少し上に掛かっていれば接している(乗っている・頭が当たっている)。
    const float bodyRadius = shape.BodyRadius();
    constexpr float kTouchMargin = 4.0f;
    const auto touchesPlayer = [&](const Vector3& center, const Vector3& half) {
        const float outX = std::max(0.0f, std::abs(playerPosition.x - center.x) - half.x);
        const float outZ = std::max(0.0f, std::abs(playerPosition.z - center.z) - half.z);
        if (outX * outX + outZ * outZ > bodyRadius * bodyRadius) {
            return false;
        }
        const float bottom = playerPosition.y - kTouchMargin;
        const float top = playerPosition.y + shape.headTop + kTouchMargin;
        return center.y + half.y >= bottom && center.y - half.y <= top;
    };
    const Color solidColor(1.0f, 0.25f, 0.2f, 0.9f);
    const Color openColor(0.3f, 1.0f, 0.45f, 0.95f);
    std::vector<Vector3> centers;
    std::vector<Vector3> halves;
    std::vector<bool> solids;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.component || record.component->IsPreview()) {
            continue;
        }
        const Vector3 d = record.placement.position - playerPosition;
        if (d.x * d.x + d.z * d.z > range * range) {
            continue;
        }
        centers.clear();
        halves.clear();
        solids.clear();
        BuildingManager::AppendCellBoxes(record.placement, centers, halves, solids);
        const bool isFloor = record.placement.type == BuildingType::Floor;
        for (std::size_t i = 0; i < centers.size(); ++i) {
            if (isFloor && solids[i] && !touchesPlayer(centers[i], halves[i])) {
                continue;
            }
            // 枠が隣のマスと重なってチラつかないよう、少しだけ内側に縮める。
            const Vector3 half(std::max(0.5f, halves[i].x - 0.6f), std::max(0.5f, halves[i].y - 0.6f), std::max(0.5f, halves[i].z - 0.6f));
            DrawWireBox(centers[i], half, 1.2f, solids[i] ? solidColor : openColor);
        }
    }
}

void GameScene::DrawCollisionViewLabels()
{
    if (!IsCollisionViewOn() || !m_playerObject) {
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
    const float fontPx = std::round(17.0f * hud);
    const auto toImColor = [](const Color& c) {
        return IM_COL32(static_cast<int>(c.x * 255.0f), static_cast<int>(c.y * 255.0f), static_cast<int>(c.z * 255.0f), 255);
    };
    // 文字の後ろに紺の帯を敷き、左に段の色の四角を置く。
    const auto drawTag = [&](const ImVec2& leftCenter, const Color& chip, const char* text) {
        const ImVec2 size = font->CalcTextSizeA(fontPx, 10000.0f, 0.0f, text);
        const float pad = fontPx * 0.4f;
        const float chipW = fontPx * 0.7f;
        const ImVec2 p0(leftCenter.x, leftCenter.y - size.y * 0.5f - pad * 0.5f);
        const ImVec2 p1(leftCenter.x + chipW + pad * 3.0f + size.x, leftCenter.y + size.y * 0.5f + pad * 0.5f);
        drawList->AddRectFilled(p0, p1, IM_COL32(16, 22, 38, 220), fontPx * 0.2f);
        drawList->AddRectFilled(ImVec2(p0.x + pad, leftCenter.y - chipW * 0.5f), ImVec2(p0.x + pad + chipW, leftCenter.y + chipW * 0.5f), toImColor(chip), 2.0f);
        drawList->AddText(font, fontPx, ImVec2(p0.x + pad * 2.0f + chipW, leftCenter.y - size.y * 0.5f), IM_COL32(255, 255, 255, 240), text);
    };

    // 色の意味は左の真ん中より少し下に出す(左上はハートとやることリスト、左下はゴールの方向の矢印が出るため)。
    const float x = vpX + 24.0f * hud;
    const float y = vpY + vpH * 0.56f;
    drawTag(ImVec2(x, y), Color(1.0f, 0.25f, 0.2f, 1.0f), reinterpret_cast<const char*>(u8"赤い枠　当たるマス"));
    drawTag(ImVec2(x, y + fontPx * 1.9f), Color(0.3f, 1.0f, 0.45f, 1.0f), reinterpret_cast<const char*>(u8"緑の枠　編集で開けたマス（通れる）"));
    drawTag(ImVec2(x, y + fontPx * 3.8f), kCollisionTorsoColor, reinterpret_cast<const char*>(u8"キャラ　脚・胴は壁に、頭は床の板と天井に当たる"));
}

// -----------------------------
//  建築ごとの当たり判定のワイヤフレーム(11/09 依頼者依頼。当たり判定の見直し用)。
//  判定のコード(BuildingManager)が使っている形をそのまま線で描く。
//   ・壁: マスごとの箱(9個)。床: マスごとの箱(4個)。編集で開けたマスは緑。
//   ・階段: 歩く・進めるかの判定に使う斜面(踏み面)と、天井の判定に使う斜面の裏。
//  隣り合うピースの境目が分かるよう、グリッドの座標の偶奇で色を2色に分ける。
// -----------------------------
void GameScene::DrawBuildingCollisionWire() const
{
    if (!m_showBuildingCollisionWire) {
        return;
    }

    const bool hasCenter = m_playerObject != nullptr;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const bool limitRange = hasCenter && m_buildingCollisionWireRange > 0;
    // 範囲を絞る時は、キャラのいるマスを中心にする(マスが変わった時だけ線を作り直すため)。
    Vector3 rangeCenter(0.0f, 0.0f, 0.0f);
    if (hasCenter) {
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        rangeCenter = Vector3((std::floor(p.x / gridSize) + 0.5f) * gridSize, 0.0f, (std::floor(p.z / gridSize) + 0.5f) * gridSize);
    }
    const float range = static_cast<float>(std::max(0, m_buildingCollisionWireRange)) * gridSize;

    // 線は全部ためて1回で描き(1本ずつだと壁1枚で108回)、建築が変わった時だけ作り直して GPU へ送る
    // (毎フレーム十数万の頂点を作って送ると、ON で FPS が 40 台に落ちていた。2026-11-11 依頼者指摘)。
    // 変わったかは、描く物に効く値をまとめた「しるし」で見る。
    std::uint64_t signature = 1469598103934665603ull;
    const auto mix = [&signature](const void* data, std::size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (std::size_t i = 0; i < size; ++i) {
            signature = (signature ^ bytes[i]) * 1099511628211ull;
        }
    };
    mix(&m_buildingCollisionWireRange, sizeof(m_buildingCollisionWireRange));
    mix(&rangeCenter, sizeof(rangeCenter));
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        const BuildingPiecePlacement& p = record.placement;
        const bool drawn = record.component && !record.component->IsPreview() && !p.isMarker
            && record.gameObject && !record.gameObject->IsDestroyRequested();
        mix(&drawn, sizeof(drawn));
        if (!drawn) {
            continue;
        }
        mix(&p.type, sizeof(p.type));
        mix(&p.position, sizeof(p.position));
        mix(&p.gridCoord, sizeof(p.gridCoord));
        mix(&p.yawQuarterTurns, sizeof(p.yawQuarterTurns));
        mix(&p.size, sizeof(p.size));
        mix(&p.gridSize, sizeof(p.gridSize));
        for (bool on : p.wallCells) { mix(&on, sizeof(on)); }
        for (bool on : p.floorCells) { mix(&on, sizeof(on)); }
    }
    if (signature == 0) {
        signature = 1;
    }

    SetLineWidth(1.0f);
    static std::vector<VERTEX_3D> lineVertices;
    static std::uint64_t builtSignature = 0;
    const bool rebuild = (signature != builtSignature);
    if (rebuild) {
        lineVertices.clear();
        builtSignature = signature;
    }
    const auto drawLine = [](const Vector3& a, const Vector3& b, const Color& color) {
        if ((b - a).LengthSquared() <= 1.0e-8f) {
            return;
        }
        VERTEX_3D v{};
        v.Diffuse = color;
        v.Position = a;
        lineVertices.push_back(v);
        v.Position = b;
        lineVertices.push_back(v);
    };
    // 軸にそろった箱の12本の辺。隣のマスの線と重ならないよう、長い向きは inset だけ内側に縮める。
    // 薄い向き(壁の厚さ 1・床の厚さ 2 など)は、縮めると線が壁の中に隠れるので逆に inset だけ外へ広げる。
    const auto drawBox = [&](const Vector3& center, const Vector3& half, float inset, const Color& color) {
        const auto fit = [inset](float v) { return (v < inset * 4.0f) ? v + inset : v - inset; };
        const Vector3 h(fit(half.x), fit(half.y), fit(half.z));
        Vector3 c[8];
        for (int i = 0; i < 8; ++i) {
            c[i] = center + Vector3((i & 1) ? h.x : -h.x, (i & 2) ? h.y : -h.y, (i & 4) ? h.z : -h.z);
        }
        static const int kEdges[12][2] = {
            {0, 1}, {2, 3}, {4, 5}, {6, 7},   // X 方向
            {0, 2}, {1, 3}, {4, 6}, {5, 7},   // Y 方向
            {0, 4}, {1, 5}, {2, 6}, {3, 7},   // Z 方向
        };
        for (const auto& e : kEdges) {
            drawLine(c[e[0]], c[e[1]], color);
        }
    };

    // 色: 壁 = 赤/橙、床 = 青/水色、階段の斜面 = 紫/桃、階段の天井(斜面の裏) = 暗い紫、編集で開けたマス = 緑。
    const Color wallColors[2] = { Color(1.0f, 0.3f, 0.2f, 1.0f), Color(1.0f, 0.72f, 0.15f, 1.0f) };
    const Color floorColors[2] = { Color(0.25f, 0.55f, 1.0f, 1.0f), Color(0.35f, 0.95f, 1.0f, 1.0f) };
    const Color stairsColors[2] = { Color(0.8f, 0.35f, 1.0f, 1.0f), Color(1.0f, 0.45f, 0.8f, 1.0f) };
    const Color stairsCeilingColor(0.55f, 0.3f, 0.75f, 1.0f);
    const Color openColor(0.3f, 1.0f, 0.45f, 1.0f);

    if (m_buildingCollisionWireXray) {
        Renderer::SetDepthEnable(false);
    }

    std::vector<Vector3> centers;
    std::vector<Vector3> halves;
    std::vector<bool> solids;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!rebuild) {
            break;
        }
        const BuildingPiecePlacement& p = record.placement;
        if (!record.component || record.component->IsPreview() || p.isMarker
            || !record.gameObject || record.gameObject->IsDestroyRequested()) {
            continue;
        }
        if (limitRange) {
            const Vector3 d = p.position - rangeCenter;
            if (d.x * d.x + d.z * d.z > range * range) {
                continue;
            }
        }
        const int parity = ((p.gridCoord.x + p.gridCoord.y + p.gridCoord.z) % 2 + 2) % 2;

        if (p.type == BuildingType::Wall || p.type == BuildingType::Floor) {
            centers.clear();
            halves.clear();
            solids.clear();
            BuildingManager::AppendCellBoxes(p, centers, halves, solids);
            const Color& solidColor = (p.type == BuildingType::Wall) ? wallColors[parity] : floorColors[parity];
            for (std::size_t i = 0; i < centers.size(); ++i) {
                drawBox(centers[i], halves[i], 0.8f, solids[i] ? solidColor : openColor);
            }
            continue;
        }

        if (p.type == BuildingType::Stairs) {
            // 斜面(踏み面)。BuildingManager::IsHeadInsideFloorSlab などと同じ「下端 = 中心 - 半マス、上端 = 中心 + 半マス」の対角線。
            // 見た目の板(厚みの半分だけ上)に隠れないよう、線だけ少し上に描く。
            const float halfSize = std::max(1.0f, p.gridSize) * 0.5f;
            const Vector3 right = BuildingManager::GetWallRight(p.yawQuarterTurns);
            const Vector3 forward = BuildingManager::GetWallForward(p.yawQuarterTurns);
            const Vector3 lift(0.0f, std::max(1.0f, p.size.y) * 0.5f + 0.8f, 0.0f);
            const Vector3 lowL = p.position - forward * halfSize - right * halfSize + Vector3(0.0f, -halfSize, 0.0f) + lift;
            const Vector3 lowR = p.position - forward * halfSize + right * halfSize + Vector3(0.0f, -halfSize, 0.0f) + lift;
            const Vector3 highL = p.position + forward * halfSize - right * halfSize + Vector3(0.0f, halfSize, 0.0f) + lift;
            const Vector3 highR = p.position + forward * halfSize + right * halfSize + Vector3(0.0f, halfSize, 0.0f) + lift;
            const Color& treadColor = stairsColors[parity];
            drawLine(lowL, lowR, treadColor);
            drawLine(highL, highR, treadColor);
            drawLine(lowL, highL, treadColor);
            drawLine(lowR, highR, treadColor);
            // 斜面の中の段の線(4本)。上り方向が分かるように。
            for (int k = 1; k <= 4; ++k) {
                const float t = static_cast<float>(k) / 5.0f;
                drawLine(lowL + (highL - lowL) * t, lowR + (highR - lowR) * t, treadColor);
            }
            // 天井の判定に使う斜面の裏(ResolvePlayerCeilingCollision。踏み面から板の厚みの半分だけ下)。
            const Vector3 drop(0.0f, -(std::max(1.0f, p.size.y) * 0.5f + 0.8f), 0.0f);
            const Vector3 underLowL = lowL - lift + drop;
            const Vector3 underLowR = lowR - lift + drop;
            const Vector3 underHighL = highL - lift + drop;
            const Vector3 underHighR = highR - lift + drop;
            drawLine(underLowL, underLowR, stairsCeilingColor);
            drawLine(underHighL, underHighR, stairsCeilingColor);
            drawLine(underLowL, underHighL, stairsCeilingColor);
            drawLine(underLowR, underHighR, stairsCeilingColor);
        }
    }

    LineDrawerDrawBatch(lineVertices.data(), static_cast<unsigned int>(lineVertices.size()), signature);

    if (m_buildingCollisionWireXray) {
        Renderer::SetDepthEnable(true);
    }
}

void GameScene::DrawPlayerCollisionGizmos() const
{
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        const PlayerBodyShape shape = MakePlayerBodyShape();
        // 体の当たり判定(高さ3段)。脚 = 緑がかった黄色、胴 = 黄色。頭は下の Head Circle Visible。
        if (m_showPlayerCollision) {
            Cylinder legs(shape.legRadius, shape.legTop);
            legs.Draw(Matrix4x4::CreateTranslation(playerPosition), Color(0.65f, 0.95f, 0.2f, 0.35f));
            const float torsoHeight = std::max(0.5f, shape.torsoTop - shape.legTop);
            Cylinder torso(shape.torsoRadius, torsoHeight);
            torso.Draw(Matrix4x4::CreateTranslation(playerPosition + Vector3(0.0f, shape.legTop, 0.0f)), Color(1.0f, 0.85f, 0.1f, 0.35f));
        }
        // 足場判定の円: 床/階段の上面を掴む判定が、足元からどこまで外に効くか(緑の薄い円盤)。
        if (m_showPlayerSupportCircle) {
            constexpr float kSupportDiscThickness = 2.0f;
            Cylinder disc(std::max(0.5f, m_playerFootSupportMargin), kSupportDiscThickness);
            disc.Draw(Matrix4x4::CreateTranslation(playerPosition), Color(0.2f, 1.0f, 0.5f, 0.45f));
        }
        // 頭: 床の板・天井に頭を当てる判定だけに使う(3段の一番上。半径と高さは Inspector で調整)。
        if (m_showPlayerHeadCircle) {
            Sphere head(shape.headRadius);
            const Vector3 headCenter(
                playerPosition.x,
                playerPosition.y + shape.headTop - shape.headRadius,
                playerPosition.z);
            head.Draw(Matrix4x4::CreateTranslation(headCenter), Color(0.2f, 0.8f, 1.0f, 0.45f));
        }

        // 高さの基準線は薄い円盤で描く(足元からの高さが横から見て分かるようにする)。
        constexpr float kMarkerLineThickness = 1.5f;
        const auto drawHeightLine = [&](float worldY, float radius, const Color& color) {
            Cylinder line(std::max(0.5f, radius), kMarkerLineThickness);
            const Vector3 center(playerPosition.x, worldY - kMarkerLineThickness * 0.5f, playerPosition.z);
            line.Draw(Matrix4x4::CreateTranslation(center), color);
        };

        // 見た目の身長(足元から55)と、当たり判定の上端(足元から40)の差を見せる。
        if (m_showPlayerVisualHeightLine) {
            const float lineRadius = shape.BodyRadius() * 1.5f;
            drawHeightLine(playerPosition.y + shape.headTop, lineRadius,
                Color(1.0f, 0.5f, 0.15f, 0.55f));    // 見た目の身長
            drawHeightLine(playerPosition.y + m_playerCollisionHeight, lineRadius,
                Color(1.0f, 0.78f, 0.45f, 0.45f));   // 当たり判定の上端
        }

        // 直近の接地面と、階段を歩いて登れる段差の上限(接地面+30)。
        // 階段の斜面と交わる所が「ここまでは歩いて乗れる」の境目になるよう、
        // 隣のマスへ届く大きさで描く。
        if (m_showPlayerStepLine && m_playerGroundCollisionComponent) {
            const float lastGroundedY = m_playerGroundCollisionComponent->GetLastGroundedY();
            const float lineRadius = std::max(1.0f, m_buildGridSpacing) * 0.5f;
            drawHeightLine(lastGroundedY, lineRadius,
                Color(0.75f, 0.35f, 0.95f, 0.40f));   // 直近の接地面
            drawHeightLine(lastGroundedY + GetScaledStairsStepUpHeight(), lineRadius,
                Color(0.95f, 0.25f, 0.65f, 0.45f));   // 歩いて乗れる段差の上限
        }
    }
}

#if GAME_ENABLE_GAME_UI
// -----------------------------
//  本編用ゲームUI(Title/HUD/Clear/GameOver)を描画する。
// -----------------------------
#pragma region GameUI

void GameScene::GetGameUiViewport(float& x, float& y, float& w, float& h) const
{
    if (m_gameUiViewportW > 1.0f && m_gameUiViewportH > 1.0f) {
        x = m_gameUiViewportX;
        y = m_gameUiViewportY;
        w = m_gameUiViewportW;
        h = m_gameUiViewportH;
        return;
    }
    x = 0.0f;
    y = 0.0f;
    w = static_cast<float>(Application::GetWidth());
    h = static_cast<float>(Application::GetHeight());
}

void GameScene::GetPickViewport(float& originX, float& originY, float& width, float& height,
                                Matrix4x4& view, Matrix4x4& projection) const
{
    if (m_gameUiViewportW > 1.0f && m_gameUiViewportH > 1.0f) {
        originX = m_gameUiViewportX;
        originY = m_gameUiViewportY;
        width = m_gameUiViewportW;
        height = m_gameUiViewportH;
        view = m_gameViewPickView;
        projection = m_gameViewPickProjection;
        return;
    }
    originX = 0.0f;
    originY = 0.0f;
    width = std::max(1.0f, static_cast<float>(Application::GetWidth()));
    height = std::max(1.0f, static_cast<float>(Application::GetHeight()));
    view = CameraManager::GetViewMatrix();
    projection = CameraManager::GetProjectionMatrix();
}

// -----------------------------
//  操作UI(HUD)の共通描画。文字は ImGuiSystem が「表示するピクセルサイズそのまま」で焼いた
//  HUDフォントで描き、18pxのフォントを拡大した時のにじみを出さない。寸法はDPI倍率を掛けて整数へ丸める。
// -----------------------------
namespace
{
using HudFont = ImGuiSystem::HudFont;

// HUDの文言(UTF-8)。漢字を足した時は ImGuiSystem.cpp の kHudKanjiUtf8 にも足す。
constexpr const char* kHudTextPlace = "\xE7\xBD\xAE\xE3\x81\x8F";                                                     // 置く
constexpr const char* kHudTextQuit = "\xE3\x82\x84\xE3\x82\x81\xE3\x82\x8B";                                            // やめる
constexpr const char* kHudTextResetEdit = "\xE5\x85\x83\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x99";                          // 元に戻す
constexpr const char* kHudTextEdit = "\xE7\xB7\xA8\xE9\x9B\x86";                                                       // 編集
constexpr const char* kHudTextDestroy = "\xE3\x81\x93\xE3\x82\x8F\xE3\x81\x99";                                         // こわす
constexpr const char* kHudTextJump = "\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97";                                // ジャンプ
constexpr const char* kHudTextDash = "\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5";                                // ダッシュ
constexpr const char* kHudTextWall = "\xE5\xA3\x81";                                                                   // 壁
constexpr const char* kHudTextFloor = "\xE5\xBA\x8A";                                                                  // 床
constexpr const char* kHudTextStairs = "\xE9\x9A\x8E\xE6\xAE\xB5";                                                     // 階段
constexpr const char* kHudTextMouseLeft = "\xE5\xB7\xA6\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF";               // 左クリック
constexpr const char* kHudTextMouseRight = "\xE5\x8F\xB3\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF";              // 右クリック
constexpr const char* kHudTextMouseWheel = "\xE3\x83\x9B\xE3\x82\xA4\xE3\x83\xBC\xE3\x83\xAB";                          // ホイール
constexpr const char* kHudTextMouse = "\xE3\x83\x9E\xE3\x82\xA6\xE3\x82\xB9";                                           // マウス
constexpr const char* kHudTextFreeBuild = "\xE3\x83\x95\xE3\x83\xAA\xE3\x83\xBC\xE3\x83\x93\xE3\x83\xAB\xE3\x83\x89";   // フリービルド

// HUDの寸法(96dpi時のピクセル)。
constexpr float kHudMargin = 22.0f;      // 画面端からの余白
constexpr float kHudChipHeight = 36.0f;  // キー+動詞の札の高さ
constexpr float kHudChipGap = 10.0f;     // 札どうしの間隔
constexpr float kHudSlotSize = 64.0f;    // 建築バーのスロット1個の大きさ
constexpr float kHudSlotGap = 12.0f;     // スロットどうしの間隔

// DPI倍率 × UIの大きさを掛けて整数ピクセルへ丸める(線や文字を半端な位置に置かず、にじませない)。
float HudPx(float basePixels)
{
    return std::round(basePixels * ImGuiSystem::GetHudScale());
}

// メニュー(ポーズ・設定・確かめる窓)の寸法に UIの大きさを掛ける(2026-11-24)。
// メニューは DPI を掛けずに作ってあったので、UIの大きさだけを掛ける(1 なら今までと同じ)。
float MenuPx(float basePixels)
{
    return std::round(basePixels * ImGuiSystem::GetMenuScale());
}

// メニューを描く間だけ、文字を UIの大きさで焼いたメニューの文字にし、ImGui の余白・角の丸み・枠の太さなどにも同じ倍率を掛ける。
struct MenuScaleScope
{
    ImGuiStyle backup;
    bool scaled = false;
    bool fontPushed = false;
    MenuScaleScope()
    {
        const float s = ImGuiSystem::GetMenuScale();
        if (std::abs(s - 1.0f) > 0.001f) {
            backup = ImGui::GetStyle();
            ImGui::GetStyle().ScaleAllSizes(s);
            scaled = true;
        }
        if (ImFont* font = ImGuiSystem::GetMenuFont()) {
            ImGui::PushFont(font);
            fontPushed = true;
        }
        ImGuiSystem::BeginMenuScale();
    }
    ~MenuScaleScope()
    {
        ImGuiSystem::EndMenuScale();
        if (fontPushed) {
            ImGui::PopFont();
        }
        if (scaled) {
            ImGui::GetStyle() = backup;
        }
    }
    MenuScaleScope(const MenuScaleScope&) = delete;
    MenuScaleScope& operator=(const MenuScaleScope&) = delete;
};

ImFont* GetHudFontOrDefault(HudFont font)
{
    ImFont* hudFont = ImGuiSystem::GetHudFont(font);
    return hudFont ? hudFont : ImGui::GetFont();
}

ImVec2 CalcHudTextSize(HudFont font, const char* text)
{
    ImFont* hudFont = GetHudFontOrDefault(font);
    return hudFont->CalcTextSizeA(hudFont->FontSize * hudFont->Scale, 10000.0f, 0.0f, text);
}

// HUDの文字を焼いたサイズのまま描く。3D背景に直接置く文字は、読みやすいよう右下へ影を落とす。
void DrawHudText(ImDrawList* drawList, HudFont font, const ImVec2& pos, ImU32 color, const char* text, bool withShadow)
{
    ImFont* hudFont = GetHudFontOrDefault(font);
    const ImVec2 snapped(std::floor(pos.x), std::floor(pos.y));
    if (withShadow) {
        const float offset = std::max(1.0f, HudPx(1.0f));
        const ImU32 alpha = (color >> IM_COL32_A_SHIFT) & 0xFF;
        drawList->AddText(hudFont, hudFont->FontSize * hudFont->Scale, ImVec2(snapped.x + offset, snapped.y + offset),
            IM_COL32(0, 0, 0, alpha * 2 / 3), text);
    }
    drawList->AddText(hudFont, hudFont->FontSize * hudFont->Scale, snapped, color, text);
}

// キー設定の表示名(設定画面向けの長い英大文字)を、キーキャップに収まる短い表記にする。
std::string GetHudKeyLabel(const InputBinding& binding)
{
    if (binding.device == InputBindingDevice::MouseButton) {
        switch (binding.code) {
        case 0: return kHudTextMouseLeft;
        case 1: return kHudTextMouseRight;
        case 2: return kHudTextMouseWheel;
        default: return std::string(kHudTextMouse) + std::to_string(binding.code + 1);
        }
    }

    struct KeyAlias
    {
        const char* settingName;
        const char* hudName;
    };
    static constexpr KeyAlias kAliases[] = {
        { "LEFT SHIFT", "Shift" }, { "RIGHT SHIFT", "Shift" },
        { "LEFT CTRL", "Ctrl" }, { "RIGHT CTRL", "Ctrl" },
        { "LEFT ALT", "Alt" }, { "RIGHT ALT", "Alt" },
        { "SPACE", "Space" }, { "BACKSPACE", "BackSpace" }, { "ENTER", "Enter" },
        { "ESC", "Esc" }, { "TAB", "Tab" }, { "CAPS LOCK", "Caps" },
        { "DELETE", "Del" }, { "INSERT", "Ins" }, { "HOME", "Home" }, { "END", "End" },
        { "PAGE UP", "PgUp" }, { "PAGE DOWN", "PgDn" },
        { "UP", "Up" }, { "DOWN", "Down" }, { "LEFT", "Left" }, { "RIGHT", "Right" },
    };
    const std::string name = GameSettings::GetBindingDisplayName(binding);
    for (const KeyAlias& alias : kAliases) {
        if (name == alias.settingName) {
            return alias.hudName;
        }
    }
    return name;
}

// ---- コントローラーの札(docs/コントローラー対応_仕様書.md §4) ----
// 札の文字の先頭に印(\x01)を付けると、DrawHudKeyCap がキーキャップではなくボタンの形で描く。
constexpr char kPadKeyMark = '\x01';

std::string PadKeyLabel(const char* name)
{
    return std::string(1, kPadKeyMark) + name;
}

std::string PadKeyLabel(PadButton button)
{
    switch (button) {
    case PadButton::DPadUp:
    case PadButton::DPadDown:
    case PadButton::DPadLeft:
    case PadButton::DPadRight:
        return PadKeyLabel("DPad");
    // 札では LS / RS を「Lスティック」「Rスティック」と書く(2026-12-10 依頼者・案X。設定ファイルの名前は LS / RS のまま)。
    case PadButton::LStick:
        return PadKeyLabel(reinterpret_cast<const char*>(u8"Lスティック"));
    case PadButton::RStick:
        return PadKeyLabel(reinterpret_cast<const char*>(u8"Rスティック"));
    default:
        return PadKeyLabel(GamepadInput::GetButtonName(button));
    }
}

bool IsPadKeyLabel(const std::string& key)
{
    return !key.empty() && key[0] == kPadKeyMark;
}

// 最後に触ったのがコントローラーなら、札をコントローラーのボタンにする。
bool UsePadHudLabels()
{
    return GamepadInput::GetInstance().IsLastUsedPad();
}

// アクションの札(コントローラーを使っていて、そのアクションにボタンがあればボタン。無ければキー)。
std::string HudActionKey(InputAction action)
{
    const auto& settings = GameSettings::GetInstance();
    if (UsePadHudLabels()) {
        const PadButton button = settings.GetPadBinding(action);
        if (button != PadButton::None) {
            return PadKeyLabel(button);
        }
    }
    return GetHudKeyLabel(settings.GetBinding(action));
}

// 「キーキャップ(白地に黒文字) + 動詞」の札1枚。
struct HudKeyChip
{
    std::string key;
    const char* label = "";
    ImU32 labelColor = IM_COL32(255, 255, 255, 255);
    // 練習のやることリストの「今使う札」(黄色い枠で点滅させる。docs/練習場と編集の直し_仕様書.md §3.4)。
    bool flash = false;
};

// 今使う札の点滅(0.8 秒ごとに前の 0.5 秒だけ光る)。
bool IsHudFlashOn()
{
    return std::fmod(ImGui::GetTime(), 0.8) < 0.5;
}

// 今使う札を囲む黄色い枠。
void DrawHudFlashFrame(ImDrawList* drawList, const ImVec2& p0, const ImVec2& p1)
{
    if (!IsHudFlashOn()) {
        return;
    }
    const float grow = HudPx(4.0f);
    drawList->AddRect(ImVec2(p0.x - grow, p0.y - grow), ImVec2(p1.x + grow, p1.y + grow),
        IM_COL32(255, 214, 40, 255), HudPx(10.0f), 0, HudPx(3.0f));
}

float CalcHudKeyCapWidth(const std::string& key)
{
    if (IsPadKeyLabel(key)) {
        const std::string name = key.substr(1);
        if (name == "A" || name == "B" || name == "X" || name == "Y" || name == "DPad") {
            return HudPx(26.0f);   // 丸いボタン・十字ボタンは正方形
        }
        return std::max(HudPx(30.0f), std::ceil(CalcHudTextSize(HudFont::Small, name.c_str()).x) + HudPx(16.0f));
    }
    return std::max(HudPx(26.0f), std::ceil(CalcHudTextSize(HudFont::Small, key.c_str()).x) + HudPx(14.0f));
}

// コントローラーのボタンの形を描く(A・B・X・Y は丸に色の文字、肩・トリガー・小さいボタンは角の丸い札、十字ボタンは十字)。
void DrawHudPadButton(ImDrawList* drawList, const ImVec2& p0, float width, float height, const std::string& name)
{
    const ImU32 dark = IM_COL32(28, 30, 38, 255);
    const ImU32 edge = IM_COL32(235, 238, 245, 255);
    const ImVec2 center(p0.x + width * 0.5f, p0.y + height * 0.5f);
    if (name == "A" || name == "B" || name == "X" || name == "Y") {
        ImU32 letter = IM_COL32(110, 200, 80, 255);            // A = 緑
        if (name == "B") letter = IM_COL32(235, 75, 65, 255);   // B = 赤
        if (name == "X") letter = IM_COL32(70, 145, 240, 255);  // X = 青
        if (name == "Y") letter = IM_COL32(245, 200, 40, 255);  // Y = 黄
        const float r = std::min(width, height) * 0.5f;
        drawList->AddCircleFilled(center, r, dark, 32);
        drawList->AddCircle(center, r - 0.5f, edge, 32, HudPx(1.5f));
        const ImVec2 textSize = CalcHudTextSize(HudFont::Small, name.c_str());
        DrawHudText(drawList, HudFont::Small, ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f), letter, name.c_str(), false);
        return;
    }
    const ImVec2 p1(p0.x + width, p0.y + height);
    if (name == "DPad") {
        drawList->AddRectFilled(p0, p1, dark, HudPx(5.0f));
        const float arm = height * 0.36f;
        const float thick = height * 0.14f;
        drawList->AddRectFilled(ImVec2(center.x - thick, center.y - arm), ImVec2(center.x + thick, center.y + arm), edge, HudPx(1.5f));
        drawList->AddRectFilled(ImVec2(center.x - arm, center.y - thick), ImVec2(center.x + arm, center.y + thick), edge, HudPx(1.5f));
        return;
    }
    // 肩(LB/RB)・トリガー(LT/RT)は上の角を大きく丸め、トリガーは少し明るい色にする。
    const bool trigger = (name == "LT" || name == "RT");
    const bool shoulder = trigger || name == "LB" || name == "RB";
    const ImU32 fill = trigger ? IM_COL32(58, 62, 74, 255) : dark;
    drawList->AddRectFilled(p0, p1, fill, shoulder ? HudPx(9.0f) : HudPx(5.0f),
        shoulder ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
    drawList->AddRect(p0, p1, edge, shoulder ? HudPx(9.0f) : HudPx(5.0f),
        shoulder ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll, HudPx(1.5f));
    const ImVec2 textSize = CalcHudTextSize(HudFont::Small, name.c_str());
    DrawHudText(drawList, HudFont::Small, ImVec2(center.x - textSize.x * 0.5f, center.y - textSize.y * 0.5f),
        IM_COL32(255, 255, 255, 255), name.c_str(), false);
}

float CalcHudKeyChipWidth(const HudKeyChip& chip)
{
    return HudPx(6.0f) + CalcHudKeyCapWidth(chip.key) + HudPx(8.0f)
        + std::ceil(CalcHudTextSize(HudFont::Body, chip.label).x) + HudPx(10.0f);
}

float CalcHudKeyChipRowWidth(const std::vector<HudKeyChip>& chips)
{
    float width = 0.0f;
    for (const HudKeyChip& chip : chips) {
        width += CalcHudKeyChipWidth(chip);
    }
    if (!chips.empty()) {
        width += HudPx(kHudChipGap) * static_cast<float>(chips.size() - 1);
    }
    return width;
}

// キーキャップを描く(操作ガイドの札と、建築バーのスロット角で共通)。
void DrawHudKeyCap(ImDrawList* drawList, const ImVec2& topLeft, float height, const std::string& key)
{
    const float width = CalcHudKeyCapWidth(key);
    const ImVec2 p0(std::floor(topLeft.x), std::floor(topLeft.y));
    if (IsPadKeyLabel(key)) {
        DrawHudPadButton(drawList, p0, width, height, key.substr(1));
        return;
    }
    const ImVec2 p1(p0.x + width, p0.y + height);
    drawList->AddRectFilled(p0, p1, IM_COL32(242, 244, 248, 255), HudPx(5.0f));
    const ImVec2 textSize = CalcHudTextSize(HudFont::Small, key.c_str());
    DrawHudText(drawList, HudFont::Small,
        ImVec2(p0.x + (width - textSize.x) * 0.5f, p0.y + (height - textSize.y) * 0.5f),
        IM_COL32(20, 22, 28, 255), key.c_str(), false);
}

// 札を1枚描き、その幅を返す。
float DrawHudKeyChip(ImDrawList* drawList, const ImVec2& topLeft, const HudKeyChip& chip)
{
    const float width = CalcHudKeyChipWidth(chip);
    const float height = HudPx(kHudChipHeight);
    const ImVec2 p0(std::floor(topLeft.x), std::floor(topLeft.y));
    drawList->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), IM_COL32(10, 12, 18, 180), HudPx(8.0f));

    const float capHeight = HudPx(26.0f);
    const ImVec2 capPos(p0.x + HudPx(6.0f), p0.y + std::floor((height - capHeight) * 0.5f));
    DrawHudKeyCap(drawList, capPos, capHeight, chip.key);

    const ImVec2 labelSize = CalcHudTextSize(HudFont::Body, chip.label);
    DrawHudText(drawList, HudFont::Body,
        ImVec2(capPos.x + CalcHudKeyCapWidth(chip.key) + HudPx(8.0f), p0.y + (height - labelSize.y) * 0.5f),
        chip.labelColor, chip.label, false);
    if (chip.flash) {
        DrawHudFlashFrame(drawList, p0, ImVec2(p0.x + width, p0.y + height));
    }
    return width;
}
}

void GameScene::DrawGameUI()
{
    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    // エディタの Pause 中は画面が見えるよう HUD を全部隠す(選んで調整中のテキストだけ DrawStageTextUi が出す)。
    if (IsEditorPausedForTextUi()) {
        DrawStageTextUi();
        return;
    }

    if (m_gameState == GameState::Playing) {
        if (m_pauseUiState != PauseUiState::Gameplay) {
            DrawPauseAndSettingsUI();
            return;
        }
        DrawCollisionViewLabels();
        // 根元判定のつながりの数字(何歩目か・隅の数字)。
        DrawRootViewOverlay();
        // 置き場所の表と、マス・辺の名札(Hierarchy「建築」の欄「置き場所を見せる」)。
        DrawAimDebugOverlay();
        // 設定のテスト中の札とクイックホイール(2026-11-21)。
        DrawSettingTestOverlay();

        // 左上はライフ表示用に空けておき、フリービルドの時だけモード名を出す。
        // 操作の案内は常時の文章ではなく、下中央のガイド・右下の建築バー・照準の近くの札で状況に応じて出す。
        if (IsFreeBuildStage()) {
            DrawHudText(ImGui::GetForegroundDrawList(), HudFont::Body,
                ImVec2(vpX + HudPx(kHudMargin), vpY + HudPx(18.0f)), IM_COL32(255, 255, 255, 235), kHudTextFreeBuild, true);
        }

        if (DoesCurrentStageUseTimeLimit()) {
            DrawTimerUI();
        }
        // 審査会パネルの「HUD を隠す」の間は、やることリスト・ハート・進行バー・操作ガイド・建築バーを出さない
        // (照準・編集の札・形のお手本は遊ぶのに要るので残す)。
        const bool hudHidden = PresentationMode::IsHudHidden();
        if (!hudHidden) {
            DrawLessonUI();
        }
        // 俯瞰カメラの間は操作できないので、ハート・進行バーと操作の UI(照準・札・操作ガイド・建築バー)を出さない。
        if (!IsStageCueCameraPlaying()) {
            if (!hudHidden) {
                DrawLifeUI();
                DrawStageProgressBar();
            }
            // 審査会の観察カメラ(F4)の間は操作しないので、照準・札・操作ガイド・建築バーを出さない。
            const bool observing = IsPresentationObserving();
            if (!observing) {
                // 設定のテストのクイックホイールを開いている間は、照準をホイールの真ん中に重ねない(2026-11-21)。
                if (!m_settingWheelOpen) {
                    DrawBuildCursor();
                }
                DrawPadEditCursor();
                DrawEditPrompt();
                DrawDestroyPrompt();
            }
            if (!hudHidden && !observing) {
                DrawControlGuide(DrawBuildBar());
            }
            if (!observing) {
                DrawEditListUI();
            }
        }
        DrawGoalArrow();
        DrawStageTextUi();
        // やられた時の黒い丸(死因の帯はその上に出す)。
        DrawDeathIris();
        // 死因と警告は、ステージのテキストより手前に出す(帯で隠れないように)。
        DrawDeathMessageUI();
        DrawStageWarningUI();
        // 練習の説明の札と、画面の下寄りの今の行(いちばん手前。2026-11-26)。
        if (!IsStageCueCameraPlaying() && !IsPresentationObserving()) {
            DrawLessonCardUI();
        }
        if (m_isStageEditerRuntime) {
            DrawStageEditerRuntimeUI();
        }
        return;
    }

    // クリア画面とゲームオーバー画面(同じ作り。2026-11-06)。
    if (m_gameState == GameState::Clear || m_gameState == GameState::GameOver) {
        DrawClearScreen();
    }
}

void GameScene::DrawStageEditerRuntimeUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    ImGui::SetNextWindowPos(ImVec2(screenWidth * 0.5f - 195.0f, 64.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(390.0f, 210.0f), ImGuiCond_Always);
    ImGui::Begin("StageEditer Runtime", nullptr, ImGuiWindowFlags_NoCollapse);

    ImGui::Text("Runtime Scene: %s", GetCurrentStageDebugName());
    ImGui::TextWrapped("Edit StageLayout is protected. Save/Load targets the Runtime copy until Apply is confirmed.");
    ImGui::Text("Runtime File: %s", GetActiveStageLayoutFileName().c_str());

    if (ImGui::Button("Apply To Stage", ImVec2(150.0f, 0.0f))) {
        m_applyToStageConfirmOpen = true;
        m_applyStageLayoutSelected = true;
        ImGui::OpenPopup("Apply To Stage - Confirm");
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop", ImVec2(100.0f, 0.0f))) {
        StopStageEditerRuntime();
    }

    if (!m_stageEditerRuntimeMessage.empty()) {
        ImGui::TextWrapped("%s", m_stageEditerRuntimeMessage.c_str());
    }

    if (m_applyToStageConfirmOpen) {
        ImGui::OpenPopup("Apply To Stage - Confirm");
    }

    if (ImGui::BeginPopupModal("Apply To Stage - Confirm", &m_applyToStageConfirmOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Apply selected Runtime changes to the Edit Scene.");
        ImGui::Separator();
        ImGui::Text("Target Edit Scene : %s", GetCurrentStageDebugName());
        ImGui::Text("Runtime Scene     : %s_Runtime", GetCurrentStageDebugName());
        ImGui::Text("Change Count      : 1");
        ImGui::Separator();
        ImGui::Checkbox("Apply this change", &m_applyStageLayoutSelected);
        ImGui::Text("[Modified] StageLayout.txt");
        ImGui::BulletText("Before : %s", kStageLayoutFileName);
        ImGui::BulletText("After  : %s", GetActiveStageLayoutFileName().c_str());
        ImGui::BulletText("Delta  : Runtime StageLayout file content");
        ImGui::BulletText("Source : StageEditer Runtime");
        ImGui::BulletText("Reason : Apply To Stage was explicitly confirmed");
        ImGui::Separator();

        if (ImGui::Button("Apply To Stage", ImVec2(160.0f, 0.0f))) {
            if (m_applyStageLayoutSelected) {
                std::error_code ec;
                std::filesystem::copy_file(
                    GetActiveStageLayoutFileName(),
                    kStageLayoutFileName,
                    std::filesystem::copy_options::overwrite_existing,
                    ec);
                m_stageEditerRuntimeMessage = ec
                    ? "Apply failed: StageLayout.txt was not changed."
                    : "Apply completed: selected change was written to StageLayout.txt.";
            }
            else {
                m_stageEditerRuntimeMessage = "Apply completed: no changes were selected.";
            }
            m_applyToStageConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            m_stageEditerRuntimeMessage = "Apply canceled: Edit Scene was not changed.";
            m_applyToStageConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::End();
}

void GameScene::StopStageEditerRuntime()
{
    if (!m_isStageEditerRuntime) {
        return;
    }

    std::error_code ec;
    std::filesystem::remove(GetActiveStageLayoutFileName(), ec);
    StageSelection::ClearStageEditerRuntime();
    LoadingScene::RequestSceneChangeWithLoading("StageEditorScene");
}

// -----------------------------
//  StageEditer エディタモードの Play / Stop。
//  Play: GameObject 更新の凍結を解除し、Player を spawn へ戻してゲーム進行を開始する。
//  Stop: Player を spawn へスナップして再凍結する。ピース編集(BuildingManager)は保持される。
// -----------------------------
void GameScene::EnterEditorPlay()
{
    SetGameObjectUpdateEnabled(true);
    m_pauseUiState = PauseUiState::Gameplay;
    RestartStage();
}

void GameScene::SetEditorPlayOverrides(bool hasSpawn, const Vector3& spawnPos,
                                       bool hasGoal, const Vector3& goalPos)
{
    m_hasEditorSpawnOverride = hasSpawn;
    m_editorSpawnOverride = spawnPos;

    if (hasGoal) {
        m_goalPosition = goalPos;
        // マーカー(半セル幅)に「乗れば」クリアになるよう到達半径を少し広げる。
        m_goalReachRadius = std::max(m_defaultGoalReachRadius, m_buildGridSpacing * 0.25f);
    }
    else {
        m_goalPosition = m_stageGoalPosition;
        m_goalReachRadius = m_defaultGoalReachRadius;
    }

    // 目印 GameObject もマーカー位置へ合わせておく(GameView の見た目用)。
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(m_goalPosition.x, m_goalPosition.y + kStageMarkerHeight * 0.5f, m_goalPosition.z));
    }
    if (m_startMarkerObject) {
        const Vector3 s = hasSpawn ? spawnPos : m_stageSpawnPosition;
        m_startMarkerObject->GetTransform().SetPosition(
            Vector3(s.x, s.y + kStageMarkerHeight * 0.5f, s.z));
    }
}

void GameScene::MoveGoalFlagTo(const Vector3& goalPos)
{
    // 到達判定の位置も旗と同じ所にする(見た目と判定をずらさない)。
    m_goalPosition = goalPos;
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(goalPos.x, goalPos.y + kStageMarkerHeight * 0.5f, goalPos.z));
    }
}

void GameScene::ExitEditorPlay()
{
    RestartStage();
    SetGameObjectUpdateEnabled(false);
}

void GameScene::DrawPauseAndSettingsUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    m_padConfirmConsumed = false;

    constexpr ImGuiWindowFlags shellFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, screenHeight), ImGuiCond_Always);
    // UIの大きさ(2026-11-24): ポーズ・設定・確かめる窓の文字と余白に同じ倍率を掛ける(寸法は MenuPx)。
    MenuScaleScope menuScale;
    ImGui::Begin("##PauseSettingsShell", nullptr, shellFlags);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + screenWidth, min.y + screenHeight);
    drawList->AddRectFilledMultiColor(
        min,
        max,
        IM_COL32(9, 42, 62, 244),
        IM_COL32(10, 12, 31, 244),
        IM_COL32(13, 62, 110, 244),
        IM_COL32(9, 9, 24, 244));

    if (m_pauseUiState == PauseUiState::PauseMenu) {
        DrawPauseMenuUI();
    }
    else {
        DrawSettingsUI();
    }

    DrawConfirmDialogUI();
    ImGui::End();
    DrawPadBindWaitOverlay();
    // 更新(UpdatePauseUiInput)でコントローラーの入力を使った印は、このフレームの描画まで。
    m_settingsPadConsumed = false;
}

void GameScene::DrawPauseMenuUI()
{
    ImGui::SetCursorPos(ImVec2(MenuPx(96.0f), MenuPx(92.0f)));
    // 拡大(SetWindowFontScale)ではなく、そのサイズで焼いたHUDフォントで描いてにじませない。
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Large));
    ImGui::Text("%s", reinterpret_cast<const char*>(u8"ポーズ"));
    ImGui::PopFont();

    ImGui::SetCursorPos(ImVec2(MenuPx(96.0f), MenuPx(170.0f)));
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, MenuPx(7.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(MenuPx(24.0f), MenuPx(14.0f)));

    // コントローラー: 十字ボタン・左スティックで選び、A で決定(docs/コントローラー対応_仕様書.md §2.2)。
    // 選んでいる項目は明るい色にする(コントローラーを使っている時だけ)。
    const auto& pad = GamepadInput::GetInstance();
    // 「ステージセレクトへ」はエディタの Play でも出す(エディタを閉じて移る。2026-12-01 依頼者「エディタにも全部の機能を」)。
    const bool showStageSelect = true;
    const int kPauseItemCount = showStageSelect ? 5 : 4;
    // 決めた後の黒いフェードの間は、もう選ばせない(項目は出したまま)。
    const bool acceptInput = !m_clearActionPending;
    if (acceptInput && m_confirmDialog == PauseConfirmDialog::None) {
        if (pad.MenuUp() || pad.IsTriggered(PadButton::LB)) {   // RB / LB でも上下(2026-12-10 依頼者・案X)
            m_pauseMenuIndex = (m_pauseMenuIndex + kPauseItemCount - 1) % kPauseItemCount;
            SoundManager::PlaySE(SeId::UiSelect);
        }
        else if (pad.MenuDown() || pad.IsTriggered(PadButton::RB)) {
            m_pauseMenuIndex = (m_pauseMenuIndex + 1) % kPauseItemCount;
            SoundManager::PlaySE(SeId::UiSelect);
        }
    }
    const bool padConfirm = acceptInput && m_confirmDialog == PauseConfirmDialog::None && pad.MenuConfirm();
    const bool showPadSelection = pad.IsLastUsedPad();
    const auto menuButton = [&](const char* label, int index) {
        const bool selected = showPadSelection && index == m_pauseMenuIndex;
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.95f, 0.72f, 0.18f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.08f, 0.08f, 0.12f, 1.0f));
        }
        bool pressed = ImGui::Button(label, ImVec2(MenuPx(330.0f), MenuPx(52.0f)));
        if (selected) {
            ImGui::PopStyleColor(2);
        }
        if (padConfirm && index == m_pauseMenuIndex) {
            pressed = true;
            m_padConfirmConsumed = true;   // 同じフレームに開く確認の窓で、続けて「はい」にしない
        }
        return pressed && acceptInput;
    };
    if (menuButton(reinterpret_cast<const char*>(u8"つづける"), 0)) {
        ResumeGameplay();
    }
    if (menuButton(reinterpret_cast<const char*>(u8"設定"), 1)) {
        OpenSettings();
    }
    if (menuButton(reinterpret_cast<const char*>(u8"最初からやり直す"), 2)) {
        m_confirmDialog = PauseConfirmDialog::Restart;
    }
    if (showStageSelect && menuButton(reinterpret_cast<const char*>(u8"ステージセレクトへ"), 3)) {
        m_confirmDialog = PauseConfirmDialog::ReturnToStageSelect;
    }
    if (menuButton(reinterpret_cast<const char*>(u8"タイトルへ戻る"), showStageSelect ? 4 : 3)) {
        m_confirmDialog = PauseConfirmDialog::ReturnToTitle;
    }

    ImGui::PopStyleVar(2);
    ImGui::EndGroup();
}

// 設定画面の文字(日本語。11/09 依頼者指摘で英語から直した)。
#define SETTINGS_JP(text) reinterpret_cast<const char*>(u8##text)

namespace
{
// コントローラーのタブの行の名前(右の説明欄の見出しは HUD のフォントなので、ステージに入る時に字を焼く)。
const char* const kPadRowSensitivityX = SETTINGS_JP("右スティックの感度(X)");
const char* const kPadRowSensitivityY = SETTINGS_JP("右スティックの感度(Y)");
const char* const kPadRowEditSensitivityX = SETTINGS_JP("編集の感度(X)");
const char* const kPadRowEditSensitivityY = SETTINGS_JP("編集の感度(Y)");
const char* const kPadRowInvertY = SETTINGS_JP("右スティックの上下を逆にする");
const char* const kPadRowDeadZoneLeft = SETTINGS_JP("左スティックのデッドゾーン");
const char* const kPadRowDeadZoneRight = SETTINGS_JP("右スティックのデッドゾーン");
const char* const kPadRowReset = SETTINGS_JP("コントローラーの設定を初めに戻す");

// 設定画面の色。選んでいる行の枠はポーズの選んでいる項目と同じ黄色。
constexpr ImU32 kSettingsRowFill = IM_COL32(255, 255, 255, 14);
constexpr ImU32 kSettingsRowSelectedFill = IM_COL32(18, 26, 46, 235);
constexpr ImU32 kSettingsRowFrame = IM_COL32(255, 214, 60, 255);
constexpr ImU32 kSettingsLabel = IM_COL32(200, 206, 222, 255);
constexpr ImU32 kSettingsLabelSelected = IM_COL32(255, 255, 255, 255);

// 割り当てたボタンの形を描く(十字ボタンは押す向きの腕を黄色くする)。None は「なし」。
void DrawSettingsPadGlyph(ImDrawList* drawList, const ImVec2& center, float height, PadButton button, ImU32 noneColor)
{
    if (button == PadButton::None) {
        const char* text = SETTINGS_JP("なし");
        const ImVec2 size = ImGui::CalcTextSize(text);
        drawList->AddText(ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), noneColor, text);
        return;
    }
    const std::string name = GamepadInput::GetButtonName(button);
    const bool dpad = name.rfind("DPad", 0) == 0;
    const bool round = (name == "A" || name == "B" || name == "X" || name == "Y");
    const float width = (round || dpad) ? height
        : std::max(height * 1.3f, std::ceil(CalcHudTextSize(HudFont::Small, name.c_str()).x) + HudPx(16.0f));
    const ImVec2 p0(std::floor(center.x - width * 0.5f), std::floor(center.y - height * 0.5f));
    DrawHudPadButton(drawList, p0, width, height, dpad ? "DPad" : name);
    if (dpad) {
        const ImU32 yellow = IM_COL32(255, 214, 40, 255);
        const float arm = height * 0.36f;
        const float thick = height * 0.14f;
        if (button == PadButton::DPadUp) drawList->AddRectFilled(ImVec2(center.x - thick, center.y - arm), ImVec2(center.x + thick, center.y - thick), yellow);
        if (button == PadButton::DPadDown) drawList->AddRectFilled(ImVec2(center.x - thick, center.y + thick), ImVec2(center.x + thick, center.y + arm), yellow);
        if (button == PadButton::DPadLeft) drawList->AddRectFilled(ImVec2(center.x - arm, center.y - thick), ImVec2(center.x - thick, center.y + thick), yellow);
        if (button == PadButton::DPadRight) drawList->AddRectFilled(ImVec2(center.x + thick, center.y - thick), ImVec2(center.x + arm, center.y + thick), yellow);
    }
}

// ボタンの左にコントローラーのボタンの形を添える(コントローラーを使っている時だけ)。
bool SettingsButtonWithPadGlyph(const char* label, const char* id, const ImVec2& size, const char* padName, bool showPad)
{
    const std::string text = std::string(showPad ? "      " : "") + label + "###" + id;
    const bool clicked = ImGui::Button(text.c_str(), size);
    if (showPad && padName) {
        const ImVec2 itemMin = ImGui::GetItemRectMin();
        const ImVec2 itemMax = ImGui::GetItemRectMax();
        const float h = std::min(MenuPx(26.0f), (itemMax.y - itemMin.y) - MenuPx(12.0f));
        const ImVec2 center(itemMin.x + MenuPx(14.0f) + h * 0.5f, (itemMin.y + itemMax.y) * 0.5f);
        DrawSettingsPadGlyph(ImGui::GetWindowDrawList(), center, h, GamepadInput::ButtonFromName(padName), kSettingsLabel);
    }
    return clicked;
}

// ---- 設定画面の行の共通の部品(どのタブも、コントローラーのタブと同じ作り。2026-11-11 依頼者確定) ----
//  左に行の一覧(選んでいる行は黄色い枠)、右に選んでいる行の説明。
float SettingsRowHeight() { return MenuPx(44.0f); }   // 行の高さ(UIの大きさを掛ける)

struct SettingsRowRect
{
    ImVec2 p0;
    ImVec2 p1;
    float valueX = 0.0f;
    float valueWidth = 0.0f;
    float controlY = 0.0f;
    bool hovered = false;
};

void GetSettingsListRect(ImVec2& outPos, ImVec2& outSize)
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    outPos = ImVec2(MenuPx(110.0f), MenuPx(150.0f));
    outSize = ImVec2(std::min(MenuPx(780.0f), screenWidth * 0.55f), std::max(MenuPx(240.0f), screenHeight - outPos.y - MenuPx(100.0f)));
}

// 見出し(移動・建築など)。前の行と違う時だけ出す。
void DrawSettingsSection(const char* section, std::string& lastSection, bool first)
{
    if (lastSection == section) {
        return;
    }
    if (*section) {
        ImGui::Dummy(ImVec2(0.0f, first ? 0.0f : MenuPx(8.0f)));
        ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
        ImGui::Text("%s", section);
        ImGui::PopFont();
    }
    else {
        ImGui::Dummy(ImVec2(0.0f, MenuPx(14.0f)));
    }
    lastSection = section;
}

// 行の下地と名前を描き、値の欄の場所を返す。
SettingsRowRect BeginSettingsRow(const char* label, bool selected)
{
    SettingsRowRect r;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rowWidth = ImGui::GetContentRegionAvail().x - MenuPx(6.0f);
    const float valueOffset = std::min(MenuPx(360.0f), rowWidth * 0.48f);
    r.p0 = ImGui::GetCursorScreenPos();
    r.p1 = ImVec2(r.p0.x + rowWidth, r.p0.y + SettingsRowHeight());
    r.valueX = r.p0.x + valueOffset;
    r.valueWidth = rowWidth - valueOffset - MenuPx(14.0f);
    r.controlY = r.p0.y + (SettingsRowHeight() - ImGui::GetFrameHeight()) * 0.5f;
    r.hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(r.p0, r.p1);
    drawList->AddRectFilled(r.p0, r.p1, selected ? kSettingsRowSelectedFill : kSettingsRowFill, MenuPx(8.0f));
    drawList->AddText(ImVec2(r.p0.x + MenuPx(18.0f), r.p0.y + (SettingsRowHeight() - ImGui::GetFontSize()) * 0.5f),
        selected ? kSettingsLabelSelected : kSettingsLabel, label);
    return r;
}

// 選んでいる行を黄色い枠で囲い、次の行へ進む。
void EndSettingsRow(const SettingsRowRect& r, bool selected, bool scrollTo)
{
    if (selected) {
        ImGui::GetWindowDrawList()->AddRect(ImVec2(r.p0.x - 1.0f, r.p0.y - 1.0f), ImVec2(r.p1.x + 1.0f, r.p1.y + 1.0f),
            kSettingsRowFrame, MenuPx(9.0f), 0, MenuPx(3.0f));
    }
    ImGui::SetCursorScreenPos(r.p0);
    ImGui::Dummy(ImVec2(r.p1.x - r.p0.x, SettingsRowHeight()));
    if (selected && scrollTo) {
        ImGui::SetScrollHereY(0.5f);
    }
    ImGui::Dummy(ImVec2(0.0f, MenuPx(2.0f)));
}

// 右の説明欄。見出しは選んでいる行の名前。
void DrawSettingsHelpPane(const ImVec2& listPos, const ImVec2& listSize, const char* title, const char* body, const std::string& extra)
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float helpX = listPos.x + listSize.x + MenuPx(40.0f);
    ImGui::SetCursorPos(ImVec2(helpX, listPos.y + MenuPx(6.0f)));
    ImGui::BeginChild("##SettingsHelpPane", ImVec2(std::max(MenuPx(200.0f), screenWidth - helpX - MenuPx(60.0f)), listSize.y), false);
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
    ImGui::TextWrapped("%s", title);
    ImGui::PopFont();
    ImGui::Spacing();
    ImGui::TextWrapped("%s", body);
    if (!extra.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", extra.c_str());
    }
    ImGui::EndChild();
}

// 行の上下・値の左右・決定(コントローラーの十字/スティック/A と、キーボードの矢印/Enter)。
struct SettingsNav
{
    int row = 0;
    int step = 0;
    bool confirm = false;
};
SettingsNav ReadSettingsNav(bool padFree, bool keyboardFree)
{
    SettingsNav nav;
    const auto& pad = GamepadInput::GetInstance();
    if (padFree) {
        nav.row += (pad.MenuDown() ? 1 : 0) - (pad.MenuUp() ? 1 : 0);
        nav.step += (pad.MenuRight() ? 1 : 0) - (pad.MenuLeft() ? 1 : 0);
        nav.confirm = nav.confirm || pad.MenuConfirm();
    }
    if (keyboardFree) {
        nav.row += (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true) ? 1 : 0);
        nav.step += (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true) ? 1 : 0) - (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) ? 1 : 0);
        nav.confirm = nav.confirm || ImGui::IsKeyPressed(ImGuiKey_Enter, false);
    }
    return nav;
}
}

// -----------------------------
//  ステージ内の練習の文(STEP)のコントローラー版(11/10 依頼者指示)。
//  文に「左クリック」「F を押そう」と書いてあると、コントローラーで遊ぶ人に合わない。
//  ・STEP の padtext= があればそれを使う(依頼者がファイルに書く)。
//  ・無ければ、下の対応表に今の文と同じ文があればその文を使う(ファイルを書き換えずに済ませるための仮の表)。
//  ・{BuildWall} のような {操作名} は、キーボードの時はキーの名前、コントローラーの時はボタンの名前に置き換える。
// -----------------------------
namespace {
struct StepPadText { const char8_t* keyboard; const char8_t* pad; };
constexpr StepPadText kStepPadTexts[] = {
    // 2026-12-10 依頼者(案X): コントローラーは RB / LB で種類を選び、RT で置く・決める。
    { u8"T を押して、壁の建築モードにしよう",
      u8"{CycleBuild} / {CycleBuildPrev} を押して、壁の建築モードにしよう" },
    { u8"黄色い所を見て、左クリックで壁を置こう（動く壁が止まる）",
      u8"黄色い所を見て、{ConfirmEdit} で壁を置こう（動く壁が止まる）" },
    { u8"マウスホイールを回して、床に切り替えよう（V でもOK）",
      u8"{CycleBuild} / {CycleBuildPrev} で、床に切り替えよう" },
    { u8"ホイールで階段に切り替えよう（R でもOK）",
      u8"{CycleBuild} / {CycleBuildPrev} で、階段に切り替えよう" },
    { u8"木目の壁を見て F を押そう（灰色の壁は編集できない）",
      u8"木目の壁を見て {Edit} を押そう（灰色の壁は編集できない）" },
    { u8"ホイールで「形のお手本」を選んでみよう",
      u8"{CycleBuild} / {CycleBuildPrev} で「形のお手本」を選んでみよう" },
    { u8"扉を開けよう（黄色いマスがお手本。なぞって離す ／ お手本なら F で決定）",
      u8"扉を開けよう（黄色いマスがお手本。{ConfirmEdit} を押したままなぞって離す ／ お手本なら {ConfirmEdit} で決定）" },
    { u8"木目の床を見て F、黄色いマスを開けて下へ降りよう",
      u8"木目の床を見て {Edit}、黄色いマスを開けて下へ降りよう" },
};
}

std::string GetStepPadTemplate(const StepDef& step)
{
    if (!step.padText.empty()) {
        return step.padText;
    }
    for (const StepPadText& entry : kStepPadTexts) {
        if (step.text == reinterpret_cast<const char*>(entry.keyboard)) {
            return reinterpret_cast<const char*>(entry.pad);
        }
    }
    return std::string();
}

std::string ExpandInputTokens(const std::string& text, bool pad)
{
    const auto& settings = GameSettings::GetInstance();
    std::string result;
    for (std::size_t i = 0; i < text.size();) {
        const std::size_t close = (text[i] == '{') ? text.find('}', i) : std::string::npos;
        if (close == std::string::npos) {
            result += text[i++];
            continue;
        }
        const std::string name = text.substr(i + 1, close - i - 1);
        InputAction action = InputAction::Count;
        for (int a = 0; a < static_cast<int>(InputAction::Count); ++a) {
            if (name == GameSettings::GetActionName(static_cast<InputAction>(a))) {
                action = static_cast<InputAction>(a);
            }
        }
        if (action == InputAction::Count) {
            result += text.substr(i, close - i + 1);   // 知らない名前はそのまま
        }
        else if (pad) {
            const PadButton button = settings.GetPadBinding(action);
            if (button == PadButton::DPadUp || button == PadButton::DPadDown
                || button == PadButton::DPadLeft || button == PadButton::DPadRight) {
                result += reinterpret_cast<const char*>(u8"十字ボタン");
            }
            else if (button == PadButton::LStick || button == PadButton::RStick) {
                result += (button == PadButton::LStick) ? reinterpret_cast<const char*>(u8"左スティック押し込み")
                                                          : reinterpret_cast<const char*>(u8"右スティック押し込み");
            }
            else if (button == PadButton::None) {
                // 割り当ての無い操作(初めは壁・床・階段のボタンが無い。2026-12-10 案X): 建築なら RB / LB で持てると書く。
                if (action == InputAction::BuildWall || action == InputAction::BuildFloor || action == InputAction::BuildStair) {
                    result += GamepadInput::GetButtonName(settings.GetPadBinding(InputAction::CycleBuild));
                    result += " / ";
                    result += GamepadInput::GetButtonName(settings.GetPadBinding(InputAction::CycleBuildPrev));
                }
                else {
                    result += reinterpret_cast<const char*>(u8"（割り当て無し）");
                }
            }
            else {
                result += GamepadInput::GetButtonName(button);
            }
        }
        else {
            result += GetHudKeyLabel(settings.GetBinding(action));
        }
        i = close + 1;
    }
    return result;
}

// 今出す文: コントローラーを最後に使っていて、コントローラー版の文があればそれ。{操作名} は置き換える。
std::string GetStepDisplayText(const StepDef& step)
{
    const bool pad = GamepadInput::GetInstance().IsLastUsedPad();
    if (pad) {
        const std::string padText = GetStepPadTemplate(step);
        if (!padText.empty()) {
            return ExpandInputTokens(padText, true);
        }
    }
    return ExpandInputTokens(step.text, pad);
}

const char* GetPadButtonDisplayNameJp(PadButton button)
{
    switch (button) {
    case PadButton::View: return SETTINGS_JP("ビュー");
    case PadButton::Menu: return SETTINGS_JP("メニュー");
    case PadButton::LStick: return SETTINGS_JP("左スティック押し込み");
    case PadButton::RStick: return SETTINGS_JP("右スティック押し込み");
    case PadButton::DPadUp: return SETTINGS_JP("十字ボタン上");
    case PadButton::DPadDown: return SETTINGS_JP("十字ボタン下");
    case PadButton::DPadLeft: return SETTINGS_JP("十字ボタン左");
    case PadButton::DPadRight: return SETTINGS_JP("十字ボタン右");
    case PadButton::None: return SETTINGS_JP("なし");
    default: return GamepadInput::GetButtonName(button);
    }
}

void RequestSettingsScreenGlyphs()
{
    for (const char* text : {
             SETTINGS_JP("ゲーム サウンド マウス キーボード コントローラー"),
             SETTINGS_JP("移動 建築 編集 全般 そのほか スティック ボタンの割り当て"),
             SETTINGS_JP("どれかボタンを押してください"),
             SETTINGS_JP("に割り当てます でやめる"),
             SETTINGS_JP("保存していない変更があります"),
             SETTINGS_JP("ポーズ つづける 設定 最初からやり直す タイトルへ戻る"),
             SETTINGS_JP("ステージセレクトへ戻りますか？"),
             SETTINGS_JP("十字ボタン 左右 スティック押し込み Lスティック Rスティック"),
             kPadRowSensitivityX, kPadRowSensitivityY, kPadRowEditSensitivityX, kPadRowEditSensitivityY,
             kPadRowInvertY, kPadRowDeadZoneLeft, kPadRowDeadZoneRight, kPadRowReset }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
    for (InputAction action : kPadSettingsBindActions) {
        ImGuiSystem::RequestHudGlyphs(GameSettings::GetPadActionDisplayName(action));
    }
    // ほかのタブの右の説明欄の見出し(行の名前。2026-11-11 にコントローラーのタブと同じ作りにした)。
    for (int i = 0; i < static_cast<int>(InputAction::Count); ++i) {
        ImGuiSystem::RequestHudGlyphs(GameSettings::GetActionDisplayName(static_cast<InputAction>(i)));
    }
    for (const char* text : { kUiDifficultyLabel, SETTINGS_JP("カメラの感度(横) カメラの感度(縦)"),
             SETTINGS_JP("キーの割り当てを初めに戻す") }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
    // 「ゲーム」タブの行の名前と選ぶボタン(2026-11-17・11-19 に足した行。焼いていないと文字化けする。2026-11-19 依頼者指摘)。
    for (const char* text : {
             SETTINGS_JP("ダッシュの入力 ダッシュのカメラの揺れ 建築のボタンの長押し 編集の視点 ダッシュで視野を広げる"),
             SETTINGS_JP("切り替え 押している間 オン オフ 置く 置かない Fortnite カーソル") }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
    // 設定のテストの札・クイックホイール・プレビュー(2026-11-21)。
    for (const char* text : {
             SETTINGS_JP("テスト中: （）% クイックホイール 設定に戻る 切り替え この設定に決める キャンセル 設定のテスト"),
             SETTINGS_JP("右スティックで選ぶ 決める 閉じる ↑↓←→ / マウス 選ぶ Enter / クリック Tab / Esc"),
             SETTINGS_JP("設定画面のこの行へ戻ります。試している値は「保存していない変更」として残り、保存すると入ります。"),
             SETTINGS_JP("もう一方に切り替えて、すぐ試せます。今: と、テストの前の値を入れ替えて比べます。"),
             SETTINGS_JP("を、この設定だけ保存して、テストを終えます。に戻して"),
             SETTINGS_JP("テスト プレビュー 0123456789") }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
}

void GameScene::DrawSettingsUI()
{
    if (!m_hasEditingSettings) {
        OpenSettings();
    }

    ImGui::SetCursorPos(ImVec2(MenuPx(72.0f), MenuPx(28.0f)));
    ImGui::BeginGroup();
    const struct TabDef {
        SettingsTab tab;
        const char* label;
    } tabs[] = {
        { SettingsTab::Game, SETTINGS_JP("ゲーム") },
        { SettingsTab::Audio, SETTINGS_JP("サウンド") },
        { SettingsTab::Mouse, SETTINGS_JP("マウス") },
        { SettingsTab::KeyboardControls, SETTINGS_JP("キーボード") },
        { SettingsTab::Controller, SETTINGS_JP("コントローラー") },
    };

    // コントローラー: LB / RB でタブ、Y で保存、X でキャンセル(B で戻るは UpdatePauseUiInput)。
    const bool padFree = m_confirmDialog == PauseConfirmDialog::None
        && m_waitingPadBindAction == InputAction::Count && !m_settingsPadConsumed;
    if (padFree) {
        const auto& pad = GamepadInput::GetInstance();
        const int tabCount = static_cast<int>(std::size(tabs));
        int tabIndex = 0;
        for (int i = 0; i < tabCount; ++i) {
            if (tabs[i].tab == m_settingsTab) tabIndex = i;
        }
        if (pad.IsTriggered(PadButton::LB) || pad.IsTriggered(PadButton::RB)) {
            tabIndex = (tabIndex + (pad.IsTriggered(PadButton::RB) ? 1 : tabCount - 1)) % tabCount;
            m_settingsTab = tabs[tabIndex].tab;
            SoundManager::PlaySE(SeId::UiSelect);
        }
        if (pad.IsTriggered(PadButton::Y)) {
            if (HasUnsavedSettings()) m_confirmDialog = PauseConfirmDialog::SaveSettings;
            else m_keyConfigMessage = SETTINGS_JP("変更はありません。");
            SoundManager::PlaySE(SeId::UiSelect);
        }
        else if (pad.IsTriggered(PadButton::X) && HasUnsavedSettings()) {
            m_confirmDialog = PauseConfirmDialog::DiscardEdits;
            SoundManager::PlaySE(SeId::UiSelect);
        }
        else if (pad.IsTriggered(PadButton::LT) && GetSelectedPreviewName()) {
            TogglePreview();   // プレビュー(2026-11-21)
        }
        else if (pad.IsTriggered(PadButton::RT) && GetSelectedSettingTestId() != SettingTestId::None) {
            BeginSettingTest();   // テスト(2026-11-21)。今のゲームに戻る
        }
    }
    // キーボード: T でテスト、P でプレビュー(キーの割り当てを待っている間・確認の窓の間は使わない)。
    if (m_confirmDialog == PauseConfirmDialog::None && m_waitingForInputAction == InputAction::Count
        && m_waitingPadBindAction == InputAction::Count && m_pauseUiState == PauseUiState::Settings) {
        auto& keys = CDirectInput::GetInstance();
        if (keys.CheckKeyBufferTrigger(DIK_P) && GetSelectedPreviewName()) {
            TogglePreview();
        }
        else if (keys.CheckKeyBufferTrigger(DIK_T) && GetSelectedSettingTestId() != SettingTestId::None) {
            BeginSettingTest();
        }
    }
    // 選んでいる行がプレビューの行でなくなったら、流している映像を止める。
    if (!m_previewName.empty() && m_previewName != "test") {
        const char* previewName = GetSelectedPreviewName();
        if (!previewName || m_previewName != previewName) {
            ClosePreview();
        }
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, MenuPx(7.0f));
    for (const TabDef& tab : tabs) {
        if (tab.tab != SettingsTab::Game) {
            ImGui::SameLine();
        }
        const bool selected = (m_settingsTab == tab.tab);
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.78f, 0.80f, 0.94f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.04f, 0.05f, 0.10f, 1.0f));
        }
        if (ImGui::Button(tab.label, ImVec2(tab.tab == SettingsTab::Controller ? MenuPx(170.0f) : MenuPx(130.0f), MenuPx(42.0f)))) {
            m_settingsTab = tab.tab;
        }
        if (selected) {
            ImGui::PopStyleColor(2);
        }
    }
    ImGui::PopStyleVar();
    // コントローラーの時は、タブの両側に LB / RB の札を出す。
    if (GamepadInput::GetInstance().IsLastUsedPad()) {
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImVec2 groupMin = ImGui::GetItemRectMin();
        const ImVec2 groupMax = ImGui::GetItemRectMax();
        const float y = (groupMin.y + groupMax.y) * 0.5f;
        DrawSettingsPadGlyph(drawList, ImVec2(ImGui::GetWindowPos().x + MenuPx(40.0f), y), MenuPx(24.0f), PadButton::LB, kSettingsLabel);
        DrawSettingsPadGlyph(drawList, ImVec2(groupMax.x + MenuPx(34.0f), y), MenuPx(24.0f), PadButton::RB, kSettingsLabel);
    }
    ImGui::EndGroup();

    const char* heading = SETTINGS_JP("ゲーム");
    for (const TabDef& tab : tabs) {
        if (tab.tab == m_settingsTab) heading = tab.label;
    }
    ImGui::SetCursorPos(ImVec2(MenuPx(96.0f), MenuPx(105.0f)));
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
    ImGui::Text("%s", heading);
    ImGui::PopFont();

    if (m_settingsTab == SettingsTab::Mouse) {
        DrawMouseSettingsUI();
    }
    else if (m_settingsTab == SettingsTab::Controller) {
        DrawControllerSettingsUI();
    }
    else if (m_settingsTab == SettingsTab::KeyboardControls) {
        DrawKeyboardControlsUI();
    }
    else if (m_settingsTab == SettingsTab::Game) {
        DrawGameSettingsUI();
    }
    else {
        ImGui::SetCursorPos(ImVec2(MenuPx(120.0f), MenuPx(180.0f)));
        ImGui::TextDisabled("%s", kUiNoSettingsInTab);
    }

    DrawSettingsFooterUI();
}

// -----------------------------
//  設定画面の下: 保存 / キャンセル / 戻る(11/09 依頼者指摘)。
//  保存 … 確かめてから、変えた値を決めてファイルへ書く。
//  キャンセル … 確かめてから、変えた値を捨てて保存してある値へ戻す(画面はそのまま)。
//  戻る … ポーズへ。保存していない変更があれば「保存して戻る / 保存せずに戻る / やめる」を聞く。
// -----------------------------
void GameScene::DrawSettingsFooterUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const bool showPad = GamepadInput::GetInstance().IsLastUsedPad();
    const bool dirty = HasUnsavedSettings();
    const ImVec2 buttonSize(MenuPx(170.0f), MenuPx(46.0f));
    const float gap = MenuPx(10.0f);
    const float top = screenHeight - MenuPx(76.0f);
    // テスト・プレビュー(2026-11-21)と、保存・キャンセル・戻るの5つ。
    const float left = screenWidth - MenuPx(64.0f) - buttonSize.x * 5.0f - gap * 4.0f;

    // 左に、保存していない変更があることか、直前の操作の結果を出す。
    ImGui::SetCursorPos(ImVec2(MenuPx(96.0f), top + MenuPx(12.0f)));
    if (dirty) {
        ImGui::TextColored(ImVec4(1.0f, 0.84f, 0.24f, 1.0f), "%s", SETTINGS_JP("保存していない変更があります"));
    }
    else if (!m_keyConfigMessage.empty() && m_settingsTab != SettingsTab::KeyboardControls) {
        ImGui::TextDisabled("%s", m_keyConfigMessage.c_str());
    }

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, MenuPx(7.0f));
    ImGui::SetCursorPos(ImVec2(left, top));
    // テスト: 選んでいる行の値だけを今のゲームに入れて試す。プレビュー: 選んでいる行の映像を右に流す(使えない行では暗くする)。
    ImGui::BeginDisabled(GetSelectedSettingTestId() == SettingTestId::None);
    if (SettingsButtonWithPadGlyph(showPad ? SETTINGS_JP("テスト") : SETTINGS_JP("テスト (T)"), "SettingsTest", buttonSize, "RT", showPad)) {
        BeginSettingTest();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, gap);
    ImGui::BeginDisabled(GetSelectedPreviewName() == nullptr);
    if (SettingsButtonWithPadGlyph(showPad ? SETTINGS_JP("プレビュー") : SETTINGS_JP("プレビュー (P)"), "SettingsPreview", buttonSize, "LT", showPad)) {
        TogglePreview();
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, gap);
    ImGui::BeginDisabled(!dirty);
    if (SettingsButtonWithPadGlyph(SETTINGS_JP("保存"), "SettingsSave", buttonSize, "Y", showPad)) {
        m_confirmDialog = PauseConfirmDialog::SaveSettings;
    }
    ImGui::SameLine(0.0f, gap);
    if (SettingsButtonWithPadGlyph(SETTINGS_JP("キャンセル"), "SettingsCancel", buttonSize, "X", showPad)) {
        m_confirmDialog = PauseConfirmDialog::DiscardEdits;
    }
    ImGui::EndDisabled();
    ImGui::SameLine(0.0f, gap);
    if (SettingsButtonWithPadGlyph(SETTINGS_JP("戻る"), "SettingsBack", buttonSize, "B", showPad)) {
        StepBackPauseUi();
    }
    ImGui::PopStyleVar();
}

// -----------------------------
//  設定画面の GAME タブ。ゲームモード(難易度)を選ぶ。
//  保存を押すまでは m_editingSettings の中だけが変わる(他の設定と同じ流儀)。
//  仕様: docs/ゲームモード_仕様.md
// -----------------------------
void GameScene::DrawGameSettingsUI()
{
    // 行は「ゲームモード（難易度）」「ダッシュの入力」「ダッシュのカメラの揺れ」(コントローラーのタブと同じ作り。
    // 上下で行、左右で選ぶ。2026-11-11・ダッシュの2行は 2026-11-17 依頼者確定)。
    // 「建築のボタンの長押し」「編集の視点」は 2026-11-19 依頼者確定。
    // 「ダッシュで視野を広げる」は 2026-12-04 依頼者確定(ほかの行の番号を変えないよう、いちばん下に足した)。
    constexpr int kRowCount = 6;
    const char* const labels[kRowCount] = {
        kUiDifficultyLabel, SETTINGS_JP("ダッシュの入力"), SETTINGS_JP("ダッシュのカメラの揺れ"),
        SETTINGS_JP("建築のボタンの長押し"), SETTINGS_JP("編集の視点"), SETTINGS_JP("ダッシュで視野を広げる") };
    const char* const dashToggleNames[2] = { SETTINGS_JP("切り替え"), SETTINGS_JP("押している間") };
    const char* const bobNames[2] = { SETTINGS_JP("オン"), SETTINGS_JP("オフ") };
    const char* const holdPlaceNames[2] = { SETTINGS_JP("置く"), SETTINGS_JP("置かない") };
    const char* const editViewNames[2] = { SETTINGS_JP("Fortnite"), SETTINGS_JP("カーソル") };
    GameSettingsSnapshot& s = m_editingSettings;
    // 行ごとの選んでいる番号(ボタンの並び順)と数。
    const auto choiceCount = [](int row) { return (row == 0) ? static_cast<int>(GameDifficulty::Count) : 2; };
    const auto getChoice = [&](int row) {
        if (row == 0) return static_cast<int>(s.difficulty);
        if (row == 1) return s.dashToggle ? 0 : 1;
        if (row == 2) return s.dashCameraBob ? 0 : 1;
        if (row == 3) return s.buildHoldPlace ? 0 : 1;
        if (row == 5) return s.dashFov ? 0 : 1;
        return s.fortniteEditView ? 0 : 1;
    };
    const auto setChoice = [&](int row, int index) {
        if (row == 0) s.difficulty = static_cast<GameDifficulty>(index);
        else if (row == 1) s.dashToggle = (index == 0);
        else if (row == 2) s.dashCameraBob = (index == 0);
        else if (row == 3) s.buildHoldPlace = (index == 0);
        else if (row == 5) s.dashFov = (index == 0);
        else s.fortniteEditView = (index == 0);
    };
    const auto choiceName = [&](int row, int index) -> const char* {
        if (row == 0) return GetDifficultyDisplayName(static_cast<GameDifficulty>(index));
        if (row == 1) return dashToggleNames[index];
        if (row == 2) return bobNames[index];
        if (row == 3) return holdPlaceNames[index];
        if (row == 5) return bobNames[index];
        return editViewNames[index];
    };

    const bool padFree = m_confirmDialog == PauseConfirmDialog::None && !m_settingsPadConsumed;
    const SettingsNav nav = ReadSettingsNav(padFree, m_confirmDialog == PauseConfirmDialog::None);
    m_gameSettingsRow = std::clamp(m_gameSettingsRow, 0, kRowCount - 1);
    if (nav.row != 0) {
        m_gameSettingsRow = std::clamp(m_gameSettingsRow + nav.row, 0, kRowCount - 1);
        SoundManager::PlaySE(SeId::UiSelect);
    }
    if (nav.step != 0) {
        const int index = std::clamp(getChoice(m_gameSettingsRow) + nav.step, 0, choiceCount(m_gameSettingsRow) - 1);
        setChoice(m_gameSettingsRow, index);
        SoundManager::PlaySE(SeId::UiSelect);
    }

    ImVec2 listPos, listSize;
    GetSettingsListRect(listPos, listSize);
    ImGui::SetCursorPos(listPos);
    ImGui::BeginChild("##GameSettingsList", listSize, false);
    const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    for (int rowIndex = 0; rowIndex < kRowCount; ++rowIndex) {
        const bool selected = (rowIndex == m_gameSettingsRow);
        const SettingsRowRect row = BeginSettingsRow(labels[rowIndex], selected);
        if (row.hovered && mouseMoved) {
            m_gameSettingsRow = rowIndex;
        }
        const int count = choiceCount(rowIndex);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, MenuPx(7.0f));
        const float buttonWidth = (row.valueWidth - MenuPx(6.0f) * static_cast<float>(count - 1)) / static_cast<float>(count);
        for (int index = 0; index < count; ++index) {
            const bool chosen = (getChoice(rowIndex) == index);
            ImGui::SetCursorScreenPos(ImVec2(row.valueX + (buttonWidth + MenuPx(6.0f)) * static_cast<float>(index), row.controlY));
            if (chosen) {
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.78f, 0.80f, 0.94f, 1.0f));
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.04f, 0.05f, 0.10f, 1.0f));
            }
            const char* name = choiceName(rowIndex, index);
            ImGui::PushID(rowIndex * 16 + index);
            if (ImGui::Button(name, ImVec2(buttonWidth, ImGui::GetFrameHeight()))) {
                setChoice(rowIndex, index);
                m_gameSettingsRow = rowIndex;
            }
            ImGui::PopID();
            if (chosen) {
                ImGui::PopStyleColor(2);
            }
        }
        ImGui::PopStyleVar();
        EndSettingsRow(row, selected, false);
    }
    ImGui::EndChild();

    std::string body;
    if (m_gameSettingsRow == 0) {
        body = std::string(GetDifficultyDescription(s.difficulty)) + "\n\n" + kUiDifficultyHelp;
    }
    else if (m_gameSettingsRow == 1) {
        body = SETTINGS_JP("切り替え: ダッシュのボタンを1回押すと走り続けます。"
            "もう一度押す・建築を持つ・止まると、走るのをやめます。\n"
            "押している間: ダッシュのボタンを押している間だけ走ります。\n\n"
            "どちらも、走っている間は建築を持ちません（やめると、持っていた建築に戻ります）。");
    }
    else if (m_gameSettingsRow == 2) {
        body = SETTINGS_JP("走っている間、足が着くたびにカメラが小さくうなずきます。\n"
            "画面の揺れが苦手な時はオフにしてください（照準はどちらでも揺れません）。");
    }
    else if (m_gameSettingsRow == 3) {
        body = SETTINGS_JP("置く: 建築のボタン（壁・床・階段）を押すとプレビューを持ち、長押しするとそのまま置きます。"
            "押し続けると続けて置きます。\n"
            "置かない: 押すとプレビューを持つだけです。置くには、もう一度押します。\n\n"
            "どちらも、プレビュー中に同じボタンを押すと置きます。");
    }
    else if (m_gameSettingsRow == 5) {
        body = SETTINGS_JP("ダッシュを始めると、少しだけ視野が広がり、速く走っている感じが出ます（やめると戻ります）。\n"
            "画面が広がるのが苦手な時はオフにしてください。");
    }
    else {
        body = SETTINGS_JP("Fortnite: 編集中もカメラが回ります。画面の真ん中の照準でマスを選びます"
            "（押したまま視点を動かすとなぞれます）。\n"
            "カーソル: 編集中はカメラが止まり、カーソル（コントローラーは右スティック）でマスを選びます。");
    }
    // テスト・プレビューの案内(2026-11-21)。
    if (GetSelectedSettingTestId() != SettingTestId::None) {
        body += SETTINGS_JP("\n\nテスト: 今のゲームに戻って、この値で試せます。");
    }
    if (GetSelectedPreviewName()) {
        body += SETTINGS_JP("\nプレビュー: オンとオフの違いを映像で見られます。");
    }
    DrawSettingsHelpPane(listPos, listSize, labels[m_gameSettingsRow], body.c_str(), "");
    // プレビューの映像は説明欄の下側に出す。
    const float helpX = listPos.x + listSize.x + MenuPx(40.0f);
    const float paneWidth = std::max(MenuPx(200.0f), static_cast<float>(Application::GetWidth()) - helpX - MenuPx(60.0f));
    DrawPreviewVideo(helpX, listPos.y, paneWidth, listPos.y + listSize.y);
}

// -----------------------------
//  設定のプレビューの映像(2026-11-21)。流している時は説明欄の下に、映像が無い時はその知らせを出す。
// -----------------------------
void GameScene::DrawPreviewVideo(float paneX, float paneY, float paneWidth, float paneBottom)
{
    if (m_previewName.empty()) {
        return;
    }
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 windowPos = ImGui::GetWindowPos();
    const float x = windowPos.x + paneX;
    const float bottom = windowPos.y + paneBottom;
    if (m_previewMissing || !m_preview || !m_preview->IsOpen()) {
        const std::string text = std::string(SETTINGS_JP("プレビューの映像はまだありません（assets/preview/"))
            + m_previewName + SETTINGS_JP(".mp4）");
        drawList->AddText(ImVec2(x, bottom - MenuPx(30.0f)), IM_COL32(255, 200, 90, 255), text.c_str());
        return;
    }
    m_preview->Update(ImGui::GetIO().DeltaTime);
    const float width = std::min(MenuPx(480.0f), paneWidth);
    const float height = width * static_cast<float>(m_preview->GetHeight()) / std::max(1.0f, static_cast<float>(m_preview->GetWidth()));
    const ImVec2 p0(x, std::max(windowPos.y + paneY + MenuPx(160.0f), bottom - height));
    const ImVec2 p1(p0.x + width, p0.y + height);
    drawList->AddRectFilled(ImVec2(p0.x - MenuPx(4.0f), p0.y - MenuPx(4.0f)), ImVec2(p1.x + MenuPx(4.0f), p1.y + MenuPx(4.0f)), IM_COL32(255, 214, 60, 255), MenuPx(6.0f));
    drawList->AddImage(reinterpret_cast<ImTextureID>(m_preview->GetSRV()), p0, p1);
}


// -----------------------------
//  設定画面のコントローラーのタブ(docs/コントローラー対応_仕様書.md §8。11/09 依頼者指摘で作り直し)。
//  ・選んでいる行は黄色い枠で囲う(マウスを乗せた行も選ぶ)。
//  ・右スティックの感度は横(X)と縦(Y)で分ける。
//  ・ボタンの割り当ては Fortnite と同じ流れ: 行を選んで A(クリック)→「どれかボタンを押してください」→ 押したボタン。
//    行の右の × で外す(コントローラーは右へ動かして A)。
//  保存を押すまでは m_editingSettings の中だけが変わる。
// -----------------------------
void GameScene::DrawControllerSettingsUI()
{
    enum class RowKind { SensitivityX, SensitivityY, EditSensitivityX, EditSensitivityY, InvertY, DeadZoneLeft, DeadZoneRight, Bind, Reset };
    struct Row { RowKind kind; InputAction action; };
    static const std::vector<Row> kRows = [] {
        std::vector<Row> rows = {
            { RowKind::SensitivityX, InputAction::Count }, { RowKind::SensitivityY, InputAction::Count },
            { RowKind::EditSensitivityX, InputAction::Count }, { RowKind::EditSensitivityY, InputAction::Count },
            { RowKind::InvertY, InputAction::Count },
            { RowKind::DeadZoneLeft, InputAction::Count }, { RowKind::DeadZoneRight, InputAction::Count },
        };
        for (InputAction action : kPadSettingsBindActions) {
            rows.push_back({ RowKind::Bind, action });
        }
        rows.push_back({ RowKind::Reset, InputAction::Count });
        return rows;
    }();
    const int rowCount = static_cast<int>(kRows.size());
    GameSettingsSnapshot& s = m_editingSettings;
    m_controllerSettingsRow = std::clamp(m_controllerSettingsRow, 0, rowCount - 1);

    const auto rowLabel = [](const Row& row) -> const char* {
        switch (row.kind) {
        case RowKind::SensitivityX: return kPadRowSensitivityX;
        case RowKind::SensitivityY: return kPadRowSensitivityY;
        case RowKind::EditSensitivityX: return kPadRowEditSensitivityX;
        case RowKind::EditSensitivityY: return kPadRowEditSensitivityY;
        case RowKind::InvertY: return kPadRowInvertY;
        case RowKind::DeadZoneLeft: return kPadRowDeadZoneLeft;
        case RowKind::DeadZoneRight: return kPadRowDeadZoneRight;
        case RowKind::Bind: return GameSettings::GetPadActionDisplayName(row.action);
        default: return kPadRowReset;
        }
    };
    const auto padBinding = [&](InputAction action) -> PadButton& {
        return s.padBindings[static_cast<std::size_t>(action)];
    };
    const auto clearBinding = [&](InputAction action) {
        padBinding(action) = PadButton::None;
        m_keyConfigMessage = std::string(GameSettings::GetPadActionDisplayName(action)) + SETTINGS_JP(" の割り当てを外しました。");
    };

    // ---- コントローラーでの操作: 上下で行、左右で値(割り当ての行は ボタンの欄 / ×)、A で決定 ----
    const auto& pad = GamepadInput::GetInstance();
    const bool padFree = m_confirmDialog == PauseConfirmDialog::None
        && m_waitingPadBindAction == InputAction::Count && !m_settingsPadConsumed;
    if (padFree) {
        if (pad.MenuUp() || pad.MenuDown()) {
            m_controllerSettingsRow = (m_controllerSettingsRow + (pad.MenuDown() ? 1 : rowCount - 1)) % rowCount;
            m_controllerSettingsColumn = 0;
            m_controllerSettingsScrollToRow = true;
            SoundManager::PlaySE(SeId::UiSelect);
        }
        const Row& row = kRows[static_cast<std::size_t>(m_controllerSettingsRow)];
        const int step = (pad.MenuRight() ? 1 : 0) - (pad.MenuLeft() ? 1 : 0);
        if (step != 0) {
            switch (row.kind) {
            case RowKind::SensitivityX: s.stickSensitivityXPercent += step * 10; break;
            case RowKind::SensitivityY: s.stickSensitivityYPercent += step * 10; break;
            case RowKind::EditSensitivityX: s.editSensitivityXPercent += step * 10; break;
            case RowKind::EditSensitivityY: s.editSensitivityYPercent += step * 10; break;
            case RowKind::InvertY: s.stickInvertY = !s.stickInvertY; break;
            case RowKind::DeadZoneLeft: s.leftDeadZonePercent += step; break;
            case RowKind::DeadZoneRight: s.rightDeadZonePercent += step; break;
            case RowKind::Bind: m_controllerSettingsColumn = (step > 0) ? 1 : 0; break;
            default: break;
            }
            SoundManager::PlaySE(SeId::UiSelect);
        }
        if (pad.MenuConfirm()) {
            if (row.kind == RowKind::InvertY) {
                s.stickInvertY = !s.stickInvertY;
            }
            else if (row.kind == RowKind::Bind) {
                if (m_controllerSettingsColumn == 0) BeginPadBindWait(row.action);
                else clearBinding(row.action);
            }
            else if (row.kind == RowKind::Reset) {
                m_confirmDialog = PauseConfirmDialog::ResetPadSettings;
                m_padConfirmConsumed = true;
            }
            SoundManager::PlaySE(SeId::UiSelect);
        }
    }

    // ---- 左: 行の一覧 ----
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const ImVec2 listPos(MenuPx(110.0f), MenuPx(150.0f));
    const ImVec2 listSize(std::min(MenuPx(780.0f), screenWidth * 0.55f), std::max(MenuPx(240.0f), screenHeight - listPos.y - MenuPx(100.0f)));
    ImGui::SetCursorPos(listPos);
    ImGui::BeginChild("##ControllerSettingsList", listSize, false);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const bool mouseMoved = io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f;
    const bool mouseFree = m_confirmDialog == PauseConfirmDialog::None && m_waitingPadBindAction == InputAction::Count;
    const float rowWidth = ImGui::GetContentRegionAvail().x - MenuPx(6.0f);
    const float rowHeight = MenuPx(44.0f);
    const float valueOffset = std::min(MenuPx(360.0f), rowWidth * 0.48f);
    const float frameHeight = ImGui::GetFrameHeight();

    const char* lastSection = "";
    for (int i = 0; i < rowCount; ++i) {
        const Row& row = kRows[static_cast<std::size_t>(i)];
        // 見出し(スティック / 移動 / 建築 / 編集 / 全般)。
        const char* section = (row.kind == RowKind::Bind) ? GameSettings::GetActionCategoryName(row.action)
            : (row.kind == RowKind::Reset ? "" : SETTINGS_JP("感度"));
        if (std::string(section) != lastSection) {
            if (*section) {
                ImGui::Dummy(ImVec2(0.0f, i == 0 ? 0.0f : MenuPx(8.0f)));
                ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
                ImGui::Text("%s", section);
                ImGui::PopFont();
            }
            else {
                ImGui::Dummy(ImVec2(0.0f, MenuPx(14.0f)));
            }
            lastSection = section;
        }

        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + rowWidth, p0.y + rowHeight);
        const float valueX = p0.x + valueOffset;
        const float valueWidth = rowWidth - valueOffset - MenuPx(14.0f);
        const float clearWidth = MenuPx(52.0f);
        const float controlY = p0.y + (rowHeight - frameHeight) * 0.5f;

        // マウスを乗せた行を選ぶ(マウスを動かした時だけ。コントローラーで選んだ行を勝手に変えない)。
        const bool hovered = ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(p0, p1);
        if (hovered && mouseMoved && mouseFree) {
            m_controllerSettingsRow = i;
            m_controllerSettingsColumn = (row.kind == RowKind::Bind && io.MousePos.x >= valueX + valueWidth - clearWidth) ? 1 : 0;
        }
        const bool selected = (i == m_controllerSettingsRow);

        drawList->AddRectFilled(p0, p1, selected ? kSettingsRowSelectedFill : kSettingsRowFill, MenuPx(8.0f));
        const char* label = rowLabel(row);
        drawList->AddText(ImVec2(p0.x + MenuPx(18.0f), p0.y + (rowHeight - ImGui::GetFontSize()) * 0.5f),
            selected ? kSettingsLabelSelected : kSettingsLabel, label);

        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(valueX, controlY));
        ImGui::PushItemWidth(valueWidth);
        switch (row.kind) {
        case RowKind::SensitivityX:
        case RowKind::SensitivityY: {
            int& value = (row.kind == RowKind::SensitivityX) ? s.stickSensitivityXPercent : s.stickSensitivityYPercent;
            ImGui::SliderInt("##Sensitivity", &value, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax, "%d%%");
            break;
        }
        case RowKind::EditSensitivityX:
        case RowKind::EditSensitivityY: {
            int& value = (row.kind == RowKind::EditSensitivityX) ? s.editSensitivityXPercent : s.editSensitivityYPercent;
            // 編集の視点「Fortnite」の時は使わない(編集中も視点の感度でカメラが回る)ので暗くする(2026-11-19)。
            ImGui::BeginDisabled(s.fortniteEditView);
            ImGui::SliderInt("##EditSensitivity", &value, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax, "%d%%");
            ImGui::EndDisabled();
            break;
        }
        case RowKind::InvertY:
            if (ImGui::Button(s.stickInvertY ? SETTINGS_JP("オン") : SETTINGS_JP("オフ"), ImVec2(MenuPx(140.0f), frameHeight))) {
                s.stickInvertY = !s.stickInvertY;
            }
            break;
        case RowKind::DeadZoneLeft:
            ImGui::SliderInt("##DeadZoneL", &s.leftDeadZonePercent, 0, GameSettings::kDeadZonePercentMax, "%d%%");
            break;
        case RowKind::DeadZoneRight:
            ImGui::SliderInt("##DeadZoneR", &s.rightDeadZonePercent, 0, GameSettings::kDeadZonePercentMax, "%d%%");
            break;
        case RowKind::Bind: {
            // ボタンの欄(押すと割り当て待ち)と、外す ×。
            const float fieldWidth = valueWidth - clearWidth - MenuPx(8.0f);
            const float fieldHeight = rowHeight - MenuPx(10.0f);
            const ImVec2 f0(valueX, p0.y + MenuPx(5.0f));
            const ImVec2 f1(valueX + fieldWidth, f0.y + fieldHeight);
            ImGui::SetCursorScreenPos(f0);
            if (ImGui::InvisibleButton("##BindField", ImVec2(fieldWidth, fieldHeight)) && mouseFree) {
                m_controllerSettingsRow = i;
                m_controllerSettingsColumn = 0;
                BeginPadBindWait(row.action);
            }
            const bool waiting = (m_waitingPadBindAction == row.action);
            const bool fieldFocused = selected && m_controllerSettingsColumn == 0;
            const ImU32 fieldFill = waiting ? IM_COL32(255, 230, 70, 255)
                : (fieldFocused ? IM_COL32(236, 240, 250, 255) : IM_COL32(176, 190, 220, 255));
            drawList->AddRectFilled(f0, f1, fieldFill, MenuPx(6.0f));
            DrawSettingsPadGlyph(drawList, ImVec2((f0.x + f1.x) * 0.5f, (f0.y + f1.y) * 0.5f), fieldHeight - MenuPx(8.0f),
                padBinding(row.action), IM_COL32(60, 66, 84, 255));

            const ImVec2 c0(f1.x + MenuPx(8.0f), f0.y);
            const ImVec2 c1(c0.x + clearWidth, f1.y);
            ImGui::SetCursorScreenPos(c0);
            if (ImGui::InvisibleButton("##BindClear", ImVec2(clearWidth, fieldHeight)) && mouseFree) {
                m_controllerSettingsRow = i;
                m_controllerSettingsColumn = 1;
                clearBinding(row.action);
            }
            const bool clearFocused = selected && m_controllerSettingsColumn == 1;
            drawList->AddRectFilled(c0, c1, clearFocused ? IM_COL32(236, 240, 250, 255) : IM_COL32(176, 190, 220, 255), MenuPx(6.0f));
            const ImVec2 cc((c0.x + c1.x) * 0.5f, (c0.y + c1.y) * 0.5f);
            const float r = fieldHeight * 0.22f;
            drawList->AddLine(ImVec2(cc.x - r, cc.y - r), ImVec2(cc.x + r, cc.y + r), IM_COL32(210, 40, 50, 255), MenuPx(3.0f));
            drawList->AddLine(ImVec2(cc.x - r, cc.y + r), ImVec2(cc.x + r, cc.y - r), IM_COL32(210, 40, 50, 255), MenuPx(3.0f));
            if (clearFocused) {
                drawList->AddRect(ImVec2(c0.x - MenuPx(2.0f), c0.y - MenuPx(2.0f)), ImVec2(c1.x + MenuPx(2.0f), c1.y + MenuPx(2.0f)), kSettingsRowFrame, MenuPx(7.0f), 0, MenuPx(2.0f));
            }
            else if (fieldFocused) {
                drawList->AddRect(ImVec2(f0.x - MenuPx(2.0f), f0.y - MenuPx(2.0f)), ImVec2(f1.x + MenuPx(2.0f), f1.y + MenuPx(2.0f)), kSettingsRowFrame, MenuPx(7.0f), 0, MenuPx(2.0f));
            }
            break;
        }
        default:
            if (ImGui::Button(SETTINGS_JP("初めに戻す"), ImVec2(std::min(MenuPx(220.0f), valueWidth), frameHeight))) {
                m_controllerSettingsRow = i;
                m_confirmDialog = PauseConfirmDialog::ResetPadSettings;
            }
            break;
        }
        // スライダーなどをマウスで動かしている行も選ぶ。
        if (ImGui::IsItemActive()) {
            m_controllerSettingsRow = i;
        }
        ImGui::PopItemWidth();
        ImGui::PopID();

        // 選んでいる行を枠で囲う(11/09 依頼者指摘: どの項目を調整しているか分かるように)。
        if (selected) {
            drawList->AddRect(ImVec2(p0.x - 1.0f, p0.y - 1.0f), ImVec2(p1.x + 1.0f, p1.y + 1.0f), kSettingsRowFrame, MenuPx(9.0f), 0, MenuPx(3.0f));
        }

        ImGui::SetCursorScreenPos(p0);
        ImGui::Dummy(ImVec2(rowWidth, rowHeight));
        if (selected && m_controllerSettingsScrollToRow) {
            ImGui::SetScrollHereY(0.5f);
        }
        ImGui::Dummy(ImVec2(0.0f, MenuPx(2.0f)));
    }
    m_controllerSettingsScrollToRow = false;
    ImGui::EndChild();
    s.stickSensitivityXPercent = std::clamp(s.stickSensitivityXPercent, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax);
    s.stickSensitivityYPercent = std::clamp(s.stickSensitivityYPercent, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax);
    s.editSensitivityXPercent = std::clamp(s.editSensitivityXPercent, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax);
    s.editSensitivityYPercent = std::clamp(s.editSensitivityYPercent, GameSettings::kStickSensitivityMin, GameSettings::kStickSensitivityMax);
    s.leftDeadZonePercent = std::clamp(s.leftDeadZonePercent, 0, GameSettings::kDeadZonePercentMax);
    s.rightDeadZonePercent = std::clamp(s.rightDeadZonePercent, 0, GameSettings::kDeadZonePercentMax);

    // ---- 右: 選んでいる項目の説明 ----
    const Row& current = kRows[static_cast<std::size_t>(m_controllerSettingsRow)];
    const float helpX = listPos.x + listSize.x + MenuPx(40.0f);
    ImGui::SetCursorPos(ImVec2(helpX, listPos.y + MenuPx(6.0f)));
    ImGui::BeginChild("##ControllerSettingsHelp", ImVec2(std::max(MenuPx(200.0f), screenWidth - helpX - MenuPx(60.0f)), listSize.y), false);
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
    ImGui::TextWrapped("%s", rowLabel(current));
    ImGui::PopFont();
    ImGui::Spacing();
    const char* description = "";
    switch (current.kind) {
    case RowKind::SensitivityX:
        description = SETTINGS_JP("右スティックを横に倒した時に、カメラが回る速さです。(標準 100%)");
        break;
    case RowKind::SensitivityY:
        description = SETTINGS_JP("右スティックを縦に倒した時に、カメラが上下を向く速さです。(標準 100%)");
        break;
    case RowKind::EditSensitivityX:
        description = SETTINGS_JP("編集中に右スティックを横に倒した時に、カーソルが動く速さです。(標準 60%)\n\n"
            "「ゲーム」タブの編集の視点が「カーソル」の時だけ使います（「Fortnite」の時は、編集中もカメラの感度で視点が回ります）。");
        break;
    case RowKind::EditSensitivityY:
        description = SETTINGS_JP("編集中に右スティックを縦に倒した時に、カーソルが動く速さです。(標準 60%)\n\n"
            "「ゲーム」タブの編集の視点が「カーソル」の時だけ使います（「Fortnite」の時は、編集中もカメラの感度で視点が回ります）。");
        break;
    case RowKind::InvertY:
        description = SETTINGS_JP("オンにすると、右スティックを上に倒した時にカメラが下を向きます。");
        break;
    case RowKind::DeadZoneLeft:
        description = SETTINGS_JP("左スティックをこれより小さく倒した時は動きません(一番奥まで倒した時を 100% とした割合)。触っていないのに歩き出す時は大きくします。(標準 10%)");
        break;
    case RowKind::DeadZoneRight:
        description = SETTINGS_JP("右スティックをこれより小さく倒した時は動きません(一番奥まで倒した時を 100% とした割合)。触っていないのにカメラが回る時は大きくします。(標準 10%)");
        break;
    case RowKind::Bind:
        description = GameSettings::GetPadActionDescription(current.action);
        break;
    default:
        description = SETTINGS_JP("ボタンの割り当て・感度・上下の逆・効き始めを、初めの値に戻します。保存するまでは決まりません。");
        break;
    }
    ImGui::TextWrapped("%s", description);
    if (current.kind == RowKind::Bind) {
        // 今の割り当てを大きく出す。
        ImGui::Spacing();
        ImGui::TextDisabled("%s", SETTINGS_JP("今の割り当て"));
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(MenuPx(120.0f), MenuPx(52.0f)));
        DrawSettingsPadGlyph(ImGui::GetWindowDrawList(), ImVec2(at.x + MenuPx(40.0f), at.y + MenuPx(26.0f)), MenuPx(40.0f),
            padBinding(current.action), kSettingsLabel);
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    ImGui::TextDisabled("%s", SETTINGS_JP("十字ボタン・左スティックの上下: 項目を選ぶ"));
    ImGui::TextDisabled("%s", current.kind == RowKind::Bind
        ? SETTINGS_JP("左右: ボタンの欄 / ×(割り当てを外す)")
        : SETTINGS_JP("左右: 値を変える"));
    ImGui::TextDisabled("%s", current.kind == RowKind::Bind
        ? SETTINGS_JP("A: ボタンを変える(押したボタンにする)")
        : SETTINGS_JP("A: 決定"));
    ImGui::TextDisabled("%s", SETTINGS_JP("LB / RB: タブを切り替える"));
    ImGui::EndChild();
}

// -----------------------------
//  設定のテスト中の札と、クイックホイール(2026-11-21 依頼者確定)。
//  札: 画面の上に「テスト中: 項目（値）」と、ホイールを出すボタン・設定に戻るボタン。
//  ホイール: 4つの欄(上 設定に戻る / 右 切り替え / 下 この設定に決める / 左 キャンセル)。選んでいる欄は黄色。
//  選んでいる欄の説明はホイールの右、操作の札は大きめにホイールの下(依頼者指定)。
// -----------------------------
void GameScene::DrawSettingTestOverlay()
{
    if (!m_settingTestActive) {
        return;
    }
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const bool showPad = GamepadInput::GetInstance().IsLastUsedPad();
    const ImU32 yellow = IM_COL32(255, 214, 60, 255);
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    const ImU32 soft = IM_COL32(220, 226, 240, 255);

    // キーボードのキーの札(角の丸い四角に文字)。幅を返す。
    const auto keyCap = [&](const ImVec2& pos, float height, const char* text) {
        const ImVec2 size = CalcHudTextSize(HudFont::Body, text);
        const float width = std::max(height, size.x + 20.0f);
        drawList->AddRectFilled(pos, ImVec2(pos.x + width, pos.y + height), IM_COL32(236, 240, 248, 255), 6.0f);
        DrawHudText(drawList, HudFont::Body, ImVec2(pos.x + (width - size.x) * 0.5f, pos.y + (height - size.y) * 0.5f),
            IM_COL32(20, 24, 40, 255), text, false);
        return width;
    };
    // 操作の札を1つ描き、次の札の x を返す(コントローラーはボタンの絵、キーボードはキーの札)。
    const auto hint = [&](float x, float y, float height, PadButton pad, const char* key, const char* label) {
        float width = 0.0f;
        if (showPad) {
            width = height * 1.4f;
            DrawSettingsPadGlyph(drawList, ImVec2(x + width * 0.5f, y + height * 0.5f), height, pad, soft);
        }
        else {
            width = keyCap(ImVec2(x, y), height, key);
        }
        const ImVec2 size = CalcHudTextSize(HudFont::Body, label);
        DrawHudText(drawList, HudFont::Body, ImVec2(x + width + 10.0f, y + (height - size.y) * 0.5f), white, label, true);
        return x + width + 10.0f + size.x + 34.0f;
    };

    // ---- 画面の上の札 ----
    const std::string title = std::string(SETTINGS_JP("テスト中: ")) + GetSettingTestName(m_settingTestId)
        + SETTINGS_JP("（") + FormatSettingTestValue(m_settingTestId, m_settingTestApplied) + SETTINGS_JP("）");
    const ImVec2 titleSize = CalcHudTextSize(HudFont::Body, title.c_str());
    const float bannerWidth = std::max(titleSize.x, 620.0f) + 60.0f;
    const ImVec2 b0((screenWidth - bannerWidth) * 0.5f, 70.0f);
    const ImVec2 b1(b0.x + bannerWidth, b0.y + titleSize.y + 64.0f);
    drawList->AddRectFilled(b0, b1, IM_COL32(12, 20, 40, 225), 10.0f);
    drawList->AddRect(b0, b1, yellow, 10.0f, 0, 2.0f);
    DrawHudText(drawList, HudFont::Body, ImVec2((screenWidth - titleSize.x) * 0.5f, b0.y + 10.0f), yellow, title.c_str(), true);
    {
        const float rowY = b0.y + titleSize.y + 20.0f;
        float x = b0.x + 30.0f;
        x = hint(x, rowY, 30.0f, PadButton::RStick, "Tab", SETTINGS_JP("クイックホイール"));
        hint(x, rowY, 30.0f, PadButton::Menu, "Esc", SETTINGS_JP("設定に戻る"));
    }

    if (!m_settingWheelOpen) {
        return;
    }

    // ---- クイックホイール ----
    drawList->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(screenWidth, screenHeight), IM_COL32(4, 8, 20, 120));
    const ImVec2 center(screenWidth * 0.5f, screenHeight * 0.5f);
    constexpr float kOuter = 170.0f;
    constexpr float kInner = 62.0f;
    constexpr float kPi = 3.14159265f;
    const char* const items[4] = { SETTINGS_JP("設定に戻る"), SETTINGS_JP("切り替え"), SETTINGS_JP("この設定に決める"), SETTINGS_JP("キャンセル") };
    drawList->AddCircleFilled(center, kOuter + 8.0f, IM_COL32(10, 16, 34, 235), 64);
    for (int i = 0; i < 4; ++i) {
        // 上(0)・右(1)・下(2)・左(3)。それぞれ 90 度の扇。
        const float mid = -kPi * 0.5f + static_cast<float>(i) * kPi * 0.5f;
        const bool selected = (i == m_settingWheelIndex);
        const ImU32 fill = selected ? IM_COL32(255, 214, 60, 210) : IM_COL32(40, 56, 92, 230);
        constexpr int kSteps = 12;
        const float gapAngle = 0.03f;
        for (int s = 0; s < kSteps; ++s) {
            const float a0 = mid - kPi * 0.25f + gapAngle + (kPi * 0.5f - gapAngle * 2.0f) * static_cast<float>(s) / kSteps;
            const float a1 = mid - kPi * 0.25f + gapAngle + (kPi * 0.5f - gapAngle * 2.0f) * static_cast<float>(s + 1) / kSteps;
            drawList->AddQuadFilled(
                ImVec2(center.x + std::cos(a0) * kInner, center.y + std::sin(a0) * kInner),
                ImVec2(center.x + std::cos(a0) * kOuter, center.y + std::sin(a0) * kOuter),
                ImVec2(center.x + std::cos(a1) * kOuter, center.y + std::sin(a1) * kOuter),
                ImVec2(center.x + std::cos(a1) * kInner, center.y + std::sin(a1) * kInner), fill);
        }
        const float labelRadius = (kOuter + kInner) * 0.5f;
        const ImVec2 size = CalcHudTextSize(HudFont::Body, items[i]);
        const ImVec2 labelCenter(center.x + std::cos(mid) * labelRadius, center.y + std::sin(mid) * labelRadius);
        DrawHudText(drawList, HudFont::Body, ImVec2(labelCenter.x - size.x * 0.5f, labelCenter.y - size.y * 0.5f),
            selected ? IM_COL32(20, 24, 40, 255) : white, items[i], !selected);
    }
    drawList->AddCircle(center, kOuter + 8.0f, yellow, 64, 2.0f);
    {
        const char* centerText = SETTINGS_JP("設定のテスト");
        const ImVec2 size = CalcHudTextSize(HudFont::Body, centerText);
        DrawHudText(drawList, HudFont::Body, ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f), soft, centerText, true);
    }

    // 選んでいる欄の説明(ホイールの右。選んでいる欄だけ)。
    std::string description;
    const std::string tested = FormatSettingTestValue(m_settingTestId, m_settingTestValue);
    const std::string before = FormatSettingTestValue(m_settingTestId, m_settingTestBefore);
    const std::string applied = FormatSettingTestValue(m_settingTestId, m_settingTestApplied);
    switch (m_settingWheelIndex) {
    case 0:
        description = SETTINGS_JP("設定画面のこの行へ戻ります。\n試している値（") + tested
            + SETTINGS_JP("）は「保存していない変更」として残り、保存すると入ります。");
        break;
    case 1:
        description = IsSettingTestOnOff(m_settingTestId)
            ? std::string(SETTINGS_JP("もう一方に切り替えて、すぐ試せます。\n今: ")) + applied
            : std::string(SETTINGS_JP("試している値（")) + tested + SETTINGS_JP("）と、テストの前の値（") + before
                + SETTINGS_JP("）を入れ替えて比べます。\n今: ") + applied;
        break;
    case 2:
        description = SETTINGS_JP("今の値（") + applied + SETTINGS_JP("）を、この設定だけ保存して、テストを終えます。");
        break;
    default:
        description = SETTINGS_JP("テストの前の値（") + before + SETTINGS_JP("）に戻して、テストを終えます。");
        break;
    }
    {
        const float panelX = center.x + kOuter + 50.0f;
        const float panelWidth = std::min(420.0f, screenWidth - panelX - 40.0f);
        const ImVec2 p0(panelX, center.y - 90.0f);
        ImFont* font = GetHudFontOrDefault(HudFont::Body);
        const ImVec2 textSize = font->CalcTextSizeA(font->FontSize, 10000.0f, panelWidth - 32.0f, description.c_str());
        const ImVec2 headSize = CalcHudTextSize(HudFont::Body, items[m_settingWheelIndex]);
        const ImVec2 p1(panelX + panelWidth, p0.y + headSize.y + textSize.y + 52.0f);
        drawList->AddRectFilled(p0, p1, IM_COL32(12, 20, 40, 235), 10.0f);
        drawList->AddRect(p0, p1, yellow, 10.0f, 0, 2.0f);
        DrawHudText(drawList, HudFont::Body, ImVec2(p0.x + 16.0f, p0.y + 14.0f), yellow, items[m_settingWheelIndex], true);
        drawList->AddText(font, font->FontSize, ImVec2(p0.x + 16.0f, p0.y + headSize.y + 30.0f), white, description.c_str(), nullptr,
            panelWidth - 32.0f);
    }

    // 操作の札(大きめに、ホイールの下)。
    {
        const float height = 40.0f;
        const float y = center.y + kOuter + 46.0f;
        // 先に幅を測って真ん中にそろえる(だいたいの幅)。
        const float approxWidth = showPad ? 640.0f : 760.0f;
        float x = (screenWidth - approxWidth) * 0.5f;
        if (showPad) {
            // 右スティックの絵は無いので、「RS」の札で「右スティック」を表す。
            x = hint(x, y, height, PadButton::RStick, "", SETTINGS_JP("右スティックで選ぶ"));
            x = hint(x, y, height, PadButton::A, "", SETTINGS_JP("決める"));
            hint(x, y, height, PadButton::Menu, "", SETTINGS_JP("閉じる"));
        }
        else {
            x = hint(x, y, height, PadButton::None, SETTINGS_JP("↑↓←→ / マウス"), SETTINGS_JP("選ぶ"));
            x = hint(x, y, height, PadButton::None, SETTINGS_JP("Enter / クリック"), SETTINGS_JP("決める"));
            hint(x, y, height, PadButton::None, SETTINGS_JP("Tab / Esc"), SETTINGS_JP("閉じる"));
        }
    }
}

// ボタンの割り当て待ちの間、画面を暗くして「どれかボタンを押してください」を出す(Fortnite と同じ)。
void GameScene::DrawPadBindWaitOverlay()
{
    if (m_waitingPadBindAction == InputAction::Count) {
        return;
    }
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(ImVec2(0.0f, 0.0f), ImVec2(screenWidth, screenHeight), IM_COL32(4, 8, 20, 200));

    const char* title = SETTINGS_JP("どれかボタンを押してください");
    const ImVec2 titleSize = CalcHudTextSize(HudFont::Large, title);
    const float centerY = screenHeight * 0.45f;
    // 文字の後ろに帯を敷く(後ろの行と重なって読みにくくならないように)。
    const float panelHalfWidth = std::max(titleSize.x * 0.5f + 60.0f, 300.0f);
    drawList->AddRectFilled(ImVec2(screenWidth * 0.5f - panelHalfWidth, centerY - titleSize.y - 36.0f),
        ImVec2(screenWidth * 0.5f + panelHalfWidth, centerY + 130.0f), IM_COL32(12, 20, 40, 245), 12.0f);
    drawList->AddRect(ImVec2(screenWidth * 0.5f - panelHalfWidth, centerY - titleSize.y - 36.0f),
        ImVec2(screenWidth * 0.5f + panelHalfWidth, centerY + 130.0f), IM_COL32(255, 214, 60, 200), 12.0f, 0, 2.0f);
    DrawHudText(drawList, HudFont::Large, ImVec2((screenWidth - titleSize.x) * 0.5f, centerY - titleSize.y), IM_COL32(255, 255, 255, 255), title, true);

    const std::string target = std::string(SETTINGS_JP("「")) + GameSettings::GetPadActionDisplayName(m_waitingPadBindAction) + SETTINGS_JP("」に割り当てます");
    const ImVec2 targetSize = CalcHudTextSize(HudFont::Body, target.c_str());
    DrawHudText(drawList, HudFont::Body, ImVec2((screenWidth - targetSize.x) * 0.5f, centerY + 14.0f), IM_COL32(255, 220, 90, 255), target.c_str(), true);

    // 「(メニュー) でやめる」。キーボードの Esc でもやめられる(B は割り当てられるボタンなので、やめるには使わない)。
    const char* cancel = SETTINGS_JP("でやめる (Esc)");
    const ImVec2 cancelSize = CalcHudTextSize(HudFont::Body, cancel);
    const float glyph = 28.0f;
    const float glyphWidth = 72.0f;   // メニューボタンの札の幅
    const float rowWidth = glyphWidth + 8.0f + cancelSize.x;
    const float x = (screenWidth - rowWidth) * 0.5f;
    const float y = centerY + 14.0f + targetSize.y + 18.0f;
    DrawSettingsPadGlyph(drawList, ImVec2(x + glyphWidth * 0.5f, y + cancelSize.y * 0.5f), glyph, PadButton::Menu, kSettingsLabel);
    DrawHudText(drawList, HudFont::Body, ImVec2(x + glyphWidth + 8.0f, y), IM_COL32(220, 226, 240, 255), cancel, true);
}

void GameScene::DrawMouseSettingsUI()
{
    // 行はカメラの感度の横・縦(コントローラーのタブと同じ作り。上下で行、左右で値。2026-11-11)。
    const char* const labels[2] = { SETTINGS_JP("カメラの感度(横)"), SETTINGS_JP("カメラの感度(縦)") };
    int* const values[2] = { &m_editingSettings.mouseSensitivityXPercent, &m_editingSettings.mouseSensitivityYPercent };
    int selectedRow = (m_selectedMouseSensitivityAxis == MouseSensitivityAxis::X) ? 0 : 1;

    const bool padFree = m_confirmDialog == PauseConfirmDialog::None && !m_settingsPadConsumed;
    const SettingsNav nav = ReadSettingsNav(padFree, m_confirmDialog == PauseConfirmDialog::None);
    if (nav.row != 0) {
        selectedRow = std::clamp(selectedRow + nav.row, 0, 1);
        SoundManager::PlaySE(SeId::UiSelect);
    }
    if (nav.step != 0) {
        *values[selectedRow] = std::clamp(*values[selectedRow] + nav.step, 0, 100);
    }

    ImVec2 listPos, listSize;
    GetSettingsListRect(listPos, listSize);
    ImGui::SetCursorPos(listPos);
    ImGui::BeginChild("##MouseSettingsList", listSize, false);
    const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    std::string lastSection;
    DrawSettingsSection(SETTINGS_JP("感度"), lastSection, true);
    for (int i = 0; i < 2; ++i) {
        const bool selected = (i == selectedRow);
        const SettingsRowRect row = BeginSettingsRow(labels[i], selected);
        if (row.hovered && mouseMoved) {
            selectedRow = i;
        }
        ImGui::PushID(i);
        ImGui::SetCursorScreenPos(ImVec2(row.valueX, row.controlY));
        ImGui::PushItemWidth(row.valueWidth);
        ImGui::SliderInt("##MouseSensitivity", values[i], 0, 100, "%d%%");
        if (ImGui::IsItemActive()) {
            selectedRow = i;
        }
        ImGui::PopItemWidth();
        ImGui::PopID();
        EndSettingsRow(row, selected, false);
    }
    ImGui::EndChild();
    for (int* value : values) {
        *value = std::clamp(*value, 0, 100);
    }
    m_selectedMouseSensitivityAxis = (selectedRow == 0) ? MouseSensitivityAxis::X : MouseSensitivityAxis::Y;

    DrawSettingsHelpPane(listPos, listSize, labels[selectedRow], kUiMouseSensitivityHelp, "");
}

void GameScene::DrawKeyboardControlsUI()
{
    // キーの割り当て(コントローラーのタブと同じ作り。2026-11-11): 上下で行、左右で「キーの欄 / 外す ×」、Enter / A で決める。
    // 行を選んで決める(クリック)→「キーを押してください」→ 押したキー。
    // 見出しが同じ所にまとまるよう、建築の物(壊す・戻す)を編集より前に並べる。最後の行は「初めの設定に戻す」。
    static const InputAction actions[] = {
        InputAction::MoveForward, InputAction::MoveBackward, InputAction::MoveLeft, InputAction::MoveRight,
        InputAction::Jump, InputAction::Sprint, InputAction::Crouch, InputAction::Climb,
        InputAction::BuildWall, InputAction::BuildFloor, InputAction::BuildStair, InputAction::Destroy, InputAction::UndoBuild,
        InputAction::Edit, InputAction::ConfirmEdit, InputAction::ResetEdit,
        InputAction::Pause,
    };
    const int actionCount = static_cast<int>(std::size(actions));
    const int rowCount = actionCount + 1;
    m_keyboardSettingsRow = std::clamp(m_keyboardSettingsRow, 0, rowCount - 1);
    const bool waiting = (m_waitingForInputAction != InputAction::Count);

    const auto clearBinding = [this](InputAction action) {
        m_editingSettings.bindings[static_cast<std::size_t>(action)] = InputBinding{};
        m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(action)) + kUiBindingCleared;
    };
    const auto confirmRow = [&](int row) {
        if (row >= actionCount) {
            m_confirmDialog = PauseConfirmDialog::ResetBindings;
        }
        else if (m_keyboardSettingsColumn == 0) {
            BeginBindingWait(actions[row]);
        }
        else {
            clearBinding(actions[row]);
        }
    };

    const bool padFree = m_confirmDialog == PauseConfirmDialog::None && !waiting && !m_settingsPadConsumed;
    const SettingsNav nav = ReadSettingsNav(padFree, m_confirmDialog == PauseConfirmDialog::None && !waiting);
    if (nav.row != 0) {
        m_keyboardSettingsRow = (m_keyboardSettingsRow + nav.row + rowCount) % rowCount;
        m_keyboardSettingsColumn = 0;
        m_keyboardSettingsScrollToRow = true;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    if (nav.step != 0 && m_keyboardSettingsRow < actionCount) {
        m_keyboardSettingsColumn = (nav.step > 0) ? 1 : 0;
        SoundManager::PlaySE(SeId::UiSelect);
    }
    if (nav.confirm) {
        confirmRow(m_keyboardSettingsRow);
        SoundManager::PlaySE(SeId::UiSelect);
    }

    ImVec2 listPos, listSize;
    GetSettingsListRect(listPos, listSize);
    ImGui::SetCursorPos(listPos);
    ImGui::BeginChild("##KeyboardBindings", listSize, false);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const bool mouseMoved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
    const bool mouseFree = m_confirmDialog == PauseConfirmDialog::None && !waiting;
    const float clearWidth = MenuPx(52.0f);
    std::string lastSection;
    for (int i = 0; i < rowCount; ++i) {
        const bool isReset = (i >= actionCount);
        const InputAction action = isReset ? InputAction::Count : actions[i];
        DrawSettingsSection(isReset ? "" : GameSettings::GetActionCategoryName(action), lastSection, i == 0);
        const bool selected = (i == m_keyboardSettingsRow);
        const char* label = isReset ? SETTINGS_JP("キーの割り当てを初めに戻す") : GameSettings::GetActionDisplayName(action);
        const SettingsRowRect row = BeginSettingsRow(label, selected);
        if (row.hovered && mouseMoved && mouseFree) {
            m_keyboardSettingsRow = i;
            m_keyboardSettingsColumn = (!isReset && ImGui::GetIO().MousePos.x >= row.valueX + row.valueWidth - clearWidth) ? 1 : 0;
        }
        ImGui::PushID(i);
        if (isReset) {
            ImGui::SetCursorScreenPos(ImVec2(row.valueX, row.controlY));
            if (ImGui::Button(SETTINGS_JP("初めに戻す"), ImVec2(std::min(MenuPx(220.0f), row.valueWidth), ImGui::GetFrameHeight())) && mouseFree) {
                m_keyboardSettingsRow = i;
                m_confirmDialog = PauseConfirmDialog::ResetBindings;
            }
        }
        else {
            // キーの欄(押すと割り当て待ち)と、外す ×。選んでいる欄は黄色い枠。
            const float fieldWidth = row.valueWidth - clearWidth - MenuPx(8.0f);
            const float fieldHeight = SettingsRowHeight() - MenuPx(10.0f);
            const ImVec2 f0(row.valueX, row.p0.y + MenuPx(5.0f));
            const ImVec2 f1(row.valueX + fieldWidth, f0.y + fieldHeight);
            ImGui::SetCursorScreenPos(f0);
            if (ImGui::InvisibleButton("##KeyField", ImVec2(fieldWidth, fieldHeight)) && mouseFree) {
                m_keyboardSettingsRow = i;
                m_keyboardSettingsColumn = 0;
                BeginBindingWait(action);
            }
            const bool waitingThis = (m_waitingForInputAction == action);
            const bool fieldFocused = selected && m_keyboardSettingsColumn == 0;
            drawList->AddRectFilled(f0, f1, waitingThis ? IM_COL32(255, 230, 70, 255)
                : (fieldFocused ? IM_COL32(236, 240, 250, 255) : IM_COL32(176, 190, 220, 255)), MenuPx(6.0f));
            const char* keyText = waitingThis ? kUiWaitingForKey
                : GameSettings::GetBindingDisplayName(m_editingSettings.bindings[static_cast<std::size_t>(action)]);
            const ImVec2 keySize = ImGui::CalcTextSize(keyText);
            drawList->AddText(ImVec2((f0.x + f1.x - keySize.x) * 0.5f, (f0.y + f1.y - keySize.y) * 0.5f), IM_COL32(30, 34, 48, 255), keyText);

            const ImVec2 c0(f1.x + MenuPx(8.0f), f0.y);
            const ImVec2 c1(c0.x + clearWidth, f1.y);
            ImGui::SetCursorScreenPos(c0);
            if (ImGui::InvisibleButton("##KeyClear", ImVec2(clearWidth, fieldHeight)) && mouseFree) {
                m_keyboardSettingsRow = i;
                m_keyboardSettingsColumn = 1;
                clearBinding(action);
            }
            const bool clearFocused = selected && m_keyboardSettingsColumn == 1;
            drawList->AddRectFilled(c0, c1, clearFocused ? IM_COL32(236, 240, 250, 255) : IM_COL32(176, 190, 220, 255), MenuPx(6.0f));
            const ImVec2 cc((c0.x + c1.x) * 0.5f, (c0.y + c1.y) * 0.5f);
            const float r = fieldHeight * 0.22f;
            drawList->AddLine(ImVec2(cc.x - r, cc.y - r), ImVec2(cc.x + r, cc.y + r), IM_COL32(210, 40, 50, 255), MenuPx(3.0f));
            drawList->AddLine(ImVec2(cc.x - r, cc.y + r), ImVec2(cc.x + r, cc.y - r), IM_COL32(210, 40, 50, 255), MenuPx(3.0f));
            if (clearFocused) {
                drawList->AddRect(ImVec2(c0.x - MenuPx(2.0f), c0.y - MenuPx(2.0f)), ImVec2(c1.x + MenuPx(2.0f), c1.y + MenuPx(2.0f)), kSettingsRowFrame, MenuPx(7.0f), 0, MenuPx(2.0f));
            }
            else if (fieldFocused) {
                drawList->AddRect(ImVec2(f0.x - MenuPx(2.0f), f0.y - MenuPx(2.0f)), ImVec2(f1.x + MenuPx(2.0f), f1.y + MenuPx(2.0f)), kSettingsRowFrame, MenuPx(7.0f), 0, MenuPx(2.0f));
            }
        }
        ImGui::PopID();
        EndSettingsRow(row, selected, m_keyboardSettingsScrollToRow);
    }
    m_keyboardSettingsScrollToRow = false;
    ImGui::EndChild();

    // 右の説明: 選んでいる行の名前と、割り当て待ちの案内か、使い方。直前の操作の結果も出す。
    const bool resetSelected = (m_keyboardSettingsRow >= actionCount);
    const char* title = resetSelected ? SETTINGS_JP("キーの割り当てを初めに戻す")
        : GameSettings::GetActionDisplayName(actions[m_keyboardSettingsRow]);
    std::string body;
    if (waiting) {
        body = std::string(kUiWaitingForKeyEllipsis) + "\n" + kUiEscCancelsKeyChange;
    }
    else if (resetSelected) {
        body = SETTINGS_JP("キーの割り当てを、初めの値に戻します。保存するまでは決まりません。");
    }
    else {
        body = kUiKeyboardHelp;
    }
    DrawSettingsHelpPane(listPos, listSize, title, body.c_str(), m_keyConfigMessage);
}
void GameScene::DrawConfirmDialogUI()
{
    // 出した最初のフレームは、開いた時に押したボタン(A・B・Y など)で続けて決めない。
    const bool justOpened = (m_confirmDialog != m_lastDrawnConfirmDialog);
    m_lastDrawnConfirmDialog = m_confirmDialog;
    if (m_confirmDialog == PauseConfirmDialog::None) {
        return;
    }

    ImGui::OpenPopup("###CONFIRM");
    if (!ImGui::BeginPopupModal(SETTINGS_JP("確認###CONFIRM"), nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    // コントローラー: A ではい(決める)、B でいいえ(やめる)。3つある窓は X が真ん中。
    const auto& pad = GamepadInput::GetInstance();
    const bool padReady = !justOpened && !m_settingsPadConsumed;
    const bool padYes = padReady && pad.MenuConfirm() && !m_padConfirmConsumed;
    const bool padNo = padReady && pad.MenuBack();
    const bool padAlt = padReady && pad.IsTriggered(PadButton::X);
    const bool showPad = pad.IsLastUsedPad();
    const ImVec2 buttonSize(showPad ? MenuPx(200.0f) : MenuPx(170.0f), MenuPx(40.0f));
    const auto yesButton = [&](const char* label) {
        return SettingsButtonWithPadGlyph(label, "DialogYes", buttonSize, "A", showPad) || padYes;
    };
    const auto noButton = [&](const char* label) {
        return SettingsButtonWithPadGlyph(label, "DialogNo", buttonSize, "B", showPad) || padNo;
    };
    const auto altButton = [&](const char* label) {
        return SettingsButtonWithPadGlyph(label, "DialogAlt", buttonSize, "X", showPad) || padAlt;
    };
    const auto closeDialog = [&]() { m_confirmDialog = PauseConfirmDialog::None; };

    if (m_confirmDialog == PauseConfirmDialog::Restart) {
        ImGui::Text("%s", kUiRestartConfirm);
        if (yesButton(SETTINGS_JP("はい"))) {
            closeDialog();
            ResumeGameplay();
            RestartFromResultScreen();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("いいえ"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ReturnToTitle) {
        ImGui::Text("%s", kUiReturnToTitleConfirm);
        if (yesButton(SETTINGS_JP("はい"))) {
            closeDialog();
            // クリア画面の「タイトルへ」と同じ: 黒くしてから切り替える(ロード画面は挟まない。エディタの Play はすぐ)。
            ConfirmClearMenuItem(ClearMenuItem::Title);
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("いいえ"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ReturnToStageSelect) {
        // ポーズの「ステージセレクトへ」(2026-11-24 依頼者)。クリア画面の「ステージセレクトへ」と同じ流れ。
        ImGui::Text("%s", SETTINGS_JP("ステージセレクトへ戻りますか？"));
        if (yesButton(SETTINGS_JP("はい"))) {
            closeDialog();
            // ステージセレクトでは、今遊んでいたステージを選んでおく。
            StageSelection::SetSelectedStageId(m_currentStageId);
            ConfirmClearMenuItem(ClearMenuItem::StageSelect);
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("いいえ"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ResetBindings) {
        // キーボードのタブの「初めの設定に戻す」。キーの割り当てだけを戻す(感度やコントローラーは変えない)。
        ImGui::Text("%s", kUiResetBindingsConfirm);
        if (yesButton(SETTINGS_JP("はい"))) {
            m_editingSettings.bindings = GameSettings::CreateDefaultSnapshot().bindings;
            m_keyConfigMessage = kUiBindingsReset;
            closeDialog();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("いいえ"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ReplaceBinding) {
        ImGui::Text("%s", kUiBindingConflictTitle);
        ImGui::Text(kUiBindingConflictFormat,
            GameSettings::GetBindingDisplayName(m_pendingBinding),
            GameSettings::GetActionDisplayName(m_conflictingBindingAction));
        if (yesButton(SETTINGS_JP("置き換える"))) {
            CommitPendingBinding(true);
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("やめる"))) {
            m_pendingBindingAction = InputAction::Count;
            m_conflictingBindingAction = InputAction::Count;
            closeDialog();
            m_keyConfigMessage = kUiKeyChangeCanceled;
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::SaveSettings) {
        ImGui::Text("%s", SETTINGS_JP("変更した設定を保存しますか？"));
        ImGui::Spacing();
        if (yesButton(SETTINGS_JP("保存する"))) {
            ApplyEditedSettings();
            closeDialog();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("やめる"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::DiscardEdits) {
        ImGui::Text("%s", SETTINGS_JP("変更を取り消して、保存してある設定に戻しますか？"));
        ImGui::Spacing();
        if (yesButton(SETTINGS_JP("取り消す"))) {
            m_editingSettings = GameSettings::GetInstance().CreateSnapshot();
            m_keyConfigMessage = SETTINGS_JP("変更を取り消しました。");
            closeDialog();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("やめる"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::LeaveUnsaved) {
        ImGui::Text("%s", SETTINGS_JP("保存していない変更があります。"));
        ImGui::Text("%s", SETTINGS_JP("保存してから戻りますか？"));
        ImGui::Spacing();
        if (yesButton(SETTINGS_JP("保存して戻る"))) {
            ApplyEditedSettings();
            closeDialog();
            LeaveSettingsToPauseMenu();
        }
        ImGui::SameLine();
        if (altButton(SETTINGS_JP("保存せずに戻る"))) {
            closeDialog();
            LeaveSettingsToPauseMenu();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("やめる"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ResetPadSettings) {
        ImGui::Text("%s", SETTINGS_JP("コントローラーの設定を初めの値に戻しますか？"));
        ImGui::TextDisabled("%s", SETTINGS_JP("(保存するまでは決まりません)"));
        ImGui::Spacing();
        if (yesButton(SETTINGS_JP("初めに戻す"))) {
            GameSettings::ResetPadSettings(m_editingSettings);
            m_keyConfigMessage = SETTINGS_JP("コントローラーの設定を初めの値にしました。");
            closeDialog();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("やめる"))) {
            closeDialog();
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::PadBindConflict) {
        // Fortnite と同じく、決定すると同じボタンで両方の操作をする(使う場面が違えばそのままでよい。例: RT の壁となぞる)。
        ImGui::Text("%s", SETTINGS_JP("ボタンはすでに割り当てられています"));
        ImGui::Spacing();
        ImGui::Text("%s%s", GetPadButtonDisplayNameJp(m_pendingPadBindButton), SETTINGS_JP(" は、次の操作にも使っています。"));
        for (InputAction other : kPadSettingsBindActions) {
            if (other != m_pendingPadBindAction
                && m_editingSettings.padBindings[static_cast<std::size_t>(other)] == m_pendingPadBindButton) {
                ImGui::BulletText("%s", GameSettings::GetPadActionDisplayName(other));
            }
        }
        ImGui::Spacing();
        ImGui::TextDisabled("%s", SETTINGS_JP("決定すると、同じボタンで両方の操作をします。"));
        ImGui::Spacing();
        if (yesButton(SETTINGS_JP("決定"))) {
            CommitPadBinding(m_pendingPadBindAction, m_pendingPadBindButton);
            closeDialog();
        }
        ImGui::SameLine();
        if (noButton(SETTINGS_JP("キャンセル"))) {
            m_pendingPadBindAction = InputAction::Count;
            m_pendingPadBindButton = PadButton::None;
            closeDialog();
        }
    }

    ImGui::EndPopup();
}

#undef SETTINGS_JP

// -----------------------------
//  残り時間タイマーUI(画面上部中央、横約50%・縦約13%)を描画する。ゲーム本編の
//  正式UIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
// -----------------------------
// ハートの形(円2つ+下向きの三角)。size はハートの幅。
static void DrawHudHeart(ImDrawList* drawList, const ImVec2& center, float size, ImU32 color)
{
    const float radius = size * 0.28f;
    drawList->AddCircleFilled(ImVec2(center.x - size * 0.22f, center.y - size * 0.12f), radius, color);
    drawList->AddCircleFilled(ImVec2(center.x + size * 0.22f, center.y - size * 0.12f), radius, color);
    drawList->AddTriangleFilled(
        ImVec2(center.x - size * 0.5f, center.y - size * 0.02f),
        ImVec2(center.x + size * 0.5f, center.y - size * 0.02f),
        ImVec2(center.x, center.y + size * 0.45f), color);
}

// -----------------------------
//  左上のライフ表示(ハート)。残りは赤、失った分は暗く出す。
//  死因を表示している間は、いま失ったハートを点滅させて「1つ減った」ことを伝える。
// -----------------------------
void GameScene::DrawLifeUI()
{
    if (!UsesLives()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const float heartSize = HudPx(30.0f);
    const float gap = HudPx(8.0f);
    const float pad = HudPx(8.0f);
    const float left = vpX + HudPx(kHudMargin);
    const float top = vpY + HudPx(18.0f);
    const int total = std::max(m_lifeStock, m_livesRemaining);
    const float width = total * heartSize + (total - 1) * gap;

    // 3D背景の上でも形が読めるよう、後ろに暗い帯を敷く。
    drawList->AddRectFilled(ImVec2(left - pad, top - pad), ImVec2(left + width + pad, top + heartSize + pad),
        IM_COL32(0, 0, 0, 90), HudPx(10.0f));

    const bool blinkLostHeart = m_deathFeedbackEnabled && m_deathMessageRemaining > 0.0f
        && std::fmod(ImGui::GetTime(), 0.3) < 0.15;
    for (int i = 0; i < total; ++i) {
        const ImVec2 center(left + i * (heartSize + gap) + heartSize * 0.5f, top + heartSize * 0.5f);
        ImU32 color = (i < m_livesRemaining) ? IM_COL32(235, 60, 70, 255) : IM_COL32(70, 70, 80, 200);
        if (i == m_livesRemaining && blinkLostHeart) {
            color = IM_COL32(255, 235, 235, 255);
        }
        DrawHudHeart(drawList, center, heartSize, color);
    }
}

// -----------------------------
//  クリア画面(docs/クリア画面とフェード_仕様書.md)。ゲーム画面の上に重ねる。
//  ① 画面を少し暗くする ② 上から帯が降りてきて、少し行き過ぎて戻って止まる
//  (STAGE CLEAR!!・ステージ名・残りハート) ③ 帯の下にメニューが浮き上がって出る。
//  寸法は GameView の高さに合わせる(エディタの小さな GameView でも同じ見た目になるように)。
// -----------------------------
void GameScene::DrawClearScreen()
{
    float vpX, vpY, vpW, vpH;
    GetGameUiViewport(vpX, vpY, vpW, vpH);
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), true);

    // 文字は大きく焼いた Display フォントを縮めて描く(拡大してにじませない)。
    ImFont* font = ImGuiSystem::GetHudFont(ImGuiSystem::HudFont::Display);
    if (!font) font = ImGui::GetFont();
    const auto textSize = [font](float px, const char* text) {
        return font->CalcTextSizeA(px, FLT_MAX, 0.0f, text);
    };
    const auto drawText = [&](float px, const ImVec2& pos, ImU32 color, const char* text) {
        drawList->AddText(font, px, ImVec2(std::floor(pos.x), std::floor(pos.y)), color, text);
    };
    const auto clamp01 = [](float x) { return std::clamp(x, 0.0f, 1.0f); };
    const auto alphaOf = [](int a, float k) { return static_cast<int>(std::clamp(static_cast<float>(a) * k, 0.0f, 255.0f)); };
    const float t = m_clearScreenElapsed;
    const float centerX = vpX + vpW * 0.5f;
    // ゲームオーバー画面は同じ作りで、帯と差し色を赤にする(クリアは紺と黄色)。
    const bool gameOver = m_resultIsGameOver;
    const auto accent = [gameOver](int a) {
        return gameOver ? IM_COL32(235, 70, 70, a) : IM_COL32(245, 200, 40, a);
    };
    const ImU32 bannerTop = gameOver ? IM_COL32(40, 12, 18, 242) : IM_COL32(16, 22, 38, 242);
    const ImU32 bannerBottom = gameOver ? IM_COL32(66, 20, 28, 232) : IM_COL32(28, 38, 62, 232);

    // ① 暗くする。
    const float dim = clamp01(t / kClearDimSeconds);
    drawList->AddRectFilled(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), IM_COL32(8, 10, 18, alphaOf(130, dim)));

    // ② 帯。行き過ぎて戻る動き(ease-out-back)。
    const float bannerP = clamp01((t - kClearBannerStartSeconds) / kClearBannerSeconds);
    // UIの大きさ(2026-11-24)。帯は画面の 6 割まで、見出しは画面の幅に収まるまで。
    const float ui = ImGuiSystem::GetUiScale();
    const float bannerH = std::min(vpH * 0.40f * ui, vpH * 0.6f);
    if (bannerP > 0.0f) {
        const float x = bannerP - 1.0f;
        const float eased = 1.0f + 2.70158f * x * x * x + 1.70158f * x * x;
        const float bottom = vpY + bannerH * eased;
        const float top = bottom - bannerH;
        // 行き過ぎた時に上が空かないよう、上に余分に伸ばしておく。
        drawList->AddRectFilledMultiColor(ImVec2(vpX, top - vpH * 0.06f), ImVec2(vpX + vpW, bottom),
            bannerTop, bannerTop, bannerBottom, bannerBottom);
        // 下の縁: ゴールの旗と同じ黄色(ゲームオーバーは赤)の線と、その下の薄い影。
        const float stripe = std::max(2.0f, std::round(vpH * 0.009f));
        drawList->AddRectFilled(ImVec2(vpX, bottom - stripe), ImVec2(vpX + vpW, bottom), accent(255));
        drawList->AddRectFilled(ImVec2(vpX, bottom), ImVec2(vpX + vpW, bottom + std::max(2.0f, vpH * 0.007f)), IM_COL32(0, 0, 0, 90));

        // 見出し: 差し色の縁取り + 白。
        const char* const headline = gameOver ? "GAME OVER" : "STAGE CLEAR!!";
        const float headPx = std::min(vpH * 0.13f * ui, vpH * 0.13f * (vpW * 0.92f) / std::max(1.0f, textSize(vpH * 0.13f, headline).x));
        const ImVec2 headSize = textSize(headPx, headline);
        const ImVec2 headPos(centerX - headSize.x * 0.5f, top + bannerH * 0.36f - headSize.y * 0.5f);
        const float outline = std::max(2.0f, headPx * 0.045f);
        for (int k = 0; k < 16; ++k) {
            const float a = static_cast<float>(k) * 3.14159265f / 8.0f;
            drawText(headPx, ImVec2(headPos.x + std::cos(a) * outline, headPos.y + std::sin(a) * outline), accent(255), headline);
        }
        drawText(headPx, headPos, IM_COL32(255, 255, 255, 255), headline);

        // ステージ名。
        const char* const stageName = GetStageDisplayName(m_currentStageId);
        const float namePx = vpH * 0.036f * ui;
        const ImVec2 nameSize = textSize(namePx, stageName);
        drawText(namePx, ImVec2(centerX - nameSize.x * 0.5f, top + bannerH * 0.66f - nameSize.y * 0.5f), IM_COL32(190, 205, 230, 255), stageName);

        // 残りハート(ライフを使うステージだけ)。失った分は暗く出す。ゲームオーバー画面には出さない。
        if (UsesLives() && !gameOver) {
            const char* const lifeLabel = kClearTextLife;
            const float lifePx = vpH * 0.03f * ui;
            const float heart = vpH * 0.036f * ui;
            const float gap = heart * 0.3f;
            const int total = std::max(m_lifeStock, m_livesRemaining);
            const ImVec2 labelSize = textSize(lifePx, lifeLabel);
            const float rowW = labelSize.x + heart * 0.6f + total * heart + std::max(0, total - 1) * gap;
            const float rowY = top + bannerH * 0.83f;
            const float left = centerX - rowW * 0.5f;
            drawText(lifePx, ImVec2(left, rowY - labelSize.y * 0.5f), IM_COL32(255, 255, 255, 255), lifeLabel);
            for (int i = 0; i < total; ++i) {
                const ImVec2 c(left + labelSize.x + heart * 0.6f + i * (heart + gap) + heart * 0.5f, rowY);
                DrawHudHeart(drawList, c, heart, (i < m_livesRemaining) ? IM_COL32(235, 60, 70, 255) : IM_COL32(70, 70, 80, 220));
            }
        }
    }

    // ③ メニュー。帯が止まってから、下から少し浮き上がって出る。
    const float menuP = clamp01((t - kClearMenuStartSeconds) / kClearMenuSeconds);
    if (menuP > 0.0f && !m_clearMenuLabels.empty()) {
        const float a = 1.0f - (1.0f - menuP) * (1.0f - menuP) * (1.0f - menuP);
        const float rise = (1.0f - a) * vpH * 0.033f;
        // UIの大きさ(2026-11-24)。メニューは帯の下から始め、画面の下に収まらない時は収まる大きさまで縮める。
        const int itemCount = static_cast<int>(m_clearMenuLabels.size());
        const float menuTop = std::max(vpH * 0.5f, bannerH + vpH * 0.04f);
        const float needAtOne = vpH * (0.064f * static_cast<float>(itemCount) + 0.026f + 0.07f);
        const float mu = std::max(0.3f, std::min(ui, (vpH - menuTop - vpH * 0.02f) / std::max(1.0f, needAtOne)));
        const float itemPx = vpH * 0.031f * mu;
        const float rowH = vpH * 0.064f * mu;
        const float pad = vpH * 0.013f * mu;
        const float markW = vpH * 0.05f * mu;   // 選んでいる行の ▶ の分
        float labelW = 0.0f;
        for (const std::string& label : m_clearMenuLabels) {
            labelW = std::max(labelW, textSize(itemPx, label.c_str()).x);
        }
        const float boxW = std::max(std::min(vpW * 0.3f * mu, vpW * 0.9f), labelW + markW + pad * 4.0f);
        const int count = static_cast<int>(m_clearMenuLabels.size());
        const ImVec2 boxMin(centerX - boxW * 0.5f, vpY + menuTop + rise);
        const ImVec2 boxMax(centerX + boxW * 0.5f, boxMin.y + rowH * count + pad * 2.0f);
        drawList->AddRectFilled(boxMin, boxMax,
            gameOver ? IM_COL32(40, 12, 18, alphaOf(215, a)) : IM_COL32(16, 22, 38, alphaOf(215, a)), vpH * 0.006f);

        for (int i = 0; i < count; ++i) {
            const float rowTop = boxMin.y + pad + rowH * i;
            const bool selected = (i == m_clearMenuIndex);
            if (selected) {
                const ImVec2 r0(boxMin.x + pad, rowTop + rowH * 0.06f);
                const ImVec2 r1(boxMax.x - pad, rowTop + rowH * 0.94f);
                drawList->AddRectFilled(r0, r1, accent(alphaOf(70, a)));
                drawList->AddRectFilled(r0, ImVec2(r0.x + vpH * 0.009f, r1.y), accent(alphaOf(255, a)));
                // ▶(フォントに無い字なので三角で描く)
                const float cy = rowTop + rowH * 0.5f;
                const float s = itemPx * 0.36f;
                const float tx = r0.x + markW * 0.45f;
                drawList->AddTriangleFilled(ImVec2(tx - s * 0.6f, cy - s), ImVec2(tx - s * 0.6f, cy + s), ImVec2(tx + s, cy),
                    accent(alphaOf(255, a)));
            }
            const char* label = m_clearMenuLabels[static_cast<std::size_t>(i)].c_str();
            const ImVec2 ls = textSize(itemPx, label);
            const ImU32 color = selected ? IM_COL32(255, 255, 255, alphaOf(255, a)) : IM_COL32(185, 195, 210, alphaOf(255, a));
            drawText(itemPx, ImVec2(boxMin.x + pad + markW, rowTop + (rowH - ls.y) * 0.5f), color, label);
        }

        // 操作の案内。
        const char* const hint = kClearTextHint;
        const float hintPx = vpH * 0.021f * mu;
        const ImVec2 hs = textSize(hintPx, hint);
        float nextY = boxMax.y + vpH * 0.025f;
        if (UsePadHudLabels()) {
            // コントローラーを最後に使っている時は、ボタンの絵で案内する(11/10 依頼者指摘)。
            const SceneText::HintItem items[] = {
                { "DPad", "W/S", reinterpret_cast<const char*>(u8"選択"), reinterpret_cast<const char*>(u8"上下: 選択") },
                { "A", "Enter/Space", reinterpret_cast<const char*>(u8"決定"), nullptr },
            };
            const float rowW = SceneText::MeasureHintRow(hintPx, items, 2, true);
            SceneText::DrawHintRow(drawList, hintPx, ImVec2(std::floor(centerX - rowW * 0.5f), nextY),
                IM_COL32(220, 228, 240, 255), items, 2, true, 0, alphaOf(230, a));
        }
        else {
            drawText(hintPx, ImVec2(centerX - hs.x * 0.5f, nextY), IM_COL32(220, 228, 240, alphaOf(230, a)), hint);
        }
        nextY += hs.y * 1.45f + vpH * 0.012f;
        // エディタの Play: 保存していない編集は、次のステージへ進むと消える。
        if (m_isStageEditorEditor && m_editor && m_editor->HadUnappliedChangesAtPlay()
            && !m_clearMenuItems.empty() && m_clearMenuItems.front() == ClearMenuItem::NextStage) {
            const char* const unapplied = kClearTextUnapplied;
            const ImVec2 us = textSize(hintPx, unapplied);
            drawText(hintPx, ImVec2(centerX - us.x * 0.5f, nextY), IM_COL32(255, 190, 90, alphaOf(255, a)), unapplied);
        }
    }
    drawList->PopClipRect();
}

// -----------------------------
//  やられた時の黒い丸(2026-11-06)。キャラに向かって閉じ、復活地点で開く。
//  丸の外側を、内側の円と外側の大きな円の間の四角で埋めて描く。
// -----------------------------
void GameScene::DrawDeathIris()
{
    const float openness = GetDeathIrisOpenness();
    if (openness >= 1.0f || !m_playerObject) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);

    // 丸の中心: やられた所(閉じる時)/ 復活したキャラ(開く時)の体の真ん中。画面の外なら画面の中へ寄せる。
    const Vector3 base = m_isDying ? m_deathPosition : m_playerObject->GetTransform().GetPosition();
    const Vector3 world(base.x, base.y + kDeathIrisCenterHeight, base.z);
    ImVec2 center(vpX + vpW * 0.5f, vpY + vpH * 0.5f);
    if (Vector3::Transform(world, view).z > 0.0f) {
        DirectX::XMFLOAT3 screen{};
        DirectX::XMStoreFloat3(&screen, DirectX::XMVector3Project(
            DirectX::XMVectorSet(world.x, world.y, world.z, 1.0f),
            0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, DirectX::XMMatrixIdentity()));
        const float margin = vpH * 0.12f;
        center = ImVec2(vpX + std::clamp(screen.x, margin, vpW - margin), vpY + std::clamp(screen.y, margin, vpH - margin));
    }

    // 開いている時の半径 = 中心から一番遠い画面の角まで。
    const float dx = std::max(center.x - vpX, vpX + vpW - center.x);
    const float dy = std::max(center.y - vpY, vpY + vpH - center.y);
    const float maxRadius = std::sqrt(dx * dx + dy * dy) * 1.02f;
    const float radius = maxRadius * std::clamp(openness, 0.0f, 1.0f);
    const float outer = maxRadius * 2.0f + 10.0f;

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), true);
    const ImU32 black = IM_COL32(0, 0, 0, 255);
    if (radius < 1.0f) {
        drawList->AddRectFilled(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), black);
    }
    else {
        // 四角どうしの境目に細い隙間が出ないよう、ふちのぼかしを切って描く。
        const ImDrawListFlags savedFlags = drawList->Flags;
        drawList->Flags &= ~ImDrawListFlags_AntiAliasedFill;
        constexpr int kSegments = 72;
        for (int i = 0; i < kSegments; ++i) {
            const float a0 = 6.28318531f * static_cast<float>(i) / kSegments;
            const float a1 = 6.28318531f * static_cast<float>(i + 1) / kSegments;
            const ImVec2 d0(std::cos(a0), std::sin(a0));
            const ImVec2 d1(std::cos(a1), std::sin(a1));
            drawList->AddQuadFilled(
                ImVec2(center.x + d0.x * radius, center.y + d0.y * radius),
                ImVec2(center.x + d0.x * outer, center.y + d0.y * outer),
                ImVec2(center.x + d1.x * outer, center.y + d1.y * outer),
                ImVec2(center.x + d1.x * radius, center.y + d1.y * radius), black);
        }
        drawList->Flags = savedFlags;
    }
    drawList->PopClipRect();
}

// -----------------------------
//  画面の黒いフェード。ステージに入った時は真っ黒から明るくし、クリア画面で決めた後は暗くしてから次へ進む。
// -----------------------------
void GameScene::DrawScreenFade()
{
    if (m_screenFadeAlpha <= 0.0f) {
        return;
    }
    // ゆっくり始まりゆっくり終わる(smoothstep)。ロード画面と同じく、ウィンドウ全体に掛ける。
    const float a = m_screenFadeAlpha * m_screenFadeAlpha * (3.0f - 2.0f * m_screenFadeAlpha);
    ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f),
        ImVec2(static_cast<float>(Application::GetWidth()), static_cast<float>(Application::GetHeight())),
        IM_COL32(0, 0, 0, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f)));
}
// -----------------------------
//  練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3.2)。左上(ハートの下)に
//  「見出し やること 2/6」と行を並べる。今の行は大きく、終わった行は ✓ で薄く、まだの行は □。
//  1行できたら「OK！」を画面の中央より右上に大きく出す。全部終わったら終わりの文を出す。
// -----------------------------
void GameScene::DrawLessonUI()
{
    if (m_activeLessonIndex < 0 || m_activeLessonIndex >= static_cast<int>(m_stageObjects.lessons.size())
        || m_activeLessonIndex >= static_cast<int>(m_lessonRuntime.size()) || m_stageCueActive >= 0) {
        return;
    }
    const LessonDef& lesson = m_stageObjects.lessons[static_cast<std::size_t>(m_activeLessonIndex)];
    const LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)];
    const std::vector<const StepDef*> steps = GetLessonSteps(m_activeLessonIndex);
    ImGuiSystem::RequestHudGlyphs(kHudTextLessonHeading);
    ImGuiSystem::RequestHudGlyphs(kHudTextLessonOk);

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);

    // 見出し(リストの名前)と、何行目か。
    char countText[32]{};
    std::snprintf(countText, sizeof(countText), "%s %d/%d", kHudTextLessonHeading,
        std::min(runtime.doneCount + (runtime.finished ? 0 : 1), static_cast<int>(steps.size())), static_cast<int>(steps.size()));
    const ImVec2 titleSize = CalcHudTextSize(HudFont::Body, lesson.title.c_str());
    const ImVec2 countSize = CalcHudTextSize(HudFont::Small, countText);

    const float pad = HudPx(10.0f);
    const float markSize = HudPx(14.0f);
    const float markGap = HudPx(8.0f);
    const float rowGap = HudPx(5.0f);
    const bool showDoneText = runtime.finished && m_lessonDoneTextRemaining > 0.0f && !lesson.doneText.empty();
    // 欄の幅は、一番長い行に合わせる。
    float contentWidth = titleSize.x + HudPx(14.0f) + countSize.x;
    for (int i = 0; i < static_cast<int>(steps.size()); ++i) {
        if (!IsLessonStepShown(m_activeLessonIndex, i)) continue;
        const bool current = !runtime.finished && i == runtime.doneCount;
        const ImVec2 size = CalcHudTextSize(current ? HudFont::Body : HudFont::Small, steps[static_cast<std::size_t>(i)]->text.c_str());
        contentWidth = std::max(contentWidth, markSize + markGap + size.x);
    }
    if (showDoneText) {
        contentWidth = std::max(contentWidth, CalcHudTextSize(HudFont::Body, lesson.doneText.c_str()).x);
    }

    const float left = vpX + HudPx(kHudMargin);
    const float top = vpY + (UsesLives() ? HudPx(18.0f + 30.0f + 8.0f + 14.0f) : HudPx(18.0f));
    float y = top + pad;
    // 先に高さを数える(背景を先に敷くため)。
    float height = pad + std::max(titleSize.y, countSize.y) + HudPx(8.0f);
    for (int i = 0; i < static_cast<int>(steps.size()); ++i) {
        if (!IsLessonStepShown(m_activeLessonIndex, i)) continue;
        const bool current = !runtime.finished && i == runtime.doneCount;
        height += CalcHudTextSize(current ? HudFont::Body : HudFont::Small, steps[static_cast<std::size_t>(i)]->text.c_str()).y
            + (current ? HudPx(8.0f) : 0.0f) + rowGap;
    }
    if (showDoneText) {
        height += CalcHudTextSize(HudFont::Body, lesson.doneText.c_str()).y + HudPx(10.0f);
    }
    height += pad - rowGap;
    const float width = contentWidth + pad * 2.0f;
    drawList->AddRectFilled(ImVec2(left, top), ImVec2(left + width, top + height), IM_COL32(10, 12, 18, 190), HudPx(8.0f));
    drawList->AddRect(ImVec2(left, top), ImVec2(left + width, top + height), IM_COL32(255, 255, 255, 60), HudPx(8.0f));

    DrawHudText(drawList, HudFont::Body, ImVec2(left + pad, y), IM_COL32(255, 220, 90, 255), lesson.title.c_str(), true);
    DrawHudText(drawList, HudFont::Small, ImVec2(left + width - pad - countSize.x, y + (titleSize.y - countSize.y) * 0.5f),
        IM_COL32(220, 225, 235, 255), countText, true);
    y += std::max(titleSize.y, countSize.y) + HudPx(8.0f);

    const float lineWidth = std::max(1.5f, HudPx(2.0f));
    for (int i = 0; i < static_cast<int>(steps.size()); ++i) {
        if (!IsLessonStepShown(m_activeLessonIndex, i)) continue;
        const StepDef& step = *steps[static_cast<std::size_t>(i)];
        const bool done = i < runtime.doneCount;
        const bool current = !runtime.finished && i == runtime.doneCount;
        const HudFont font = current ? HudFont::Body : HudFont::Small;
        const std::string stepText = GetStepDisplayText(step);
        const ImVec2 textSize = CalcHudTextSize(font, stepText.c_str());
        const float rowHeight = textSize.y + (current ? HudPx(8.0f) : 0.0f);
        if (current) {
            // 今の行は青い帯で目立たせる。
            drawList->AddRectFilled(ImVec2(left + HudPx(4.0f), y - HudPx(2.0f)), ImVec2(left + width - HudPx(4.0f), y + rowHeight - HudPx(2.0f)),
                IM_COL32(28, 104, 210, 200), HudPx(6.0f));
        }
        const float textY = y + (current ? HudPx(2.0f) : 0.0f);
        // 印(✓ / □)。フォントに無い字を避けて線で描く。
        const ImVec2 m0(left + pad, textY + (textSize.y - markSize) * 0.5f);
        const ImVec2 m1(m0.x + markSize, m0.y + markSize);
        if (done) {
            drawList->AddLine(ImVec2(m0.x + markSize * 0.10f, m0.y + markSize * 0.55f), ImVec2(m0.x + markSize * 0.40f, m0.y + markSize * 0.85f),
                IM_COL32(120, 230, 140, 255), lineWidth + 1.0f);
            drawList->AddLine(ImVec2(m0.x + markSize * 0.40f, m0.y + markSize * 0.85f), ImVec2(m0.x + markSize * 0.95f, m0.y + markSize * 0.12f),
                IM_COL32(120, 230, 140, 255), lineWidth + 1.0f);
        }
        else {
            drawList->AddRect(m0, m1, current ? IM_COL32(255, 255, 255, 255) : IM_COL32(200, 200, 200, 150), HudPx(2.0f), 0, lineWidth);
        }
        const ImU32 textColor = current ? IM_COL32(255, 255, 255, 255) : done ? IM_COL32(200, 205, 215, 150) : IM_COL32(220, 220, 220, 170);
        DrawHudText(drawList, font, ImVec2(m1.x + markGap, textY), textColor, stepText.c_str(), true);
        y += rowHeight + rowGap;
    }
    if (showDoneText) {
        y += HudPx(4.0f);
        DrawHudText(drawList, HudFont::Body, ImVec2(left + pad, y), IM_COL32(255, 220, 90, 255), lesson.doneText.c_str(), true);
    }

    // 1行できた時の「OK！」。出始めは大きく、少しずつ元の大きさへ。最後は薄くして消す。
    if (m_lessonOkRemaining > 0.0f) {
        ImFont* font = ImGuiSystem::GetHudFont(HudFont::Display);
        if (!font) {
            font = GetHudFontOrDefault(HudFont::Large);
        }
        const float shown = 1.0f - m_lessonOkRemaining;
        const float pop = 1.0f + 0.35f * std::max(0.0f, 1.0f - shown / 0.15f);
        const float alpha = std::clamp(m_lessonOkRemaining / 0.3f, 0.0f, 1.0f);
        const float fontPx = HudPx(64.0f) * pop;
        const ImVec2 size = font->CalcTextSizeA(fontPx, FLT_MAX, 0.0f, kHudTextLessonOk);
        const ImVec2 pos(std::floor(vpX + screenWidth * 0.64f - size.x * 0.5f), std::floor(vpY + screenHeight * 0.30f - size.y * 0.5f));
        const int a = static_cast<int>(255.0f * alpha);
        DrawHudTextPlate(drawList, ImVec2(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f), size, fontPx, alpha, IM_COL32(140, 240, 120, 0));
        drawList->AddText(font, fontPx, ImVec2(pos.x + HudPx(3.0f), pos.y + HudPx(3.0f)), IM_COL32(0, 0, 0, a * 2 / 3), kHudTextLessonOk);
        drawList->AddText(font, fontPx, pos, IM_COL32(140, 240, 120, a), kHudTextLessonOk);
    }
    drawList->PopClipRect();
}

namespace
{
// 日本語の文を、幅に収まるよう1文字ずつ測って折り返す(ImGui の折り返しは空白でしか切らないため)。
// 「。」「、」「）」「」」などは行の頭に来ないよう、前の行に付けたまま少しはみ出させる。
std::vector<std::string> WrapLessonText(ImFont* font, float px, const std::string& text, float width)
{
    std::vector<std::string> lines;
    std::string line;
    const auto isNoStart = [](const std::string& ch) {
        static const char8_t* const kNoStart[] = { u8"。", u8"、", u8"）", u8"」", u8"』", u8"！", u8"？", u8"ー", u8"ッ", u8"っ", u8"ャ", u8"ゃ", u8"ュ", u8"ゅ", u8"ョ", u8"ょ", u8")", u8",", u8".", u8"!", u8"?" };
        for (const char8_t* s : kNoStart) {
            if (ch == reinterpret_cast<const char*>(s)) return true;
        }
        return false;
    };
    std::size_t i = 0;
    while (i < text.size()) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        // 改行(ファイルの「\n」)はそこで行を変える(文の切れ目で行を変えたい時。2026-12-07)。
        if (c == '\n') {
            lines.push_back(line);
            line.clear();
            i += 1;
            continue;
        }
        const std::size_t len = (c < 0x80) ? 1 : (c < 0xE0) ? 2 : (c < 0xF0) ? 3 : 4;
        const std::string ch = text.substr(i, len);
        i += len;
        const std::string next = line + ch;
        const float w = font->CalcTextSizeA(px, FLT_MAX, 0.0f, next.c_str()).x;
        if (w > width && !line.empty() && !isNoStart(ch)) {
            // 英数字の途中(WASD など)では切らず、その語の頭から次の行へ送る。
            std::size_t cut = line.size();
            while (cut > 0 && std::isalnum(static_cast<unsigned char>(line[cut - 1])) && (ch.size() == 1 && std::isalnum(static_cast<unsigned char>(ch[0])))) {
                --cut;
            }
            if (cut > 0 && cut < line.size()) {
                lines.push_back(line.substr(0, cut));
                line = line.substr(cut) + ch;
            }
            else {
                lines.push_back(line);
                line = (ch == " ") ? std::string() : ch;
            }
            continue;
        }
        line = next;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}
}

// -----------------------------
//  練習の説明の札(STEP の intro)と、画面の下寄りに出す今の行(2026-11-26)。
//  第2回審査会の指摘「見てほしい順に1つずつフォーカスする」「UI が小さい・初見では左上のやることリストが見えない」。
//  札が出ている間はゲームを止め(GameScene::OnUpdate)、決定で閉じる。
// -----------------------------
void GameScene::DrawLessonCardUI()
{
    const StepDef* step = GetCurrentLessonStep();
    if (!step || m_gameState != GameState::Playing || m_isDying) {
        return;
    }
    const LessonDef& lesson = m_stageObjects.lessons[static_cast<std::size_t>(m_activeLessonIndex)];
    const LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)];
    const int stepCount = static_cast<int>(GetLessonSteps(m_activeLessonIndex).size());
    const bool usePad = UsePadHudLabels();

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    const float centerX = vpX + screenWidth * 0.5f;

    if (m_lessonCardOpen) {
        // プレビューを見せる行(setup=focus:preview)は、札を画面の上に寄せて真ん中のプレビューを空け、
        // 札からプレビューへ矢印を出す(2026-12-07 依頼者「真ん中に札があってプレビューが見えない」)。
        const bool topCard = step->setup.find("focus:preview") != std::string::npos;
        // 後ろを少し暗くして、札だけを見せる(上に寄せる時は、プレビューが見えるよう薄く)。
        drawList->AddRectFilled(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), IM_COL32(0, 0, 0, topCard ? 40 : 110));

        const std::string introTemplate = (usePad && !step->padIntro.empty()) ? step->padIntro : step->intro;
        std::string intro = ExpandInputTokens(introTemplate, usePad);
        // エディタの Inspector で打った「\n」(2文字)も改行にする。
        for (std::size_t at = intro.find("\\n"); at != std::string::npos; at = intro.find("\\n", at)) {
            intro.replace(at, 2, "\n");
        }
        char heading[160]{};
        std::snprintf(heading, sizeof(heading), "%s  %d/%d", lesson.title.c_str(), runtime.doneCount + 1, stepCount);

        ImFont* bodyFont = GetHudFontOrDefault(HudFont::Large);
        const float bodyPx = bodyFont->FontSize * bodyFont->Scale;
        const float pad = HudPx(26.0f);
        float width = std::min(screenWidth - HudPx(40.0f), HudPx(820.0f));
        // 改行で行を分けた文は、1行が折り返さずに入るよう札を広げる(画面の幅まで)。
        if (intro.find('\n') != std::string::npos) {
            float longest = 0.0f;
            std::size_t from = 0;
            while (from <= intro.size()) {
                const std::size_t to = intro.find('\n', from);
                const std::string part = intro.substr(from, (to == std::string::npos ? intro.size() : to) - from);
                longest = std::max(longest, bodyFont->CalcTextSizeA(bodyPx, FLT_MAX, 0.0f, part.c_str()).x);
                if (to == std::string::npos) break;
                from = to + 1;
            }
            width = std::min(screenWidth - HudPx(40.0f), std::max(width, longest + pad * 2.0f + bodyPx * 0.8f + HudPx(4.0f)));
        }
        // 「。」などを前の行に付けてはみ出させる分(1文字)を空けておく。
        const float wrap = width - pad * 2.0f - bodyPx * 0.8f;
        const ImVec2 headSize = CalcHudTextSize(HudFont::Body, heading);
        const std::vector<std::string> bodyLines = WrapLessonText(bodyFont, bodyPx, intro, wrap);
        const float lineGap = bodyPx * 0.25f;
        const ImVec2 bodySize(wrap, bodyLines.empty() ? 0.0f
            : bodyPx * static_cast<float>(bodyLines.size()) + lineGap * static_cast<float>(bodyLines.size() - 1));

        const float hintPx = HudPx(22.0f);
        const SceneText::HintItem hints[] = {
            { "A", "Enter/Space", reinterpret_cast<const char*>(u8"次へ"), nullptr },
            { "View", "Backspace", reinterpret_cast<const char*>(u8"練習を飛ばす"), nullptr },
        };
        const float hintW = SceneText::MeasureHintRow(hintPx, hints, 2, usePad);
        const float height = pad + headSize.y + HudPx(14.0f) + bodySize.y + HudPx(22.0f) + hintPx * 1.6f + pad;
        const float left = std::floor(centerX - width * 0.5f);
        // 上に寄せる時は進行バー(上の端から 45px ほど)のすぐ下。
        const float top = topCard ? std::floor(vpY + HudPx(58.0f)) : std::floor(vpY + screenHeight * 0.42f - height * 0.5f);

        // 出始めに少し下から上がる。
        const float appear = std::clamp(m_lessonCardShownSeconds / 0.15f, 0.0f, 1.0f);
        const float lift = (1.0f - appear) * HudPx(16.0f);
        const ImVec2 p0(left, top + lift);
        const ImVec2 p1(left + width, top + height + lift);
        drawList->AddRectFilled(p0, p1, IM_COL32(16, 22, 38, 240), HudPx(12.0f));
        drawList->AddRect(p0, p1, IM_COL32(245, 200, 40, 255), HudPx(12.0f), 0, std::max(2.0f, HudPx(3.0f)));
        // 左の黄色い差し色(ほかの帯と同じ色)。
        drawList->AddRectFilled(ImVec2(p0.x, p0.y + HudPx(12.0f)), ImVec2(p0.x + HudPx(6.0f), p1.y - HudPx(12.0f)),
            IM_COL32(245, 200, 40, 255));

        float y = p0.y + pad;
        DrawHudText(drawList, HudFont::Body, ImVec2(p0.x + pad, y), IM_COL32(255, 220, 90, 255), heading, true);
        y += headSize.y + HudPx(14.0f);
        for (std::size_t li = 0; li < bodyLines.size(); ++li) {
            const float ly = std::floor(y + (bodyPx + lineGap) * static_cast<float>(li));
            drawList->AddText(bodyFont, bodyPx, ImVec2(std::floor(p0.x + pad + HudPx(2.0f)), ly + HudPx(2.0f)),
                IM_COL32(0, 0, 0, 170), bodyLines[li].c_str());
            drawList->AddText(bodyFont, bodyPx, ImVec2(std::floor(p0.x + pad), ly), IM_COL32(255, 255, 255, 255), bodyLines[li].c_str());
        }
        y += bodySize.y + HudPx(22.0f);
        // 決定できるまでの短い間は、案内を薄くしておく。
        const int hintAlpha = (m_lessonCardShownSeconds >= 0.4f) ? 255 : 110;
        SceneText::DrawHintRow(drawList, hintPx, ImVec2(std::floor(centerX - hintW * 0.5f), std::floor(y)),
            IM_COL32(230, 235, 245, 255), hints, 2, usePad, 0, hintAlpha);

        // 札の下から、プレビューの上の端へ向けて黄色い矢印(上下に揺らす)。
        if (topCard && m_isBuildingMode && m_wallPreviewHasTarget) {
            float pvX, pvY, pvW, pvH;
            Matrix4x4 view, projection;
            GetPickViewport(pvX, pvY, pvW, pvH, view, projection);
            const Vector3 target = m_wallPreviewPlacement.position + Vector3(0.0f, m_wallPreviewPlacement.size.y * 0.5f, 0.0f);
            if (Vector3::Transform(target, view).z > 0.0f) {
                Vector3 screen;
                DirectX::XMStoreFloat3(&screen, DirectX::XMVector3Project(DirectX::XMVectorSet(target.x, target.y, target.z, 1.0f),
                    0.0f, 0.0f, pvW, pvH, 0.0f, 1.0f, projection, view, DirectX::XMMatrixIdentity()));
                const float bob = std::sin(static_cast<float>(ImGui::GetTime()) * 4.0f) * HudPx(6.0f);
                const float x = std::floor(pvX + screen.x);
                const float startY = p1.y + HudPx(10.0f);
                const float tipY = std::floor(std::max(startY + HudPx(60.0f), pvY + screen.y) + bob);
                const float headH = HudPx(26.0f);
                const float headW = HudPx(22.0f);
                const ImU32 yellow = IM_COL32(245, 200, 40, 255);
                const ImU32 outline = IM_COL32(40, 30, 0, 220);
                const float shaftW = HudPx(8.0f);
                drawList->AddRectFilled(ImVec2(x - shaftW * 0.5f - 2.0f, startY - 2.0f), ImVec2(x + shaftW * 0.5f + 2.0f, tipY - headH + 2.0f), outline);
                drawList->AddRectFilled(ImVec2(x - shaftW * 0.5f, startY), ImVec2(x + shaftW * 0.5f, tipY - headH + 1.0f), yellow);
                drawList->AddTriangleFilled(ImVec2(x - headW, tipY - headH), ImVec2(x + headW, tipY - headH), ImVec2(x, tipY), yellow);
                drawList->AddTriangle(ImVec2(x - headW, tipY - headH), ImVec2(x + headW, tipY - headH), ImVec2(x, tipY), outline,
                    std::max(1.5f, HudPx(2.0f)));
            }
        }
    }
    else if (m_lessonOkRemaining <= 0.0f) {
        // 札を閉じた後は、今の行を画面の下寄り(照準より下)に大きめに出す。左上の欄は全体を見る用に残す。
        const std::string text = GetStepDisplayText(*step);
        const ImVec2 size = CalcHudTextSize(HudFont::Large, text.c_str());
        const float fontPx = size.y;
        // 照準とゴールの目印(あと○マス)より下、操作ガイドより上。
        const ImVec2 center(centerX, vpY + screenHeight * 0.83f);
        DrawHudTextPlate(drawList, center, size, fontPx, 1.0f);
        DrawHudText(drawList, HudFont::Large, ImVec2(center.x - size.x * 0.5f, center.y - size.y * 0.5f),
            IM_COL32(255, 255, 255, 255), text.c_str(), true);
    }
    drawList->PopClipRect();
}


// -----------------------------
//  ステージ進捗バー。スタート→中継地点→ゴールの道のりの、どこまで来たかを
//  画面の上中央に出す。ゴールのあるステージ(FreeBuild以外)でだけ表示する。
//  仕様: docs/ステージ進捗バー_仕様.md
// -----------------------------
void GameScene::DrawStageProgressBar()
{
    if (!m_stageProgressBarEnabled || !DoesCurrentStageUseGoal()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    float barWidth = std::min(screenWidth * 0.42f, HudPx(520.0f));
    const float barHeight = HudPx(12.0f);
    float left = vpX + (screenWidth - barWidth) * 0.5f;
    // UIの大きさを大きくするとハートの列が伸びるので、ハートの帯の右に寄せ、はみ出す分は短くする(2026-11-24)。
    if (UsesLives()) {
        const int hearts = std::max(m_lifeStock, m_livesRemaining);
        const float heartsRight = vpX + HudPx(kHudMargin) + hearts * HudPx(30.0f) + std::max(0, hearts - 1) * HudPx(8.0f)
            + HudPx(8.0f) + HudPx(24.0f);
        if (left < heartsRight) {
            left = heartsRight;
            barWidth = std::max(HudPx(80.0f), std::min(barWidth, vpX + screenWidth - HudPx(kHudMargin) - left));
        }
    }
    const float top = vpY + HudPx(26.0f);
    const float radius = barHeight * 0.5f;
    const float pad = HudPx(7.0f);

    // 3D背景の上でも形が読めるよう、後ろに暗い帯を敷く(ライフ表示と同じ考え方)。
    drawList->AddRectFilled(ImVec2(left - pad, top - pad), ImVec2(left + barWidth + pad, top + barHeight + pad),
        IM_COL32(0, 0, 0, 90), radius + pad);
    drawList->AddRectFilled(ImVec2(left, top), ImVec2(left + barWidth, top + barHeight),
        IM_COL32(26, 30, 38, 225), radius);

    // 進んだ分。0 の時も丸く見えるよう、最低でもバーの高さ分は塗る。
    const float fillWidth = std::max(barHeight, barWidth * m_stageProgress01);
    drawList->AddRectFilled(ImVec2(left, top), ImVec2(left + fillWidth, top + barHeight),
        IM_COL32(242, 204, 38, 235), radius);
    drawList->AddRect(ImVec2(left, top), ImVec2(left + barWidth, top + barHeight),
        IM_COL32(255, 255, 255, 70), radius, 0, HudPx(1.0f));

    // 中継地点の目盛り。通過済みは暗く、これからの分は明るく出す。
    std::vector<float> ticks;
    GetStageProgressTickRatios(ticks);
    for (const float ratio : ticks) {
        const float x = left + barWidth * ratio;
        const bool passed = (ratio <= m_stageProgress01);
        drawList->AddRectFilled(ImVec2(x - HudPx(1.0f), top + HudPx(2.0f)),
            ImVec2(x + HudPx(1.0f), top + barHeight - HudPx(2.0f)),
            passed ? IM_COL32(120, 95, 10, 200) : IM_COL32(255, 255, 255, 110));
    }

    // 今いる場所のつまみ。
    const float markerX = left + barWidth * m_stageProgress01;
    const float markerY = top + barHeight * 0.5f;
    drawList->AddCircleFilled(ImVec2(markerX, markerY), radius + HudPx(3.0f), IM_COL32(20, 22, 28, 220));
    drawList->AddCircleFilled(ImVec2(markerX, markerY), radius + HudPx(1.0f), IM_COL32(255, 255, 255, 250));

    // 両端の文字と、今の割合。
    const char* startLabel = "START";
    const char* goalLabel = "GOAL";
    const ImVec2 startSize = CalcHudTextSize(HudFont::Small, startLabel);
    const ImVec2 goalSize = CalcHudTextSize(HudFont::Small, goalLabel);
    const float labelY = top + barHeight + pad + HudPx(2.0f);
    DrawHudText(drawList, HudFont::Small, ImVec2(left, labelY), IM_COL32(210, 215, 230, 230), startLabel, true);
    DrawHudText(drawList, HudFont::Small, ImVec2(left + barWidth - goalSize.x, labelY),
        IM_COL32(242, 204, 38, 240), goalLabel, true);

    char percentText[8]{};
    std::snprintf(percentText, sizeof(percentText), "%d%%", static_cast<int>(m_stageProgress01 * 100.0f + 0.5f));
    const ImVec2 percentSize = CalcHudTextSize(HudFont::Small, percentText);
    DrawHudText(drawList, HudFont::Small,
        ImVec2(left + (barWidth - percentSize.x) * 0.5f, labelY),
        IM_COL32(255, 255, 255, 235), percentText, true);

    (void)startSize;
}

// -----------------------------
//  やられた時の死因表示(「串刺しになって死んだ」など)。文字だけだと見落とすため、
//  画面の中央上寄りに赤い帯を敷いて大きく出し、出始めは上から少し落として目を引く。
// -----------------------------
void GameScene::DrawDeathMessageUI()
{
    if (!m_deathFeedbackEnabled || m_deathMessageRemaining <= 0.0f) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const char* text = GetDeathCauseInfo(m_lastDeathCause).message;
    const ImVec2 textSize = CalcHudTextSize(HudFont::Large, text);
    const float shownSeconds = kDeathMessageSeconds - m_deathMessageRemaining;
    const float fadeIn = std::clamp(shownSeconds / 0.12f, 0.0f, 1.0f);
    const float fadeOut = std::clamp(m_deathMessageRemaining / 0.5f, 0.0f, 1.0f);
    const float alpha = std::min(fadeIn, fadeOut);

    const float centerX = vpX + screenWidth * 0.5f;
    const float centerY = vpY + screenHeight * 0.30f - (1.0f - fadeIn) * HudPx(12.0f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawHudTextPlate(drawList, ImVec2(centerX, centerY), textSize, textSize.y, alpha, IM_COL32(235, 60, 70, 0));
    DrawHudText(drawList, HudFont::Large,
        ImVec2(centerX - textSize.x * 0.5f, centerY - textSize.y * 0.5f),
        IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha)), text, true);
}

// -----------------------------
//  ステージの外へ出ようとした・範囲外/建築禁止に建築しようとした時の警告(画面上部)。
//  死因の表示と同じ作りで、左に黄色い警告の三角を付ける。
// -----------------------------
void GameScene::DrawStageWarningUI()
{
    if (!m_stageWarningText || m_stageWarningRemaining <= 0.0f || m_isDying) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const char* text = m_stageWarningText;
    const ImVec2 textSize = CalcHudTextSize(HudFont::Body, text);
    const float fadeIn = std::clamp(m_stageWarningShownSeconds / 0.10f, 0.0f, 1.0f);
    const float fadeOut = std::clamp(m_stageWarningRemaining / 0.4f, 0.0f, 1.0f);
    const float alpha = std::min(fadeIn, fadeOut);

    const float iconSize = textSize.y * 0.95f;
    const float gap = HudPx(12.0f);
    const float contentWidth = iconSize + gap + textSize.x;
    const float centerX = vpX + screenWidth * 0.5f;
    const float centerY = vpY + screenHeight * 0.20f;
    const float left = centerX - contentWidth * 0.5f;

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    DrawHudTextPlate(drawList, ImVec2(centerX, centerY), ImVec2(contentWidth, textSize.y), textSize.y, alpha, IM_COL32(235, 60, 70, 0));

    // 警告の三角(黄)と「!」。
    const ImU32 iconColor = IM_COL32(255, 206, 60, static_cast<int>(255.0f * alpha));
    const ImU32 markColor = IM_COL32(16, 22, 38, static_cast<int>(255.0f * alpha));
    const ImVec2 top(left + iconSize * 0.5f, centerY - iconSize * 0.5f);
    const ImVec2 bottomLeft(left, centerY + iconSize * 0.45f);
    const ImVec2 bottomRight(left + iconSize, centerY + iconSize * 0.45f);
    drawList->AddTriangleFilled(top, bottomRight, bottomLeft, iconColor);
    const float markWidth = std::max(1.5f, iconSize * 0.11f);
    drawList->AddLine(ImVec2(top.x, centerY - iconSize * 0.18f), ImVec2(top.x, centerY + iconSize * 0.14f), markColor, markWidth);
    drawList->AddCircleFilled(ImVec2(top.x, centerY + iconSize * 0.30f), markWidth * 0.65f, markColor);

    DrawHudText(drawList, HudFont::Body,
        ImVec2(left + iconSize + gap, centerY - textSize.y * 0.5f),
        IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha)), text, true);
}

void GameScene::DrawTimerUI()
{
    if (!DoesCurrentStageUseTimeLimit()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    ImGui::SetNextWindowPos(
        ImVec2(vpX + screenWidth * 0.5f, vpY + screenHeight * 0.13f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("##StageTimer", nullptr, kOverlayFlags);

    // 文字は拡大せず、そのサイズで焼いたHUDフォントで描く(にじみ防止)。
    const char* label = "TIME";
    const ImVec2 labelSize = CalcHudTextSize(HudFont::Small, label);

    char valueText[16]{};
    std::snprintf(valueText, sizeof(valueText), "%.1f", m_stageTimeRemaining);
    const ImVec2 valueSize = CalcHudTextSize(HudFont::Large, valueText);

    const float blockWidth = std::max(labelSize.x, valueSize.x);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    // 残り5秒以下は赤みを強くし、一目で残り時間が少ないと分かるようにする。
    const bool isUrgent = m_stageTimeRemaining <= 5.0f;
    const ImU32 valueColor = isUrgent ? IM_COL32(255, 90, 90, 255) : IM_COL32(255, 255, 255, 255);

    DrawHudText(drawList, HudFont::Small,
        ImVec2(origin.x + (blockWidth - labelSize.x) * 0.5f, origin.y),
        IM_COL32(200, 205, 220, 255), label, true);
    DrawHudText(drawList, HudFont::Large,
        ImVec2(origin.x + (blockWidth - valueSize.x) * 0.5f, origin.y + labelSize.y + 2.0f),
        valueColor, valueText, true);

    ImGui::Dummy(ImVec2(blockWidth, labelSize.y + valueSize.y + 4.0f));
    ImGui::End();
}

// -----------------------------
//  画面中央固定の建築カーソル(照準)を描画する。デバッグ表示ではなく正式な
//  ゲームUIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
//  cursor_01.pngは横に白(左半分)/赤(右半分)を並べたテクスチャで、UVだけを
//  切り替えて表示する(建築可能=白、不可能=赤)。色の判定は最終的な
//  IsWallPlacementAllowed()の結果をそのまま使う(Rayが何かに当たっただけでは
//  白にしない)。
// -----------------------------
// -----------------------------
//  コントローラーで編集している時の仮のカーソル(白い丸と点)。
// -----------------------------
void GameScene::DrawPadEditCursor()
{
#if GAME_ENABLE_GAME_UI
    if (!m_isWallEditMode || !m_padEditCursorActive) {
        return;
    }
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const ImVec2 c(m_padEditCursorX, m_padEditCursorY);
    const float r = HudPx(12.0f);
    drawList->AddCircle(c, r + 1.5f, IM_COL32(0, 0, 0, 160), 32, 4.0f);
    drawList->AddCircle(c, r, IM_COL32(255, 255, 255, 240), 32, 2.5f);
    drawList->AddCircleFilled(c, HudPx(2.5f), IM_COL32(255, 255, 255, 240), 12);
#endif
}
void GameScene::DrawBuildCursor()
{
    const bool placeable = IsCurrentCursorPlacementValid();

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);
    const ImVec2 center(vpX + screenWidth * 0.5f, vpY + screenHeight * 0.5f);

    // 2026-11-06 依頼者確定(D3): 絵(cursor_01.png)を縮めて貼るとギザギザ・もやが出るので、同じ形を線と図形で描く。
    // 形は元の絵(片方 887px 四方)の座標で書き、画面の大きさへ縮める。真ん中は元の絵の真ん中(443,443)。
    const float halfSize = HudPx(kBuildCursorHalfSize) * std::clamp(m_debugCursorScale, 0.5f, 8.0f);
    const float k = halfSize / 443.5f;
    const auto P = [&](float x, float y) { return ImVec2(center.x + (x - 443.5f) * k, center.y + (y - 443.5f) * k); };
    const float outline = std::max(1.0f, 10.0f * k);
    const ImU32 fill = placeable ? IM_COL32(242, 242, 242, 255) : IM_COL32(232, 32, 32, 255);
    const ImU32 edge = IM_COL32(10, 10, 12, 235);
    constexpr float kDeg = 3.14159265f / 180.0f;

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    // 黒いふち → 色の順に、同じ形を2回描く。
    for (int pass = 0; pass < 2; ++pass) {
        const bool isEdge = (pass == 0);
        const ImU32 col = isEdge ? edge : fill;
        const float grow = isEdge ? outline : 0.0f;
        const auto arc = [&](float cx, float cy, float r, float a0, float a1, float thick) {
            drawList->PathArcTo(P(cx, cy), r * k, a0 * kDeg, a1 * kDeg, 24);
            drawList->PathStroke(col, 0, thick * k + grow * 2.0f);
        };
        const auto rect = [&](float x0, float y0, float x1, float y1) {
            drawList->AddRectFilled(ImVec2(P(x0, y0).x - grow, P(x0, y0).y - grow), ImVec2(P(x1, y1).x + grow, P(x1, y1).y + grow), col);
        };
        // 外の括弧「( )」と内の括弧
        arc(443.5f, 415.0f, 313.0f, 122.0f, 238.0f, 42.0f);
        arc(443.5f, 415.0f, 313.0f, -58.0f, 58.0f, 42.0f);
        arc(443.5f, 380.0f, 160.0f, 145.0f, 232.0f, 26.0f);
        arc(443.5f, 380.0f, 160.0f, -52.0f, 35.0f, 26.0f);
        // 上の棒・真ん中の点
        rect(425.0f, 140.0f, 462.0f, 265.0f);
        drawList->AddCircleFilled(P(443.5f, 385.0f), 37.0f * k + grow, col, 20);
        // 下の楕円の輪
        drawList->AddEllipse(P(443.5f, 600.0f), ImVec2(185.0f * k, 52.0f * k), col, 0.0f, 32, 22.0f * k + grow * 2.0f);
        // 下向きの矢印(軸と先)
        rect(414.0f, 425.0f, 473.0f, 510.0f);
        const ImVec2 t0 = P(368.0f, 505.0f), t1 = P(519.0f, 505.0f), t2 = P(443.5f, 592.0f);
        drawList->AddTriangleFilled(ImVec2(t0.x - grow * 1.6f, t0.y - grow), ImVec2(t1.x + grow * 1.6f, t1.y - grow),
            ImVec2(t2.x, t2.y + grow * 1.6f), col);
    }
}

// -----------------------------
//  カーソルが編集可能なピースを指している間、編集キーの札(キーキャップ+「編集」)を
//  照準の上に表示する。キーはキー設定の現在の割り当てを出す。
//  デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
//  対象の探索はTryBeginWallEditと同じFindEditablePieceUnderCursor()を使うため、
//  この案内が出ている時は必ず編集キーで実際に編集を開始できる。
// -----------------------------
void GameScene::DrawEditPrompt()
{
    if (!IsHintEnabled(HintKind::ControlGuide)) {
        return;
    }
    if (m_isWallEditMode) {
        // 編集中は編集オーバーレイ自体が表示されるため、開始案内は出さない。
        return;
    }

    if (!FindEditablePieceUnderCursor()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    HudKeyChip chip{ HudActionKey(InputAction::Edit), kHudTextEdit };
    chip.flash = IsLessonKeyFlashing("edit");
    const float width = CalcHudKeyChipWidth(chip);
    // カーソル本体(半径18px)と重ならないよう、照準の上へ表示する。
    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(
        vpX + (screenWidth - width) * 0.5f,
        vpY + screenHeight * 0.5f - kCursorHalfSize - HudPx(8.0f) - HudPx(kHudChipHeight));
    DrawHudKeyChip(ImGui::GetForegroundDrawList(), topLeft, chip);
}

// -----------------------------
//  カーソルが破壊可能なピースを指している間、破壊キーの札(キーキャップ+「こわす」)を
//  照準の下に表示する。キーはキー設定の現在の割り当てを出す。
//  デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
//  対象の探索はTryDestroyPieceUnderCursorと同じFindDestructiblePieceUnderCursor()を
//  使うため、この案内が出ている時は必ず破壊キーで実際に破壊できる。
// -----------------------------
void GameScene::DrawDestroyPrompt()
{
    if (!IsHintEnabled(HintKind::ControlGuide)) {
        return;
    }
    if (m_isWallEditMode) {
        // 編集中は破壊キーを受け付けないため、案内も出さない。
        return;
    }

    if (!FindDestructiblePieceUnderCursor()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const HudKeyChip chip{
        HudActionKey(InputAction::Destroy),
        kHudTextDestroy,
        IM_COL32(255, 150, 150, 255) };
    const float width = CalcHudKeyChipWidth(chip);
    // 編集の札(照準の上)と重ならないよう、照準の下へ表示する。
    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(
        vpX + (screenWidth - width) * 0.5f,
        vpY + screenHeight * 0.5f + kCursorHalfSize + HudPx(8.0f));
    DrawHudKeyChip(ImGui::GetForegroundDrawList(), topLeft, chip);
}

// -----------------------------
//  画面下中央の操作ガイド。通常/建築中/編集中で「今押すと意味のあるキー」だけを出す。
//  キー名はキー設定の現在の割り当て(GameSettings)から作るため、キーを変えればガイドも変わる。
// -----------------------------
void GameScene::DrawControlGuide(float buildBarLeft)
{
    // ゲームモード(難易度)で操作の札を出さないことがある。
    if (!IsHintEnabled(HintKind::ControlGuide)) {
        return;
    }
    auto& settings = GameSettings::GetInstance();
    const auto keyOf = [&settings](InputAction action) {
        return GetHudKeyLabel(settings.GetBinding(action));
    };

    std::vector<HudKeyChip> chips;
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    // お手本を選んでいる間はなぞれないので、「なぞる」の札を「決める」にする(2026-12-10。前は暗くしていた)。
    const bool patternChosen = m_isWallEditMode && m_editPatternIndex[GetEditTargetKindIndex()] >= 0;
    if (UsePadHudLabels()) {
        // コントローラー(docs/コントローラー対応_仕様書.md §2.1・§4)。
        const auto padOf = [&settings](InputAction action) { return PadKeyLabel(settings.GetPadBinding(action)); };
        // 2026-12-10 依頼者(案X): RT＝置く / 決める、RB・LB＝種類 / お手本、B＝編集を取り消す、X＝建築をやめる。
        if (m_isWallEditMode) {
            // お手本を選んでいる間は、RT はなぞらずにその形で決める。
            chips.push_back({ padOf(InputAction::ConfirmEdit), patternChosen ? kHudTextEditDecide : kHudTextEditDrag, white,
                IsLessonKeyFlashing("drag") || IsLessonKeyFlashing("confirm") });
            chips.push_back({ padOf(InputAction::CycleBuildPrev), "", white, IsLessonKeyFlashing("wheel") });
            chips.push_back({ padOf(InputAction::CycleBuild), kHudTextEditPattern, white, IsLessonKeyFlashing("wheel") });
            chips.push_back({ padOf(InputAction::Edit), kHudTextEditCancel });
            chips.push_back({ padOf(InputAction::ResetEdit), kHudTextResetEdit });
        }
        else if (m_isBuildingMode) {
            chips.push_back({ padOf(InputAction::ConfirmEdit), kHudTextPlace, white, IsLessonKeyFlashing("place") });
            chips.push_back({ padOf(InputAction::CycleBuildPrev), "", white, IsLessonKeyFlashing("wheel") });
            chips.push_back({ padOf(InputAction::CycleBuild), kHudTextCycleBuild, white, IsLessonKeyFlashing("wheel") });
            chips.push_back({ padOf(InputAction::CancelBuild), kHudTextQuit });
        }
        else {
            chips.push_back({ padOf(InputAction::Jump), kHudTextJump });
            chips.push_back({ padOf(InputAction::Sprint), kHudTextDash });
        }
    }
    else if (m_isWallEditMode) {
        // 編集中: なぞって離すと決定。ホイールで形のお手本。F で決定(何も変えていなければやめる)。
        // (docs/練習場と編集の直し_仕様書.md §2.7)
        const InputBinding drag = settings.GetBinding(InputAction::ConfirmEdit);
        const bool leftMouse = drag.device == InputBindingDevice::MouseButton && drag.code == 0;
        // 2026-12-10 依頼者(案X): F は取り消して出る。決めるのは左クリック(なぞって離す・お手本を選んでいればクリック)。
        if (patternChosen) {
            chips.push_back({ keyOf(InputAction::ConfirmEdit), kHudTextEditDecide, white, IsLessonKeyFlashing("drag") || IsLessonKeyFlashing("confirm") });
        }
        else {
            chips.push_back({ leftMouse ? std::string(kHudTextLeftDrag) : keyOf(InputAction::ConfirmEdit), kHudTextEditDrag, white,
                IsLessonKeyFlashing("drag") || IsLessonKeyFlashing("confirm") });
        }
        chips.push_back({ kHudTextMouseWheel, kHudTextEditPattern, IM_COL32(255, 255, 255, 255), IsLessonKeyFlashing("wheel") });
        chips.push_back({ keyOf(InputAction::Edit), kHudTextEditCancel });
        chips.push_back({ keyOf(InputAction::ResetEdit), kHudTextResetEdit });
    }
    else if (m_isBuildingMode) {
        chips.push_back({ keyOf(InputAction::ConfirmEdit), kHudTextPlace, IM_COL32(255, 255, 255, 255), IsLessonKeyFlashing("place") });
        if (!m_isCreateStageMode) {
            // 建築中と同じ種類の建築キーをもう一度押すと建築をやめる(UpdateBuildingSystem の toggleBuildPiece)。
            InputAction pieceAction = InputAction::BuildWall;
            if (m_buildPieceMode == BuildPieceMode::EditableFloor) {
                pieceAction = InputAction::BuildFloor;
            }
            else if (m_buildPieceMode == BuildPieceMode::PlainStairs) {
                pieceAction = InputAction::BuildStair;
            }
            chips.push_back({ keyOf(pieceAction), kHudTextQuit });
        }
    }
    else {
        chips.push_back({ keyOf(InputAction::Jump), kHudTextJump });
        chips.push_back({ keyOf(InputAction::Sprint), kHudTextDash });
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const float rowWidth = CalcHudKeyChipRowWidth(chips);
    const float margin = HudPx(kHudMargin);
    float left = vpX + (screenWidth - rowWidth) * 0.5f;
    // エディタの小さいGameView等で右下の建築バーと重なる時は、バーの左側へ寄せる。
    left = std::min(left, buildBarLeft - HudPx(16.0f) - rowWidth);
    left = std::max(left, vpX + margin);
    const float top = vpY + screenHeight - margin - HudPx(kHudChipHeight);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    float x = left;
    for (const HudKeyChip& chip : chips) {
        x += DrawHudKeyChip(drawList, ImVec2(x, top), chip) + HudPx(kHudChipGap);
    }
    drawList->PopClipRect();
}

// -----------------------------
//  編集リスト(docs/編集の見直し_仕様書.md §4.2)。リストのやり方で編集している間だけ、画面の右寄りに
//  「形の小さな絵(白 = 残る / 暗い = 開ける) + 名前 + 通れる/落ちられる」の行を並べる。選んでいる行は青。
// -----------------------------
void GameScene::DrawEditListUI()
{
    // 形のお手本の欄。編集中はいつも出す(docs/練習場と編集の直し_仕様書.md §2.3)。
    if (!m_isWallEditMode || !m_editTargetWallComponent) {
        return;
    }
    const int kind = GetEditTargetKindIndex();
    const EditPatterns::Kind patternKind = static_cast<EditPatterns::Kind>(kind);
    const std::vector<EditPatterns::ListEntry> list = EditPatterns::Get().GetList(patternKind);

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);
    const float scale = ImGuiSystem::GetHudScale();
    const float rowHeight = HudPx(44.0f);
    const float panelWidth = HudPx(300.0f);
    const float padding = HudPx(10.0f);
    constexpr int kMaxRows = 8;
    const int count = static_cast<int>(list.size());
    // 一番上の行は「お手本なし」。
    const int totalRows = count + 1;
    const int shown = std::max(1, std::min(totalRows, kMaxRows));
    const float titleHeight = HudPx(34.0f);
    const float panelHeight = titleHeight + rowHeight * static_cast<float>(shown) + padding;
    const float left = std::floor(vpX + screenWidth - HudPx(kHudMargin) - panelWidth);
    const float top = std::floor(vpY + (screenHeight - panelHeight) * 0.45f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    drawList->AddRectFilled(ImVec2(left, top), ImVec2(left + panelWidth, top + panelHeight), IM_COL32(10, 12, 18, 200), HudPx(8.0f));
    drawList->AddRect(ImVec2(left, top), ImVec2(left + panelWidth, top + panelHeight), IM_COL32(255, 255, 255, 70), HudPx(8.0f));
    DrawHudText(drawList, HudFont::Body, ImVec2(left + padding, top + HudPx(6.0f)), IM_COL32(255, 220, 90, 255),
        kind == 1 ? kHudTextEditListFloor : kHudTextEditListWall, true);

    if (count == 0) {
        DrawHudText(drawList, HudFont::Small, ImVec2(left + padding, top + titleHeight + HudPx(8.0f)),
            IM_COL32(220, 220, 220, 255), kHudTextEditListEmpty, true);
        drawList->PopClipRect();
        return;
    }

    // 選んでいる行が見えるよう、8行を超える時はずらして見せる。行0 = お手本なし、行 i+1 = お手本 i。
    const int selectedRow = std::clamp(m_editPatternIndex[kind], -1, count - 1) + 1;
    const int first = std::clamp(selectedRow - kMaxRows / 2, 0, std::max(0, totalRows - kMaxRows));
    const int columns = (kind == 1) ? 2 : 3;
    const int rows = (kind == 1) ? 2 : 3;
    for (int r = 0; r < shown; ++r) {
        const int row = first + r;
        const float rowTop = top + titleHeight + rowHeight * static_cast<float>(r);
        if (row == selectedRow) {
            drawList->AddRectFilled(ImVec2(left + HudPx(4.0f), rowTop), ImVec2(left + panelWidth - HudPx(4.0f), rowTop + rowHeight - HudPx(4.0f)),
                IM_COL32(28, 104, 210, 215), HudPx(6.0f));
        }
        if (row == 0) {
            DrawHudText(drawList, HudFont::Body, ImVec2(left + padding + HudPx(20.0f), rowTop + HudPx(8.0f)), IM_COL32(220, 220, 220, 255),
                kHudTextEditPatternNone, true);
            continue;
        }
        const int index = row - 1;
        const EditPatterns::ListEntry& entry = list[static_cast<std::size_t>(index)];
        // 番号(1〜9 キーで直接選べる)。
        char number[8];
        std::snprintf(number, sizeof(number), "%d", index + 1);
        DrawHudText(drawList, HudFont::Small, ImVec2(left + padding, rowTop + HudPx(11.0f)), IM_COL32(200, 200, 200, 255), number, false);
        // 形の小さな絵。
        const float cell = std::round(10.0f * scale);
        const float iconLeft = left + padding + HudPx(20.0f);
        const float iconTop = rowTop + (rowHeight - HudPx(4.0f) - cell * static_cast<float>(rows)) * 0.5f;
        for (int cr = 0; cr < rows; ++cr) {
            for (int cc = 0; cc < columns; ++cc) {
                const bool open = ((entry.mask >> (cr * columns + cc)) & 1u) != 0;
                const ImVec2 a(iconLeft + cell * static_cast<float>(cc), iconTop + cell * static_cast<float>(cr));
                const ImVec2 b(a.x + cell - 1.0f, a.y + cell - 1.0f);
                if (open) {
                    drawList->AddRect(a, b, IM_COL32(255, 255, 255, 110));
                }
                else {
                    drawList->AddRectFilled(a, b, IM_COL32(235, 235, 235, 255));
                }
            }
        }
        // 名前と、通れる/落ちられるの印。
        const float textLeft = iconLeft + cell * 3.0f + HudPx(12.0f);
        DrawHudText(drawList, HudFont::Body, ImVec2(textLeft, rowTop + HudPx(8.0f)), IM_COL32(255, 255, 255, 255), entry.name.c_str(), true);
        const EditPatterns::Info info = EditPatterns::Get().GetInfo(patternKind, entry.mask);
        const bool good = (kind == 1) ? info.fallthrough : info.passable;
        const char* tag = (kind == 1) ? (good ? kHudTextFallthrough : "") : (good ? kHudTextPassable : kHudTextNotPassable);
        if (tag[0] != '\0') {
            const ImVec2 tagSize = CalcHudTextSize(HudFont::Small, tag);
            DrawHudText(drawList, HudFont::Small, ImVec2(left + panelWidth - padding - tagSize.x, rowTop + HudPx(12.0f)),
                good ? IM_COL32(120, 230, 140, 255) : IM_COL32(170, 170, 170, 255), tag, false);
        }
    }
    drawList->PopClipRect();
}

// -----------------------------
//  建築バーの上の札「建てられる数」。下端 bottom に合わせて描き、札の上端(次に積む物の下端)を返す。
// -----------------------------
GameScene::BuildLimitColor GameScene::GetBuildLimitColor(int remaining, int limit)
{
    if (limit <= 0) {
        return BuildLimitColor::Plenty;
    }
    // 境目の数を含む(30 なら 15 個以下でオレンジ、7 個以下で赤)。
    if (remaining * 4 <= limit) {
        return BuildLimitColor::Quarter;
    }
    if (remaining * 2 <= limit) {
        return BuildLimitColor::Half;
    }
    return BuildLimitColor::Plenty;
}

float GameScene::DrawBuildLimitPlate(ImDrawList* drawList, float left, float width, float bottom, int remaining, int limit)
{
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f);
    // 数が変わった瞬間に動きを始める(減った = 置いた → 数字が跳ねる / 増えた = 壊して戻った → +1)。
    // 上限そのものが変わった時(エディタで変えた時など)は動きを出さない。
    if (limit != m_buildLimitShownLimit) {
        m_buildLimitShownRemaining = -1;
        m_buildLimitShownLimit = limit;
    }
    if (m_buildLimitShownRemaining >= 0 && remaining != m_buildLimitShownRemaining) {
        m_buildLimitPopSeconds = kBuildLimitPopSeconds;
        if (remaining > m_buildLimitShownRemaining) {
            m_buildLimitPlusSeconds = kBuildLimitPlusSeconds;
        }
    }
    m_buildLimitShownRemaining = remaining;
    m_buildLimitPopSeconds = std::max(0.0f, m_buildLimitPopSeconds - dt);
    m_buildLimitPlusSeconds = std::max(0.0f, m_buildLimitPlusSeconds - dt);

    const BuildLimitColor level = GetBuildLimitColor(remaining, limit);
    const ImU32 accent = (level == BuildLimitColor::Quarter) ? IM_COL32(235, 87, 87, 255)
        : (level == BuildLimitColor::Half) ? IM_COL32(242, 153, 74, 255)
        : IM_COL32(242, 201, 76, 255);
    const bool empty = remaining <= 0;

    const float pad = HudPx(8.0f);
    const float trackHeight = HudPx(10.0f);
    const ImVec2 titleSize = CalcHudTextSize(HudFont::Small, kHudTextBuildLimitTitle);
    char numberText[16] = {};
    std::snprintf(numberText, sizeof(numberText), "%d", remaining);
    char limitText[16] = {};
    std::snprintf(limitText, sizeof(limitText), " / %d", limit);
    const ImVec2 numberSize = CalcHudTextSize(HudFont::Body, numberText);
    const ImVec2 limitSize = CalcHudTextSize(HudFont::Small, limitText);
    const float headerHeight = std::max(titleSize.y, numberSize.y);
    const float recoverHeight = empty ? HudPx(24.0f) : 0.0f;
    const float height = pad + headerHeight + HudPx(5.0f) + trackHeight + (empty ? HudPx(6.0f) + recoverHeight : 0.0f) + pad;

    const ImVec2 p0(std::floor(left), std::floor(bottom - height));
    const ImVec2 p1(std::floor(left + width), std::floor(bottom));
    drawList->AddRectFilled(p0, p1, IM_COL32(16, 24, 38, 215), HudPx(8.0f));
    if (empty) {
        drawList->AddRect(p0, p1, accent, HudPx(8.0f), 0, HudPx(2.0f));
    }

    // 見出し(左)と数字(右)。数字は置いた瞬間に少し上へ跳ねる。
    DrawHudText(drawList, HudFont::Small, ImVec2(p0.x + pad, p0.y + pad + (headerHeight - titleSize.y)),
        IM_COL32(205, 214, 223, 255), kHudTextBuildLimitTitle, false);
    const float popT = (kBuildLimitPopSeconds > 0.0f) ? m_buildLimitPopSeconds / kBuildLimitPopSeconds : 0.0f;
    const float jump = std::sin(popT * 3.14159265f) * HudPx(5.0f);
    const float numberRight = p1.x - pad - limitSize.x;
    DrawHudText(drawList, HudFont::Body, ImVec2(numberRight - numberSize.x, p0.y + pad - jump),
        level == BuildLimitColor::Plenty ? IM_COL32(255, 255, 255, 255) : accent, numberText, true);
    DrawHudText(drawList, HudFont::Small, ImVec2(numberRight, p0.y + pad + (headerHeight - limitSize.y)),
        IM_COL32(205, 214, 223, 255), limitText, false);

    // 残りの割合のバー。
    const float trackTop = p0.y + pad + headerHeight + HudPx(5.0f);
    const ImVec2 t0(p0.x + pad, trackTop);
    const ImVec2 t1(p1.x - pad, trackTop + trackHeight);
    drawList->AddRectFilled(t0, t1, IM_COL32(74, 82, 96, 255), HudPx(3.0f));
    const float ratio = std::clamp(static_cast<float>(remaining) / static_cast<float>(limit), 0.0f, 1.0f);
    if (ratio > 0.0f) {
        drawList->AddRectFilled(t0, ImVec2(t0.x + (t1.x - t0.x) * ratio, t1.y), accent, HudPx(3.0f));
    }

    // 0 の時は「X で壊すと戻る」(キーはその時の割り当て。コントローラーならボタンの絵)。
    if (empty) {
        const float capHeight = HudPx(20.0f);
        const ImVec2 capPos(p0.x + pad, t1.y + HudPx(6.0f));
        const std::string key = HudActionKey(InputAction::Destroy);
        DrawHudKeyCap(drawList, capPos, capHeight, key);
        const ImVec2 textSize = CalcHudTextSize(HudFont::Small, kHudTextBuildLimitRecover);
        DrawHudText(drawList, HudFont::Small,
            ImVec2(capPos.x + CalcHudKeyCapWidth(key) + HudPx(4.0f), capPos.y + (capHeight - textSize.y) * 0.5f),
            accent, kHudTextBuildLimitRecover, false);
    }

    // 壊して戻った時の「+1」(札の右上から少し上へ浮いて消える)。
    if (m_buildLimitPlusSeconds > 0.0f) {
        const float t = 1.0f - m_buildLimitPlusSeconds / kBuildLimitPlusSeconds;
        const ImU32 plusColor = IM_COL32(120, 230, 140, static_cast<int>(255.0f * (1.0f - t)));
        const ImVec2 plusSize = CalcHudTextSize(HudFont::Body, "+1");
        DrawHudText(drawList, HudFont::Body, ImVec2(p1.x - plusSize.x - pad, p0.y - plusSize.y - HudPx(2.0f) - t * HudPx(14.0f)),
            plusColor, "+1", true);
    }
    return p0.y - HudPx(6.0f);
}

// -----------------------------
//  画面右下の建築バー(壁/床/階段)。建築中の種類を青く強調し、まだ1度も置いていない種類は
//  暗く出す(キーキャップは押せることが分かるよう常に明るく出す)。戻り値はバーの左端X。
// -----------------------------
float GameScene::DrawBuildBar()
{
    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    struct BuildSlot
    {
        InputAction action;
        BuildPieceMode mode;
        const char* name;
    };
    // 並びは m_hasPlacedBuildPiece の添字(0=壁/1=床/2=階段)と一致させる。
    const BuildSlot slots[] = {
        { InputAction::BuildWall, BuildPieceMode::EditableWall, kHudTextWall },
        { InputAction::BuildFloor, BuildPieceMode::EditableFloor, kHudTextFloor },
        { InputAction::BuildStair, BuildPieceMode::PlainStairs, kHudTextStairs },
    };

    const float slotSize = HudPx(kHudSlotSize);
    const float slotGap = HudPx(kHudSlotGap);
    const float margin = HudPx(kHudMargin);
    const float barWidth = slotSize * 3.0f + slotGap * 2.0f;
    const float left = std::floor(vpX + screenWidth - margin - barWidth);
    const float top = std::floor(vpY + screenHeight - margin - slotSize);
    const float scale = ImGuiSystem::GetHudScale();
    const float lineThickness = std::max(1.5f, std::round(2.0f * scale));

    auto& settings = GameSettings::GetInstance();
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    for (int i = 0; i < 3; ++i) {
        const BuildSlot& slot = slots[i];
        const ImVec2 p0(left + static_cast<float>(i) * (slotSize + slotGap), top);
        const ImVec2 p1(p0.x + slotSize, p0.y + slotSize);
        const bool selected = m_isBuildingMode && !m_isWallEditMode && m_buildPieceMode == slot.mode;
        // ダッシュ中(素手)に覚えている建築: 置くボタンで置かれる種類を、うすい枠で知らせる(2026-11-24 依頼者)。
        const bool remembered = !selected && !m_isBuildingMode && !m_isWallEditMode && m_dashRestoreBuild
            && m_dashRestorePieceMode == slot.mode;
        const bool bright = selected || remembered || m_hasPlacedBuildPiece[static_cast<std::size_t>(i)];
        const ImU32 contentColor = IM_COL32(255, 255, 255, bright ? 255 : 110);

        drawList->AddRectFilled(p0, p1, selected ? IM_COL32(28, 104, 210, 215)
            : remembered ? IM_COL32(20, 52, 100, 190) : IM_COL32(10, 12, 18, 175), HudPx(8.0f));
        if (selected) {
            drawList->AddRect(p0, p1, IM_COL32(150, 205, 255, 255), HudPx(8.0f), 0, HudPx(3.0f));
        }
        else if (remembered) {
            drawList->AddRect(p0, p1, IM_COL32(150, 205, 255, 150), HudPx(8.0f), 0, std::max(1.0f, HudPx(2.0f)));
        }
        else {
            drawList->AddRect(p0, p1, IM_COL32(255, 255, 255, bright ? 90 : 45), HudPx(8.0f), 0, std::max(1.0f, HudPx(1.5f)));
        }

        // 種類のアイコン(線画)。スロットの上側40%の高さを中心にする。
        const ImVec2 c(std::floor(p0.x + slotSize * 0.5f), std::floor(p0.y + slotSize * 0.40f));
        if (slot.mode == BuildPieceMode::EditableWall) {
            // 壁: 3x3の編集マスを表す格子
            const float halfW = std::round(11.0f * scale);
            const float halfH = std::round(13.0f * scale);
            drawList->AddRect(ImVec2(c.x - halfW, c.y - halfH), ImVec2(c.x + halfW, c.y + halfH), contentColor, 0.0f, 0, lineThickness);
            for (int k = 1; k <= 2; ++k) {
                const float gx = std::round(c.x - halfW + 2.0f * halfW * static_cast<float>(k) / 3.0f);
                const float gy = std::round(c.y - halfH + 2.0f * halfH * static_cast<float>(k) / 3.0f);
                drawList->AddLine(ImVec2(gx, c.y - halfH), ImVec2(gx, c.y + halfH), contentColor, 1.0f);
                drawList->AddLine(ImVec2(c.x - halfW, gy), ImVec2(c.x + halfW, gy), contentColor, 1.0f);
            }
        }
        else if (slot.mode == BuildPieceMode::EditableFloor) {
            // 床: 斜め上から見た板
            drawList->AddQuad(
                ImVec2(c.x - 15.0f * scale, c.y + 7.0f * scale), ImVec2(c.x - 6.0f * scale, c.y - 7.0f * scale),
                ImVec2(c.x + 15.0f * scale, c.y - 7.0f * scale), ImVec2(c.x + 6.0f * scale, c.y + 7.0f * scale),
                contentColor, lineThickness);
        }
        else {
            // 階段: 3段の段差
            const ImVec2 points[] = {
                ImVec2(c.x - 14.0f * scale, c.y + 12.0f * scale), ImVec2(c.x - 14.0f * scale, c.y + 4.0f * scale),
                ImVec2(c.x - 5.0f * scale, c.y + 4.0f * scale), ImVec2(c.x - 5.0f * scale, c.y - 4.0f * scale),
                ImVec2(c.x + 4.0f * scale, c.y - 4.0f * scale), ImVec2(c.x + 4.0f * scale, c.y - 12.0f * scale),
                ImVec2(c.x + 14.0f * scale, c.y - 12.0f * scale), ImVec2(c.x + 14.0f * scale, c.y + 12.0f * scale),
            };
            drawList->AddPolyline(points, static_cast<int>(std::size(points)), contentColor, ImDrawFlags_Closed, lineThickness);
        }

        // 種類名(スロットの下側)
        const ImVec2 nameSize = CalcHudTextSize(HudFont::Small, slot.name);
        DrawHudText(drawList, HudFont::Small,
            ImVec2(p0.x + (slotSize - nameSize.x) * 0.5f, p1.y - HudPx(4.0f) - nameSize.y),
            contentColor, slot.name, false);

        // キーキャップ(左上の角に重ねる)。コントローラーで直のボタンが無い種類(初めの値)は出さない(RB / LB を両脇に出す)。
        if (!UsePadHudLabels() || settings.GetPadBinding(slot.action) != PadButton::None) {
            DrawHudKeyCap(drawList, ImVec2(p0.x - HudPx(6.0f), p0.y - HudPx(9.0f)), HudPx(22.0f),
                HudActionKey(slot.action));
        }
        // 練習のやることリストで今使う種類(§3.4)。
        static const char* const kSlotKeys[] = { "wall", "floor", "stairs" };
        if (IsLessonKeyFlashing(kSlotKeys[i])) {
            DrawHudFlashFrame(drawList, p0, p1);
        }
    }
    // ステージに建築の上限がある時は、建築バーの上に同じ幅の札「建てられる数」を出す
    // (数字と残りの割合のバー。半分以下でオレンジ・四分の一以下で赤・0 は赤い枠と「X で壊すと戻る」。
    // 置くと数字が少し跳ね、壊して戻ると「+1」。2026-11-12 依頼者確定・案B)。素手の時も出す。
    float hintBottom = top - HudPx(14.0f);
    const int remaining = GetStageBuildRemaining();
    const int limit = m_stageObjectsActive ? m_stageObjects.buildLimit : 0;
    if (remaining >= 0 && limit > 0 && !m_isCreateStageMode) {
        hintBottom = DrawBuildLimitPlate(drawList, left, barWidth, hintBottom, remaining, limit);
    }
    else {
        m_buildLimitShownRemaining = -1;
    }
    // 建築中は、ホイールでも切り替えられることを小さく出す(UpdateBuildingSystem の CanSwitchBuildPieceByWheel)。
    if (m_isBuildingMode && !m_isWallEditMode && !m_isCreateStageMode && !UsePadHudLabels()) {
        const ImVec2 hintSize = CalcHudTextSize(HudFont::Small, kHudTextWheelSwitch);
        const ImVec2 hintPos(std::floor(left + (barWidth - hintSize.x) * 0.5f), std::floor(hintBottom - hintSize.y));
        const bool hintFlash = IsLessonKeyFlashing("wheel");
        DrawHudText(drawList, HudFont::Small, hintPos,
            hintFlash ? IM_COL32(255, 224, 80, 255) : IM_COL32(255, 255, 255, 210), kHudTextWheelSwitch, true);
        if (hintFlash) {
            DrawHudFlashFrame(drawList, ImVec2(hintPos.x - HudPx(4.0f), hintPos.y - HudPx(2.0f)),
                ImVec2(hintPos.x + hintSize.x + HudPx(4.0f), hintPos.y + hintSize.y + HudPx(2.0f)));
        }
    }
    // コントローラー: バーの左に LB(前へ)、右に RB(次へ)を出す(2026-12-10 依頼者・案X。種類は RB / LB で回す)。
    float barLeftEdge = left;
    if (UsePadHudLabels() && !m_isCreateStageMode) {
        const PadButton prevButton = settings.GetPadBinding(InputAction::CycleBuildPrev);
        const PadButton nextButton = settings.GetPadBinding(InputAction::CycleBuild);
        const float capHeight = HudPx(22.0f);
        const float capTop = std::floor(top + (slotSize - capHeight) * 0.5f);
        const bool flash = IsLessonKeyFlashing("wheel");
        if (prevButton != PadButton::None) {
            const std::string key = PadKeyLabel(prevButton);
            const float w = CalcHudKeyCapWidth(key);
            const ImVec2 pos(std::floor(left - HudPx(6.0f) - w), capTop);
            DrawHudKeyCap(drawList, pos, capHeight, key);
            if (flash) {
                DrawHudFlashFrame(drawList, pos, ImVec2(pos.x + w, pos.y + capHeight));
            }
            barLeftEdge = pos.x;
        }
        if (nextButton != PadButton::None) {
            const std::string key = PadKeyLabel(nextButton);
            const float w = CalcHudKeyCapWidth(key);
            // 右の余白(margin)の中に収める。
            const ImVec2 pos(std::floor(std::min(left + barWidth + HudPx(6.0f), vpX + screenWidth - w - HudPx(2.0f))), capTop);
            DrawHudKeyCap(drawList, pos, capHeight, key);
            if (flash) {
                DrawHudFlashFrame(drawList, pos, ImVec2(pos.x + w, pos.y + capHeight));
            }
        }
    }
    drawList->PopClipRect();
    return barLeftEdge - HudPx(6.0f);
}

// -----------------------------
//  行動誘導ピラー用: 次の目的地(角の中継地点 → 最後はゴール)が画面内に見えている間は
//  何も描かず、見えていない間だけ画面端にその方向の矢印を出す(常時表示にすると
//  資料の「配置から行動を想像させる」意図から外れるため最小限にする)。
//  ビュー空間(アフィン変換のみ)のXY符号を使うため、カメラの背後でも
//  射影のw反転に振り回されず安定して矢印の向きを求められる。
// -----------------------------
GameScene::GuideIndicator GameScene::ComputeGuideIndicator(Vector3& outTarget, Vector3& outScreen, Vector3& outView) const
{
    // ゲームモード(難易度)で矢印を出さないことがある。
    if (!IsHintEnabled(HintKind::GuideArrow)) {
        return GuideIndicator::None;
    }
    if (!DoesCurrentStageUseGoal()) {
        return GuideIndicator::None;
    }
#if GAME_ENABLE_DEBUG_UI
    if (m_debugHideGuideArrow) {
        return GuideIndicator::None;
    }
#endif

    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);
    if (vpW <= 1.0f || vpH <= 1.0f) {
        return GuideIndicator::None;
    }

    const Vector3 target = GetGuideTargetPosition();
    outTarget = target;
    // 目的地のすぐそば(足元に見えている)なら矢印は出さない。
    if (m_playerObject) {
        Vector3 toTarget = target - m_playerObject->GetTransform().GetPosition();
        toTarget.y = 0.0f;
        const float nearDistance = std::max(1.0f, m_buildGridSpacing) * 1.5f;
        if (toTarget.LengthSquared() <= nearDistance * nearDistance) {
            return GuideIndicator::None;
        }
    }
    const Vector3 goalTop(target.x, target.y + kStageMarkerHeight * 0.5f, target.z);
    outView = Vector3::Transform(goalTop, view);

    const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
        DirectX::XMVectorSet(goalTop.x, goalTop.y, goalTop.z, 1.0f),
        0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, DirectX::XMMatrixIdentity());
    DirectX::XMStoreFloat3(&outScreen, projected);

    // 画面内に少しでも映っていれば、端の矢印ではなく目的地の上の目印にする(端ぎりぎりで両方出ないように)。
    if (outView.z > 0.0f
        && outScreen.x >= 0.0f && outScreen.x <= vpW
        && outScreen.y >= 0.0f && outScreen.y <= vpH) {
        return GuideIndicator::OnScreen;
    }
    return GuideIndicator::Edge;
}

// -----------------------------
//  端の矢印が出た時の音と、足元の矢印(docs/できない理由とゴール矢印_仕様書.md §3.2・§3.3)。
// -----------------------------
void GameScene::UpdateGuideIndicators(float deltaSeconds)
{
    m_guideSoundCooldown = std::max(0.0f, m_guideSoundCooldown - deltaSeconds);
    const bool cuePlaying = (m_stageCueActive >= 0);
    const bool editorStopped = m_isStageEditorEditor && (!m_editor || !m_editor->IsPlaying());
    const bool playing = (m_gameState == GameState::Playing) && !m_isDying && !editorStopped;

    Vector3 target, screen, viewPos;
    const GuideIndicator indicator = playing ? ComputeGuideIndicator(target, screen, viewPos) : GuideIndicator::None;
    // 端の矢印が出始めた時に音を鳴らす。カメラを振るたびに鳴らないよう、間を空ける。演出の間は鳴らさない。
    if (indicator == GuideIndicator::Edge && m_guideIndicator != GuideIndicator::Edge
        && !cuePlaying && m_guideSoundCooldown <= 0.0f) {
        SoundManager::PlaySE(SeId::GuideAppear);
        m_guideSoundCooldown = kGuideSoundInterval;
        ++m_guideSoundCount;
    }
    m_guideIndicator = indicator;

    // 足元の矢印: 建築・編集中・演出の間は出さない(建築のプレビューと重なるため)。
    if (m_guideGroundArrow && m_guideGroundArrowObject && m_playerObject) {
        const bool show = (indicator != GuideIndicator::None) && !cuePlaying
            && !m_isBuildingMode && !m_isWallEditMode;
        Vector3 feet = m_playerObject->GetTransform().GetPosition();
        if (m_playerGroundCollisionComponent) {
            // ジャンプ中も地面に描く(最後に立っていた面の高さ)。
            feet.y = std::min(feet.y, m_playerGroundCollisionComponent->GetLastGroundedY());
        }
        // 肩越しのカメラではキャラが画面の真ん中より左に立ち、キャラの真正面の地面はキャラに隠れる。
        // 矢印の列はカメラの右側へ少しずらして、キャラの横に見えるようにする。
        Vector3 cameraForward = CameraManager::GetActiveCameraLookat() - CameraManager::GetActiveCameraPosition();
        cameraForward.y = 0.0f;
        Vector3 arrowBase = feet;
        if (cameraForward.LengthSquared() > 0.0001f) {
            cameraForward.Normalize();
            const Vector3 cameraRight(cameraForward.z, 0.0f, -cameraForward.x);
            arrowBase = feet + cameraRight * (std::max(1.0f, m_buildGridSpacing) * kGuideGroundArrowSideCells);
        }
        m_guideGroundArrowObject->GetTransform().SetPosition(arrowBase);
        if (indicator != GuideIndicator::None) {
            m_guideGroundArrow->SetDirection(target - arrowBase);
        }
        m_guideGroundArrow->SetCellSize(m_buildGridSpacing);
        m_guideGroundArrow->SetShown(show);
    }
}

// -----------------------------
//  目的地が画面に映っている時の目印: ひし形のピン＋「GOAL」/「ここへ」＋「あと12マス」(§3.1)。
// -----------------------------
void GameScene::DrawGuideOnScreenMarker(const Vector3& target, const Vector3& screen) const
{
    if (m_stageCueActive >= 0) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);

    // ゴールのアピールの目印(矢印と光の柱)が出ている間は、ひし形のピンは重ねず、
    // 文字だけを目印の矢印の上に出す(チュートリアルは目印をずっと出しているので、文字が消えないように)。
    const bool isGoal = IsGuideTargetGoal();
    Vector3 anchor = screen;
    bool overMarker = false;
    if (isGoal) {
        for (std::size_t i = 0; i < m_markerComponents.size() && i < m_markerObjects.size(); ++i) {
            const StageMarkerRenderComponent* marker = m_markerComponents[i];
            if (!marker || !m_markerObjects[i] || marker->GetVisibleScale() <= 0.01f) {
                continue;
            }
            const Vector3 base = m_markerObjects[i]->GetTransform().GetPosition();
            const Vector3 top(base.x, base.y + marker->GetTopHeight() + 20.0f, base.z);
            if (Vector3::Transform(top, view).z <= 0.0f) {
                continue;
            }
            const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
                DirectX::XMVectorSet(top.x, top.y, top.z, 1.0f),
                0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, DirectX::XMMatrixIdentity());
            DirectX::XMStoreFloat3(&anchor, projected);
            overMarker = true;
            break;
        }
    }

    const float scale = ImGuiSystem::GetHudScale();
    const float bob = std::sin(static_cast<float>(ImGui::GetTime()) * 3.0f) * 6.0f * scale;
    const float x = std::floor(vpX + anchor.x);
    // ピンの先が目的地の上の点。画面の上の端で切れないよう下げる。
    const float tipY = std::floor(std::max(vpY + 96.0f * scale, vpY + anchor.y - 20.0f * scale) + bob);
    const float halfW = 15.0f * scale;
    const float height = overMarker ? 0.0f : 34.0f * scale;
    const ImVec2 tip(x, tipY);
    const ImVec2 left(x - halfW, tipY - height * 0.62f);
    const ImVec2 top(x, tipY - height);
    const ImVec2 right(x + halfW, tipY - height * 0.62f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + vpW, vpY + vpH), true);
    if (!overMarker) {
        drawList->AddQuadFilled(tip, right, top, left, IM_COL32(242, 204, 38, 240));
        drawList->AddQuad(tip, right, top, left, IM_COL32(40, 30, 0, 220), std::max(1.5f, 2.5f * scale));
    }

    // 文字: ピンの上に「GOAL」(または「ここへ」)、その上に残りのマス。
    const char* label = isGoal ? kGuideLabelGoal : kGuideLabelWaypoint;
    int cells = 0;
    if (m_playerObject) {
        Vector3 toTarget = target - m_playerObject->GetTransform().GetPosition();
        toTarget.y = 0.0f;
        cells = static_cast<int>(std::ceil(toTarget.Length() / std::max(1.0f, m_buildGridSpacing)));
    }
    char distance[64];
    std::snprintf(distance, sizeof(distance), kGuideDistanceFormat, cells);
    const ImVec2 labelSize = CalcHudTextSize(HudFont::Body, label);
    const ImVec2 distanceSize = CalcHudTextSize(HudFont::Small, distance);
    const float labelY = top.y - 8.0f * scale - labelSize.y;
    // 「あと○マス」と「GOAL」をまとめて、後ろに帯を敷く。
    const ImVec2 plateText(std::max(labelSize.x, distanceSize.x), labelSize.y + distanceSize.y);
    DrawHudTextPlate(drawList, ImVec2(x, labelY - distanceSize.y + plateText.y * 0.5f), plateText, labelSize.y, 1.0f);
    DrawHudText(drawList, HudFont::Body, ImVec2(std::floor(x - labelSize.x * 0.5f), std::floor(labelY)),
        IM_COL32(255, 226, 90, 255), label, true);
    DrawHudText(drawList, HudFont::Small, ImVec2(std::floor(x - distanceSize.x * 0.5f), std::floor(labelY - distanceSize.y)),
        IM_COL32(255, 255, 255, 235), distance, true);
    drawList->PopClipRect();
}

void GameScene::DrawGoalArrow() const
{
    Vector3 target, screenPos, viewPos;
    const GuideIndicator indicator = ComputeGuideIndicator(target, screenPos, viewPos);
    if (indicator == GuideIndicator::OnScreen) {
        DrawGuideOnScreenMarker(target, screenPos);
        return;
    }
    if (indicator != GuideIndicator::Edge) {
        return;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);

    // ビュー空間のXYを、射影行列のスケールとビューポートサイズで画面上の方向へ直す。
    // (x_px ∝ viewPos.x * P11 * vpW / y_px ∝ -viewPos.y * P22 * vpH。Yは画面が下向きなので反転)
    // 通常はアスペクトが打ち消し合って viewPos.xy とほぼ同じ向きになるが、
    // GameViewのパネル比と射影のアスペクトがずれても正しく向くよう明示的に掛ける。
    //
    // カメラ背後(viewPos.z < 0)でも左右反転してはいけない。
    // 反転が要るのは透視除算(w<0で像が原点対称に反転する)を経た射影座標であって、
    // 除算前のビュー空間座標ではない。ビュー空間では「右後ろにある目的地」は
    // viewPos.x > 0 のままで、右へ回れば正対する = 矢印も右を指すのが正しい。
    // 以前はここで反転していたため、目的地が背後にある間だけ矢印が真逆を指していた。
    float dx = viewPos.x * projection._11 * vpW;
    float dy = -viewPos.y * projection._22 * vpH;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0.0001f) {
        dx = 0.0f;
        dy = -1.0f;
        len = 1.0f;
    }
    dx /= len;
    dy /= len;

    // 表示中は3秒に1回、「消える→出る」を3回繰り返して点滅させる(目に留まりやすくする)。
    // 周期の最後の kBlinkCount × kBlinkStepSeconds 秒が点滅区間で、各ステップの前半だけ消す。
    // 一度隠れてから再び出た時は、出た瞬間から数え直す(出た直後に点滅しないように)。
    // 「隠れていたか」は、最後に描いてから 0.5 秒以上空いたかで判定する。
    // (フレーム番号や 0.1 秒で判定すると、FPS が落ちた時やスクリーンショットを撮った
    //  フレームで「隠れた」と誤判定して周期が毎回リセットされ、点滅しなかった)
    constexpr double kBlinkPeriodSeconds = 3.0;
    constexpr int kBlinkCount = 3;
    constexpr double kBlinkStepSeconds = 0.3;   // 1回の点滅(消える0.15秒 + 出る0.15秒)
    constexpr double kBlinkOffSeconds = 0.15;
    constexpr double kHiddenResetSeconds = 0.5;
    const double now = ImGui::GetTime();
    if (m_guideArrowLastDrawAt < 0.0 || now - m_guideArrowLastDrawAt > kHiddenResetSeconds) {
        m_guideArrowShownAt = now;
    }
    m_guideArrowLastDrawAt = now;
    const double phase = std::fmod(now - m_guideArrowShownAt, kBlinkPeriodSeconds);
    const double blinkStart = kBlinkPeriodSeconds - kBlinkStepSeconds * kBlinkCount;
    if (phase >= blinkStart && std::fmod(phase - blinkStart, kBlinkStepSeconds) < kBlinkOffSeconds) {
        return;
    }

    const ImVec2 center(vpX + vpW * 0.5f, vpY + vpH * 0.5f);
    constexpr float kEdgeMargin = 76.0f;
    const float halfW = std::max(1.0f, vpW * 0.5f - kEdgeMargin);
    const float halfH = std::max(1.0f, vpH * 0.5f - kEdgeMargin);
    constexpr float kHuge = 1.0e6f;
    const float scale = std::min(
        (std::abs(dx) > 0.0001f) ? halfW / std::abs(dx) : kHuge,
        (std::abs(dy) > 0.0001f) ? halfH / std::abs(dy) : kHuge);
    const ImVec2 arrowPos(center.x + dx * scale, center.y + dy * scale);

    constexpr float kArrowHalfLen = 27.0f;
    constexpr float kArrowHalfWide = 17.0f;
    const ImVec2 tip(arrowPos.x + dx * kArrowHalfLen, arrowPos.y + dy * kArrowHalfLen);
    const ImVec2 baseCenter(arrowPos.x - dx * kArrowHalfLen, arrowPos.y - dy * kArrowHalfLen);
    const ImVec2 perp(-dy * kArrowHalfWide, dx * kArrowHalfWide);
    const ImVec2 baseL(baseCenter.x + perp.x, baseCenter.y + perp.y);
    const ImVec2 baseR(baseCenter.x - perp.x, baseCenter.y - perp.y);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddTriangleFilled(tip, baseL, baseR, IM_COL32(242, 204, 38, 235));
    drawList->AddTriangle(tip, baseL, baseR, IM_COL32(40, 30, 0, 200), 2.5f);
}

#pragma endregion
#endif
