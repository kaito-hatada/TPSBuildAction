// -----------------------------
//  StageEditor(SceneView/GameView 同時表示エディタ)の入口。
//  毎フレームの更新・描画と、世界を独自RTへ描く処理、カメラ合わせをまとめる。
//  他の部分は StageEditor*.cpp に分けてある(分け方は docs/StageEditor_ファイル分け.md)。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"
#include "Application.h"
#include "system/CDirectInput.h"
#include "Component/Renderer/StageMarkerRenderComponent.h"
#include "Component/Renderer/GuideGroundArrowRenderComponent.h"

using namespace StageEditorInternal;

StageEditorController::StageEditorController(GameScene& owner)
    : m_owner(owner)
{
    AddLog("[StageEditer] Ready. SceneView / GameView are two windows onto the same scene.");
    AddLog("[StageEditer] W move / E rotate / R scale. Delete, Ctrl+D, Ctrl+C/V.");
    AddLog("[StageEditer] Edit Scene is protected until Apply To Stage is confirmed.");
    m_chainPlayPending = StageSelection::ConsumeEditorChainPlay();

    // エディタ中はグローバルの "Debug Information" 浮遊ウィンドウを抑止し、
    // 自前レイアウト内の Debug Information パネルへ FPS を表示する。
    // (DebugUI は Debug/Develop 限定。Release ではそもそも存在しない)
#if GAME_ENABLE_DEBUG_UI
    DebugUI::SetInfoWindowVisible(false);
#endif
    // ウィンドウの × で閉じる時も、未保存があれば確かめる。
    Application::SetCloseGuard(&StageEditorController::CloseGuard, this);
    // 自走検証では、台本で変えた設定値を Apply でテスト用の設定ファイルへ書かない(次のテストの値が変わるため)。
    // 設定値の保存を試す台本は EDITOR_APPLY_SETTINGS 1 で入れる。
    m_applyIncludeSettings = !CDirectInput::IsAutomationLaunch();
}

StageEditorController::~StageEditorController()
{
    Application::SetCloseGuard(nullptr, nullptr);
#if GAME_ENABLE_DEBUG_UI
    DebugUI::SetInfoWindowVisible(true);
#endif
}

void StageEditorController::Update(uint64_t deltatime)
{
    // F フォーカス: 注視点と距離を smoothstep で目標へ寄せる(yaw/pitch は触らない)。
    if (m_camFocusActive) {
        constexpr float kCamFocusDuration = 0.22f;   // 寄せきるまでの秒数
        const float dtSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
        m_camFocusElapsed += dtSeconds;
        const float t = std::clamp(m_camFocusElapsed / kCamFocusDuration, 0.0f, 1.0f);
        const float e = t * t * (3.0f - 2.0f * t);   // smoothstep(0,1,t)
        m_camera.target = m_camFocusFromTarget + (m_camFocusToTarget - m_camFocusFromTarget) * e;
        m_camera.distance = m_camFocusFromDistance + (m_camFocusToDistance - m_camFocusFromDistance) * e;
        if (t >= 1.0f) {
            m_camFocusActive = false;
        }
    }

    const ImGuiIO& io = ImGui::GetIO();
    // GameView にフォーカスがあると NavEnableKeyboard により io.WantCaptureKeyboard が常時 true になり、
    // Play 中でもプレイヤーが動かなくなる。テキスト入力中(スナップ値の直接入力など)だけ抑止する。
    m_suppressGameInput = !m_playing || !m_gameViewFocused || io.WantTextInput;

    ++m_frameCounter;

    // カメラ距離の方向反転を数える(グワングワン検出。EDITOR_CAM_DIST_WATCH_BEGIN で開始)。
    if (m_camDistWatching && m_playing && m_owner.m_tpsCamera) {
        const float dist = m_owner.m_tpsCamera->GetDistance();
        const float delta = dist - m_camDistWatchLast;
        if (std::abs(delta) > 2.0f) {
            const int dir = (delta > 0.0f) ? 1 : -1;
            if (m_camDistWatchLastDir != 0 && dir != m_camDistWatchLastDir) {
                ++m_camDistWatchReversals;
            }
            m_camDistWatchLastDir = dir;
        }
        m_camDistWatchLast = dist;
        ++m_camDistWatchSamples;
    }

    // [一時診断] カメラ遮蔽掃査の毎フレーム記録(EDITOR_CAM_PROBE_LOG_BEGIN で開始)。
    if (m_camProbeLogging && m_playing && m_owner.m_tpsCamera && m_owner.m_playerObject) {
        const auto& d = m_owner.m_cameraProbeDebug;
        const Vector3 playerPos = m_owner.m_playerObject->GetTransform().GetPosition();
        const Vector3 camPos = m_owner.m_tpsCamera->GetPosition();
        constexpr float kRadToDeg = 57.2957795f;
        char line[640];
        std::snprintf(line, sizeof(line),
            "%5d  player=(%7.1f,%7.1f,%7.1f) pivotY=%8.2f lag=%7.2f  cam=(%7.1f,%7.1f,%7.1f) "
            "yaw=%7.1f pitch=%6.1f  arm=%6.3f target=%6.3f  "
            "hit=%d seg=%7.2f  stairs(considered=%d hit=%d inside=%d) rectHit=%d  "
            "dt=%7.2fms build=%d mode=%d edit=%d pieces=%zu playerPieces=%zu preview=%7.3fms",
            m_frameCounter,
            playerPos.x, playerPos.y, playerPos.z,
            m_owner.m_cameraProbeDebugPivot.y,
            m_owner.m_cameraProbeDebugPivot.y - (playerPos.y + m_owner.m_tpsCameraTargetHeight),
            camPos.x, camPos.y, camPos.z,
            m_owner.m_tpsCamera->GetYaw() * kRadToDeg,
            m_owner.m_tpsCamera->GetPitch() * kRadToDeg,
            m_owner.m_tpsCamera->GetArmFraction(),
            m_owner.m_cameraProbeDebugClearFraction,
            m_owner.m_cameraProbeDebugHit ? 1 : 0,
            m_owner.m_cameraProbeDebugSegmentLength,
            d.stairsConsidered, d.stairsHit, d.stairsInsideOriginSkipped, d.rectHit,
            static_cast<double>(deltatime) / 1000.0,
            m_owner.m_isBuildingMode ? 1 : 0,
            static_cast<int>(m_owner.m_buildPieceMode),
            m_owner.m_isWallEditMode ? 1 : 0,
            m_owner.m_buildingManager.GetPlacedCount(),
            m_owner.m_buildingManager.GetPlayerPlacedCount(),
            m_owner.m_debugPreviewMicros / 1000.0);
        m_camProbeLogLines.emplace_back(line);
    }

    RunAutoHooks();
}

void StageEditorController::Draw(uint64_t deltatime)
{
    EnsurePieceIdsAndBaseline();
    SyncObjectSelection();
    // Inspector で値を触り始めた時の Undo 用に、このフレームの頭の値を控える。
    m_objectsBeforeEdit = m_owner.m_stageObjects;

    // F11: SceneView 最大化トグル、Shift+F11: GameView 最大化トグル。
    // GameView 最大化中は SceneView(以前はここから HandleShortcuts 経由で判定していた)を
    // 描画しないため、その中に置くと戻すキーが二度と効かなくなる
    // (2026-09-14: Shift+F11 で元のサイズに戻せない不具合。ここへ移して毎フレーム独立に判定する)。
    if (ImGui::IsKeyPressed(ImGuiKey_F11, false)) {
        ToggleMaximize(ImGui::GetIO().KeyShift ? MaxPanel::GameView : MaxPanel::SceneView);
    }
    // Shift+Space: Play(止まっている時だけ。Play 中の Shift+Space はダッシュ＋ジャンプなので Play には使わない。
    // 文字を入力している欄では効かせない。2026-11-11 依頼者指定)。
    if (!m_playing && !ImGui::GetIO().WantTextInput && ImGui::GetIO().KeyShift
        && ImGui::IsKeyPressed(ImGuiKey_Space, false)) {
        RequestPlay();
    }

    if (!m_cameraFramed) {
        FrameCameraToStage();
    }

    // 選択ピースが削除等で消えていたら選択解除。
    if (m_selected && !m_owner.m_buildingManager.FindRecordByComponent(m_selected)) {
        m_selected = nullptr;
    }

    ComputeLayout();

    // Goal の足場を動かしたら、旗(台座・竿・布)も一緒に動かす。
    SyncGoalFlagToMarker();

    DrawBackdrop();         // 最背面: 下地(隙間から青が見えないように)
    DrawToolbar();
    DrawSceneViewPanel();
    DrawGameViewPanel();
    DrawHierarchyPanel();
    DrawInspectorPanel();
    DrawPalettePanel();
    DrawConsolePanel();
    DrawDebugInfoPanel();
    DrawSplitters();         // 最前面: 分割バー(ドラッグで比率変更)
    DrawApplyModal();
    DrawLeaveConfirmModal();  // 未保存のまま離れる時の確認
    DrawPauseToEditModal();   // Play 中(未 Pause)に編集しようとした時の案内 / トースト

    MaybeRunRootCollapse();   // 編集操作が確定したら未接地の建築を崩壊させる

    (void)deltatime;
}

// 編集可能ピースの追加 / 移動 / 削除で m_rootCheckDirty が立つ。ドラッグ確定後に
// 一度だけ、ステージ形状に接続していない編集可能ピースを撤去する。
void StageEditorController::MaybeRunRootCollapse()
{
    if (!m_rootCheckDirty) {
        return;
    }
    // ドラッグ中は確定を待つ(掴んだピースが手の中で消えるのを防ぐ)。
    if (m_gizmoDrag.active || m_bodyDragging || ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        return;
    }
    m_rootCheckDirty = false;

    const std::size_t collapsed = m_owner.m_buildingManager.CollapseUnsupportedPieces();
    if (collapsed > 0) {
        PruneDeadPieceTracking();
        AddLog(StageIssue::Level::Warning,
            U8(u8"[StageEditer] 未接地の建築 ") + std::to_string(collapsed) + U8(u8" 個を撤去しました(Ctrl+Z で復元)。"));
    }
}

void StageEditorController::PruneDeadPieceTracking()
{
    std::unordered_set<const BuildingPieceComponent*> live;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component) {
            live.insert(r.component);
        }
    }
    for (auto it = m_pieceIds.begin(); it != m_pieceIds.end(); ) {
        if (live.find(it->first) == live.end()) {
            m_pieceMarkers.erase(it->second);
            m_changeMeta.erase(it->second);
            it = m_pieceIds.erase(it);
        }
        else {
            ++it;
        }
    }
    if (m_selected && live.find(m_selected) == live.end()) {
        m_selected = nullptr;
        m_bodyDragging = false;
        m_gizmoDrag.active = false;
    }
    PruneDeadGroupRefs();
}

// =============================================================
//  RenderTarget
// =============================================================
bool StageEditorController::EnsureTarget(RenderTarget& target, int width, int height)
{
    width = std::max(64, width);
    height = std::max(64, height);
    if (target.srv && target.rtv && target.dsv && target.width == width && target.height == height) {
        return true;
    }

    target = RenderTarget{};
    target.width = width;
    target.height = height;

    ID3D11Device* device = Renderer::GetDevice();
    if (!device) {
        return false;
    }

    D3D11_TEXTURE2D_DESC colorDesc{};
    colorDesc.Width = static_cast<UINT>(width);
    colorDesc.Height = static_cast<UINT>(height);
    colorDesc.MipLevels = 1;
    colorDesc.ArraySize = 1;
    colorDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    colorDesc.SampleDesc.Count = 1;
    colorDesc.Usage = D3D11_USAGE_DEFAULT;
    colorDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&colorDesc, nullptr, target.texture.GetAddressOf()))) { target = RenderTarget{}; return false; }
    if (FAILED(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf()))) { target = RenderTarget{}; return false; }
    if (FAILED(device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf()))) { target = RenderTarget{}; return false; }

    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = static_cast<UINT>(width);
    depthDesc.Height = static_cast<UINT>(height);
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device->CreateTexture2D(&depthDesc, nullptr, target.depthTexture.GetAddressOf()))) { target = RenderTarget{}; return false; }
    if (FAILED(device->CreateDepthStencilView(target.depthTexture.Get(), nullptr, target.dsv.GetAddressOf()))) { target = RenderTarget{}; return false; }
    return true;
}

void StageEditorController::RenderWorldInto(
    RenderTarget& target, const Matrix4x4& view, const Matrix4x4& projection, uint64_t deltatime)
{
    if (!target.rtv || !target.dsv) {
        return;
    }
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    if (!context) {
        return;
    }

    ID3D11RenderTargetView* prevRtv = nullptr;
    ID3D11DepthStencilView* prevDsv = nullptr;
    context->OMGetRenderTargets(1, &prevRtv, &prevDsv);

    UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT prevViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    context->RSGetViewports(&viewportCount, prevViewports);

    ID3D11ShaderResourceView* nullSrv = nullptr;
    context->PSSetShaderResources(0, 1, &nullSrv);

    ID3D11RenderTargetView* rtv = target.rtv.Get();
    context->OMSetRenderTargets(1, &rtv, target.dsv.Get());

    D3D11_VIEWPORT viewport{};
    viewport.Width = static_cast<float>(target.width);
    viewport.Height = static_cast<float>(target.height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    context->RSSetViewports(1, &viewport);

    const float clearColor[4] = { 0.10f, 0.11f, 0.13f, 1.0f };
    context->ClearRenderTargetView(rtv, clearColor);
    context->ClearDepthStencilView(target.dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    Renderer::SetDepthEnable(true);
    Renderer::SetBlendState(BS_ALPHABLEND);

    Matrix4x4 viewCopy = view;
    Matrix4x4 projectionCopy = projection;
    Renderer::SetViewMatrix(&viewCopy);
    Renderer::SetProjectionMatrix(&projectionCopy);

    // 空は世界より先に描く(深度を書かないので、グリッド・ピースは必ず手前に出る)。
    SkyRenderer::Draw(view, projection);

    if (&target == &m_sceneTarget) {
        DrawSceneGrid();
        DrawCameraGizmo();   // F10
    }

    // リスポーンゾーンの目印は SceneView だけに描く(GameView は実際のゲーム画面と同じ見た目にする)。
    BuildingPieceComponent::SetRespawnZoneOverlayVisible(&target == &m_sceneTarget);
    m_owner.DrawGameObjectsForEditor(deltatime);
    BuildingPieceComponent::DrawDeferredGlass();   // 半透明(ガラス)の壁は最後にまとめて
    StageMarkerRenderComponent::DrawDeferredBeams();   // 目印の光の柱も同じく最後に
    GuideGroundArrowRenderComponent::DrawDeferredArrows();   // ゴールの方向を指す足元の矢印も
    m_owner.DrawDropShadow();   // 落下地点の丸い影(課題用・一時的)
    BuildingPieceComponent::DrawDeferredPreviews();   // 建築のプレビュー(薄い面と縁)も
    BuildingPieceComponent::SetRespawnZoneOverlayVisible(false);

    // 当たり判定の可視化(Inspector の Collision の Visible 系)。SceneView / GameView の
    // どちらにも出す。ここで呼ばないと、エディタでは GameScene::OnDraw が早期 return
    // するためチェックを入れても何も出ない(9/18 依頼者指摘)。
    m_owner.DrawPlayerCollisionGizmos();
    // 建築ごとの当たり判定の線と、根元判定のつながり(Hierarchy の「建築」の欄)。
    m_owner.DrawBuildingCollisionWire();
    m_owner.DrawRootView3D();
    m_owner.DrawAimDebug3D(&target == &m_sceneTarget);

    if (&target == &m_sceneTarget) {
        // ステージオブジェクトの範囲・レーン・復活地点の枠(SceneView だけ)。
        DrawSceneViewObjects();
        // ステージ本体へ反映ウィンドウを開いている間は、保存対象の全ピースを赤枠で示す。
        if (m_applyModalOpen) {
            for (const ApplyRow& row : m_applyRows) {
                const BuildingPiecePlacement& p =
                    (row.type == ChangeType::Deleted) ? row.before : row.after;
                DrawPlacementOutline(p, Color(0.95f, 0.20f, 0.20f, 1.0f), row.checked ? 3.5f : 1.5f);
            }
        }
        if (m_selected) {
            DrawSelectionOutline(m_selected);
        }
        // 印選択(グループ化候補)= 橙の枠。
        for (int mid : m_markedIds) {
            if (const BuildingPieceComponent* c = PieceById(mid)) {
                DrawPlacementOutline(c->GetPlacement(), Color(1.0f, 0.55f, 0.10f, 1.0f), 2.5f);
            }
        }
        // グループを選択中 = 子ピースを細い橙で囲う。
        if (m_selectedGroupId != 0) {
            if (const SceneGroup* g = FindGroup(m_selectedGroupId)) {
                for (int cid : g->childIds) {
                    if (const BuildingPieceComponent* c = PieceById(cid)) {
                        DrawPlacementOutline(c->GetPlacement(), Color(1.0f, 0.62f, 0.16f, 1.0f), 2.0f);
                    }
                }
            }
        }
    }

    context->OMSetRenderTargets(1, &prevRtv, prevDsv);
    if (viewportCount > 0) {
        context->RSSetViewports(viewportCount, prevViewports);
    }
    if (prevRtv) prevRtv->Release();
    if (prevDsv) prevDsv->Release();
}

void StageEditorController::DrawPlacementOutline(const BuildingPiecePlacement& placement, const Color& color, float width) const
{
    float halfX = 0.0f, halfY = 0.0f, halfZ = 0.0f;
    PieceHalfExtent(placement, halfX, halfY, halfZ);
    const Vector3 c = placement.position;
    const float m = 8.0f;   // メッシュ表面と Z ファイトしないよう少し外側に出す
    halfX += m; halfY += m; halfZ += m;

    const Vector3 corners[8] = {
        { c.x - halfX, c.y - halfY, c.z - halfZ }, { c.x + halfX, c.y - halfY, c.z - halfZ },
        { c.x + halfX, c.y - halfY, c.z + halfZ }, { c.x - halfX, c.y - halfY, c.z + halfZ },
        { c.x - halfX, c.y + halfY, c.z - halfZ }, { c.x + halfX, c.y + halfY, c.z - halfZ },
        { c.x + halfX, c.y + halfY, c.z + halfZ }, { c.x - halfX, c.y + halfY, c.z + halfZ },
    };
    const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7},
    };
    for (const auto& e : edges) {
        Segment seg(corners[e[0]], corners[e[1]]);
        seg.SetWidth(width);
        seg.Draw(Matrix4x4::Identity, color);
    }
}

void StageEditorController::DrawSelectionOutline(const BuildingPieceComponent* piece) const
{
    if (!piece) {
        return;
    }
    // 選択中を示す赤いワイヤーフレーム。
    DrawPlacementOutline(piece->GetPlacement(), Color(0.95f, 0.15f, 0.15f, 1.0f), 4.0f);
}

// SceneView のグリッド。既定は「設置ピース周辺のみ」、トグルで全域。
void StageEditorController::DrawSceneGrid() const
{
    if (!m_showSceneGrid) {
        return;
    }
    if (m_showFullGrid) {
        DrawFullSceneGrid();
    }
    else {
        DrawRelevantSceneGrid();
    }
}

// 選択ピースを中心に、3x3x3 の立方体ブロック＋6 方向(±X/±Y/±Z)へ ±10 マスの立方体の腕を描く。
void StageEditorController::DrawRelevantSceneGrid() const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    constexpr int kArmHalf = 10;   // 各腕の長さ(±マス)

    auto drawLine = [](const Vector3& a, const Vector3& b, float w, const Color& col) {
        Segment s(a, b);
        s.SetWidth(w);
        s.Draw(Matrix4x4::Identity, col);
    };

    const Color cubeColor(0.45f, 0.82f, 1.00f, 0.85f);   // 立方体グリッド: 水色
    const Color selColor(1.00f, 0.85f, 0.30f, 1.00f);    // 選択マスの立方体: 黄
    const Color axisXColor(1.00f, 0.35f, 0.35f, 1.00f);
    const Color axisZColor(0.35f, 0.55f, 1.00f, 1.00f);
    const Color axisYColor(0.35f, 1.00f, 0.45f, 1.00f);

    const float baseY = std::round(m_gridPlaneY / g) * g;

    // 原点の世界軸は常に描く。
    {
        const float ext = 12.0f * g;
        drawLine(Vector3(-ext, baseY, 0.0f), Vector3(ext, baseY, 0.0f), 3.0f, axisXColor);
        drawLine(Vector3(0.0f, baseY, -ext), Vector3(0.0f, baseY, ext), 3.0f, axisZColor);
        drawLine(Vector3(0.0f, baseY, 0.0f), Vector3(0.0f, baseY + 6.0f * g, 0.0f), 3.0f, axisYColor);
    }

    if (!m_selected) {
        return;   // 選択が無ければ立方体グリッドは出さない(軸のみ)
    }

    const BuildingPiecePlacement& p = m_selected->GetPlacement();
    const int sgx = static_cast<int>(std::floor(p.position.x / g));
    const int sgz = static_cast<int>(std::floor(p.position.z / g));
    // 段 0 の底面 = ピースの底。段 cy は [y0 + cy*g, y0 + (cy+1)*g]。
    const float y0 = p.position.y - p.size.y * 0.5f;

    // 立方体の辺を辺キーで重複除去して描く。
    //  dir 0=X辺 / 1=Y辺(1段分) / 2=Z辺。 iy は Y のグリッド線番号(Y辺は下端の段番号)。
    std::unordered_set<uint64_t> drawnEdges;
    drawnEdges.reserve(4096);
    auto edgeKey = [](int dir, int ix, int iz, int iy) -> uint64_t {
        return static_cast<uint64_t>(dir & 3)
            | (static_cast<uint64_t>(static_cast<uint16_t>(ix + 32768)) << 2)
            | (static_cast<uint64_t>(static_cast<uint16_t>(iz + 32768)) << 18)
            | (static_cast<uint64_t>(static_cast<uint16_t>(iy + 4096)) << 34);
    };
    auto edge = [&](int dir, int ix, int iz, int iy, float w, const Color& col) {
        if (!drawnEdges.insert(edgeKey(dir, ix, iz, iy)).second) {
            return;
        }
        const float x = static_cast<float>(ix) * g;
        const float z = static_cast<float>(iz) * g;
        const float y = y0 + static_cast<float>(iy) * g;
        if (dir == 0)      drawLine(Vector3(x, y, z), Vector3(x + g, y, z), w, col);
        else if (dir == 2) drawLine(Vector3(x, y, z), Vector3(x, y, z + g), w, col);
        else               drawLine(Vector3(x, y, z), Vector3(x, y + g, z), w, col);
    };
    auto addCube = [&](int cx, int cy, int cz, bool selected) {
        const Color& col = selected ? selColor : cubeColor;
        const float w = selected ? 2.6f : 1.5f;
        for (int iy = cy; iy <= cy + 1; ++iy) {
            edge(0, cx, cz, iy, w, col);
            edge(0, cx, cz + 1, iy, w, col);
            edge(2, cx, cz, iy, w, col);
            edge(2, cx + 1, cz, iy, w, col);
        }
        edge(1, cx, cz, cy, w, col);
        edge(1, cx + 1, cz, cy, w, col);
        edge(1, cx, cz + 1, cy, w, col);
        edge(1, cx + 1, cz + 1, cy, w, col);
    };

    // 中心 3x3x3 ブロック
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dz = -1; dz <= 1; ++dz) {
            for (int dx = -1; dx <= 1; ++dx) {
                addCube(sgx + dx, dy, sgz + dz, false);
            }
        }
    }
    // 6 方向の腕(±2..±kArmHalf。±1 はブロックに含まれる)
    for (int i = -kArmHalf; i <= kArmHalf; ++i) {
        if (std::abs(i) <= 1) {
            continue;
        }
        addCube(sgx + i, 0, sgz, false);   // ±X
        addCube(sgx, 0, sgz + i, false);   // ±Z
        addCube(sgx, i, sgz, false);       // ±Y
    }
    // 選択マス(最後に黄で上書き)
    drawnEdges.clear();
    addCube(sgx, 0, sgz, true);
}

// 全域 3D グリッド(トグル ON の時のみ)。
void StageEditorController::DrawFullSceneGrid() const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);

    constexpr int kHalfXZ = 8;        // 中心から ±8 セルだけ
    constexpr int kMajorEvery = 5;    // 5 セルごとに太線
    constexpr int kUpCells = 5;       // 鉛直グリッドの高さ(セル数)
    constexpr int kVertStride = 2;    // 鉛直線・高所グリッドは 2 セルおき

    const float cx = std::round(m_camera.target.x / g) * g;
    const float cz = std::round(m_camera.target.z / g) * g;
    const float baseY = std::round(m_gridPlaneY / g) * g;
    const float ext = static_cast<float>(kHalfXZ) * g;
    const float yTop = baseY + static_cast<float>(kUpCells) * g;

    // 暗背景からしっかり浮く明るい水色。太線はほぼ白。
    const Color minorColor(0.40f, 0.80f, 1.00f, 0.90f);
    const Color majorColor(0.72f, 0.94f, 1.00f, 1.00f);
    const Color vertColor(0.55f, 0.55f, 1.00f, 0.70f);       // 鉛直線: 水色寄りの青紫(「縦」だと分かる)
    const Color vertMajorColor(0.70f, 0.70f, 1.00f, 0.95f);
    const Color highColor(0.42f, 0.72f, 0.98f, 0.42f);       // 高所の水平グリッド(段ごとに薄く)
    // 原点の世界軸
    const Color axisXColor(1.00f, 0.35f, 0.35f, 1.00f);  // +X 赤
    const Color axisZColor(0.35f, 0.55f, 1.00f, 1.00f);  // +Z 青
    const Color axisYColor(0.35f, 1.00f, 0.45f, 1.00f);  // +Y 緑(縦)

    auto drawLine = [](const Vector3& a, const Vector3& b, float w, const Color& col) {
        Segment s(a, b);
        s.SetWidth(w);
        s.Draw(Matrix4x4::Identity, col);
    };

    // --- 地面グリッド ---
    for (int i = -kHalfXZ; i <= kHalfXZ; ++i) {
        const float x = cx + static_cast<float>(i) * g;
        const float z = cz + static_cast<float>(i) * g;
        if (std::abs(x) >= 0.5f) {
            const bool major = (std::llround(x / g) % kMajorEvery) == 0;
            drawLine(Vector3(x, baseY, cz - ext), Vector3(x, baseY, cz + ext),
                major ? 2.4f : 1.6f, major ? majorColor : minorColor);
        }
        if (std::abs(z) >= 0.5f) {
            const bool major = (std::llround(z / g) % kMajorEvery) == 0;
            drawLine(Vector3(cx - ext, baseY, z), Vector3(cx + ext, baseY, z),
                major ? 2.4f : 1.6f, major ? majorColor : minorColor);
        }
    }

    // --- 鉛直グリッド線(格子交点から Y 方向へ、2 セルおき) ---
    for (int i = -kHalfXZ; i <= kHalfXZ; i += kVertStride) {
        for (int j = -kHalfXZ; j <= kHalfXZ; j += kVertStride) {
            const float vx = cx + static_cast<float>(i) * g;
            const float vz = cz + static_cast<float>(j) * g;
            const bool major = (std::llround(vx / g) % kMajorEvery) == 0
                && (std::llround(vz / g) % kMajorEvery) == 0;
            drawLine(Vector3(vx, baseY, vz), Vector3(vx, yTop, vz),
                major ? 2.0f : 1.3f, major ? vertMajorColor : vertColor);
        }
    }

    // --- 高所の水平グリッド(各セル高さ、2 セルおき・段が上がるほど薄く) ---
    for (int ly = 1; ly <= kUpCells; ++ly) {
        const float y = baseY + static_cast<float>(ly) * g;
        Color c = highColor;
        c.w *= (1.0f - static_cast<float>(ly - 1) / static_cast<float>(kUpCells) * 0.6f);
        for (int i = -kHalfXZ; i <= kHalfXZ; i += kVertStride) {
            const float x = cx + static_cast<float>(i) * g;
            const float z = cz + static_cast<float>(i) * g;
            drawLine(Vector3(x, y, cz - ext), Vector3(x, y, cz + ext), 1.1f, c);
            drawLine(Vector3(cx - ext, y, z), Vector3(cx + ext, y, z), 1.1f, c);
        }
    }

    // --- 原点の世界軸 (X=赤 / Y=緑・縦 / Z=青) ---
    drawLine(Vector3(cx - ext, baseY, 0.0f), Vector3(cx + ext, baseY, 0.0f), 3.0f, axisXColor);
    drawLine(Vector3(0.0f, baseY, cz - ext), Vector3(0.0f, baseY, cz + ext), 3.0f, axisZColor);
    drawLine(Vector3(0.0f, baseY, 0.0f), Vector3(0.0f, yTop + g, 0.0f), 3.0f, axisYColor);
}

// =============================================================
//  カメラ
// =============================================================
Matrix4x4 StageEditorController::BuildSceneViewMatrix() const
{
    const float cp = std::cos(m_camera.pitch);
    const Vector3 dir(cp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), cp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + dir * m_camera.distance;
    return DirectX::XMMatrixLookAtLH(eye, m_camera.target, Vector3(0.0f, 1.0f, 0.0f));
}

Matrix4x4 StageEditorController::BuildProjectionLH(float aspect, float fovRadians) const
{
    aspect = std::max(0.1f, aspect);
    return DirectX::XMMatrixPerspectiveFovLH(fovRadians, aspect, kNearPlane, kFarPlane);
}

void StageEditorController::FrameCameraToStage()
{
    const auto& pieces = m_owner.m_buildingManager.GetPieces();
    if (pieces.empty()) {
        m_camera.target = Vector3(0.0f, 45.0f, 0.0f);
        m_camera.distance = 1400.0f;
        m_cameraFramed = true;
        return;
    }
    Vector3 mn = pieces.front().placement.position;
    Vector3 mx = mn;
    for (const BuildingPieceRecord& r : pieces) {
        const Vector3& p = r.placement.position;
        mn = Vector3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
        mx = Vector3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
    }
    m_camera.target = (mn + mx) * 0.5f;
    const Vector3 ext = mx - mn;
    m_camera.distance = std::max(600.0f, std::max(ext.x, ext.z) * 1.3f + 500.0f);
    m_gridPlaneY = mn.y;   // グリッドはステージ最下部の高さへ
    m_cameraFramed = true;
}

void StageEditorController::FocusCameraOn(const Vector3& worldPos)
{
    m_camera.target = worldPos;
    m_camera.distance = std::min(m_camera.distance, 900.0f);
}

void StageEditorController::FocusCameraOnApplyRows()
{
    if (m_applyRows.empty()) {
        return;
    }
    Vector3 mn(1e9f, 1e9f, 1e9f), mx(-1e9f, -1e9f, -1e9f);
    for (const ApplyRow& row : m_applyRows) {
        const Vector3& p = (row.type == ChangeType::Deleted) ? row.before.position : row.after.position;
        mn = Vector3(std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z));
        mx = Vector3(std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z));
    }
    m_camera.target = (mn + mx) * 0.5f;
    const Vector3 ext = mx - mn;
    m_camera.distance = std::clamp(std::max(ext.x, ext.z) * 1.3f + 400.0f, 400.0f, 4000.0f);
}

void StageEditorController::FocusOrbitCameraOnSelection()
{
    // 選択中の対象の「中心」と「代表半径」を求める。
    //  - 建築 / Plain / マーカー ピース: 中心 = placement.position、半径 = 外接箱の最大半辺
    //  - Player(Play 中に SceneView で選択): 中心 = 足元 + 身長/2、半径 = max(当たり半径, 身長/2)
    Vector3 center(0.0f, 0.0f, 0.0f);
    float radius = 0.0f;

    if (m_selected) {
        const BuildingPiecePlacement& p = m_selected->GetPlacement();
        float halfX = 0.0f, halfY = 0.0f, halfZ = 0.0f;
        PieceHalfExtent(p, halfX, halfY, halfZ);
        center = p.position;
        radius = std::max({ halfX, halfY, halfZ });
    }
    else if (m_playerSelected && m_owner.m_playerObject) {
        const Vector3 foot = m_owner.m_playerObject->GetTransform().GetPosition();
        const float r = std::max(4.0f, m_owner.GetPlayerBodyRadius());
        const float h = std::max(4.0f, m_owner.m_playerCollisionHeight);
        center = Vector3(foot.x, foot.y + h * 0.5f, foot.z);
        radius = std::max(r, h * 0.5f);
    }
    else if (IsObjectSelected()) {
        // ギミック(迫る壁・とげ・範囲・テキストUI など): 範囲の箱の中心と大きさ。
        if (!GetObjectFocusBounds(m_objKind, m_objIndex, center, radius)) {
            return;
        }
    }
    else {
        return;   // 選択なし: 何もしない
    }

    radius = std::max(radius, 8.0f);
    // オブジェクトが画面に程よく収まる距離(半径の約 3.2 倍 + マージン)。
    const float toDistance =
        std::clamp(radius * 3.2f + 90.0f, kCameraDistanceMin, kCameraDistanceMax);

    m_camFocusFromTarget = m_camera.target;
    m_camFocusToTarget = center;
    m_camFocusFromDistance = m_camera.distance;
    m_camFocusToDistance = toDistance;
    m_camFocusElapsed = 0.0f;
    m_camFocusActive = true;
}

bool StageEditorController::WorldToPanel(
    const Vector3& world, const Matrix4x4& view, const Matrix4x4& projection,
    float imageW, float imageH, const ImVec2& imageMin, ImVec2& out) const
{
    using namespace DirectX;
    const XMVECTOR w = XMVectorSet(world.x, world.y, world.z, 1.0f);
    // クリップ空間 w<=0 はカメラ後方。
    const XMMATRIX vp = XMMatrixMultiply(view, projection);
    const XMVECTOR clip = XMVector4Transform(w, vp);
    if (XMVectorGetW(clip) <= 0.05f) {
        return false;
    }
    const XMVECTOR proj = XMVector3Project(
        w, 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f,
        projection, view, XMMatrixIdentity());
    out.x = imageMin.x + XMVectorGetX(proj);
    out.y = imageMin.y + XMVectorGetY(proj);
    return true;
}

// =============================================================
//  ピース編集
// =============================================================
