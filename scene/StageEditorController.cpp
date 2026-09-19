#include "scene/StageEditorController.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>
#include <unordered_set>

#include <DirectXMath.h>

#include "Application.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"
#include "scene/GameScene.h"
#include "scene/LoadingScene.h"
#include "scene/StageSelection.h"
#include "system/BuildConfig.h"
#include "system/Scene/scenemanager.h"
#include "system/C3DShape.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/DebugUI.h"
#include "system/renderer.h"
#include "system/SkyRenderer.h"
#include "system/utility.h"
#include "system/imgui/imgui.h"

namespace
{
// MSVC は既定で narrow 文字列リテラルを実行文字セット(このPCでは CP932)へ変換するため、
// 日本語をそのまま ImGui(UTF-8 想定)へ渡すと文字化けする。u8"" リテラルで UTF-8 バイト列を
// 保証し、それを const char* として ImGui へ渡すためのヘルパ。
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

// 画像の下に確保する高さ。フッター(操作早見表 / 状態表示)はツールバーと「?」へ移したので 0。
constexpr float kSceneViewReservedHeight = 0.0f;
constexpr float kGameViewReservedHeight = 0.0f;
constexpr float kToolbarHeight = 84.0f;   // 2 段レイアウト(操作行 / ギズモ・スナップ行)
constexpr float kDebugInfoHeight = 56.0f;
constexpr float kSplitterThickness = 6.0f;

// エディタの各パネル共通フラグ。位置/サイズは ComputeLayout が毎フレーム決めるので
// ユーザーによる移動/リサイズ/畳み込み/ini 保存を禁止し、フォーカスで前面へ来ないようにする。
constexpr ImGuiWindowFlags kPanelFlags =
    ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
    | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
// near を 1 → 5 に上げて深度バッファの精度を稼ぐ(遠くの面同士の Z-fight 低減)。
// SceneView オービットは最短でも 10 まで、GameView パネルの TPS カメラも壁からは
// コリジョンマージン分離れるため、5 で手前がクリップされることは実質ない。
constexpr float kNearPlane = 5.0f;
constexpr float kFarPlane = 60000.0f;
constexpr float kCameraDistanceMin = 10.0f;      // これ以上寄れない下限(コリジョンではなく単純クランプ)
constexpr float kCameraDistanceMax = 30000.0f;
constexpr float kPositionEpsilon = 0.5f;
constexpr float kHandlePickPixels = 12.0f;
constexpr float kSceneFovYRadians = 0.733038f;   // 42 度
constexpr float kGizmoScreenPixels = 90.0f;       // ギズモ軸長(画面ピクセル一定)
constexpr float kScreenHandlePixels = 7.0f;        // スクリーン移動ハンドルの半径

// 凸四角形(画面座標)内に点があるか。
bool PointInQuad(const ImVec2& p, const ImVec2 q[4])
{
    float sign = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const ImVec2& a = q[i];
        const ImVec2& b = q[(i + 1) % 4];
        const float cross = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
        if (std::abs(cross) < 1e-4f) {
            continue;
        }
        const float s = (cross > 0.0f) ? 1.0f : -1.0f;
        if (sign == 0.0f) {
            sign = s;
        }
        else if (s != sign) {
            return false;
        }
    }
    return true;
}

const char* StageDisplayName(StageId stageId)
{
    switch (stageId) {
    case StageId::FreeBuild: return "FreeBuild";
    case StageId::Prototype: return "Prototype";
    case StageId::Tutorial:
    default:                 return "Tutorial";
    }
}

const char* TypeName(BuildingType type)
{
    switch (type) {
    case BuildingType::Wall:   return "Wall";
    case BuildingType::Floor:  return "Floor";
    case BuildingType::Stairs: return "Stairs";
    default:                   return "Piece";
    }
}

bool EnvFlagEnabled(const char* name)
{
    char* value = nullptr;
    std::size_t length = 0;
    const errno_t err = _dupenv_s(&value, &length, name);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}

std::string EnvValue(const char* name)
{
    char* value = nullptr;
    std::size_t length = 0;
    std::string result;
    if (_dupenv_s(&value, &length, name) == 0 && value != nullptr) {
        result = value;
    }
    std::free(value);
    return result;
}

// 壁は yaw で footprint の X/Z が入れ替わる。軸平行の外接半径を返す。
void PieceHalfExtent(const BuildingPiecePlacement& placement, float& halfX, float& halfY, float& halfZ)
{
    const bool rotateRightAngle = (std::abs(placement.yawQuarterTurns) % 2) != 0;
    halfX = (rotateRightAngle ? placement.size.z : placement.size.x) * 0.5f;
    halfY = placement.size.y * 0.5f;
    halfZ = (rotateRightAngle ? placement.size.x : placement.size.z) * 0.5f;

    // 階段は 45 度傾けた箱として描画され、実際には 1 グリッドセル(gridSize 立方)を
    // 占める。判定用の外接箱も見た目に合わせて高さをセル 1 段ぶんにする(平たいスラブの
    // ままだと選択枠・端吸着・隙間判定・浮きチェックが見た目とずれる)。
    if (placement.type == BuildingType::Stairs) {
        halfY = std::max({ halfX, halfZ, placement.gridSize * 0.5f });
    }
}

// ローカル軸(yaw 回転後)をワールドベクトルで返す。
Vector3 LocalAxisWorld(int axis, int yawQuarterTurns)
{
    const int y = ((yawQuarterTurns % 4) + 4) % 4;
    if (axis == 1) {
        return Vector3(0.0f, 1.0f, 0.0f);
    }
    // axis 0 = local X, axis 2 = local Z
    Vector3 base = (axis == 0) ? Vector3(1.0f, 0.0f, 0.0f) : Vector3(0.0f, 0.0f, 1.0f);
    switch (y) {
    case 1: return Vector3(-base.z, 0.0f, base.x);
    case 2: return Vector3(-base.x, 0.0f, -base.z);
    case 3: return Vector3(base.z, 0.0f, -base.x);
    default: return base;
    }
}

float PointSegmentDistance(const ImVec2& p, const ImVec2& a, const ImVec2& b)
{
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float lenSq = abx * abx + aby * aby;
    float t = 0.0f;
    if (lenSq > 1e-6f) {
        t = ((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq;
        t = std::clamp(t, 0.0f, 1.0f);
    }
    const float cx = a.x + abx * t;
    const float cy = a.y + aby * t;
    const float dx = p.x - cx;
    const float dy = p.y - cy;
    return std::sqrt(dx * dx + dy * dy);
}
}

StageEditorController::StageEditorController(GameScene& owner)
    : m_owner(owner)
{
    AddLog("[StageEditer] Ready. SceneView / GameView are two windows onto the same scene.");
    AddLog("[StageEditer] W move / E rotate / R scale. Delete, Ctrl+D, Ctrl+C/V.");
    AddLog("[StageEditer] Edit Scene is protected until Apply To Stage is confirmed.");

    // エディタ中はグローバルの "Debug Information" 浮遊ウィンドウを抑止し、
    // 自前レイアウト内の Debug Information パネルへ FPS を表示する。
    // (DebugUI は Debug/Develop 限定。Release ではそもそも存在しない)
#if GAME_ENABLE_DEBUG_UI
    DebugUI::SetInfoWindowVisible(false);
#endif
}

StageEditorController::~StageEditorController()
{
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
    BuildingPieceComponent::SetRespawnZoneOverlayVisible(false);

    // 当たり判定の可視化(Inspector の Collision の Visible 系)。SceneView / GameView の
    // どちらにも出す。ここで呼ばないと、エディタでは GameScene::OnDraw が早期 return
    // するためチェックを入れても何も出ない(9/18 依頼者指摘)。
    m_owner.DrawPlayerCollisionGizmos();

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
        const float r = std::max(4.0f, m_owner.m_playerCollisionRadius);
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
float StageEditorController::MoveSnapStep() const
{
    return std::max(0.001f, m_moveSnap);
}

Vector3 StageEditorController::ApplyMoveSnap(const Vector3& p) const
{
    if (!m_moveSnapEnabled) {
        return p;
    }
    const float s = MoveSnapStep();
    return Vector3(std::round(p.x / s) * s, p.y, std::round(p.z / s) * s);
}

int StageEditorController::TrySnapToFloor(
    BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const
{
    if (!m_floorSnapEnabled) {
        return 0;
    }
    const float radius = std::max(1.0f, std::min(placement.size.x, placement.size.z) * 0.25f);
    const float bottom = placement.position.y - placement.size.y * 0.5f;
    float topY = 0.0f;
    // F8: 底面より上の面は拾わない(上階を誤吸着しない)。自己ピースも除外。
    if (m_owner.m_buildingManager.TryGetFloorTopBelow(
            placement.position, radius, bottom + 4.0f, self, topY)) {
        if (std::abs(bottom - topY) > 0.5f) {
            placement.position.y = topY + placement.size.y * 0.5f;
            reason = "Snap To Floor: Y -> " + std::to_string(static_cast<int>(topY)) + " (nearest below)";
            return 1;
        }
        return 0;
    }
    return -1;
}

void StageEditorController::ApplyPlacement(
    BuildingPieceComponent* piece, BuildingPiecePlacement placement,
    const char* source, bool moveSnap, bool floorSnap)
{
    if (!piece) {
        return;
    }
    // F4: ドラッグ中(gizmo / body)は開始時に push 済み。単発呼び出し(nudge / script /
    //     Inspector Snap To Grid)の時だけここで push する。
    if (!m_gizmoDrag.active && !m_bodyDragging) {
        PushUndo();
    }
    std::string reason;

    if (moveSnap && m_moveSnapEnabled) {
        const Vector3 snapped = ApplyMoveSnap(placement.position);
        if ((snapped - placement.position).LengthSquared() > 0.01f) {
            reason = "Move snap: rounded to " + std::to_string(static_cast<int>(MoveSnapStep())) + " units";
        }
        placement.position = snapped;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);

    // 壁が乗るべき正しいグリッド位置(向きにより「線に乗る軸」と「セルをまたぐ軸」が入れ替わる)。
    // Y の階は「今の position の高さ」から求める(gridCoord.y が古いまま残っていても直す)。
    const bool isWall = (placement.type == BuildingType::Wall);
    const bool isStairs = (placement.type == BuildingType::Stairs);
    // リスポーンゾーンは足場ではなく「範囲」なので、グリッド線への吸着・足場より下の禁止・
    // 床との重なり回避(1マス持ち上げ)はかけない。ステージの形に合わせにくくなるため
    // (9/14 依頼者と合意: 端吸着と Move の丸めだけ残す。Grid/Floor のチェックは明示操作なので従う)。
    const bool isRespawnZone = placement.isRespawnZone;
    const int derivedLevel = std::max(0, static_cast<int>(std::lround(placement.position.y / g - 0.5f)));
    BuildingGridCoord wallCoord = isWall
        ? m_owner.WorldPositionToGridCoord(placement.position, derivedLevel, placement.yawQuarterTurns)
        : BuildingGridCoord{};
    const Vector3 wallSlot = isWall
        ? m_owner.GridCoordToWallWorldPosition(wallCoord, placement.yawQuarterTurns)
        : Vector3{};

    // グリッド線への吸着(Line スナップ)。
    //  - 壁 / 階段: 1 グリッド = 1 ピースなので、正しいスロット以外に置ける状態が無い。
    //    Line スナップ中は必ず正しいスロット(壁は線 + セル中心 + 階の中央、階段はセル中心 +
    //    階の中央)へ寄せて、隣のピースと継ぎ目が必ず合うようにする。
    //  - 床: 従来どおり近く(±16%)で少し止まるだけ(自由配置を残す)。
    if (moveSnap && m_softGridSnap && !isRespawnZone) {
        if (isWall) {
            placement.position = wallSlot;
            placement.gridCoord = wallCoord;
            reason = reason.empty() ? "Grid slot snap" : (reason + " / grid slot snap");
        }
        else if (isStairs) {
            placement.position.x = (std::floor(placement.position.x / g) + 0.5f) * g;
            placement.position.z = (std::floor(placement.position.z / g) + 0.5f) * g;
            placement.position.y = static_cast<float>(derivedLevel) * g + g * 0.5f;
            reason = reason.empty() ? "Grid slot snap" : (reason + " / grid slot snap");
        }
        else {
            const float thr = g * 0.16f;
            bool snapped = false;
            const float nx = std::round(placement.position.x / g) * g;
            const float nz = std::round(placement.position.z / g) * g;
            if (std::abs(placement.position.x - nx) < thr) { placement.position.x = nx; snapped = true; }
            if (std::abs(placement.position.z - nz) < thr) { placement.position.z = nz; snapped = true; }
            if (snapped) {
                reason = reason.empty() ? "Grid line snap" : (reason + " / grid line snap");
            }
        }
    }
    // Grid Snap(ハード): 常に正しいグリッド位置へ。
    if (m_gridSnapEnabled) {
        if (isWall) {
            placement.position = wallSlot;
            placement.gridCoord = wallCoord;
        }
        else if (isStairs) {
            placement.position.x = (std::floor(placement.position.x / g) + 0.5f) * g;
            placement.position.z = (std::floor(placement.position.z / g) + 0.5f) * g;
            placement.position.y = static_cast<float>(derivedLevel) * g + g * 0.5f;
        }
        else {
            placement.position.x = std::round(placement.position.x / g) * g;
            placement.position.z = std::round(placement.position.z / g) * g;
        }
    }
    // F9: 端吸着(Line/Grid Snap の後、Floor Snap の前)。
    if (moveSnap && m_edgeSnapEnabled) {
        std::string edgeReason;
        if (TryEdgeSnap(placement, piece, edgeReason)) {
            reason = reason.empty() ? edgeReason : (reason + " / " + edgeReason);
        }
    }
    if (floorSnap) {
        std::string floorReason;
        const int fr = TrySnapToFloor(placement, piece, floorReason);
        if (fr == 1) {
            reason = reason.empty() ? floorReason : (reason + " / " + floorReason);
        }
        else if (fr == -1) {
            AddLog(StageIssue::Level::Warning,
                "[StageEditer] Floor Snap: no floor under " + ScriptPieceName(PieceId(piece)) + ".");
        }
    }

    // 足場より下へは配置させない(ドラッグ / ギズモ / Inspector / スナップ全経由でここを通る)。
    if (!isRespawnZone) {
        const float beforeY = placement.position.y;
        ClampPlacementToPlatform(placement);
        if (placement.position.y > beforeY + 0.01f) {
            reason = reason.empty() ? "Clamped to platform level" : (reason + " / clamped to platform");
        }
    }

    // 床/階段を、同じセルの別の床/階段と同じ高さに重ねない(地面のチカチカ防止)。
    if (!isRespawnZone && ResolveFloorStack(placement, piece)) {
        reason = reason.empty() ? "Raised above existing floor" : (reason + " / raised above existing floor");
    }

    m_owner.m_buildingManager.UpdatePiecePlacement(piece, placement);
    MarkChanged(piece, source, reason);

    // 編集可能ピースを動かしたら、ドラッグ確定後に未接地チェックを走らせる。
    if (placement.isEditable) {
        m_rootCheckDirty = true;
    }
}

void StageEditorController::ClampPlacementToPlatform(BuildingPiecePlacement& placement) const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    if (placement.type == BuildingType::Wall) {
        if (placement.gridCoord.y < 0) {
            placement.gridCoord.y = 0;
        }
        // 壁の最下段セル中心 = g*0.5。これより下は不可。
        placement.position.y = std::max(placement.position.y, g * 0.5f);
    }
    else {
        // 床 / 階段 / マーカーは地面床タイル(pos.y=0)より下へ行かない。
        placement.position.y = std::max(placement.position.y, 0.0f);
    }
}

bool StageEditorController::SlotAlreadyOccupied(const BuildingPiecePlacement& p) const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float tol = g * 0.25f;
    const bool wantAxisAlongZ = (std::abs(p.yawQuarterTurns) % 2) != 0;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component || r.placement.type != p.type) {
            continue;
        }
        if (p.type == BuildingType::Wall) {
            const bool haveAxisAlongZ = (std::abs(r.placement.yawQuarterTurns) % 2) != 0;
            if (haveAxisAlongZ != wantAxisAlongZ) {
                continue;   // 直交する壁は別スロット
            }
        }
        const Vector3 d = r.placement.position - p.position;
        if (std::abs(d.x) < tol && std::abs(d.y) < tol && std::abs(d.z) < tol) {
            return true;
        }
    }
    return false;
}

bool StageEditorController::ResolveFloorStack(BuildingPiecePlacement& placement,
    const BuildingPieceComponent* self) const
{
    if (placement.type != BuildingType::Floor && placement.type != BuildingType::Stairs) {
        return false;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const int cx = static_cast<int>(std::floor(placement.position.x / g));
    const int cz = static_cast<int>(std::floor(placement.position.z / g));

    bool moved = false;
    // 衝突が無くなるまで 1 グリッドずつ持ち上げる(多重スタック対応・無限ループ保険付き)。
    for (int guard = 0; guard < 64; ++guard) {
        bool hit = false;
        float blockerTopY = -1.0e9f;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.component || r.component == self) {
                continue;
            }
            if (r.placement.type != BuildingType::Floor && r.placement.type != BuildingType::Stairs) {
                continue;
            }
            // マーカー(小さな床パッド)は床扱いしない。
            const auto mit = m_pieceMarkers.find(PieceId(r.component));
            if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
                continue;
            }
            const int rx = static_cast<int>(std::floor(r.placement.position.x / g));
            const int rz = static_cast<int>(std::floor(r.placement.position.z / g));
            if (rx != cx || rz != cz) {
                continue;
            }
            // 高さ差が半セル未満なら「同じ高さ」とみなす(= 同一平面 → Z-fight)。
            if (std::abs(r.placement.position.y - placement.position.y) < g * 0.5f) {
                hit = true;
                blockerTopY = std::max(blockerTopY, r.placement.position.y);
            }
        }
        if (!hit) {
            break;
        }
        placement.position.y = blockerTopY + g;   // 1 グリッド上へ
        moved = true;
    }
    return moved;
}

void StageEditorController::MoveSelectedBodyTo(const Vector3& worldXZ)
{
    if (!m_selected) {
        return;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    p.position.x = worldXZ.x;
    p.position.z = worldXZ.z;
    ApplyPlacement(m_selected, p, "Body Drag", true, m_floorSnapEnabled);
}

void StageEditorController::RotateSelected(int quarterTurnDelta)
{
    if (!m_selected) {
        return;
    }
    if (!m_gizmoDrag.active) {
        PushUndo();   // F4: 回転ギズモのドラッグは開始時 push 済み
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    const int oldYaw = ((p.yawQuarterTurns % 4) + 4) % 4;
    p.yawQuarterTurns = (((p.yawQuarterTurns + quarterTurnDelta) % 4) + 4) % 4;

    // 壁: 90 度回転すると「線に乗る軸」と「セルをまたぐ軸」が入れ替わるため、
    //  position をそのままにすると隣の壁と継ぎ目が半セルずれる。今いるセルを
    //  「回転前の向き」から一意に求め、その南西角を軸に新しい向きの正しいスロットへ
    //  置き直す(回転前後で同じ角を軸に回るので、繰り返してもドリフトしない)。
    //  高さ(階)は維持し、階の変更は移動側で行う。
    if (p.type == BuildingType::Wall) {
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        const bool oldRunsAlongZ = (oldYaw % 2) != 0;
        BuildingGridCoord cell = p.gridCoord;
        if (oldRunsAlongZ) {
            cell.x = static_cast<int>(std::lround(p.position.x / g));
            cell.z = static_cast<int>(std::floor(p.position.z / g));
        }
        else {
            cell.x = static_cast<int>(std::floor(p.position.x / g));
            cell.z = static_cast<int>(std::lround(p.position.z / g));
        }
        cell.y = std::max(0, static_cast<int>(std::lround(p.position.y / g - 0.5f)));
        p.gridCoord = cell;
        const float keepY = p.position.y;
        p.position = m_owner.GridCoordToWallWorldPosition(cell, p.yawQuarterTurns);
        p.position.y = keepY;
    }

    m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
    MarkChanged(m_selected, "Rotate Gizmo", "Rotated (snapped to grid slot)");
}

void StageEditorController::NudgeSelectedGrid(int dx, int dz)
{
    if (!m_selected) {
        return;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    BuildingPiecePlacement p = m_selected->GetPlacement();
    p.position.x += static_cast<float>(dx) * g;
    p.position.z += static_cast<float>(dz) * g;
    ApplyPlacement(m_selected, p, "Grid Nudge", false, false);
}

// =============================================================
//  追加 / 削除 / 複製
// =============================================================
void StageEditorController::PaletteAdd(BuildingType type, bool editable)
{
    BuildingPiecePlacement p;
    p.type = type;
    p.isEditable = editable;
    p.isFixedGeometry = true;
    p.yawQuarterTurns = 0;

    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.gridSize = g;
    if (type == BuildingType::Wall) {
        p.size = Vector3(g, g, m_owner.m_wallThickness);
        p.wallThickness = m_owner.m_wallThickness;
    }
    else {
        const float th = (type == BuildingType::Stairs) ? m_owner.m_stairsThickness : m_owner.m_floorThickness;
        p.size = Vector3(g, th, g);
        p.wallThickness = th;
    }

    // カメラ注視点近くのグリッドへ置く。
    //  - 壁: グリッド「線」上へ(セル中心ではない。yaw 0/2 は Z がグリッド線、yaw 1/3 は X)。
    //        既存 StageLayout 壁と同じスロット計算(WorldPositionToGridCoord →
    //        GridCoordToWallWorldPosition)を使い、床の縁とズレないようにする。
    //  - 床/階段: セル中心。上面を最寄りのグリッド Y へ合わせる(既存の地面床と同じ高さ基準)。
    // 注視点が「入っている階」= floor(camY / g)。round だと mid-story(y=45 等)で
    // 1 つ上の階へ跳ね、壁/床が足場から浮いて未接地→撤去される事故になる。足場より下は禁止。
    Vector3 pos = m_camera.target;
    const int aimLevel = std::max(0, static_cast<int>(std::floor(pos.y / g)));
    if (type == BuildingType::Wall) {
        const BuildingGridCoord wc = m_owner.WorldPositionToGridCoord(pos, aimLevel, p.yawQuarterTurns);
        pos = m_owner.GridCoordToWallWorldPosition(wc, p.yawQuarterTurns);
        p.gridCoord = wc;
    }
    else {
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        if (type == BuildingType::Stairs) {
            // 段の中心高さへ(ゲーム本体 CreateFloorOrStairsPlacementAtGrid と同じ)。
            pos.y = static_cast<float>(aimLevel) * g + g * 0.5f;

            // 既存の階段の高い端(= 進行方向 1 セル手前・1 段下・同 yaw)に繋がる位置なら、
            // その延長として正確にスナップし、継ぎ目の段差を無くす。
            const Vector3 fwd = BuildingManager::GetWallForward(p.yawQuarterTurns);
            for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
                if (!r.component || r.placement.type != BuildingType::Stairs) continue;
                if ((((r.placement.yawQuarterTurns % 4) + 4) % 4)
                    != (((p.yawQuarterTurns % 4) + 4) % 4)) continue;
                const Vector3 cont = r.placement.position + fwd * g + Vector3(0.0f, g, 0.0f);
                if (std::abs(cont.x - pos.x) < g * 0.75f
                    && std::abs(cont.z - pos.z) < g * 0.75f
                    && std::abs(cont.y - pos.y) < g * 0.75f) {
                    pos = cont;   // 継ぎ目ぴったりへ
                    break;
                }
            }
        }
        else {
            // 既存の地面床タイル(pos.y = レベル * グリッド)と同じ基準。
            pos.y = static_cast<float>(aimLevel) * g;
        }
    }
    p.position = pos;
    const float preStackY = p.position.y;
    const bool stackedUp = ResolveFloorStack(p, nullptr) && (p.position.y > preStackY + 0.01f);

    // 狙ったセルが埋まっている / 未接地なら、注視点から外側へ渦巻き状に探して
    // 「空いていて」「(編集可能なら)接地できる」最初のスロットへずらす。
    //  → Palette を連打すると既存ピースを避けて周囲へ敷き詰められる(FPS 検証等で便利)。
    auto slotOk = [&](const BuildingPiecePlacement& cand) {
        if (SlotAlreadyOccupied(cand)) return false;
        if (editable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(cand)) return false;
        return true;
    };
    bool placedShifted = false;
    if (!slotOk(p)) {
        const Vector3 basePos = p.position;
        const BuildingGridCoord baseWc = p.gridCoord;
        bool found = false;
        for (int ring = 1; ring <= 12 && !found; ++ring) {
            for (int dz = -ring; dz <= ring && !found; ++dz) {
                for (int dx = -ring; dx <= ring && !found; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;   // 外周のみ
                    BuildingPiecePlacement c = p;
                    if (type == BuildingType::Wall) {
                        c.gridCoord = BuildingGridCoord{ baseWc.x + dx, baseWc.y, baseWc.z + dz };
                        c.position = m_owner.GridCoordToWallWorldPosition(c.gridCoord, c.yawQuarterTurns);
                    }
                    else {
                        c.position = Vector3(basePos.x + dx * g, basePos.y, basePos.z + dz * g);
                        c.gridCoord = BuildingGridCoord{};
                        ResolveFloorStack(c, nullptr);
                    }
                    if (slotOk(c)) { p = c; found = true; placedShifted = true; }
                }
            }
        }
        if (!found) {
            AddLog(StageIssue::Level::Warning,
                U8(u8"[StageEditer] 近くに空きスロットが見つかりませんでした。"));
            return;
        }
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, editable);
    if (!created) {
        AddLog("[StageEditer] Add failed.");
        return;
    }
    if (editable) {
        m_rootCheckDirty = true;
    }
    if (placedShifted) {
        AddLog(U8(u8"[StageEditer] 狙った場所が埋まっていたため、空いている近くのセルへ配置しました。"));
    }
    else if (stackedUp) {
        AddLog(U8(u8"[StageEditer] 同じセルに床/足場があるため 1 段上に配置しました。"));
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Object Palette", "" };
    m_selected = created;
    AddLog(std::string("[StageEditer] Added ") + (editable ? "editable " : "") + TypeName(type) + ".");
}

void StageEditorController::DeleteSelected()
{
    if (!m_selected) {
        return;
    }
    PushUndo();
    const int id = PieceId(m_selected);
    const BuildingPiecePlacement last = m_selected->GetPlacement();

    if (id != 0 && m_baseline.count(id) != 0) {
        // baseline ピースの削除 → Deleted として記録。
        m_deletedPieces.emplace_back(id, m_baseline.at(id));
        m_changeMeta[id] = { "Hierarchy Delete", "" };
    }
    m_pieceIds.erase(m_selected);

    m_owner.RemoveStagePiece(m_selected);
    m_selected = nullptr;
    m_rootCheckDirty = true;   // 支えを消したら未接地ピースを崩壊させる
    AddLog(std::string("[StageEditer] Deleted ") + TypeName(last.type) + ".");
}

void StageEditorController::DuplicateSelected()
{
    if (!m_selected) {
        return;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.position.x += g;
    p.position.z += g;
    ResolveFloorStack(p, nullptr);   // 同じ高さの床/足場に重ねない

    if (SlotAlreadyOccupied(p)) {
        AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 複製先に既にピースがあります。"));
        return;
    }
    if (p.isEditable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
        AddLog(StageIssue::Level::Warning,
            U8(u8"[StageEditer] 複製先が接地していないため複製できません。"));
        return;
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, p.isEditable);
    if (!created) {
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Duplicate", "" };
    m_selected = created;
    AddLog("[StageEditer] Duplicated selected piece.");
}

void StageEditorController::CopySelected()
{
    if (!m_selected) {
        return;
    }
    m_clipboard = m_selected->GetPlacement();
    m_hasClipboard = true;
    AddLog("[StageEditer] Copied selected piece.");
}

void StageEditorController::PasteClipboard()
{
    if (!m_hasClipboard) {
        return;
    }
    BuildingPiecePlacement p = m_clipboard;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.position.x += g;
    p.position.z += g;
    ResolveFloorStack(p, nullptr);   // 同じ高さの床/足場に重ねない

    if (SlotAlreadyOccupied(p)) {
        AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 貼り付け先に既にピースがあります。"));
        return;
    }
    if (p.isEditable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
        AddLog(StageIssue::Level::Warning,
            U8(u8"[StageEditer] 貼り付け先が接地していないため貼り付けできません。"));
        return;
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, p.isEditable);
    if (!created) {
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Paste", "" };
    m_selected = created;
    AddLog("[StageEditer] Pasted piece from clipboard.");
}

// =============================================================
//  Dirty モデル
// =============================================================
void StageEditorController::EnsurePieceIdsAndBaseline()
{
    if (!m_baselineCaptured) {
        // objects ファイルの SPAWN / GOAL からマーカーを作る(baseline に入れて「追加」扱いにしない)。
        EnsureObjectMarkersCreated();
        m_objectsBaseline = m_owner.m_stageObjects;
        m_objectsBaselineCaptured = true;
    }
    // 編集ピースはコンポーネントが Play/Stop/Reset/Undo で作り直され id が安定しないため、
    // ここでは扱わない(Hierarchy では gridCoord ベースの表示名にする)。Plain のみ id 管理。
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        if (m_pieceIds.find(r.component) == m_pieceIds.end()) {
            const int id = m_nextPieceId++;
            m_pieceIds[r.component] = id;
            if (!m_baselineCaptured) {
                // 初回 Draw = ロード直後。ここまでに載っている Plain ピースを baseline とする。
                m_baseline[id] = r.placement;
            }
            // StageLayout から復元したリスポーンゾーンは isRespawnZone だけが本体に残っているため、
            // ここで m_pieceMarkers(エディタ側のブックキーピング)を合わせておく
            // (PlayerSpawn/Goal は現状ファイルへ保存していないため、ここでは復元できない)。
            if (r.placement.isRespawnZone) {
                m_pieceMarkers[id] = MarkerKind::RespawnZone;
            }
        }
        const int id = m_pieceIds[r.component];
        const auto mit = m_pieceMarkers.find(id);
        const bool isMarkerPiece = (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None);
        EnsurePieceAutoName(id, r.placement.type, /*editable=*/false, isMarkerPiece);
    }
    if (!m_baselineCaptured) {
        // 編集壁(isEditable=true、F で穴を開けられる壁)の無編集状態も控えておく。Reset の復元先。
        m_baselineEditablePieces = m_owner.CaptureEditablePieces();
    }
    m_baselineCaptured = true;

    // 全 Plain ピースに id が付いた後で、サイドカー(グループ / カスタム名)を 1 回だけ読む。
    if (!m_hierarchyLoaded) {
        m_hierarchyLoaded = true;
        LoadStageHierarchyFile();
    }
}

void StageEditorController::EnsurePieceAutoName(int id, BuildingType type, bool editable, bool isMarkerPiece)
{
    if (id == 0 || isMarkerPiece) {
        return;   // マーカーは MarkerName をそのまま使う
    }
    if (m_pieceAutoNames.find(id) != m_pieceAutoNames.end()) {
        return;   // 一度確定した番号は動かさない
    }
    const char* base = nullptr;
    switch (type) {
    case BuildingType::Wall:   base = editable ? U8(u8"編集壁")   : U8(u8"壁");   break;
    case BuildingType::Floor:  base = editable ? U8(u8"編集床")   : U8(u8"床");   break;
    case BuildingType::Stairs: base = editable ? U8(u8"編集階段") : U8(u8"階段"); break;
    default:                   base = U8(u8"ピース"); break;
    }
    const int key = static_cast<int>(type) * 2 + (editable ? 1 : 0);
    const int n = ++m_autoNameCounters[key];
    m_pieceAutoNames[id] = std::string(base) + " " + std::to_string(n);
}

std::string StageEditorController::PieceDisplayName(int id) const
{
    const auto cit = m_pieceNames.find(id);
    if (cit != m_pieceNames.end() && !cit->second.empty()) {
        return cit->second;
    }
    const auto mit = m_pieceMarkers.find(id);
    if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
        return MarkerName(mit->second);
    }
    const auto ait = m_pieceAutoNames.find(id);
    if (ait != m_pieceAutoNames.end()) {
        return ait->second;
    }
    return "Piece " + std::to_string(id);
}

int StageEditorController::PieceId(BuildingPieceComponent* piece) const
{
    const auto it = m_pieceIds.find(piece);
    return (it == m_pieceIds.end()) ? 0 : it->second;
}

BuildingPieceComponent* StageEditorController::PieceById(int id) const
{
    if (id == 0) {
        return nullptr;
    }
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && PieceId(const_cast<BuildingPieceComponent*>(r.component)) == id) {
            return r.component;
        }
    }
    return nullptr;
}

// =============================================================
//  グループ(空の親オブジェクト)
// =============================================================
StageEditorController::SceneGroup* StageEditorController::FindGroup(int groupId)
{
    for (SceneGroup& g : m_groups) {
        if (g.id == groupId) return &g;
    }
    return nullptr;
}
const StageEditorController::SceneGroup* StageEditorController::FindGroup(int groupId) const
{
    for (const SceneGroup& g : m_groups) {
        if (g.id == groupId) return &g;
    }
    return nullptr;
}

int StageEditorController::GroupIdOfPiece(int pieceId) const
{
    if (pieceId == 0) return 0;
    for (const SceneGroup& g : m_groups) {
        for (int c : g.childIds) {
            if (c == pieceId) return g.id;
        }
    }
    return 0;
}

bool StageEditorController::IsMarked(int pieceId) const
{
    return std::find(m_markedIds.begin(), m_markedIds.end(), pieceId) != m_markedIds.end();
}
void StageEditorController::ToggleMark(int pieceId)
{
    if (pieceId == 0) return;
    const auto it = std::find(m_markedIds.begin(), m_markedIds.end(), pieceId);
    if (it == m_markedIds.end()) m_markedIds.push_back(pieceId);
    else m_markedIds.erase(it);
}
void StageEditorController::ClearMarks()
{
    m_markedIds.clear();
}

void StageEditorController::RecomputeGroupPivot(SceneGroup& g)
{
    Vector3 sum(0.0f, 0.0f, 0.0f);
    int n = 0;
    for (int cid : g.childIds) {
        if (BuildingPieceComponent* c = PieceById(cid)) {
            sum += c->GetPlacement().position;
            ++n;
        }
    }
    if (n == 0) return;
    const Vector3 avg = sum * (1.0f / static_cast<float>(n));
    const float gs = std::max(1.0f, m_owner.m_buildGridSpacing);
    // ピボットをグリッド線へ吸着(90 度回転で子がグリッドから外れないように)。
    g.pivot = Vector3(std::round(avg.x / gs) * gs, avg.y, std::round(avg.z / gs) * gs);
}

void StageEditorController::GroupMarkedPieces()
{
    // 印の付いた Plain ピースだけを対象にする(マーカー / 編集ピースは除外)。
    std::vector<int> targets;
    for (int id : m_markedIds) {
        BuildingPieceComponent* c = PieceById(id);
        if (!c || c->GetPlacement().isEditable) continue;
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) continue;
        targets.push_back(id);
    }
    if (targets.empty()) { ClearMarks(); return; }

    PushUndo();
    m_hierarchyDirty = true;
    // 既存グループから外す。
    for (int id : targets) {
        for (SceneGroup& gg : m_groups) {
            gg.childIds.erase(std::remove(gg.childIds.begin(), gg.childIds.end(), id), gg.childIds.end());
        }
    }
    SceneGroup g;
    g.id = m_nextPieceId++;
    g.childIds = targets;
    RecomputeGroupPivot(g);
    m_pieceAutoNames[g.id] = std::string(U8(u8"グループ")) + " " + std::to_string(++m_groupNameCounter);
    const int newId = g.id;
    m_groups.push_back(std::move(g));
    // 子が居なくなったグループを掃除。
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());

    m_selected = nullptr;
    m_playerSelected = false;
    m_stageManagerSelected = false;
    m_selectedGroupId = newId;
    m_hierarchyScrollToSelection = true;
    ClearMarks();
    AddLog(std::string("[StageEditer] ") + PieceDisplayName(newId) + U8(u8" を作成(子 ")
        + std::to_string(static_cast<int>(targets.size())) + U8(u8" 個)。"));
}

void StageEditorController::UngroupGroup(int groupId)
{
    if (!FindGroup(groupId)) return;
    PushUndo();
    m_hierarchyDirty = true;
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [groupId](const SceneGroup& x) { return x.id == groupId; }), m_groups.end());
    if (m_selectedGroupId == groupId) m_selectedGroupId = 0;
    AddLog(U8(u8"[StageEditer] グループを解除しました(子ピースは残ります)。"));
}

void StageEditorController::RemovePieceFromGroup(int pieceId)
{
    if (GroupIdOfPiece(pieceId) == 0) return;
    PushUndo();
    m_hierarchyDirty = true;
    for (SceneGroup& g : m_groups) {
        g.childIds.erase(std::remove(g.childIds.begin(), g.childIds.end(), pieceId), g.childIds.end());
    }
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
    if (m_selectedGroupId != 0 && !FindGroup(m_selectedGroupId)) m_selectedGroupId = 0;
}

void StageEditorController::MoveGroupBy(SceneGroup& g, const Vector3& delta)
{
    m_hierarchyDirty = true;   // ピボットが動く = サイドカーの GROUP 行が変わる
    g.pivot += delta;
    for (int cid : g.childIds) {
        if (BuildingPieceComponent* c = PieceById(cid)) {
            BuildingPiecePlacement p = c->GetPlacement();
            p.position += delta;
            m_owner.m_buildingManager.UpdatePiecePlacement(c, p);
            MarkChanged(c, "Group Move", "");
        }
    }
}

void StageEditorController::RotateGroupQuarters(SceneGroup& g, int deltaQuarters)
{
    const int d = ((deltaQuarters % 4) + 4) % 4;
    if (d == 0) return;
    m_hierarchyDirty = true;
    g.yawQuarterTurns = (g.yawQuarterTurns + d) % 4;
    for (int cid : g.childIds) {
        BuildingPieceComponent* c = PieceById(cid);
        if (!c) continue;
        BuildingPiecePlacement p = c->GetPlacement();
        Vector3 rel = p.position - g.pivot;
        for (int i = 0; i < d; ++i) {
            // yaw+1 の世界回転(LocalAxisWorld と同じ向き): (x,z) -> (-z, x)
            rel = Vector3(-rel.z, rel.y, rel.x);
        }
        p.position = g.pivot + rel;
        p.yawQuarterTurns = (((p.yawQuarterTurns + d) % 4) + 4) % 4;
        // 壁/床/階段それぞれの正しいスロットへハード吸着する。
        ApplyPlacement(c, p, "Group Rotate", true, false);
    }
}

void StageEditorController::PruneDeadGroupRefs()
{
    std::unordered_set<int> liveIds;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component) liveIds.insert(PieceId(r.component));
    }
    for (SceneGroup& g : m_groups) {
        g.childIds.erase(std::remove_if(g.childIds.begin(), g.childIds.end(),
            [&](int id) { return liveIds.find(id) == liveIds.end(); }), g.childIds.end());
    }
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
    m_markedIds.erase(std::remove_if(m_markedIds.begin(), m_markedIds.end(),
        [&](int id) { return liveIds.find(id) == liveIds.end(); }), m_markedIds.end());
    if (m_selectedGroupId != 0 && !FindGroup(m_selectedGroupId)) m_selectedGroupId = 0;
}

void StageEditorController::LoadStageHierarchyFile(const std::string& path)
{
    const std::string fileName = path.empty() ? m_owner.GetActiveStageHierarchyFileName() : path;
    std::ifstream file(fileName);
    if (!file) {
        return;   // サイドカーが無いステージ = グループ無しで開始
    }

    // row index -> pieceId(Plain ピースを GetPieces() 順に)。
    std::vector<int> rowToId;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && !r.placement.isEditable) {
            rowToId.push_back(PieceId(r.component));
        }
    }
    auto idOfRow = [&](int row) -> int {
        return (row >= 0 && row < static_cast<int>(rowToId.size())) ? rowToId[row] : 0;
    };

    m_groups.clear();
    std::vector<int> groupIndexToId;   // ファイル内 GROUP 出現順 -> 生成した group.id

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;
        if (tag == "NAME") {
            int row = -1;
            ss >> row;
            std::string name;
            std::getline(ss, name);
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            const int id = idOfRow(row);
            if (id != 0 && !name.empty()) m_pieceNames[id] = name;
        }
        else if (tag == "GROUP") {
            SceneGroup g;
            int n = 0;
            ss >> g.pivot.x >> g.pivot.y >> g.pivot.z >> g.yawQuarterTurns >> n;
            for (int i = 0; i < n; ++i) {
                int row = -1;
                if (!(ss >> row)) break;
                const int id = idOfRow(row);
                if (id != 0) g.childIds.push_back(id);
            }
            if (g.childIds.empty()) continue;
            g.id = m_nextPieceId++;
            g.yawQuarterTurns = ((g.yawQuarterTurns % 4) + 4) % 4;
            m_pieceAutoNames[g.id] = std::string(U8(u8"グループ")) + " " + std::to_string(++m_groupNameCounter);
            groupIndexToId.push_back(g.id);
            m_groups.push_back(std::move(g));
        }
        else if (tag == "GNAME") {
            int gi = -1;
            ss >> gi;
            std::string name;
            std::getline(ss, name);
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            if (gi >= 0 && gi < static_cast<int>(groupIndexToId.size()) && !name.empty()) {
                m_pieceNames[groupIndexToId[gi]] = name;
            }
        }
    }
    if (!m_groups.empty()) {
        AddLog(std::string("[StageEditer] StageHierarchy.txt: ")
            + std::to_string(m_groups.size()) + U8(u8" グループを復元。"));
    }
}

void StageEditorController::WriteStageHierarchyFile(const std::vector<int>& rowToId, const std::string& path) const
{
    const std::string fileName = path.empty() ? m_owner.GetActiveStageHierarchyFileName() : path;

    // id -> row index。
    std::unordered_map<int, int> idToRow;
    for (int i = 0; i < static_cast<int>(rowToId.size()); ++i) {
        idToRow[rowToId[i]] = i;
    }

    // 書くものが無ければファイルを消す(綺麗に保つ)。
    bool anyCustomName = false;
    for (const auto& kv : m_pieceNames) {
        if (idToRow.count(kv.first) && !kv.second.empty()) { anyCustomName = true; break; }
    }
    // グループのカスタム名も見る。
    for (const SceneGroup& g : m_groups) {
        if (m_pieceNames.count(g.id)) { anyCustomName = true; break; }
    }
    if (m_groups.empty() && !anyCustomName) {
        std::error_code ec;
        std::filesystem::remove(fileName, ec);
        return;
    }

    std::ofstream file(fileName);
    if (!file) return;
    file << "VERSION 1\n";

    // ピースのカスタム名。
    for (const auto& kv : m_pieceNames) {
        const auto it = idToRow.find(kv.first);
        if (it == idToRow.end() || kv.second.empty()) continue;
        file << "NAME " << it->second << ' ' << kv.second << '\n';
    }

    // グループ(pivot / yaw / 子 row index)。子は idToRow に残っているものだけ。
    int gi = 0;
    for (const SceneGroup& g : m_groups) {
        std::vector<int> rows;
        for (int cid : g.childIds) {
            const auto it = idToRow.find(cid);
            if (it != idToRow.end()) rows.push_back(it->second);
        }
        if (rows.empty()) continue;
        file << "GROUP " << g.pivot.x << ' ' << g.pivot.y << ' ' << g.pivot.z << ' '
            << g.yawQuarterTurns << ' ' << rows.size();
        for (int r : rows) file << ' ' << r;
        file << '\n';
        const auto nit = m_pieceNames.find(g.id);
        if (nit != m_pieceNames.end() && !nit->second.empty()) {
            file << "GNAME " << gi << ' ' << nit->second << '\n';
        }
        ++gi;
    }
}

void StageEditorController::MarkChanged(BuildingPieceComponent* piece, const char* source, const std::string& reason)
{
    const int id = PieceId(piece);
    if (id == 0) {
        return;
    }
    auto& meta = m_changeMeta[id];
    meta.first = source ? source : "";
    if (!reason.empty()) {
        meta.second = reason;
    }
}

bool StageEditorController::PlacementDiffers(
    const BuildingPiecePlacement& a, const BuildingPiecePlacement& b,
    bool& pos, bool& yaw, bool& size)
{
    pos = (std::abs(a.position.x - b.position.x) > kPositionEpsilon)
       || (std::abs(a.position.y - b.position.y) > kPositionEpsilon)
       || (std::abs(a.position.z - b.position.z) > kPositionEpsilon);
    yaw = (a.yawQuarterTurns != b.yawQuarterTurns);
    size = (std::abs(a.size.x - b.size.x) > kPositionEpsilon)
        || (std::abs(a.size.y - b.size.y) > kPositionEpsilon)
        || (std::abs(a.size.z - b.size.z) > kPositionEpsilon);
    return pos || yaw || size;
}

void StageEditorController::BuildApplyRows()
{
    m_applyRows.clear();

    // 現存ピース: Modified / Added
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // Play 中にプレイヤーが置いたピース(階段・床など)はステージの形ではないので保存しない。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const int id = PieceId(r.component);
        if (id == 0) {
            continue;
        }
        const auto baseIt = m_baseline.find(id);
        ApplyRow row;
        row.id = id;
        row.source = m_changeMeta.count(id) ? m_changeMeta[id].first : "";
        row.reason = m_changeMeta.count(id) ? m_changeMeta[id].second : "";

        if (baseIt == m_baseline.end()) {
            row.type = ChangeType::Added;
            row.after = r.placement;
            row.label = std::string("[Added] ") + TypeName(r.placement.type) + "_" + std::to_string(id);
            m_applyRows.push_back(row);
        }
        else {
            bool pos = false, yaw = false, size = false;
            if (PlacementDiffers(r.placement, baseIt->second, pos, yaw, size)) {
                row.type = ChangeType::Modified;
                row.before = baseIt->second;
                row.after = r.placement;
                row.posChanged = pos;
                row.yawChanged = yaw;
                row.sizeChanged = size;
                row.label = std::string("[Modified] ") + TypeName(r.placement.type) + "_" + std::to_string(id);
                m_applyRows.push_back(row);
            }
        }
    }

    // 削除済み: Deleted
    for (const auto& del : m_deletedPieces) {
        ApplyRow row;
        row.id = del.first;
        row.type = ChangeType::Deleted;
        row.before = m_baseline.count(del.first) ? m_baseline.at(del.first) : del.second;
        row.source = m_changeMeta.count(del.first) ? m_changeMeta[del.first].first : "Delete";
        row.label = std::string("[Deleted] ") + TypeName(row.before.type) + "_" + std::to_string(del.first);
        m_applyRows.push_back(row);
    }
}

void StageEditorController::ConfirmApply()
{
    // baseline を基点に、チェック済みの変更だけ反映した出力リストを組む。
    std::unordered_map<int, BuildingPiecePlacement> output = m_baseline;

    for (const ApplyRow& row : m_applyRows) {
        if (!row.checked) {
            continue;
        }
        switch (row.type) {
        case ChangeType::Modified: output[row.id] = row.after; break;
        case ChangeType::Added:    output[row.id] = row.after; break;
        case ChangeType::Deleted:  output.erase(row.id); break;
        }
    }

    // id 昇順(= ロード時のファイル行順)で書き出し、無関係な行の並び替え差分を出さない。
    std::vector<int> ids;
    ids.reserve(output.size());
    const bool usesObjects = m_owner.UsesStageObjects();
    for (const auto& kv : output) {
        // objects ファイルを使うステージでは、PlayerSpawn / Goal マーカーは SPAWN / GOAL として
        // objects 側へ書く(StageLayout に書くと、読み直した時にただの小さな床になってしまう)。
        if (usesObjects) {
            const auto mit = m_pieceMarkers.find(kv.first);
            if (mit != m_pieceMarkers.end()
                && (mit->second == MarkerKind::PlayerSpawn || mit->second == MarkerKind::Goal)) {
                continue;
            }
        }
        ids.push_back(kv.first);
    }
    std::sort(ids.begin(), ids.end());

    std::vector<BuildingPiecePlacement> list;
    list.reserve(ids.size());
    for (int id : ids) {
        list.push_back(output[id]);
    }
    // 編集できるピース(新チュートリアル)。Plain の行の後ろに付けるので、hierarchy の行番号はずれない。
    if (m_owner.PersistsEditablePieces() && m_applyIncludeEditable) {
        AppendEditablePiecesForApply(list);
    }

    const bool ok = m_owner.WriteStageLayoutPlacements(list);
    if (ok && usesObjects && m_applyIncludeObjects) {
        WriteObjectsForApply();
    }
    if (!ok) {
        AddLog("[StageEditer] Apply failed: StageLayout.txt was not written.");
        return;
    }

    // StageLayout と同じ行順(ids 昇順 = list の並び)で、サイドカーへグループ / カスタム名を書く。
    WriteStageHierarchyFile(ids);
    if (m_hierarchyDirty) {
        AddLog(m_groups.empty()
            ? U8(u8"[StageEditer] グループ / 名前を StageLayout.hierarchy.txt へ反映(グループ無し = ファイル削除)。")
            : U8(u8"[StageEditer] グループ / 名前を StageLayout.hierarchy.txt へ反映しました。"));
        m_hierarchyDirty = false;
    }

    // baseline を更新し、チェック済み変更を「適用済み」にする。
    int applied = 0;
    for (const ApplyRow& row : m_applyRows) {
        if (!row.checked) {
            continue;
        }
        ++applied;
        switch (row.type) {
        case ChangeType::Modified:
        case ChangeType::Added:
            m_baseline[row.id] = row.after;
            m_changeMeta.erase(row.id);
            break;
        case ChangeType::Deleted:
            m_baseline.erase(row.id);
            m_changeMeta.erase(row.id);
            m_deletedPieces.erase(
                std::remove_if(m_deletedPieces.begin(), m_deletedPieces.end(),
                    [&](const std::pair<int, BuildingPiecePlacement>& d) { return d.first == row.id; }),
                m_deletedPieces.end());
            break;
        }
    }

    AddLog("[StageEditer] Apply To Stage completed. Applied " + std::to_string(applied)
        + " / " + std::to_string(static_cast<int>(m_applyRows.size())) + " change(s).");
}

// シーン開始時点(ロード直後 = m_baseline)の配置へ全ピースを戻す。未 Apply の編集を破棄。
void StageEditorController::ResetToBaseline()
{
    m_selected = nullptr;
    m_gizmoDrag.active = false;
    m_bodyDragging = false;

    // 編集壁(F で穴を開けられる壁)を無編集状態へ戻す。Play 中に建てた壁も消える。
    m_owner.RestoreEditablePiecesTo(m_baselineEditablePieces);

    // ステージオブジェクトもファイルの内容(最後に読んだ / Apply した値)へ戻す。
    ClearObjectSelection();
    if (m_objectsBaselineCaptured && m_owner.m_stageObjects != m_objectsBaseline) {
        m_owner.m_stageObjects = m_objectsBaseline;
        m_owner.RebuildStageObjectRuntime();
    }

    // 現存ピース: baseline にあれば placement を戻す / なければ(追加ピース)削除。
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto it = m_baseline.find(id);
        if (it == m_baseline.end()) {
            toRemove.push_back(r.component);
        }
        else {
            m_owner.m_buildingManager.UpdatePiecePlacement(r.component, it->second);
        }
    }
    for (BuildingPieceComponent* c : toRemove) {
        m_pieceIds.erase(c);
        m_owner.RemoveStagePiece(c);
    }

    // 削除済みピースを baseline placement で復元(元の編集 ID を維持)。
    int restored = 0;
    for (const auto& del : m_deletedPieces) {
        const BuildingPiecePlacement p =
            m_baseline.count(del.first) ? m_baseline.at(del.first) : del.second;
        if (BuildingPieceComponent* c = m_owner.CreateStagePiece(p)) {
            m_pieceIds[c] = del.first;
            ++restored;
        }
    }
    const int removed = static_cast<int>(toRemove.size());
    m_deletedPieces.clear();
    m_changeMeta.clear();

    AddLog("[StageEditer] Reset: restored to scene-start layout (discarded unsaved edits; "
        + std::to_string(removed) + " added removed, " + std::to_string(restored) + " deleted restored).");
}

// =============================================================
//  SceneView ギズモ
// =============================================================
void StageEditorController::DrawAndHandleGizmo(
    const Matrix4x4& view, const Matrix4x4& projection,
    const ImVec2& imageMin, float imageW, float imageH,
    float localMouseX, float localMouseY, bool panelHovered)
{
    // グループ選択中はギズモ対象 = そのピボット(合成 placement)。個別ピース選択時は従来通り。
    SceneGroup* group = (m_selectedGroupId != 0) ? FindGroup(m_selectedGroupId) : nullptr;
    if ((!m_selected && !group) || m_handToolActive) {
        m_gizmoHoverHandle = -1;
        return;
    }
    const bool groupMode = (group != nullptr);
    BuildingPiecePlacement placement;
    if (groupMode) {
        placement.type = BuildingType::Floor;
        placement.position = group->pivot;
        placement.yawQuarterTurns = group->yawQuarterTurns;
        const float gs = std::max(40.0f, m_owner.m_buildGridSpacing * 0.5f);
        placement.size = Vector3(gs, gs, gs);
    }
    else {
        placement = m_selected->GetPlacement();
    }
    const Vector3 c = placement.position;

    // --- スクリーン一定サイズ: ギズモ中心のカメラ距離から world/pixel を出す ---
    const float ccp = std::cos(m_camera.pitch);
    const Vector3 camDir(
        ccp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), ccp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + camDir * m_camera.distance;
    const float eyeDist = std::max(1.0f, (eye - c).Length());
    const float worldPerPixel = 2.0f * eyeDist * std::tan(kSceneFovYRadians * 0.5f) / std::max(1.0f, imageH);
    const float handleLen = std::max(1.0f, worldPerPixel * kGizmoScreenPixels);

    ImVec2 centerPx;
    if (!WorldToPanel(c, view, projection, imageW, imageH, imageMin, centerPx)) {
        m_gizmoHoverHandle = -1;
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mousePx(imageMin.x + localMouseX, imageMin.y + localMouseY);

    const ImU32 axisCol[3]    = { IM_COL32(230, 70, 70, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 240, 255) };
    const ImU32 axisDimCol[3] = { IM_COL32(140, 60, 60, 150), IM_COL32(60, 130, 60, 150), IM_COL32(60, 95, 140, 150) };
    const ImU32 kHiCol = IM_COL32(255, 220, 60, 255);

    // グループは拡縮しない。Scale モードが選ばれていても Move 扱いにする。
    const bool isScale = (m_gizmoMode == GizmoMode::Scale) && !groupMode;
    const bool isRotate = (m_gizmoMode == GizmoMode::Rotate);
    const bool isMove = !isScale && !isRotate;

    // --- 各軸方向(Scale はローカル軸、他はワールド軸) ---
    Vector3 axisDir[3];
    for (int a = 0; a < 3; ++a) {
        axisDir[a] = isScale
            ? LocalAxisWorld(a, placement.yawQuarterTurns)
            : Vector3(a == 0 ? 1.0f : 0.0f, a == 1 ? 1.0f : 0.0f, a == 2 ? 1.0f : 0.0f);
    }
    ImVec2 tipPx[3];
    bool tipOk[3] = { false, false, false };
    for (int a = 0; a < 3; ++a) {
        tipOk[a] = WorldToPanel(c + axisDir[a] * handleLen, view, projection, imageW, imageH, imageMin, tipPx[a]);
    }

    // --- プレーンハンドル(Move のみ): k=0:XY 1:XZ 2:YZ ---
    static const int planeAxes[3][2] = { {0, 1}, {0, 2}, {1, 2} };
    ImVec2 planeQuad[3][4];
    bool planeOk[3] = { false, false, false };
    // プレーン k の垂直軸(色付けに使う): XY->Z, XZ->Y, YZ->X
    static const int planePerpAxis[3] = { 2, 1, 0 };
    if (isMove) {
        const float pIn = 0.20f, pOut = 0.44f;
        for (int k = 0; k < 3; ++k) {
            const Vector3& A = axisDir[planeAxes[k][0]];
            const Vector3& B = axisDir[planeAxes[k][1]];
            const Vector3 corner[4] = {
                c + (A * pIn + B * pIn) * handleLen,
                c + (A * pOut + B * pIn) * handleLen,
                c + (A * pOut + B * pOut) * handleLen,
                c + (A * pIn + B * pOut) * handleLen,
            };
            bool ok = true;
            for (int i = 0; i < 4; ++i) {
                ok = ok && WorldToPanel(corner[i], view, projection, imageW, imageH, imageMin, planeQuad[k][i]);
            }
            planeOk[k] = ok;
        }
    }

    // --- 回転リング(3 軸)の画面投影点。Y リングのみ操作可、X/Z は見た目のみ ---
    constexpr int kRingSeg = 48;
    ImVec2 ringPx[3][kRingSeg];
    bool ringOk[3] = { false, false, false };
    if (isRotate) {
        // ring 0=X(YZ平面) 1=Y(XZ平面) 2=Z(XY平面)
        static const Vector3 ringA[3] = { {0,1,0}, {1,0,0}, {1,0,0} };
        static const Vector3 ringB[3] = { {0,0,1}, {0,0,1}, {0,1,0} };
        const float rr = handleLen * 0.5f;
        for (int r = 0; r < 3; ++r) {
            bool ok = true;
            for (int i = 0; i < kRingSeg; ++i) {
                const float t = (static_cast<float>(i) / kRingSeg) * 6.2831853f;
                const Vector3 wp = c + (ringA[r] * std::cos(t) + ringB[r] * std::sin(t)) * rr;
                ok = ok && WorldToPanel(wp, view, projection, imageW, imageH, imageMin, ringPx[r][i]);
            }
            ringOk[r] = ok;
        }
    }

    // --- ホバー判定(ドラッグ中でなければ) ---
    int hover = -1;
    if (!m_gizmoDrag.active && panelHovered && !io.KeyAlt) {
        if (isRotate) {
            if (ringOk[1]) {
                float best = kHandlePickPixels;
                for (int i = 0; i < kRingSeg; ++i) {
                    const float dd = PointSegmentDistance(mousePx, ringPx[1][i], ringPx[1][(i + 1) % kRingSeg]);
                    if (dd < best) { best = dd; hover = 0; }
                }
            }
        }
        else {
            if (isMove) {
                for (int k = 0; k < 3 && hover < 0; ++k) {
                    if (planeOk[k] && PointInQuad(mousePx, planeQuad[k])) {
                        hover = 3 + k;
                    }
                }
            }
            // 中心ハンドル: Move=スクリーン移動(6) / Scale=均一(7)
            if (hover < 0
                && std::abs(mousePx.x - centerPx.x) < kScreenHandlePixels
                && std::abs(mousePx.y - centerPx.y) < kScreenHandlePixels) {
                hover = isScale ? 7 : (isMove ? 6 : -1);
            }
            if (hover < 0) {
                float best = kHandlePickPixels;
                for (int a = 0; a < 3; ++a) {
                    if (!tipOk[a]) {
                        continue;
                    }
                    const float dd = PointSegmentDistance(mousePx, centerPx, tipPx[a]);
                    if (dd < best) {
                        best = dd;
                        hover = a;
                    }
                }
            }
        }
    }
    m_gizmoHoverHandle = hover;
    const int lit = m_gizmoDrag.active ? m_gizmoDrag.axis : hover;

    // ============ 描画 ============
    if (isRotate) {
        // 外側スクリーンリング(カメラ前方軸)
        dl->AddCircle(centerPx, handleLen * 0.62f, IM_COL32(210, 210, 210, 150), 64, 1.5f);
        // X(赤) / Z(青) は見た目のみ、Y(緑) が操作対象
        static const ImU32 ringDim[3] = {
            IM_COL32(230, 70, 70, 90), IM_COL32(90, 220, 90, 90), IM_COL32(90, 150, 240, 90) };
        for (int r = 0; r < 3; ++r) {
            if (!ringOk[r]) {
                continue;
            }
            const bool interactive = (r == 1);
            const bool on = interactive && (lit == 0);
            const ImU32 col = on ? kHiCol : interactive ? axisCol[r] : ringDim[r];
            dl->AddPolyline(ringPx[r], kRingSeg, col, ImDrawFlags_Closed, on ? 3.0f : (interactive ? 2.2f : 1.6f));
        }
    }
    else {
        // Move / Scale: プレーンハンドル(Move のみ)
        if (isMove) {
            for (int k = 0; k < 3; ++k) {
                if (!planeOk[k]) {
                    continue;
                }
                const bool on = (lit == 3 + k);
                const ImU32 edge = on ? kHiCol : axisCol[planePerpAxis[k]];
                dl->AddConvexPolyFilled(planeQuad[k], 4, on ? IM_COL32(255, 220, 60, 90) : IM_COL32(150, 150, 160, 55));
                dl->AddPolyline(planeQuad[k], 4, edge, ImDrawFlags_Closed, on ? 2.0f : 1.5f);
            }
        }
        // 軸(Move=矢印 / Scale=キューブ)
        for (int a = 0; a < 3; ++a) {
            if (!tipOk[a]) {
                continue;
            }
            const bool on = (lit == a);
            const ImU32 col = on ? kHiCol : (m_gizmoDrag.active ? axisDimCol[a] : axisCol[a]);
            float dvx = tipPx[a].x - centerPx.x, dvy = tipPx[a].y - centerPx.y;
            const float dlen = std::max(1.0f, std::sqrt(dvx * dvx + dvy * dvy));
            dvx /= dlen; dvy /= dlen;
            if (isScale) {
                const float s = on ? 6.0f : 5.0f;
                dl->AddLine(centerPx, tipPx[a], col, on ? 3.5f : 2.5f);
                dl->AddRectFilled(ImVec2(tipPx[a].x - s, tipPx[a].y - s), ImVec2(tipPx[a].x + s, tipPx[a].y + s), col);
                dl->AddRect(ImVec2(tipPx[a].x - s, tipPx[a].y - s), ImVec2(tipPx[a].x + s, tipPx[a].y + s), IM_COL32(255, 255, 255, 90));
            }
            else {
                const float ah = on ? 13.0f : 11.0f;
                const float aw = on ? 5.5f : 4.5f;
                const ImVec2 base(tipPx[a].x - dvx * ah, tipPx[a].y - dvy * ah);
                dl->AddLine(centerPx, base, col, on ? 3.5f : 2.5f);
                dl->AddTriangleFilled(
                    tipPx[a],
                    ImVec2(base.x - dvy * aw, base.y + dvx * aw),
                    ImVec2(base.x + dvy * aw, base.y - dvx * aw),
                    col);
            }
        }
        // 中心ハンドル
        if (isMove) {
            const bool on = (lit == 6);
            const float s = kScreenHandlePixels;
            dl->AddRect(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s),
                on ? kHiCol : IM_COL32(225, 225, 225, 220), 0.0f, 0, on ? 2.0f : 1.5f);
        }
        else if (isScale) {
            const bool on = (lit == 7);
            const float s = kScreenHandlePixels + 1.0f;
            dl->AddRectFilled(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s),
                on ? kHiCol : IM_COL32(220, 220, 220, 220));
            dl->AddRect(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s), IM_COL32(255, 255, 255, 110));
        }
    }
    dl->AddCircleFilled(centerPx, 3.0f, IM_COL32(255, 255, 255, 255));

    // 移動 / 回転の反映先を groupMode で振り分ける小ヘルパ。
    auto applyMoveTo = [&](const Vector3& newPos) {
        if (groupMode) {
            MoveGroupBy(*group, newPos - group->pivot);
        }
        else {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.position = newPos;
            ApplyPlacement(m_selected, p, "Move Gizmo", true, false);
        }
    };
    auto currentYaw = [&]() -> int {
        return groupMode ? group->yawQuarterTurns
                         : ((((m_selected->GetPlacement().yawQuarterTurns) % 4) + 4) % 4);
    };
    auto applyRotateDelta = [&](int deltaQuarters) {
        const int d = ((deltaQuarters % 4) + 4) % 4;
        if (d == 0) return;
        if (groupMode) RotateGroupQuarters(*group, d);
        else RotateSelected(d);
    };

    // --- 入力: ドラッグ更新 ---
    if (m_gizmoDrag.active) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (groupMode) {
                if (isRotate) {
                    applyRotateDelta(m_gizmoDrag.startYaw - group->yawQuarterTurns);
                }
                else {
                    MoveGroupBy(*group, m_gizmoDrag.startPlacement.position - group->pivot);
                }
            }
            else {
                m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, m_gizmoDrag.startPlacement);
            }
            m_gizmoDrag.active = false;
        }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_gizmoDrag.active = false;
        }
        else {
            const int h = m_gizmoDrag.axis;
            const float dxTotal = mousePx.x - m_gizmoDrag.startMouseX;
            const float dyTotal = mousePx.y - m_gizmoDrag.startMouseY;

            if (isRotate) {
                // リング上のマウス角を累積(±pi をまたいでも連続)。
                //  一定角(kRotateStepAngle)なぞるごとに 1 クォーターターン回す。
                //  90° 相当だとドラッグ量が多すぎるという指摘を受け、40° に短縮
                //  (= 最初の 1 回転は約 20° の掃引で発生。以降 40° ごと)。
                //  カーソルがギズモ中心に近いと atan2 が不安定で yaw がバタつくため、
                //  中心付近の一定半径内(kMinRotateRadiusPx)は追従を止め、抜けた
                //  瞬間に基準角を取り直す。1 更新あたりの角変化も 1 ステップ分に制限。
                constexpr float kRotateStepAngle = 0.69813170f;   // 40 度
                const float rdx = mousePx.x - centerPx.x;
                const float rdy = mousePx.y - centerPx.y;
                const float rDist = std::sqrt(rdx * rdx + rdy * rdy);
                constexpr float kMinRotateRadiusPx = 30.0f;
                if (rDist < kMinRotateRadiusPx) {
                    m_gizmoDrag.rotateEngaged = false;   // デッドゾーン: 追従停止
                }
                else {
                    const float ang = std::atan2(rdy, rdx);
                    if (m_gizmoDrag.rotateEngaged) {
                        float da = ang - m_gizmoDrag.prevAngle;
                        while (da > 3.14159265f) da -= 6.2831853f;
                        while (da < -3.14159265f) da += 6.2831853f;
                        da = std::clamp(da, -kRotateStepAngle, kRotateStepAngle);
                        m_gizmoDrag.accumAngle += da;
                    }
                    m_gizmoDrag.prevAngle = ang;
                    m_gizmoDrag.rotateEngaged = true;

                    const int steps = static_cast<int>(std::round(m_gizmoDrag.accumAngle / kRotateStepAngle));
                    const int wantYaw = (((m_gizmoDrag.startYaw + steps) % 4) + 4) % 4;
                    if (currentYaw() != wantYaw) {
                        // 開始 yaw を基点に絶対で設定(RotateSelected の相対でも可だが明示)。
                        applyRotateDelta(wantYaw - currentYaw());
                    }
                }
            }
            else if (isMove && h >= 3 && h <= 6) {
                Vector3 normal;
                if (h == 6) {
                    normal = camDir;
                }
                else {
                    normal = axisDir[planeAxes[h - 3][0]].Cross(axisDir[planeAxes[h - 3][1]]);
                }
                normal.Normalize();
                Vector3 hitNow;
                if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection,
                        m_gizmoDrag.startPlacement.position, normal, hitNow)) {
                    applyMoveTo(m_gizmoDrag.startPlacement.position + (hitNow - m_gizmoDrag.startHit));
                }
            }
            else if (isScale && h == 7) {
                // 均一スケール: 右/上ドラッグで拡大。
                const float drag = dxTotal - dyTotal;
                const float factor = std::max(0.05f, 1.0f + drag / std::max(40.0f, handleLen));
                BuildingPiecePlacement p = m_gizmoDrag.startPlacement;
                p.size.x = std::max(4.0f, m_gizmoDrag.startPlacement.size.x * factor);
                p.size.y = std::max(4.0f, m_gizmoDrag.startPlacement.size.y * factor);
                p.size.z = std::max(4.0f, m_gizmoDrag.startPlacement.size.z * factor);
                m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
                MarkChanged(m_selected, "Scale Gizmo", "uniform");
            }
            else if (h >= 0 && h < 3) {
                const Vector3 dragAxis = isScale
                    ? LocalAxisWorld(h, m_gizmoDrag.startPlacement.yawQuarterTurns)
                    : Vector3(h == 0 ? 1.0f : 0.0f, h == 1 ? 1.0f : 0.0f, h == 2 ? 1.0f : 0.0f);
                ImVec2 cPx, ePx;
                const bool okC = WorldToPanel(m_gizmoDrag.startPlacement.position, view, projection, imageW, imageH, imageMin, cPx);
                const bool okE = WorldToPanel(m_gizmoDrag.startPlacement.position + dragAxis * handleLen, view, projection, imageW, imageH, imageMin, ePx);
                if (okC && okE) {
                    const float sx = ePx.x - cPx.x;
                    const float sy = ePx.y - cPx.y;
                    const float sLen = std::sqrt(sx * sx + sy * sy);
                    if (sLen > 8.0f) {
                        const float alongPixels = (dxTotal * (sx / sLen)) + (dyTotal * (sy / sLen));
                        const float amount = alongPixels * (handleLen / sLen);
                        BuildingPiecePlacement p = m_gizmoDrag.startPlacement;
                        if (isMove) {
                            applyMoveTo(m_gizmoDrag.startPlacement.position + dragAxis * amount);
                        }
                        else {
                            float* comp = (h == 0) ? &p.size.x : (h == 1) ? &p.size.y : &p.size.z;
                            *comp = std::max(4.0f, *comp + amount);
                            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
                            MarkChanged(m_selected, "Scale Gizmo", "");
                        }
                    }
                }
            }
        }
    }
    else if (panelHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && hover >= 0
             && GuardEditDuringPlay()) {
        PushUndo();   // F4: ドラッグ開始時に 1 回だけ(以降 ApplyPlacement は active 中 push しない)
        m_gizmoDrag.active = true;
        m_gizmoDrag.axis = hover;
        m_gizmoDrag.startMouseX = mousePx.x;
        m_gizmoDrag.startMouseY = mousePx.y;
        m_gizmoDrag.startPlacement = placement;
        m_gizmoDrag.startHit = c;
        m_gizmoDrag.startYaw = (((placement.yawQuarterTurns) % 4) + 4) % 4;
        m_gizmoDrag.prevAngle = std::atan2(mousePx.y - centerPx.y, mousePx.x - centerPx.x);
        m_gizmoDrag.accumAngle = 0.0f;
        m_gizmoDrag.rotateEngaged = false;
        if (isMove && hover >= 3 && hover <= 6) {
            Vector3 normal = (hover == 6)
                ? camDir
                : axisDir[planeAxes[hover - 3][0]].Cross(axisDir[planeAxes[hover - 3][1]]);
            normal.Normalize();
            Vector3 h0;
            if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection, c, normal, h0)) {
                m_gizmoDrag.startHit = h0;
            }
        }
    }

    // --- ドラッグ中の数値表示(ギズモ横) ---
    if (m_gizmoDrag.active) {
        const BuildingPiecePlacement p = groupMode ? placement : m_selected->GetPlacement();
        char buf[96];
        if (groupMode) {
            const Vector3 d = group->pivot - m_gizmoDrag.startPlacement.position;
            std::snprintf(buf, sizeof(buf), "group  yaw %d  d %.0f / %.0f / %.0f",
                group->yawQuarterTurns, d.x, d.y, d.z);
        }
        else if (isRotate) {
            std::snprintf(buf, sizeof(buf), "yaw %d  (%d deg)  drag %.0f",
                p.yawQuarterTurns, p.yawQuarterTurns * 90,
                m_gizmoDrag.accumAngle * 57.29578f);
        }
        else if (isScale) {
            std::snprintf(buf, sizeof(buf), "size %.0f / %.0f / %.0f", p.size.x, p.size.y, p.size.z);
        }
        else {
            const Vector3 d = p.position - m_gizmoDrag.startPlacement.position;
            std::snprintf(buf, sizeof(buf), "d %.0f / %.0f / %.0f", d.x, d.y, d.z);
        }
        const ImVec2 tp(centerPx.x + 14.0f, centerPx.y - 28.0f);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 4.0f, tp.y - 2.0f), ImVec2(tp.x + ts.x + 4.0f, tp.y + ts.y + 2.0f), IM_COL32(0, 0, 0, 190));
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);
    }
}

// =============================================================
//  復活地点のギズモ(RespawnZone 選択中のみ)
// =============================================================
// 範囲のギズモとは別に、復活地点(respawnPoint)にも常に移動ギズモを出す(9/14 依頼者と合意:
// 2つ同時に表示)。呼び出し側で範囲のギズモより先に処理し、こちらに触れている間は範囲のギズモ・
// 選択・本体ドラッグを止める。ツールバーの Move の丸めだけ効かせ、床への自動着地はしない。
void StageEditorController::DrawAndHandleRespawnPointGizmo(
    const Matrix4x4& view, const Matrix4x4& projection,
    const ImVec2& imageMin, float imageW, float imageH,
    float localMouseX, float localMouseY, bool panelHovered)
{
    m_respawnGizmoHoverHandle = -1;
    if (!m_selected || m_selectedGroupId != 0 || m_handToolActive
        || !m_selected->GetPlacement().isRespawnZone) {
        m_respawnDrag.active = false;
        return;
    }
    const Vector3 c = m_selected->GetPlacement().respawnPoint;

    // 範囲のギズモと同じく画面上で一定の大きさにする(見分けやすいよう少し小さく)。
    const float ccp = std::cos(m_camera.pitch);
    const Vector3 camDir(
        ccp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), ccp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + camDir * m_camera.distance;
    const float eyeDist = std::max(1.0f, (eye - c).Length());
    const float worldPerPixel = 2.0f * eyeDist * std::tan(kSceneFovYRadians * 0.5f) / std::max(1.0f, imageH);
    const float handleLen = std::max(1.0f, worldPerPixel * kGizmoScreenPixels * 0.75f);

    ImVec2 centerPx;
    if (!WorldToPanel(c, view, projection, imageW, imageH, imageMin, centerPx)) {
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mousePx(imageMin.x + localMouseX, imageMin.y + localMouseY);

    const Vector3 axisDir[3] = { Vector3(1.0f, 0.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f), Vector3(0.0f, 0.0f, 1.0f) };
    const ImU32 axisCol[3] = { IM_COL32(230, 70, 70, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 240, 255) };
    const ImU32 kHiCol = IM_COL32(255, 220, 60, 255);
    const ImU32 kMarkCol = IM_COL32(64, 255, 102, 255);   // 復活地点の目印(BuildingPieceComponent)と同じ緑

    ImVec2 tipPx[3];
    bool tipOk[3] = { false, false, false };
    for (int a = 0; a < 3; ++a) {
        tipOk[a] = WorldToPanel(c + axisDir[a] * handleLen, view, projection, imageW, imageH, imageMin, tipPx[a]);
    }
    // XZ 平面ハンドル(床に沿って動かす用)。
    ImVec2 quad[4];
    bool quadOk = true;
    {
        const float pIn = 0.20f, pOut = 0.44f;
        const Vector3 corner[4] = {
            c + (axisDir[0] * pIn + axisDir[2] * pIn) * handleLen,
            c + (axisDir[0] * pOut + axisDir[2] * pIn) * handleLen,
            c + (axisDir[0] * pOut + axisDir[2] * pOut) * handleLen,
            c + (axisDir[0] * pIn + axisDir[2] * pOut) * handleLen,
        };
        for (int i = 0; i < 4; ++i) {
            quadOk = quadOk && WorldToPanel(corner[i], view, projection, imageW, imageH, imageMin, quad[i]);
        }
    }

    // ホバー: 3=XZ 平面 / 4=スクリーン(中心) / 0-2=軸。範囲のギズモを掴んでいる間は反応しない。
    int hover = -1;
    if (!m_respawnDrag.active && !m_gizmoDrag.active && panelHovered && !io.KeyAlt) {
        if (quadOk && PointInQuad(mousePx, quad)) {
            hover = 3;
        }
        else if (std::abs(mousePx.x - centerPx.x) < kScreenHandlePixels
            && std::abs(mousePx.y - centerPx.y) < kScreenHandlePixels) {
            hover = 4;
        }
        else {
            float best = kHandlePickPixels;
            for (int a = 0; a < 3; ++a) {
                if (!tipOk[a]) {
                    continue;
                }
                const float dd = PointSegmentDistance(mousePx, centerPx, tipPx[a]);
                if (dd < best) {
                    best = dd;
                    hover = a;
                }
            }
        }
    }
    m_respawnGizmoHoverHandle = hover;
    const int lit = m_respawnDrag.active ? m_respawnDrag.axis : hover;

    // 描画。中心の緑の輪で「復活地点のギズモ」だと分かるようにする。
    if (quadOk) {
        const bool on = (lit == 3);
        dl->AddConvexPolyFilled(quad, 4, on ? IM_COL32(255, 220, 60, 90) : IM_COL32(64, 255, 102, 50));
        dl->AddPolyline(quad, 4, on ? kHiCol : kMarkCol, ImDrawFlags_Closed, on ? 2.0f : 1.5f);
    }
    for (int a = 0; a < 3; ++a) {
        if (!tipOk[a]) {
            continue;
        }
        const bool on = (lit == a);
        const ImU32 col = on ? kHiCol : axisCol[a];
        float dvx = tipPx[a].x - centerPx.x, dvy = tipPx[a].y - centerPx.y;
        const float dlen = std::max(1.0f, std::sqrt(dvx * dvx + dvy * dvy));
        dvx /= dlen;
        dvy /= dlen;
        const float ah = on ? 12.0f : 10.0f;
        const float aw = on ? 5.0f : 4.0f;
        const ImVec2 base(tipPx[a].x - dvx * ah, tipPx[a].y - dvy * ah);
        dl->AddLine(centerPx, base, col, on ? 3.0f : 2.0f);
        dl->AddTriangleFilled(
            tipPx[a],
            ImVec2(base.x - dvy * aw, base.y + dvx * aw),
            ImVec2(base.x + dvy * aw, base.y - dvx * aw),
            col);
    }
    {
        const bool on = (lit == 4);
        dl->AddCircle(centerPx, kScreenHandlePixels + 4.0f, on ? kHiCol : kMarkCol, 24, 2.5f);
        dl->AddCircleFilled(centerPx, 3.0f, kMarkCol);
    }

    const auto applyPoint = [&](Vector3 newPoint) {
        if (m_moveSnapEnabled) {
            newPoint = ApplyMoveSnap(newPoint);
        }
        BuildingPiecePlacement p = m_selected->GetPlacement();
        p.respawnPoint = newPoint;
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Respawn Gizmo", "");
    };

    if (m_respawnDrag.active) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.respawnPoint = m_respawnDrag.startPoint;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            m_respawnDrag.active = false;
        }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_respawnDrag.active = false;
        }
        else {
            const int h = m_respawnDrag.axis;
            if (h == 3 || h == 4) {
                Vector3 normal = (h == 4) ? camDir : Vector3(0.0f, 1.0f, 0.0f);
                normal.Normalize();
                Vector3 hitNow;
                if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection,
                        m_respawnDrag.startPoint, normal, hitNow)) {
                    applyPoint(m_respawnDrag.startPoint + (hitNow - m_respawnDrag.startHit));
                }
            }
            else if (h >= 0 && h < 3) {
                ImVec2 cPx, ePx;
                const bool okC = WorldToPanel(m_respawnDrag.startPoint, view, projection, imageW, imageH, imageMin, cPx);
                const bool okE = WorldToPanel(m_respawnDrag.startPoint + axisDir[h] * handleLen, view, projection, imageW, imageH, imageMin, ePx);
                if (okC && okE) {
                    const float sx = ePx.x - cPx.x;
                    const float sy = ePx.y - cPx.y;
                    const float sLen = std::sqrt(sx * sx + sy * sy);
                    if (sLen > 8.0f) {
                        const float dxTotal = mousePx.x - m_respawnDrag.startMouseX;
                        const float dyTotal = mousePx.y - m_respawnDrag.startMouseY;
                        const float alongPixels = dxTotal * (sx / sLen) + dyTotal * (sy / sLen);
                        applyPoint(m_respawnDrag.startPoint + axisDir[h] * (alongPixels * (handleLen / sLen)));
                    }
                }
            }
        }
    }
    else if (panelHovered && hover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt
             && GuardEditDuringPlay()) {
        PushUndo();   // ドラッグ開始時に 1 回だけ
        m_respawnDrag.active = true;
        m_respawnDrag.axis = hover;
        m_respawnDrag.startMouseX = mousePx.x;
        m_respawnDrag.startMouseY = mousePx.y;
        m_respawnDrag.startPoint = c;
        m_respawnDrag.startHit = c;
        if (hover == 3 || hover == 4) {
            Vector3 normal = (hover == 4) ? camDir : Vector3(0.0f, 1.0f, 0.0f);
            normal.Normalize();
            Vector3 h0;
            if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection, c, normal, h0)) {
                m_respawnDrag.startHit = h0;
            }
        }
    }

    // ドラッグ中は今の座標をギズモの横に出す。
    if (m_respawnDrag.active) {
        const Vector3 p = m_selected->GetPlacement().respawnPoint;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "respawn %.0f / %.0f / %.0f", p.x, p.y, p.z);
        const ImVec2 tp(centerPx.x + 14.0f, centerPx.y - 28.0f);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 4.0f, tp.y - 2.0f), ImVec2(tp.x + ts.x + 4.0f, tp.y + ts.y + 2.0f), IM_COL32(0, 0, 0, 190));
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);
    }
}

bool StageEditorController::DropSelectedRespawnPointToFloor()
{
    if (!m_selected || !m_selected->GetPlacement().isRespawnZone) {
        return false;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    float topY = 0.0f;
    if (!m_owner.TryGetFloorTopBelow(p.respawnPoint, topY)) {
        return false;
    }
    PushUndo();
    p.respawnPoint.y = topY;
    m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
    MarkChanged(m_selected, "Inspector", "Respawn Point dropped to floor");
    return true;
}

// =============================================================
//  ピック / 平面レイ
// =============================================================
void StageEditorController::PickPieceAt(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection)
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    Vector3 dir = farP - nearP;
    const float len = dir.Length();
    if (len < 0.0001f) {
        return;
    }
    dir /= len;
    PickPieceAlongRay(nearP, dir, len);
}

void StageEditorController::PickPieceAlongRay(const Vector3& nearP, const Vector3& dir, float len)
{
    // SceneView クリックでの選択は常に個別ピース。グループ選択は解除する
    // (グループを選ぶのは Hierarchy のグループ行から)。
    m_selectedGroupId = 0;

    // Play 中はプレイヤー本体(AABB)も選択対象にする。
    bool playerHit = false;
    float playerT = 3.0e38f;
    if (m_playing && m_owner.m_playerObject) {
        const Vector3 pp = m_owner.m_playerObject->GetTransform().GetPosition();
        const float r = std::max(4.0f, m_owner.m_playerCollisionRadius);
        const float h = std::max(4.0f, m_owner.m_playerCollisionHeight);
        playerHit = RayIntersectsAabb(nearP, dir,
            Vector3(pp.x - r, pp.y, pp.z - r), Vector3(pp.x + r, pp.y + h, pp.z + r), playerT);
    }

    const float maxT = len + 1.0f;
    float hitDistance = maxT;
    BuildingPieceRecord* hit = m_owner.m_buildingManager.FindPieceAlongRay(nearP, dir, maxT, false, &hitDistance);

    // 階段の当たり判定は高さの真ん中の薄い板なので、見えている斜面をクリックしても外れやすい。
    // 選択では階段の見た目の箱(1段分の高さ)で当てる。
    const auto nearestStairs = [&](float limit, float& outT) -> BuildingPieceRecord* {
        const BuildingPieceRecord* best = nullptr;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.placement.type != BuildingType::Stairs || !r.gameObject || r.gameObject->IsDestroyRequested()) {
                continue;
            }
            const BuildingPiecePlacement& p = r.placement;
            const bool swap = (std::abs(p.yawQuarterTurns) % 2) != 0;
            const Vector3 half((swap ? p.size.z : p.size.x) * 0.5f,
                std::max(1.0f, p.gridSize) * 0.5f,
                (swap ? p.size.x : p.size.z) * 0.5f);
            float t = 0.0f;
            if (RayIntersectsAabb(nearP, dir, p.position - half, p.position + half, t) && t < limit) {
                limit = t;
                outT = t;
                best = &r;
            }
        }
        return best ? m_owner.m_buildingManager.FindRecordByComponent(best->component) : nullptr;
    };
    {
        float stairsT = 0.0f;
        if (BuildingPieceRecord* stairs = nearestStairs(hitDistance, stairsT)) {
            hit = stairs;
            hitDistance = stairsT;
        }
    }

    // RespawnZone 等の見えない範囲の箱は、中にあるピースより先に当たってしまう。
    // 箱の中で当たったピースがあれば、そちらを選ぶ(箱の底面に接する床は箱の中とみなさない)。
    if (hit && hit->placement.isMarker) {
        float solidDistance = maxT;
        BuildingPieceRecord* solid = m_owner.m_buildingManager.FindPieceAlongRay(
            nearP, dir, maxT, /*skipMarkers=*/true, &solidDistance);
        float stairsT = 0.0f;
        if (BuildingPieceRecord* stairs = nearestStairs(solid ? solidDistance : maxT, stairsT)) {
            solid = stairs;
            solidDistance = stairsT;
        }
        if (solid) {
            constexpr float kInsideMargin = 1.0f;
            const Vector3 p = nearP + dir * solidDistance;
            const Vector3 c = hit->placement.position;
            const Vector3 h = hit->placement.size * 0.5f;
            const bool inside =
                p.x > c.x - h.x + kInsideMargin && p.x < c.x + h.x - kInsideMargin
                && p.y > c.y - h.y + kInsideMargin && p.y < c.y + h.y - kInsideMargin
                && p.z > c.z - h.z + kInsideMargin && p.z < c.z + h.z - kInsideMargin;
            if (inside) {
                hit = solid;
            }
        }
    }

    // SceneView クリックでの選択変更 → Hierarchy を対応行までスクロールさせる。
    m_hierarchyScrollToSelection = true;

    // プレイヤーとピースの両方に当たった時は、レイ原点から近い方を優先する
    // (ピース側は中心までの距離で近似)。
    bool pickPlayer = playerHit;
    if (playerHit && hit && hit->component) {
        const Vector3 c = hit->component->GetPlacement().position;
        const float pieceT = (c - nearP).Dot(dir);
        pickPlayer = (playerT <= pieceT);
    }

    if (pickPlayer) {
        if (!m_playerSelected) {
            AddLog("[StageEditer] Selected: Player");
        }
        m_selected = nullptr;
        m_playerSelected = true;
        m_stageManagerSelected = false;
        return;
    }

    BuildingPieceComponent* prev = m_selected;
    m_playerSelected = false;
    if (hit) {
        m_stageManagerSelected = false;
    }
    m_selected = hit ? hit->component : nullptr;
    if (hit && m_selected != prev) {
        AddLog(std::string("[StageEditer] Selected: ") + (hit->gameObject ? hit->gameObject->GetName() : "piece"));
    }
}

bool StageEditorController::RayIntersectsAabb(const Vector3& origin, const Vector3& dir,
    const Vector3& boxMin, const Vector3& boxMax, float& tHit)
{
    float tNear = 0.0f;
    float tFar = 3.0e38f;
    const float o[3] = { origin.x, origin.y, origin.z };
    const float d[3] = { dir.x, dir.y, dir.z };
    const float mn[3] = { boxMin.x, boxMin.y, boxMin.z };
    const float mx[3] = { boxMax.x, boxMax.y, boxMax.z };
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-8f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
            continue;
        }
        float t1 = (mn[i] - o[i]) / d[i];
        float t2 = (mx[i] - o[i]) / d[i];
        if (t1 > t2) std::swap(t1, t2);
        tNear = std::max(tNear, t1);
        tFar = std::min(tFar, t2);
        if (tNear > tFar) return false;
    }
    tHit = tNear;
    return true;
}

bool StageEditorController::RayToGroundPlane(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection, float planeY, Vector3& outHit) const
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 dir = farP - nearP;
    if (std::abs(dir.y) < 0.0001f) {
        return false;
    }
    const float t = (planeY - nearP.y) / dir.y;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    outHit = nearP + dir * t;
    return true;
}

// 任意平面(planePoint を通り法線 planeNormal)とマウスレイの交点。
bool StageEditorController::RayToPlane(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection,
    const Vector3& planePoint, const Vector3& planeNormal, Vector3& outHit) const
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 dir = farP - nearP;
    const float denom = dir.Dot(planeNormal);
    if (std::abs(denom) < 1e-6f) {
        return false;
    }
    const float t = (planePoint - nearP).Dot(planeNormal) / denom;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    outHit = nearP + dir * t;
    return true;
}

// =============================================================
//  パネル
// =============================================================
// =============================================================
//  レイアウト(比率ベースの固定グリッド + スプリッター)
// =============================================================
void StageEditorController::ComputeLayout()
{
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());

    // F11 最大化中: 左を大きな SceneView(または GameView)、右に Palette / Hierarchy / Inspector を
    // 細めに残す。GameView / Console / Debug Info は隠す(w=0 のパネルは Draw 側で描画スキップ)。
    if (m_maxPanel != MaxPanel::None) {
        const float top0 = kToolbarHeight;
        const float ch0 = std::max(120.0f, H - top0);
        const PanelRect hidden{ 0.0f, top0, 0.0f, 0.0f };

        // GameView の最大化は録画・スクショ用なので、右のパネルも隠してツールバー下の全幅を使う。
        if (m_maxPanel == MaxPanel::GameView) {
            m_layout.sceneView = hidden;
            m_layout.gameView  = { 0.0f, top0, W, ch0 };
            m_layout.palette   = hidden;
            m_layout.hierarchy = hidden;
            m_layout.inspector = hidden;
            m_layout.console   = hidden;
            m_layout.debugInfo = hidden;
            return;
        }

        m_maxFracScene = std::clamp(m_maxFracScene, 0.25f, 0.80f);
        m_maxFracPalette = std::clamp(m_maxFracPalette, 0.06f, 0.30f);
        m_maxFracHierarchy = std::clamp(m_maxFracHierarchy, 0.06f, 0.30f);
        m_maxFracInspector = std::clamp(m_maxFracInspector, 0.08f, 0.40f);
        const float mSum = m_maxFracScene + m_maxFracPalette + m_maxFracHierarchy + m_maxFracInspector;
        const float mainW = std::floor(W * m_maxFracScene / mSum);
        const float palW  = std::floor(W * m_maxFracPalette / mSum);
        const float hierW = std::floor(W * m_maxFracHierarchy / mSum);
        const float inspW = std::max(120.0f, W - mainW - palW - hierW);
        const float xPal = mainW;
        const float xHier = xPal + palW;
        const float xInsp = xHier + hierW;
        const PanelRect mainRect{ 0.0f, top0, mainW, ch0 };

        m_layout.sceneView = (m_maxPanel == MaxPanel::SceneView) ? mainRect : hidden;
        m_layout.gameView  = (m_maxPanel == MaxPanel::GameView)  ? mainRect : hidden;
        m_layout.palette   = { xPal,  top0, palW,  ch0 };
        m_layout.hierarchy = { xHier, top0, hierW, ch0 };
        m_layout.inspector = { xInsp, top0, inspW, ch0 };
        m_layout.console   = hidden;
        m_layout.debugInfo = hidden;
        return;
    }

    const float top = kToolbarHeight;         // ツールバー直下から
    const float ch = std::max(120.0f, H - top);

    // 列比率をクランプ(各列と Inspector 列が潰れないように)。
    m_colFrac0 = std::clamp(m_colFrac0, 0.12f, 0.75f);
    m_colFrac1 = std::clamp(m_colFrac1, 0.06f, 0.40f);
    m_colFrac2 = std::clamp(m_colFrac2, 0.06f, 0.40f);
    float used = m_colFrac0 + m_colFrac1 + m_colFrac2;
    if (used > 0.92f) {
        const float scale = 0.92f / used;
        m_colFrac0 *= scale; m_colFrac1 *= scale; m_colFrac2 *= scale;
        used = m_colFrac0 + m_colFrac1 + m_colFrac2;
    }
    m_splitSceneGame = std::clamp(m_splitSceneGame, 0.15f, 0.85f);
    m_splitHierConsole = std::clamp(m_splitHierConsole, 0.15f, 0.85f);

    const float c0w = std::floor(W * m_colFrac0);
    const float c1w = std::floor(W * m_colFrac1);
    const float c2w = std::floor(W * m_colFrac2);
    const float c3w = W - c0w - c1w - c2w;

    const float x0 = 0.0f;
    const float x1 = x0 + c0w;
    const float x2 = x1 + c1w;
    const float x3 = x2 + c2w;

    // 列0: SceneView(上) / GameView(下)
    const float sceneH = std::floor(ch * m_splitSceneGame);
    m_layout.sceneView = { x0, top, c0w, sceneH };
    m_layout.gameView  = { x0, top + sceneH, c0w, ch - sceneH };

    // 列1: Palette(列いっぱい)
    m_layout.palette = { x1, top, c1w, ch };

    // 列2: Hierarchy(上) / Console(下)
    const float hierH = std::floor(ch * m_splitHierConsole);
    m_layout.hierarchy = { x2, top, c2w, hierH };
    m_layout.console   = { x2, top + hierH, c2w, ch - hierH };

    // 列3: Debug Information(固定高) / Inspector(残り)
    m_layout.debugInfo = { x3, top, c3w, kDebugInfoHeight };
    m_layout.inspector = { x3, top + kDebugInfoHeight, c3w, ch - kDebugInfoHeight };
}

void StageEditorController::DrawBackdrop()
{
    // 全ウィンドウの背面へ暗色を敷く。パネル間に隙間が出ても青い下地が見えないようにする。
    // ウィンドウではなく背景ドローリストへ直接描くので z 順の影響を受けない。
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());
    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f), ImVec2(W, H), IM_COL32(23, 26, 31, 255));
}

void StageEditorController::DrawSplitters()
{
    const ImGuiIO& io = ImGui::GetIO();
    const float W = static_cast<float>(Application::GetWidth());
    const float H = static_cast<float>(Application::GetHeight());
    const float top = kToolbarHeight;
    const float ch = std::max(120.0f, H - top);

    // 細い透明ウィンドウ + InvisibleButton で 1 本のスプリッターを処理する。
    // horizontal=false: 縦バー(左右の列幅を変更) / true: 横バー(上下の高さを変更)
    auto splitter = [&](const char* id, float x, float y, float bw, float bh,
                        bool horizontal, float* frac, float pixelsPerUnit,
                        float* frac2 /*相手側。null なら暗黙の残り列*/) {
        // 0 サイズだと InvisibleButton が assert する。畳まれた列は無視。
        if (bw <= 0.0f || bh <= 0.0f) {
            return;
        }
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(bw, bh), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        constexpr ImGuiWindowFlags flags =
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings
            | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
        ImGui::Begin(id, nullptr, flags);

        ImGui::InvisibleButton("h", ImVec2(bw, bh));
        const bool hovered = ImGui::IsItemHovered();
        const bool active = ImGui::IsItemActive();
        if (hovered || active) {
            ImGui::SetMouseCursor(horizontal ? ImGuiMouseCursor_ResizeNS : ImGuiMouseCursor_ResizeEW);
        }
        if (active && pixelsPerUnit > 1.0f) {
            const float d = (horizontal ? io.MouseDelta.y : io.MouseDelta.x) / pixelsPerUnit;
            *frac += d;
            if (frac2) { *frac2 -= d; }
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 pmin = ImGui::GetWindowPos();
        const ImVec2 pmax(pmin.x + bw, pmin.y + bh);
        const ImU32 col = active ? IM_COL32(90, 140, 210, 255)
                        : hovered ? IM_COL32(110, 125, 150, 255)
                                  : IM_COL32(48, 54, 66, 255);
        dl->AddRectFilled(pmin, pmax, col);

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(3);
    };

    const float t = kSplitterThickness;

    // F11 最大化中: 右3パネル(Palette / Hierarchy / Inspector)の幅だけドラッグで変えられる。
    // (SceneView / GameView の高さ分割・列の縦バーは畳まれた他パネルが無いので不要。)
    if (m_maxPanel == MaxPanel::GameView) {
        return;   // GameView の最大化は全幅で、分割するパネルが無い
    }
    if (m_maxPanel != MaxPanel::None) {
        const PanelRect& mainR = m_layout.sceneView;
        splitter("##maxSplitMain", mainR.x + mainR.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracScene, W, &m_maxFracPalette);
        splitter("##maxSplitPal", m_layout.palette.x + m_layout.palette.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracPalette, W, &m_maxFracHierarchy);
        splitter("##maxSplitHier", m_layout.hierarchy.x + m_layout.hierarchy.w - t * 0.5f, top, t, ch,
                 false, &m_maxFracHierarchy, W, &m_maxFracInspector);
        return;
    }

    // 縦バー: 列0|列1, 列1|列2, 列2|列3
    splitter("##splitCol0", m_layout.sceneView.x + m_layout.sceneView.w - t * 0.5f, top, t, ch,
             false, &m_colFrac0, W, &m_colFrac1);
    splitter("##splitCol1", m_layout.palette.x + m_layout.palette.w - t * 0.5f, top, t, ch,
             false, &m_colFrac1, W, &m_colFrac2);
    splitter("##splitCol2", m_layout.hierarchy.x + m_layout.hierarchy.w - t * 0.5f, top, t, ch,
             false, &m_colFrac2, W, nullptr);

    // 横バー: SceneView|GameView, Hierarchy|Console
    splitter("##splitSceneGame", m_layout.sceneView.x, m_layout.gameView.y - t * 0.5f,
             m_layout.sceneView.w, t, true, &m_splitSceneGame, ch, nullptr);
    splitter("##splitHierConsole", m_layout.hierarchy.x, m_layout.console.y - t * 0.5f,
             m_layout.hierarchy.w, t, true, &m_splitHierConsole, ch, nullptr);
}

void StageEditorController::DrawDebugInfoPanel()
{
    const ImGuiIO& io = ImGui::GetIO();
    const float fps = std::max(io.Framerate, 0.0001f);

    // GameView 最大化中は Debug Information パネルごと隠れる(レイアウトで w=h=0 にしている)。
    // 録画・スクショはこのモードで撮るため、FPS が読めるよう GameView の右上へ重ねて出す。
    // ウィンドウではなく前面ドローリストへ直接描くので、GameView のクリックフォーカスを奪わない。
    if (m_maxPanel == MaxPanel::GameView) {
        const PanelRect& g = m_layout.gameView;
        if (g.w < 1.0f || g.h < 1.0f) { return; }

        char text[64];
        std::snprintf(text, sizeof(text), "%.1f FPS  /  %.2f ms/frame", fps, 1000.0f / fps);

        constexpr float kPad = 8.0f;      // 背景の内側余白
        constexpr float kMargin = 10.0f;  // GameView の縁からの距離
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 tl(g.x + g.w - kMargin - textSize.x - kPad * 2.0f, g.y + kMargin);
        const ImVec2 br(tl.x + textSize.x + kPad * 2.0f, tl.y + textSize.y + kPad * 2.0f);

        ImDrawList* drawList = ImGui::GetForegroundDrawList();
        drawList->AddRectFilled(tl, br, IM_COL32(0, 0, 0, 140), 4.0f);
        drawList->AddText(ImVec2(tl.x + kPad, tl.y + kPad), IM_COL32(255, 255, 255, 235), text);
        return;
    }

    const PanelRect& r = m_layout.debugInfo;
    if (r.w < 1.0f || r.h < 1.0f) { return; }   // 最大化中など、隠すパネルは描かない
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h), ImGuiCond_Always);
    ImGui::Begin("Debug Information###StageEditerDebugInfo", nullptr, kPanelFlags);

    ImGui::Text("%.1f FPS  /  %.2f ms/frame", fps, 1000.0f / fps);

    ImGui::End();
}

void StageEditorController::DrawToolbar()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse
        | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
        | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_HorizontalScrollbar;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, kToolbarHeight), ImGuiCond_Always);
    ImGui::Begin("##StageEditerToolbar", nullptr, flags);

    // --- 見た目ヘルパ ---
    // グループ見出し(細い "|" の代わり)。sameLine=false で行頭に置く。
    auto group = [](const char* label, bool sameLine = true) {
        if (sameLine) { ImGui::SameLine(); ImGui::TextDisabled("|"); ImGui::SameLine(); }
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine();
    };
    // 種類が一目で分かるよう色を付けたボタン。緑=前進/確定, 赤=停止/破棄。
    const ImVec4 kGreen(0.18f, 0.42f, 0.24f, 1.0f);
    const ImVec4 kRed(0.55f, 0.20f, 0.20f, 1.0f);
    const ImVec4 kBlue(0.25f, 0.5f, 0.85f, 1.0f);   // 選択中のギズモ / Pause
    auto tintButton = [](const char* label, const ImVec4& col, const ImVec2& size) -> bool {
        ImGui::PushStyleColor(ImGuiCol_Button, col);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered,
            ImVec4(std::min(col.x * 1.3f, 1.0f), std::min(col.y * 1.3f, 1.0f), std::min(col.z * 1.3f, 1.0f), 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive,
            ImVec4(col.x * 0.8f, col.y * 0.8f, col.z * 0.8f, 1.0f));
        const bool clicked = ImGui::Button(label, size);
        ImGui::PopStyleColor(3);
        return clicked;
    };

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("STAGE EDITOR");

    // ============ 1 段目: Scene / 実行 / 履歴 / 表示 / 反映 ============
    group("scene");
    const StageId current = m_owner.m_currentStageId;
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::BeginCombo("##scene", StageDisplayName(current))) {
        const StageId options[] = { StageId::Tutorial, StageId::Prototype, StageId::FreeBuild };
        for (StageId option : options) {
            const bool sel = (option == current);
            if (ImGui::Selectable(StageDisplayName(option), sel) && option != current) {
                RequestReloadStage(option);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SetItemTooltip("%s", U8(u8"編集するステージ。切り替えると読み直します"));

    group("run");
    ImGui::BeginDisabled(m_playing);
    if (tintButton("Play", kGreen, ImVec2(58.0f, 0.0f))) { RequestPlay(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイを開始し、キャラクターを操作できる状態にします"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_playing);
    if (tintButton("Stop", kRed, ImVec2(58.0f, 0.0f))) { RequestStop(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイを終了して編集モードに戻ります"));

    // F3: Pause / Step / Revert(Play 中のみ)
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_playing);
    {
        const bool paused = m_editorPaused;
        if (paused) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button(paused ? "Resume" : "Pause", ImVec2(64.0f, 0.0f))) { SetEditorPaused(!paused); }
        if (paused) ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"ゲームの更新だけ止めます（SceneView での編集は続けられます）"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_editorPaused);
    if (ImGui::Button("Step", ImVec2(48.0f, 0.0f))) { RequestStep(1); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"1フレームだけ進めます（ポーズ中のみ使えます）"));
    ImGui::SameLine();
    if (ImGui::Button("Revert", ImVec2(60.0f, 0.0f))) { RevertRuntimeEdit(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"プレイ開始時点の状態に戻します"));

    // F4: Undo / Redo
    group("edit");
    ImGui::BeginDisabled(!CanUndo());
    if (ImGui::Button("Undo  Ctrl+Z")) { Undo(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"直前の編集操作を取り消します"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!CanRedo());
    if (ImGui::Button("Redo  Ctrl+Y")) { Redo(); }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"取り消した編集をやり直します"));

    group("view");
    if (ImGui::Button(m_maxPanel == MaxPanel::SceneView ? "Restore  F11" : "Maximize  F11")) {
        ToggleMaximize(MaxPanel::SceneView);
    }
    ImGui::SetItemTooltip("%s", U8(u8"SceneView を画面いっぱいに広げます（もう一度押すと元に戻します）"));
    ImGui::SameLine();
    if (ImGui::Button(m_maxPanel == MaxPanel::GameView ? "Restore  Shift+F11" : "Game Max  Shift+F11")) {
        ToggleMaximize(MaxPanel::GameView);
    }
    ImGui::SetItemTooltip("%s", U8(u8"GameView だけを画面の横幅いっぱいに広げます（録画・スクショ用。もう一度押すと元に戻します）"));

    group("stage");
    if (tintButton("Apply To Stage", kGreen, ImVec2(120.0f, 0.0f))) {
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
    }
    ImGui::SetItemTooltip("%s", U8(u8"編集した内容をステージ本体に反映します（確認ダイアログが出ます）"));
    ImGui::SameLine();
    ImGui::BeginDisabled(m_playing);
    if (tintButton("Reset", kRed, ImVec2(60.0f, 0.0f))) {
        m_resetConfirmOpen = true;
        ImGui::OpenPopup(U8(u8"ステージ配置をリセット###ResetStageLayout"));
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"シーン開始時の状態にすべて戻します（未反映の編集は消えます）"));

    // 録画・通しプレイ用: エディタを閉じて、タイトル→ステージ選択→ゲーム→クリアの本編の流れへ入る。
    ImGui::SameLine();
    ImGui::BeginDisabled(m_playing);
    if (ImGui::Button("Title")) {
        ImGui::OpenPopup(U8(u8"タイトルへ移動###GoToTitle"));
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"エディタを閉じてタイトル画面へ移ります（録画・通しプレイ用）"));
    if (ImGui::BeginPopupModal(U8(u8"タイトルへ移動###GoToTitle"), nullptr,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(U8(u8"エディタを閉じてタイトル画面へ移ります。"));
        ImGui::TextDisabled("%s", U8(u8"Apply To Stage していない編集は消えます。"));
        ImGui::TextDisabled("%s", U8(u8"エディタへ戻るには、ゲームを起動し直してください。"));
        ImGui::Separator();
        if (ImGui::Button("OK", ImVec2(100.0f, 0.0f))) {
            // 次に GameScene を開いた時にエディタとして開かないよう、エディタのフラグを下ろす。
            StageSelection::ClearStageEditorEditor();
            SceneManager::RequestSceneChange("TitleScene");
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    if (ImGui::BeginPopupModal(U8(u8"ステージ配置をリセット###ResetStageLayout"), &m_resetConfirmOpen,
            ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        ImGui::TextUnformatted(U8(u8"シーン開始時点の配置に全ピースを戻します。"));
        ImGui::TextDisabled("%s", U8(u8"未保存の編集（move / rotate / scale / add / delete）は破棄されます。"));
        ImGui::TextDisabled("%s", U8(u8"Play 中に開けた壁の穴・建てた壁も元に戻します。"));
        ImGui::Separator();
        if (ImGui::Button("Reset", ImVec2(100.0f, 0.0f))) {
            ResetToBaseline();
            m_resetConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            m_resetConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // ============ 2 段目: ギズモ / スナップ / 表示 ============
    group("gizmo", false);
    {
        const bool handActive = m_handToolActive;
        if (handActive) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button("Hand  Q")) { m_handToolActive = true; }
        if (handActive) ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"視点を動かすだけのモードです。オブジェクトは選択しません"));
    const char* modeNames[] = { "Move  W", "Rotate  E", "Scale  R" };
    const char* modeTips[] = {
        U8(u8"移動ギズモ。矢印で軸方向、面で平面方向にオブジェクトを動かします"),
        U8(u8"回転ギズモ。Y軸まわりに90度ずつ回します"),
        U8(u8"拡大縮小ギズモ。軸ごと、または全体を均一に拡大縮小します"),
    };
    for (int i = 0; i < 3; ++i) {
        ImGui::SameLine();
        const bool active = (!m_handToolActive && static_cast<int>(m_gizmoMode) == i);
        if (active) ImGui::PushStyleColor(ImGuiCol_Button, kBlue);
        if (ImGui::Button(modeNames[i])) { m_gizmoMode = static_cast<GizmoMode>(i); m_handToolActive = false; }
        if (active) ImGui::PopStyleColor();
        ImGui::SetItemTooltip("%s", modeTips[i]);
    }

    group("snap");
    ImGui::Checkbox("Move", &m_moveSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"移動量を右で指定した幅（px）に吸着させます"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::DragFloat("##movesnap", &m_moveSnap, 1.0f, 1.0f, 300.0f, "%.0f px");
    ImGui::SetItemTooltip("%s", U8(u8"Move スナップの吸着幅（px）"));
    ImGui::SameLine();
    ImGui::Checkbox("Floor", &m_floorSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"下にある床の上面に吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Grid", &m_gridSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"グリッドのマスに吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Line", &m_softGridSnap);
    ImGui::SetItemTooltip("%s", U8(u8"グリッドの線にゆるく吸着させます"));
    ImGui::SameLine();
    ImGui::Checkbox("Edge", &m_edgeSnapEnabled);
    ImGui::SetItemTooltip("%s", U8(u8"近くにある壁や床のふちに吸着させます"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(64.0f);
    ImGui::DragFloat("##edgesnap", &m_edgeSnapDist, 1.0f, 2.0f, 200.0f, "%.0f px");
    ImGui::SetItemTooltip("%s", U8(u8"Edge スナップが効く距離（px）"));

    group("display");
    ImGui::Checkbox("Show Grid", &m_showSceneGrid);
    ImGui::SetItemTooltip("%s", U8(u8"SceneView にグリッドを表示します"));
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_showSceneGrid);
    ImGui::Checkbox("Full", &m_showFullGrid);
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", U8(u8"グリッドを広い範囲まで表示します"));
    ImGui::SameLine();
    ImGui::Checkbox("Cam Frustum", &m_showCameraGizmo);
    ImGui::SetItemTooltip("%s", U8(u8"GameView カメラが映す範囲を SceneView に線で表示します"));
    ImGui::SameLine();
    // 各 View の下に置いていたフッター(操作早見表 / カメラ距離 / 選択状態 / GameView のフォーカス案内)は
    // 3D 表示の高さを削っていた(SceneView 136px / GameView 44px)ため、状態はここへ、早見表は「?」へ移した。
    // 「?」の表記は固定にし、ON の時はボタン色で示す(表記が伸びると右端の状態表示が押し出されるため)。
    const bool helpOn = m_showViewHelp;
    if (helpOn) {
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
    }
    if (ImGui::Button("?")) {
        m_showViewHelp = !m_showViewHelp;
    }
    if (helpOn) {
        ImGui::PopStyleColor();
    }
    ImGui::SetItemTooltip("%s", U8(u8"SceneView に操作早見表とカメラ情報を重ねて表示します"));
    ImGui::SameLine();
    if (!m_playing) {
        ImGui::TextDisabled("EDIT (frozen)");
    }
    else if (m_editorPaused) {
        ImGui::TextDisabled("PAUSED");
    }
    else if (m_gameViewFocused) {
        ImGui::TextDisabled("PLAYING");
    }
    else {
        // フォーカスが外れているとキャラが動かない理由がここで分かるよう目立たせる。
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "PLAYING - click GameView");
    }
    // 選択状態は Inspector にも出ているので、ツールバーに収まる時だけ表示する
    // (狭い画面で右端からはみ出して見えなくなるだけなら出さない)。
    char selectionText[160] = "";
    if (m_selected) {
        const BuildingPiecePlacement& p = m_selected->GetPlacement();
        std::snprintf(selectionText, sizeof(selectionText), "|  Selected: %s  pos %.0f/%.0f/%.0f  yaw %d",
            TypeName(p.type), p.position.x, p.position.y, p.position.z, p.yawQuarterTurns);
    }
    else if (m_playerSelected) {
        std::snprintf(selectionText, sizeof(selectionText), "|  Selected: Player");
    }
    if (selectionText[0] != '\0') {
        ImGui::SameLine();
        const float visibleRight = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
        if (ImGui::GetCursorScreenPos().x + ImGui::CalcTextSize(selectionText).x <= visibleRight) {
            ImGui::TextDisabled("%s", selectionText);
        }
    }

    ImGui::End();
}

void StageEditorController::DrawSceneViewPanel()
{
    const PanelRect& rect = m_layout.sceneView;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }   // GameView 最大化中は SceneView を描かない
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    // NoScroll* : ホイールがウィンドウスクロールに消費されずカメラズームへ回るようにする。
    ImGui::Begin("SceneView###StageEditerSceneView", nullptr,
        kPanelFlags | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageW = std::max(64, static_cast<int>(avail.x));
    const int imageH = std::max(64, static_cast<int>(avail.y - kSceneViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageW), static_cast<float>(imageH));

    const Matrix4x4 view = BuildSceneViewMatrix();
    const Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(42.0f));

    EnsureTarget(m_sceneTarget, imageW, imageH);
    RenderWorldInto(m_sceneTarget, view, projection, 0);

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    if (m_sceneTarget.srv) {
        ImGui::Image(reinterpret_cast<ImTextureID>(m_sceneTarget.srv.Get()), imageSize);
    }
    else {
        ImGui::Dummy(imageSize);
    }

    const bool hovered = ImGui::IsItemHovered();
    const ImVec2 mouse = ImGui::GetMousePos();
    const float localX = mouse.x - imageMin.x;
    const float localY = mouse.y - imageMin.y;
    // 3D 画像の矩形内にマウスがあるかを直接判定(ImGui のフォーカス/ブロック状態に左右されない)。
    const bool imageAreaHovered =
        (mouse.x >= imageMin.x && mouse.x < imageMin.x + imageSize.x &&
         mouse.y >= imageMin.y && mouse.y < imageMin.y + imageSize.y);

    // カメラ操作
    //  ホイール           : ズーム
    //  Alt + LMB ドラッグ : オービット(yaw/pitch)
    //  MMB ドラッグ       : パン(注視点を上下左右へ)
    //  RMB ドラッグ(上下) : ズーム微調整(前=イン / 後=アウト)
    //  Alt + WASD         : カメラ(注視点)移動
    {
        const ImGuiIO& io = ImGui::GetIO();
        const bool rmbHeld = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        const bool mmbHeld = ImGui::IsMouseDown(ImGuiMouseButton_Middle);
        const bool handPan = m_handToolActive && ImGui::IsMouseDown(ImGuiMouseButton_Left);
        // カメラ前方(注視点→シーン奥)の単位ベクトル。
        const float pcp = std::cos(m_camera.pitch);
        const Vector3 viewForward(
            -pcp * std::sin(m_camera.yaw), -std::sin(m_camera.pitch), -pcp * std::cos(m_camera.yaw));

        // F フォーカスの補間中に手動カメラ操作が入ったら、そちらを優先して補間を打ち切る。
        if (m_camFocusActive) {
            const bool manualCam =
                (imageAreaHovered && io.MouseWheel != 0.0f)
                || ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)
                || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)
                || (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
                || (handPan && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))
                || (io.KeyAlt && (ImGui::IsKeyDown(ImGuiKey_W) || ImGui::IsKeyDown(ImGuiKey_S)
                    || ImGui::IsKeyDown(ImGuiKey_A) || ImGui::IsKeyDown(ImGuiKey_D)));
            if (manualCam) {
                m_camFocusActive = false;
            }
        }

        // 指数ズーム。下限 distance に達してさらに寄ると、注視点を前方へ押し込んで
        // ステージの中へ入っていける(Blender 風の walk-through)。
        auto zoomBy = [&](float exponent) {
            exponent = std::clamp(exponent, -8.0f, 8.0f);
            const float want = m_camera.distance * std::pow(0.85f, exponent);
            if (want >= kCameraDistanceMin) {
                m_camera.distance = std::min(want, kCameraDistanceMax);
                return;
            }
            m_camera.distance = kCameraDistanceMin;
            if (exponent > 0.0f) {
                // 1 ノッチ ≒ グリッド 0.7 マス前進。中に入った後もこの経路で移動できる。
                const float step = std::max(40.0f, m_owner.m_buildGridSpacing * 0.7f) * exponent;
                m_camera.target += viewForward * step;
            }
        };

        if (imageAreaHovered || rmbHeld || mmbHeld || handPan || io.KeyAlt) {
            const float wheel = io.MouseWheel;
            if (imageAreaHovered && wheel != 0.0f) {
                zoomBy(wheel);   // 前(+)=イン
            }

            if (io.KeyAlt && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
                const ImVec2 d = io.MouseDelta;
                m_camera.yaw += d.x * 0.01f;
                m_camera.pitch = std::clamp(m_camera.pitch + d.y * 0.01f, -1.45f, 1.45f);
            }

            const float cy = std::cos(m_camera.yaw), sy = std::sin(m_camera.yaw);
            const Vector3 right(cy, 0.0f, -sy);

            // Q(Hand)ツール中はカーソルを手アイコンに。
            if (m_handToolActive && (imageAreaHovered || handPan)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }

            // MMB ドラッグ or Q(Hand)ツールの LMB ドラッグ = パン。
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)
                || (handPan && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f))) {
                const ImVec2 d = io.MouseDelta;
                // 寄っている時でも動けるよう下限を設ける。
                const float panScale = std::max(m_camera.distance * 0.0016f, 0.25f);
                m_camera.target += right * (d.x * panScale) + Vector3(0.0f, 1.0f, 0.0f) * (d.y * panScale);
            }

            // RMB ドラッグ(上下)でズーム微調整。前(上=負 dy)=イン。
            if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
                const float dy = io.MouseDelta.y;
                if (dy != 0.0f) {
                    zoomBy(-dy * 0.06f);
                }
            }

            if (io.KeyAlt && !io.WantTextInput) {
                Vector3 flatForward(viewForward.x, 0.0f, viewForward.z);
                const float flatLen = flatForward.Length();
                if (flatLen > 1e-4f) {
                    flatForward = flatForward * (1.0f / flatLen);
                }
                Vector3 move(0.0f, 0.0f, 0.0f);
                if (ImGui::IsKeyDown(ImGuiKey_W)) move += flatForward;
                if (ImGui::IsKeyDown(ImGuiKey_S)) move -= flatForward;
                if (ImGui::IsKeyDown(ImGuiKey_D)) move -= right;
                if (ImGui::IsKeyDown(ImGuiKey_A)) move += right;
                // 寄っている時でも動けるよう下限速度を設ける。
                const float speed = std::max(m_camera.distance * 0.02f, 6.0f);
                m_camera.target += move * speed;
            }
        }
    }

    // 復活地点のギズモ(RespawnZone 選択中のみ)を先に処理する。こちらに触れている/掴んでいる間は
    // 範囲のギズモ・選択・本体ドラッグを反応させない(2つのギズモが重なっても片方だけが動く)。
    // ステージオブジェクトの丸いハンドル(クリックで選択 / ドラッグで移動)を最優先で処理する。
    const bool objectHandleBusy = HandleSceneViewObjectInput(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered);
    DrawAndHandleRespawnPointGizmo(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered && !objectHandleBusy);
    const bool respawnGizmoBusy = m_respawnDrag.active || (m_respawnGizmoHoverHandle >= 0) || objectHandleBusy;

    // ギズモ(描画 + 当たり + ドラッグ)
    DrawAndHandleGizmo(view, projection, imageMin, imageSize.x, imageSize.y, localX, localY, hovered && !respawnGizmoBusy);

    // ギズモを掴んでいない時のみ、クリック=選択 / ドラッグ=本体 XZ 移動。
    // Q(Hand)ツール中はパン専用なので選択も本体ドラッグもしない。
    const bool gizmoHovered = (m_gizmoHoverHandle >= 0) || respawnGizmoBusy;
    if (!m_handToolActive && !m_gizmoDrag.active && !gizmoHovered
        && hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::GetIO().KeyAlt) {
        const bool ctrlHeld = ImGui::GetIO().KeyCtrl;
        PickPieceAt(localX, localY, imageSize.x, imageSize.y, view, projection);
        if (ctrlHeld && m_selected) {
            // Ctrl+クリック = 印選択のトグル(グループ化候補)。選択自体は動かさない。
            ToggleMark(PieceId(m_selected));
            m_bodyDragging = false;
        }
        else {
            m_bodyDragging = (m_selected != nullptr);
        }
        m_bodyDragUndoPushed = false;
    }
    if (!m_handToolActive && m_bodyDragging && !m_gizmoDrag.active && !m_respawnDrag.active && m_selected && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f)) {
        if (!CanEditNow()) {
            if (!m_bodyDragUndoPushed) { GuardEditDuringPlay(); }   // 初回だけ案内、以降はドラッグ無効
            m_bodyDragging = false;
        }
        else {
        if (!m_bodyDragUndoPushed) {
            PushUndo();   // F4: 本体ドラッグ開始時に 1 回だけ
            m_bodyDragUndoPushed = true;
        }
        Vector3 hit;
        if (RayToGroundPlane(localX, localY, imageSize.x, imageSize.y, view, projection,
                m_selected->GetPlacement().position.y, hit)) {
            MoveSelectedBodyTo(hit);
        }
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_bodyDragging = false;
    }

    HandleShortcuts(hovered);

    // 操作早見表とカメラ情報は、ツールバーの「?」が ON の時だけ画像の左上へ半透明で重ねて描く
    // (以前は画像の下に 4 行のフッターとして常時表示し、3D 表示の高さを 136px 削っていた)。
    // 選択状態はツールバーへ移した。
    if (m_showViewHelp) {
        char camLine[160];
        std::snprintf(camLine, sizeof(camLine), "cam dist %.0f  target %.0f/%.0f/%.0f%s",
            m_camera.distance, m_camera.target.x, m_camera.target.y, m_camera.target.z,
            imageAreaHovered ? "  [hover]" : "");
        // 狭い SceneView でも右端で切れないよう、短い行に分けて並べる。
        const char* lines[] = {
            "Q hand/pan  W move  E rotate  R scale  |  ESC cancel drag",
            "Alt+LMB orbit  Alt+WASD  MMB / Q+LMB pan  Wheel / RMB zoom",
            "W: arrows + plane + screen handles   E: rings (Y active)",
            "R: axis cubes + uniform cube   |   Del  Ctrl+D  Ctrl+C/V",
            camLine,
        };
        const int lineCount = static_cast<int>(sizeof(lines) / sizeof(lines[0]));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float lineH = ImGui::GetTextLineHeightWithSpacing();
        const ImVec2 pad(6.0f, 4.0f);
        float maxW = 0.0f;
        for (const char* l : lines) {
            maxW = std::max(maxW, ImGui::CalcTextSize(l).x);
        }
        const ImVec2 boxMin(imageMin.x + 4.0f, imageMin.y + 4.0f);
        const ImVec2 boxMax(boxMin.x + maxW + pad.x * 2.0f,
            boxMin.y + lineH * static_cast<float>(lineCount) + pad.y * 2.0f);
        dl->PushClipRect(imageMin, ImVec2(imageMin.x + imageSize.x, imageMin.y + imageSize.y), true);
        dl->AddRectFilled(boxMin, boxMax, IM_COL32(0, 0, 0, 150), 4.0f);
        for (int i = 0; i < lineCount; ++i) {
            dl->AddText(ImVec2(boxMin.x + pad.x, boxMin.y + pad.y + lineH * static_cast<float>(i)),
                IM_COL32(230, 230, 230, 255), lines[i]);
        }
        dl->PopClipRect();
    }

    ImGui::End();
}

void StageEditorController::DrawGameViewPanel()
{
    const PanelRect& rect = m_layout.gameView;
    if (rect.w < 1.0f || rect.h < 1.0f) {
        m_gameViewFocused = false;   // 隠れている間はゲーム入力を GameView へ渡さない
        return;
    }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("GameView###StageEditerGameView", nullptr, kPanelFlags);

    m_gameViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageW = std::max(64, static_cast<int>(avail.x));
    const int imageH = std::max(64, static_cast<int>(avail.y - kGameViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageW), static_cast<float>(imageH));

    const Vector3 eye = CameraManager::GetActiveCameraPosition();
    const Vector3 lookAt = CameraManager::GetActiveCameraLookat();
    const Matrix4x4 view = DirectX::XMMatrixLookAtLH(eye, lookAt, Vector3(0.0f, 1.0f, 0.0f));
    // [修正5] 垂直 FOV は system/camera.cpp と同じ 50 度(Fortnite 参照値)。
    //  アスペクトは GameView パネル自身の縦横比を使っているので、
    //  縦方向の画角＝キャラの写り方は実ゲームと一致する。
    const Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(CameraFov::GetDegrees()));

    EnsureTarget(m_gameTarget, imageW, imageH);
    RenderWorldInto(m_gameTarget, view, projection, 0);

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    if (m_gameTarget.srv) {
        ImGui::Image(reinterpret_cast<ImTextureID>(m_gameTarget.srv.Get()), imageSize);
    }
    else {
        ImGui::Dummy(imageSize);
    }

    // 本編の HUD(タイマー/照準/操作案内/Clear・GameOver)を、この GameView 画像の
    // 矩形へ重ねて描かせる。実描画は GameScene::OnDraw が Play 中に行う。
    // カメラ行列も渡す(編集セルのマウス投影は実画面ではなくこの矩形/射影で行う)。
    m_owner.SetGameUiViewport(imageMin.x, imageMin.y, imageSize.x, imageSize.y);
    m_owner.SetGameViewPickCamera(view, projection);

    // Pause 中はテキストUIを直接ドラッグで動かせる(移動・四隅で拡大縮小・上の丸で回転)。
    HandleTextUiGizmo(imageMin, imageSize);

    // フォーカス案内はツールバーの状態表示へ移した(以前はここに 1 行のフッター、高さ 44px)。

    ImGui::End();
}

void StageEditorController::DrawHierarchyPanel()
{
    const PanelRect& rect = m_layout.hierarchy;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Hierarchy###StageEditerHierarchy", nullptr, kPanelFlags);

    ImGui::Text("%s", StageDisplayName(m_owner.m_currentStageId));
    ImGui::Separator();

    // Hierarchy 外で選択が変わった時、その行を画面内へスクロールする(1 フレームだけ)。
    auto scrollHereIfPending = [&](bool isSelectedRow) {
        if (isSelectedRow && m_hierarchyScrollToSelection) {
            ImGui::SetScrollHereY(0.5f);
        }
    };

    // ピース行の右クリック メニュー(印 / グループ操作)。renamableId != 0 の Plain ピース専用。
    auto pieceContextMenu = [&](int pieceId) {
        if (pieceId == 0) return;
        if (ImGui::BeginPopupContextItem("##pcx")) {
            const bool marked = IsMarked(pieceId);
            if (ImGui::MenuItem(marked ? U8(u8"印を外す") : U8(u8"印を付ける"))) {
                ToggleMark(pieceId);
            }
            const int markCount = static_cast<int>(m_markedIds.size());
            if (ImGui::MenuItem(U8(u8"印を付けたピースをグループ化"), nullptr, false, markCount >= 1)) {
                GroupMarkedPieces();
            }
            if (GroupIdOfPiece(pieceId) != 0) {
                ImGui::Separator();
                if (ImGui::MenuItem(U8(u8"グループから外す"))) {
                    RemovePieceFromGroup(pieceId);
                }
            }
            ImGui::EndPopup();
        }
    };

    // ピース 1 行。renamableId != 0 ならダブルクリックでインライン リネームできる。
    auto pieceRow = [&](BuildingPieceComponent* c, int renamableId, const std::string& name) {
        const bool selectedHere = (c == m_selected) && !m_playerSelected && !m_stageManagerSelected;
        const bool marked = (renamableId != 0) && IsMarked(renamableId);
        ImGui::PushID(c);
        if (marked) ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 150, 40, 255));
        if (renamableId != 0 && m_renamingPieceId == renamableId) {
            ImGui::SetNextItemWidth(-1.0f);
            if (m_renameFocusPending) {
                ImGui::SetKeyboardFocusHere();   // 開始フレームだけ。毎フレームやるとフォーカスが外れない
                m_renameFocusPending = false;
            }
            if (ImGui::InputText("##rename", m_renameBuffer, sizeof(m_renameBuffer),
                    ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll)) {
                // 空文字なら自動名に戻す。
                if (m_renameBuffer[0] == '\0') {
                    m_pieceNames.erase(renamableId);
                }
                else {
                    m_pieceNames[renamableId] = m_renameBuffer;
                }
                m_renamingPieceId = 0;
                m_hierarchyDirty = true;
            }
            if (ImGui::IsItemDeactivated()) {
                m_renamingPieceId = 0;   // Esc / フォーカス外し
            }
        }
        else {
            char label[96];
            std::snprintf(label, sizeof(label), "%s##row", name.c_str());
            if (ImGui::Selectable(label, selectedHere)) {
                const bool ctrl = ImGui::GetIO().KeyCtrl;
                if (ctrl && renamableId != 0) {
                    ToggleMark(renamableId);   // Ctrl+クリック = 印トグル(選択は動かさない)
                }
                else {
                    m_selected = c;
                    m_selectedGroupId = 0;
                    m_playerSelected = false;
                    m_stageManagerSelected = false;
                }
            }
            scrollHereIfPending(selectedHere);
            if (renamableId != 0 && ImGui::IsItemHovered()
                && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                m_renamingPieceId = renamableId;
                m_renameFocusPending = true;
                std::snprintf(m_renameBuffer, sizeof(m_renameBuffer), "%s", name.c_str());
            }
            pieceContextMenu(renamableId);
        }
        if (marked) ImGui::PopStyleColor();
        ImGui::PopID();
    };

    ImGui::SeparatorText(U8(u8"シーン"));

    // ステージ全体の設定(制限時間・グリッド・厚み・Spawn/Goal の状態)。
    if (ImGui::Selectable("StageManager##hStageMgr", m_stageManagerSelected)) {
        m_selected = nullptr;
        m_playerSelected = false;
        m_stageManagerSelected = true;
    }
    scrollHereIfPending(m_stageManagerSelected);

    // 特殊オブジェクト(プレイヤー本体 / PlayerSpawn / Goal マーカー)を先頭にまとめて出す。
    // ここで選ぶ / SceneView でクリックする、どちらでも同じ選択状態になる。
    if (m_owner.m_playerObject) {
        if (ImGui::Selectable("Player##hPlayer", m_playerSelected)) {
            m_selected = nullptr;
            m_playerSelected = true;
            m_stageManagerSelected = false;
        }
        scrollHereIfPending(m_playerSelected);
    }
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto mit = m_pieceMarkers.find(id);
        if (mit == m_pieceMarkers.end() || mit->second == MarkerKind::None) {
            continue;
        }
        if (mit->second == MarkerKind::Goal) {
            // Goal は「足場」と「ゴールポール(旗)」の1組。どの行を選んでも Goal(足場)を選び、
            // 動かすと旗も付いて来る(SyncGoalFlagToMarker)。
            const bool selectedHere = (r.component == m_selected) && !m_playerSelected && !m_stageManagerSelected;
            ImGui::PushID(r.component);
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow
                | ImGuiTreeNodeFlags_SpanAvailWidth;
            if (selectedHere) flags |= ImGuiTreeNodeFlags_Selected;
            const bool open = ImGui::TreeNodeEx("##goalGroup", flags, "%s", PieceDisplayName(id).c_str());
            const auto selectGoal = [&]() {
                m_selected = r.component;
                m_selectedGroupId = 0;
                m_playerSelected = false;
                m_stageManagerSelected = false;
            };
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                selectGoal();
            }
            scrollHereIfPending(selectedHere);
            if (open) {
                if (ImGui::Selectable(U8(u8"足場##goalBase"), false)) selectGoal();
                if (ImGui::Selectable(U8(u8"ゴールポール(旗)##goalFlag"), false)) selectGoal();
                ImGui::TreePop();
            }
            ImGui::PopID();
            continue;
        }
        pieceRow(r.component, /*renamableId=*/0, PieceDisplayName(id));
    }

    // ステージオブジェクト(Gimmicks / UI / Guide)。
    DrawObjectHierarchy();

    ImGui::SeparatorText(U8(u8"グループ"));

    // --- 印選択の状態 + グループ化ボタン ---
    if (!m_markedIds.empty()) {
        ImGui::TextDisabled("%s%d", U8(u8"印: "), static_cast<int>(m_markedIds.size()));
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"グループ化"))) { GroupMarkedPieces(); }
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"印クリア"))) { ClearMarks(); }
    }
    if (m_groups.empty() && m_markedIds.empty()) {
        ImGui::TextDisabled("%s", U8(u8"(ピースを Ctrl+クリックで印 → 右クリックでグループ化)"));
    }

    // --- グループ(空の親)。ツリーで子ピースを畳める。行を選ぶとギズモがグループへ ---
    for (const SceneGroup& g : m_groups) {
        ImGui::PushID(g.id);
        const bool groupSelected = (m_selectedGroupId == g.id);
        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_OpenOnArrow
            | ImGuiTreeNodeFlags_SpanAvailWidth;
        if (groupSelected) flags |= ImGuiTreeNodeFlags_Selected;
        char glabel[96];
        std::snprintf(glabel, sizeof(glabel), "%s (%d)", PieceDisplayName(g.id).c_str(),
            static_cast<int>(g.childIds.size()));
        const bool open = ImGui::TreeNodeEx(glabel, flags);
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
            m_selected = nullptr;
            m_playerSelected = false;
            m_stageManagerSelected = false;
            m_selectedGroupId = g.id;
        }
        scrollHereIfPending(groupSelected);
        if (ImGui::BeginPopupContextItem("##gcx")) {
            const int markCount = static_cast<int>(m_markedIds.size());
            if (ImGui::MenuItem(U8(u8"印を付けたピースをこのグループへ"), nullptr, false, markCount >= 1)) {
                // 印を既存グループへ移す = 一旦グループ化してから統合、ではなく直接追加。
                PushUndo();
                m_hierarchyDirty = true;
                for (int mid : m_markedIds) {
                    BuildingPieceComponent* mc = PieceById(mid);
                    if (!mc || mc->GetPlacement().isEditable) continue;
                    for (SceneGroup& gg : m_groups) {
                        gg.childIds.erase(std::remove(gg.childIds.begin(), gg.childIds.end(), mid), gg.childIds.end());
                    }
                    if (SceneGroup* dst = FindGroup(g.id)) dst->childIds.push_back(mid);
                }
                m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
                    [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
                if (SceneGroup* dst = FindGroup(g.id)) RecomputeGroupPivot(*dst);
                ClearMarks();
            }
            if (ImGui::MenuItem(U8(u8"グループを解除"))) {
                UngroupGroup(g.id);
                ImGui::EndPopup();
                ImGui::PopID();
                if (open) ImGui::TreePop();
                continue;
            }
            ImGui::EndPopup();
        }
        if (open) {
            for (int cid : g.childIds) {
                if (BuildingPieceComponent* c = PieceById(cid)) {
                    pieceRow(c, /*renamableId=*/cid, PieceDisplayName(cid));
                }
            }
            ImGui::TreePop();
        }
        ImGui::PopID();
    }

    ImGui::SeparatorText(U8(u8"ステージ素材"));

    // --- ステージ素材(Plain 壁/床/階段)でグループに属さないもの。ダブルクリックでリネーム可 ---
    int shown = 0;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
            continue;   // マーカーは上でまとめて出した
        }
        if (GroupIdOfPiece(id) != 0) {
            continue;   // グループの子は上のツリーで出した
        }
        ++shown;
        pieceRow(r.component, /*renamableId=*/id, PieceDisplayName(id));
    }
    if (shown == 0) {
        ImGui::TextDisabled("%s", m_groups.empty()
            ? U8(u8"(ステージ素材なし)") : U8(u8"(全てグループに所属)"));
    }

    // --- 編集ピース(F で穴を開けられる壁/床)。id が安定しないので gridCoord 表示・
    //     リネーム/グループ化は不可。選択のみ ---
    bool editableHeader = false;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.placement.isEditable || !r.component) {
            continue;
        }
        if (!editableHeader) {
            ImGui::SeparatorText(U8(u8"編集ピース"));
            editableHeader = true;
        }
        const char* base = U8(u8"編集ピース");
        switch (r.placement.type) {
        case BuildingType::Wall:   base = U8(u8"編集壁");   break;
        case BuildingType::Floor:  base = U8(u8"編集床");   break;
        case BuildingType::Stairs: base = U8(u8"編集階段"); break;
        default: break;
        }
        const BuildingGridCoord& gc = r.placement.gridCoord;
        char label[96];
        std::snprintf(label, sizeof(label), "%s (%d,%d,%d)##e%p",
            base, gc.x, gc.y, gc.z, static_cast<const void*>(r.component));
        const bool sel = (r.component == m_selected) && !m_playerSelected && !m_stageManagerSelected;
        if (ImGui::Selectable(label, sel)) {
            m_selected = r.component;
            m_playerSelected = false;
            m_stageManagerSelected = false;
        }
        scrollHereIfPending(sel);
    }

    // 今フレームでスクロール要求を消費した(対象行が無くても立てっぱなしにしない)。
    m_hierarchyScrollToSelection = false;

    // Hierarchy で選んだ直後に F でフォーカスできるよう、Hierarchy に触れているかを覚えておく。
    m_hierarchyActive = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)
        || ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);

    ImGui::End();
}

void StageEditorController::DrawInspectorPanel()
{
    const PanelRect& rect = m_layout.inspector;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Inspector###StageEditerInspector", nullptr, kPanelFlags);

    // ステージオブジェクト(迫る壁・とげ・テキストUI など)を選んでいる場合。
    if (IsObjectSelected()) {
        DrawObjectInspector();
        ImGui::End();
        return;
    }

    // Hierarchy の "StageManager" を選択している場合は、ステージ全体の設定を出す。
    if (m_stageManagerSelected) {
        DrawStageManagerInspector();
        ImGui::End();
        return;
    }

    // Play 中にプレイヤー本体を選択している場合は、プレイヤーパラメータを出す。
    if (m_playerSelected) {
        ImGui::Text("Object : Player");
        ImGui::Separator();
        m_owner.DrawPlayerParametersEditor();
        ImGui::End();
        return;
    }

    // グループ(空の親)を選択している場合。
    if (m_selectedGroupId != 0) {
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) {
            m_selectedGroupId = 0;
        }
        else {
            char nameBuf[64];
            std::snprintf(nameBuf, sizeof(nameBuf), "%s", PieceDisplayName(g->id).c_str());
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText(U8(u8"名前"), nameBuf, sizeof(nameBuf))) {
                if (nameBuf[0] == '\0') m_pieceNames.erase(g->id);
                else m_pieceNames[g->id] = nameBuf;
                m_hierarchyDirty = true;
            }
            ImGui::Text("%s%s", U8(u8"種類    : "), U8(u8"グループ(空の親)"));
            ImGui::Text("Pivot   : %.0f / %.0f / %.0f", g->pivot.x, g->pivot.y, g->pivot.z);
            ImGui::Text("Yaw     : %d", g->yawQuarterTurns);
            ImGui::Text("%s%d", U8(u8"子ピース: "), static_cast<int>(g->childIds.size()));
            ImGui::Separator();
            ImGui::TextDisabled("%s", U8(u8"W 移動 / E 回転 で子ごと動かせます"));
            if (ImGui::Button(U8(u8"ピボットを子の中心へ"), ImVec2(-1, 0))) {
                PushUndo();
                RecomputeGroupPivot(*g);
                m_hierarchyDirty = true;
            }
            if (ImGui::Button(U8(u8"グループを解除"), ImVec2(-1, 0))) {
                UngroupGroup(m_selectedGroupId);
            }
            ImGui::End();
            return;
        }
    }

    if (!m_selected) {
        ImGui::TextDisabled("No piece selected");
        ImGui::End();
        return;
    }

    const BuildingPiecePlacement placement = m_selected->GetPlacement();
    const int id = PieceId(m_selected);
    const bool isMarkerPiece = [&] {
        const auto mit = m_pieceMarkers.find(id);
        return mit != m_pieceMarkers.end() && mit->second != MarkerKind::None;
    }();

    if (id != 0 && !isMarkerPiece && !placement.isEditable) {
        // Plain ピース: 名前を Inspector からも編集できる。
        char nameBuf[64];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", PieceDisplayName(id).c_str());
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::InputText(U8(u8"名前"), nameBuf, sizeof(nameBuf))) {
            if (nameBuf[0] == '\0') { m_pieceNames.erase(id); }
            else { m_pieceNames[id] = nameBuf; }
            m_hierarchyDirty = true;
        }
    }
    else if (isMarkerPiece) {
        const auto mit = m_pieceMarkers.find(id);
        ImGui::Text("Object ID : %s (id %d)", MarkerName(mit->second), id);
    }
    else if (placement.isEditable) {
        const BuildingGridCoord& gc = placement.gridCoord;
        ImGui::Text("Object    : %s (%d,%d,%d)", U8(u8"編集ピース"), gc.x, gc.y, gc.z);
    }
    else {
        ImGui::Text("Object ID : %s", PieceDisplayName(id).c_str());
    }
    ImGui::Text("Type      : %s", TypeName(placement.type));
    ImGui::Text("Position  : %.0f / %.0f / %.0f", placement.position.x, placement.position.y, placement.position.z);
    ImGui::Text("Yaw / Size: %d  /  %.0f %.0f %.0f", placement.yawQuarterTurns,
        placement.size.x, placement.size.y, placement.size.z);

    // Play 中(未 Pause)は値の閲覧だけ。編集ウィジェットは出さず、案内ボタンを出す。
    if (!CanEditNow()) {
        ImGui::Separator();
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "%s", U8(u8"PLAYING : 編集するには Pause"));
        if (ImGui::Button(U8(u8"Pause して編集する"), ImVec2(-1, 0))) {
            SetEditorPaused(true);
            ShowToast(U8(u8"Pause しました。ギズモ / Palette / 削除が使えます（Resume で再開）"));
        }
        ImGui::End();
        return;
    }

    // Marker(none / PlayerSpawn / Goal / RespawnZone) ... F11 ステージチェック用
    MarkerKind mk = MarkerKind::None;
    {
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end()) mk = mit->second;
        const char* items[] = { "None", "PlayerSpawn", "Goal", "RespawnZone" };
        int cur = static_cast<int>(mk);
        if (ImGui::Combo("Marker", &cur, items, 4)) {
            PushUndo();
            mk = static_cast<MarkerKind>(cur);
            m_pieceMarkers[id] = mk;
            // isMarker/isRespawnZone は実際の判定・保存に使う本体のフラグなので、
            // Marker の選択に合わせて BuildingPiecePlacement 側も更新する。
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.isMarker = (mk != MarkerKind::None);
            p.isRespawnZone = (mk == MarkerKind::RespawnZone);
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "Marker changed");
        }
    }

    if (mk == MarkerKind::RespawnZone) {
        const BuildingPiecePlacement& current = m_selected->GetPlacement();
        float respawn[3] = { current.respawnPoint.x, current.respawnPoint.y, current.respawnPoint.z };
        if (ImGui::DragFloat3("Respawn Point", respawn, 1.0f)) {
            BuildingPiecePlacement p = current;
            p.respawnPoint = Vector3(respawn[0], respawn[1], respawn[2]);
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "");
        }
        if (ImGui::IsItemActivated()) { PushUndo(); }
        ImGui::TextDisabled(U8(u8"チェックポイント: 範囲(下のPosition/Size)に入ると、以後やられた時はこの復活地点から再開"));
        ImGui::TextDisabled(U8(u8"範囲とは独立して動かせます。範囲に入っても死にません"));
        ImGui::TextDisabled(U8(u8"SceneView: 紫の枠=範囲 / 緑の十字と柱=復活地点 (GameViewには出ません)"));
        // 地面(y=0)より下だと SceneView の目印が床に隠れて見えず、復活しても地面へ押し戻される
        // (9/14 依頼者の操作で Y=-344 になっていた)。落下死の高さ(-400)に近いと復活直後にまた死ぬ。
        if (current.respawnPoint.y < -1.0f) {
            ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.2f, 1.0f), U8(u8"復活地点が地面より下です (Y=%.0f)"), current.respawnPoint.y);
        }

        // 数値だけでは場所が分からないため、見に行く / 置き直すボタンを添える。
        const auto setRespawnPoint = [&](const Vector3& point) {
            PushUndo();
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.respawnPoint = point;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Inspector", "Respawn Point");
        };
        // Inspector は幅が狭いので、ボタンは横に並べず1行に1つ(全幅)にする。
        if (ImGui::Button(U8(u8"復活地点へカメラを寄せる"), ImVec2(-1.0f, 0.0f))) {
            FocusCameraOn(m_selected->GetPlacement().respawnPoint);
        }
        if (ImGui::Button(U8(u8"カメラ注視点に置く"), ImVec2(-1.0f, 0.0f))) {
            setRespawnPoint(m_camera.target);
        }
        if (ImGui::Button(U8(u8"範囲の底の中央に戻す"), ImVec2(-1.0f, 0.0f))) {
            const BuildingPiecePlacement& zone = m_selected->GetPlacement();
            setRespawnPoint(Vector3(zone.position.x, zone.position.y - zone.size.y * 0.5f + 8.0f, zone.position.z));
        }
        // 自動では下ろさない(9/14 依頼者と合意)。必要な時だけこのボタンで真下の床/地面の上面へ。
        if (ImGui::Button(U8(u8"真下の床に下ろす"), ImVec2(-1.0f, 0.0f))) {
            if (!DropSelectedRespawnPointToFloor()) {
                AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 復活地点の真下に床が見つかりませんでした。"));
            }
        }
    }
    ImGui::Separator();

    float pos[3] = { placement.position.x, placement.position.y, placement.position.z };
    if (ImGui::DragFloat3("Position", pos, 1.0f)) {
        BuildingPiecePlacement p = placement;
        p.position = Vector3(pos[0], pos[1], pos[2]);
        if (!p.isRespawnZone) {   // リスポーンゾーンは範囲なので補正しない(ApplyPlacement と同じ)
            ClampPlacementToPlatform(p);        // 足場より下は不可
            ResolveFloorStack(p, m_selected);   // 同じ高さの床/足場に重ねない
        }
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "");
        if (p.isEditable) { m_rootCheckDirty = true; }
    }
    if (ImGui::IsItemActivated()) { PushUndo(); }

    int yaw = placement.yawQuarterTurns;
    if (ImGui::SliderInt("Yaw (x90)", &yaw, 0, 3)) {
        const int delta = (((yaw - placement.yawQuarterTurns) % 4) + 4) % 4;
        if (delta != 0) {
            RotateSelected(delta);
        }
    }

    float size[3] = { placement.size.x, placement.size.y, placement.size.z };
    if (ImGui::DragFloat3("Size", size, 1.0f, 4.0f, 4000.0f, "%.0f")) {
        BuildingPiecePlacement p = placement;
        p.size = Vector3(std::max(4.0f, size[0]), std::max(4.0f, size[1]), std::max(4.0f, size[2]));
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "");
    }
    if (ImGui::IsItemActivated()) { PushUndo(); }

    ImGui::Separator();
    if (ImGui::Button("Snap To Grid")) {
        PushUndo();
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        BuildingPiecePlacement p = placement;
        const int lvl = std::max(0, static_cast<int>(std::lround(p.position.y / g - 0.5f)));
        if (p.type == BuildingType::Wall) {
            // 壁は「線に乗る軸 + セル中心軸 + 階の中央」の正しいスロットへ。
            BuildingGridCoord wc = m_owner.WorldPositionToGridCoord(p.position, lvl, p.yawQuarterTurns);
            p.gridCoord = wc;
            p.position = m_owner.GridCoordToWallWorldPosition(wc, p.yawQuarterTurns);
        }
        else if (p.type == BuildingType::Stairs) {
            p.position.x = (std::floor(p.position.x / g) + 0.5f) * g;
            p.position.z = (std::floor(p.position.z / g) + 0.5f) * g;
            p.position.y = static_cast<float>(lvl) * g + g * 0.5f;
        }
        else {
            p.position.x = std::round(p.position.x / g) * g;
            p.position.z = std::round(p.position.z / g) * g;
        }
        ClampPlacementToPlatform(p);
        ResolveFloorStack(p, m_selected);
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Inspector", "Snap To Grid");
        if (p.isEditable) { m_rootCheckDirty = true; }
    }
    ImGui::SameLine();
    if (ImGui::Button("Delete")) { DeleteSelected(); }
    ImGui::SameLine();
    if (ImGui::Button("Duplicate")) { DuplicateSelected(); }

    ImGui::End();
}

// Hierarchy の "StageManager" 選択時: ステージ全体の設定をまとめて出す。
//  ステージ全体の設定(制限時間) と PlayerSpawn / Goal の状態をまとめて出す。
void StageEditorController::DrawStageManagerInspector()
{
    ImGui::Text("Object : StageManager");
    ImGui::TextDisabled("%s", StageDisplayName(m_owner.m_currentStageId));
    ImGui::Separator();

    // ---- 制限時間(タイマー) ----
    ImGui::SeparatorText("Timer");
    // OFF(既定)の間はタイマーを表示も計算もしない(ライフ制のみ)。切り替えたらすぐ保存する。
    const bool timerToggled = ImGui::Checkbox(U8(u8"タイマーを使う"), &m_owner.m_stageTimerEnabled);
    float timeLimit = m_owner.m_stageTimeLimitSeconds;
    if (ImGui::DragFloat("Time Limit (s)", &timeLimit, 0.5f, 1.0f, 300.0f, "%.0f")) {
        m_owner.m_stageTimeLimitSeconds = std::clamp(timeLimit, 1.0f, 300.0f);
    }
    const bool timeCommitted = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::TextDisabled("%s", U8(u8"Play / ReStart で反映"));
    if (ImGui::Button("ReStart Stage")) {
        m_owner.RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Settings") || timeCommitted || timerToggled) {
        m_owner.SaveDebugSettings();
    }

    // ---- カメラ演出(ギミックフォーカスカメラ)。資料の Before/After 撮影用。切り替えたらすぐ保存する ----
    ImGui::SeparatorText(U8(u8"カメラ演出"));
    if (ImGui::Checkbox(U8(u8"ギミックフォーカスカメラを使う"), &m_owner.m_cameraCueEnabled)) {
        m_owner.SaveDebugSettings();
    }
    ImGui::SetItemTooltip("%s", U8(u8"OFF にすると CAM_INTRO / CAM_BRACE などのカメラ演出が再生されなくなります。\n"
                                      u8"ステージのファイルは変わりません。撮影が終わったら ON に戻してください。"));

    // ---- ライフ制(既定3。0でゲームオーバー) ----
    ImGui::SeparatorText("Lives");
    int lifeStock = m_owner.m_lifeStock;
    if (ImGui::DragInt("Life Stock", &lifeStock, 0.1f, 1, 9)) {
        m_owner.m_lifeStock = std::clamp(lifeStock, 1, 9);
    }
    const bool lifeStockCommitted = ImGui::IsItemDeactivatedAfterEdit();
    ImGui::SameLine();
    ImGui::TextDisabled("(Now: %d)", m_owner.m_livesRemaining);
    ImGui::TextDisabled("%s", U8(u8"Play / ReStart で反映"));
    if (ImGui::Button("ReStart Stage##Lives")) {
        m_owner.RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save Settings##Lives") || lifeStockCommitted) {
        m_owner.SaveDebugSettings();
    }
    // 資料の Before/After 撮影用。OFF でやられた時の死因表示と待ち時間を無くす(従来どおり即座に戻る。保存しない)。
    ImGui::Checkbox(U8(u8"死因表示 / 待ち時間 (Before-After 撮影用)"), &m_owner.m_deathFeedbackEnabled);

    // ---- PlayerSpawn / Goal マーカーの状態 ----
    ImGui::SeparatorText("Markers");
    const BuildingPieceComponent* spawnPiece = nullptr;
    const BuildingPieceComponent* goalPiece = nullptr;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component) continue;
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit == m_pieceMarkers.end()) continue;
        if (mit->second == MarkerKind::PlayerSpawn) spawnPiece = r.component;
        else if (mit->second == MarkerKind::Goal) goalPiece = r.component;
    }
    ImGui::Text("PlayerSpawn : %s", spawnPiece ? "placed" : "MISSING");
    if (spawnPiece) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Select##spawn")) {
            m_selected = const_cast<BuildingPieceComponent*>(spawnPiece);
            m_playerSelected = false;
            m_stageManagerSelected = false;
            FocusCameraOn(spawnPiece->GetPlacement().position);
        }
    }
    else if (ImGui::SmallButton("Add PlayerSpawn")) {
        if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::PlayerSpawn);
    }
    ImGui::Text("Goal        : %s", goalPiece ? "placed" : "MISSING");
    if (goalPiece) {
        ImGui::SameLine();
        if (ImGui::SmallButton("Select##goal")) {
            m_selected = const_cast<BuildingPieceComponent*>(goalPiece);
            m_playerSelected = false;
            m_stageManagerSelected = false;
            FocusCameraOn(goalPiece->GetPlacement().position);
        }
    }
    else if (ImGui::SmallButton("Add Goal")) {
        if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::Goal);
    }
}

void StageEditorController::DrawPalettePanel()
{
    const PanelRect& rect = m_layout.palette;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Object / Asset Palette###StageEditerPalette", nullptr, kPanelFlags);

    ImGui::TextDisabled("Add at camera focus:");
    if (m_playing && !m_editorPaused) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.2f, 1.0f), "%s", U8(u8"PLAYING : 追加するには Pause"));
    }
    ImGui::SeparatorText("Stage");
    if (ImGui::Button("Plain Wall", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Wall); }
    if (ImGui::Button("Plain Floor", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Floor); }
    if (ImGui::Button("Plain Stairs", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Stairs); }
    ImGui::SeparatorText(U8(u8"編集可能 (Play中に F で編集)"));
    if (ImGui::Button("Editable Wall", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Wall, true); }
    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", U8(u8"Play 中に F キーで 3x3 の穴を開けられる壁")); }
    if (ImGui::Button("Editable Floor", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAdd(BuildingType::Floor, true); }
    if (ImGui::IsItemHovered()) { ImGui::SetTooltip("%s", U8(u8"Play 中に F キーで編集できる床")); }

    DrawObjectPalette();

    ImGui::SeparatorText("Marker");
    if (ImGui::Button("PlayerSpawn", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::PlayerSpawn); }
    if (ImGui::Button("Goal", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::Goal); }
    if (ImGui::Button("RespawnZone", ImVec2(-1, 0))) { if (GuardEditDuringPlay()) PaletteAddMarker(MarkerKind::RespawnZone); }

    ImGui::End();
}

void StageEditorController::DrawConsolePanel()
{
    const PanelRect& rect = m_layout.console;
    if (rect.w < 1.0f || rect.h < 1.0f) { return; }   // 最大化中は Console を描かない
    ImGui::SetNextWindowPos(ImVec2(rect.x, rect.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(rect.w, rect.h), ImGuiCond_Always);
    ImGui::Begin("Console / Debug###StageEditerConsole", nullptr, kPanelFlags);

    ImGui::BeginDisabled(m_playing);
    if (ImGui::SmallButton("Run Stage Check")) {
        ExecuteStageCheck();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear")) {
        m_console.clear();
    }
    ImGui::Separator();

    // ステージチェック結果(クリックで対象ピースを選択 + カメラ Focus)。
    if (m_stageCheckRun) {
        ImGui::TextDisabled("Stage Check: %d issue(s)", static_cast<int>(m_lastIssues.size()));
        for (std::size_t i = 0; i < m_lastIssues.size(); ++i) {
            const StageIssue& issue = m_lastIssues[i];
            ImVec4 col = (issue.level == StageIssue::Level::Error)
                ? ImVec4(1.0f, 0.42f, 0.42f, 1.0f)
                : (issue.level == StageIssue::Level::Warning)
                    ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f)
                    : ImVec4(0.75f, 0.75f, 0.75f, 1.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            char label[192];
            std::snprintf(label, sizeof(label), "[!] %s##issue%zu", issue.message.c_str(), i);
            if (ImGui::Selectable(label)) {
                SelectAndFocusIssue(static_cast<int>(i));
            }
            ImGui::PopStyleColor();
            if (!issue.suggestedFix.empty()) {
                ImGui::SameLine();
                ImGui::PushID(static_cast<int>(i));
                if (ImGui::SmallButton("Fix")) {
                    ApplyStageCheckFix(static_cast<int>(i));
                }
                ImGui::PopID();
                ImGui::SameLine();
                ImGui::TextDisabled("(%s)", issue.suggestedFix.c_str());
            }
        }
        ImGui::Separator();
    }

    for (const ConsoleLine& line : m_console) {
        ImVec4 col = (line.level == StageIssue::Level::Error)
            ? ImVec4(1.0f, 0.42f, 0.42f, 1.0f)
            : (line.level == StageIssue::Level::Warning)
                ? ImVec4(1.0f, 0.85f, 0.35f, 1.0f)
                : ImVec4(0.82f, 0.82f, 0.82f, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::TextWrapped("%s", line.text.c_str());
        ImGui::PopStyleColor();
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::End();
}

void StageEditorController::DrawApplyModal()
{
    if (m_applyModalOpen) {
        ImGui::OpenPopup(U8(u8"ステージ本体へ反映###ApplyToStageConfirm"));
        if (!m_applyRowsBuilt) {
            BuildApplyRows();
            m_applyRowsBuilt = true;
        }
    }

    ImGui::SetNextWindowSize(ImVec2(560.0f, 0.0f), ImGuiCond_Appearing);
    if (ImGui::BeginPopupModal(U8(u8"ステージ本体へ反映###ApplyToStageConfirm"), &m_applyModalOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextWrapped("%s", U8(u8"実行中シーンの編集を Edit Scene（StageLayout.txt）へ書き込みます。チェックした変更のみが対象です。"));
        ImGui::Separator();
        ImGui::Text(U8(u8"対象ステージ : %s"), StageDisplayName(m_owner.m_currentStageId));
        ImGui::Text(U8(u8"ピース変更数 : %d"), static_cast<int>(m_applyRows.size()));
        ImGui::Text(U8(u8"グループ / 名前 : %s"),
            m_hierarchyDirty ? U8(u8"変更あり(StageLayout.hierarchy.txt へ保存)") : U8(u8"変更なし"));
        if (m_owner.PersistsEditablePieces()) {
            const std::string label = std::string(U8(u8"編集できるピース(")) + std::to_string(CountPersistableEditablePieces())
                + U8(u8" 個)も保存する##applyEditable");
            ImGui::Checkbox(label.c_str(), &m_applyIncludeEditable);
            ImGui::SetItemTooltip("%s", U8(u8"F で穴を開けられる壁/床。Play 中に建てた壁と開けた穴は保存しない"));
        }
        if (m_owner.UsesStageObjects()) {
            const std::string label = std::string(U8(u8"ステージオブジェクト(迫る壁・とげ・テキストUI など)を保存する")) + (IsObjectsDirty() ? U8(u8"  [変更あり]") : "") + "##applyObjects";
            ImGui::Checkbox(label.c_str(), &m_applyIncludeObjects);
            ImGui::SetItemTooltip("%s", U8(u8"<レイアウト名>.objects.txt へ書く。スタート/ゴールのマーカーの位置もここへ保存する"));
        }
        if (ImGui::SmallButton("Select All")) { for (auto& r : m_applyRows) r.checked = true; }
        ImGui::SameLine();
        if (ImGui::SmallButton("Select None")) { for (auto& r : m_applyRows) r.checked = false; }
        ImGui::SameLine();
        if (ImGui::SmallButton(U8(u8"全体を Focus"))) { FocusCameraOnApplyRows(); }
        ImGui::TextDisabled("%s", U8(u8"※ この Window を開いている間、保存対象は SceneView で赤枠表示されます。"));
        ImGui::Separator();

        if (m_applyRows.empty()) {
            ImGui::TextDisabled("%s", m_hierarchyDirty
                ? U8(u8"ピースの座標変更はありません(グループ / 名前だけ保存されます)。")
                : U8(u8"反映できる編集はありません。"));
        }

        ImGui::BeginChild("##applyrows", ImVec2(540.0f, std::min(360.0f, 40.0f + m_applyRows.size() * 96.0f)), true);
        for (std::size_t i = 0; i < m_applyRows.size(); ++i) {
            ApplyRow& row = m_applyRows[i];
            ImGui::PushID(static_cast<int>(i));
            ImGui::Checkbox("##chk", &row.checked);
            ImGui::SameLine();
            ImGui::TextUnformatted(row.label.c_str());

            if (row.type == ChangeType::Modified) {
                if (row.posChanged) {
                    ImGui::BulletText("Position");
                    ImGui::Text("   Before %.1f / %.1f / %.1f", row.before.position.x, row.before.position.y, row.before.position.z);
                    ImGui::Text("   After  %.1f / %.1f / %.1f", row.after.position.x, row.after.position.y, row.after.position.z);
                    ImGui::Text("   Delta  %+.1f / %+.1f / %+.1f",
                        row.after.position.x - row.before.position.x,
                        row.after.position.y - row.before.position.y,
                        row.after.position.z - row.before.position.z);
                }
                if (row.yawChanged) {
                    ImGui::BulletText("Rotation  Before yaw %d  ->  After yaw %d", row.before.yawQuarterTurns, row.after.yawQuarterTurns);
                }
                if (row.sizeChanged) {
                    ImGui::BulletText("Scale");
                    ImGui::Text("   Before %.0f / %.0f / %.0f", row.before.size.x, row.before.size.y, row.before.size.z);
                    ImGui::Text("   After  %.0f / %.0f / %.0f", row.after.size.x, row.after.size.y, row.after.size.z);
                }
            }
            else if (row.type == ChangeType::Added) {
                ImGui::BulletText("Position %.1f / %.1f / %.1f  yaw %d  size %.0f/%.0f/%.0f",
                    row.after.position.x, row.after.position.y, row.after.position.z, row.after.yawQuarterTurns,
                    row.after.size.x, row.after.size.y, row.after.size.z);
            }
            else {
                ImGui::BulletText(U8(u8"削除時の値: %.1f / %.1f / %.1f  yaw %d"),
                    row.before.position.x, row.before.position.y, row.before.position.z, row.before.yawQuarterTurns);
            }
            if (!row.source.empty()) ImGui::Text(U8(u8"   要因 : %s"), row.source.c_str());
            if (!row.reason.empty()) ImGui::Text(U8(u8"   理由 : %s"), row.reason.c_str());

            ImGui::SameLine();
            if (ImGui::SmallButton("Focus")) {
                const Vector3 t = (row.type == ChangeType::Deleted) ? row.before.position : row.after.position;
                FocusCameraOn(t);
            }
            ImGui::Separator();
            ImGui::PopID();
        }
        ImGui::EndChild();

        if (ImGui::Button("Apply To Stage", ImVec2(150.0f, 0.0f))) {
            ConfirmApply();
            m_applyModalOpen = false;
            m_applyRowsBuilt = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            AddLog("[StageEditer] Apply canceled. StageLayout.txt was not changed.");
            m_applyModalOpen = false;
            m_applyRowsBuilt = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

// =============================================================
//  その他
// =============================================================
void StageEditorController::HandleShortcuts(bool sceneViewHovered)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) {
        return;
    }
    // ツール切替はパネル hover 中のみ(ゲームの WASD と競合させない)。Play 中は
    // Pause している時だけ(未 Pause は WASD がゲーム移動なので触らない)。
    // Alt 押下中は WASD がカメラ移動用なので W/E/R のモード切替は無効にする。
    if (sceneViewHovered && CanEditNow() && !io.KeyAlt) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) m_handToolActive = true;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) { m_gizmoMode = GizmoMode::Translate; m_handToolActive = false; }
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) { m_gizmoMode = GizmoMode::Rotate;    m_handToolActive = false; }
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) { m_gizmoMode = GizmoMode::Scale;     m_handToolActive = false; }
    }

    // F: 選択中の Object / Player / ギミックへオービットカメラを寄せる(非破壊なので Play 中でも可)。
    // SceneView の上か、Hierarchy に触れている時(Hierarchy で選んだ直後)に拾う。Ctrl/Alt 併用時は別操作なので拾わない。
    if ((sceneViewHovered || m_hierarchyActive) && !io.KeyCtrl && !io.KeyAlt
        && ImGui::IsKeyPressed(ImGuiKey_F, false)
        && (m_selected || m_playerSelected || IsObjectSelected())) {
        FocusOrbitCameraOnSelection();
    }

    // Esc: 印選択をクリア(ギズモ ドラッグ中は DrawAndHandleGizmo 側が先に消費する)。
    if (!m_gizmoDrag.active && !m_markedIds.empty()
        && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ClearMarks();
    }

    // Ctrl+G: 印を付けたピースをグループ化。
    if (io.KeyCtrl && sceneViewHovered && !m_markedIds.empty()
        && ImGui::IsKeyPressed(ImGuiKey_G, false)) {
        GroupMarkedPieces();
    }

    const bool ctrl = io.KeyCtrl;
    // 編集キー。Play 中(未 Pause)に押したら案内を出す(sceneViewHovered の時だけ拾う)。
    if (m_selected && sceneViewHovered) {
        const bool del = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
        const bool dup = ctrl && ImGui::IsKeyPressed(ImGuiKey_D, false);
        const bool cpy = ctrl && ImGui::IsKeyPressed(ImGuiKey_C, false);
        if (del || dup) {
            if (GuardEditDuringPlay()) { if (del) DeleteSelected(); else DuplicateSelected(); }
        }
        else if (cpy) {
            CopySelected();   // コピーは非破壊なので Play 中でも可
        }
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_V, false) && sceneViewHovered) {
        if (GuardEditDuringPlay()) PasteClipboard();
    }

    // F4: Undo / Redo(Play 中でも可)
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) Undo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) Redo();

}

void StageEditorController::RequestPlay()
{
    m_playStartSnapshot = CaptureSnapshot();   // F3: Revert Runtime Edit の復元先
    m_hasPlayStartSnapshot = true;
    PushMarkerOverridesToGame();               // PlayerSpawn / Goal マーカーをゲームへ反映
    m_owner.EnterEditorPlay();
    m_playing = true;
    m_editorPaused = false;
    m_stepFrames = 0;
    m_gizmoDrag.active = false;
    m_bodyDragging = false;
    // [一時診断] Play 中はカメラ遮蔽掃査を自動記録し、Stop で書き出す。
    //  依頼者が手動で症状を再現 → Stop → debug_output/camera_probe_log.txt を渡してもらう用途。
    m_camProbeLogging = true;
    m_camProbeLogLines.clear();
    AddLog("[StageEditer] Play: running the selected scene in GameView.");
    AddLog(U8(u8"[StageEditer] カメラ掃査ログ記録中。Stop で debug_output/camera_probe_log.txt に保存します。"));
}

void StageEditorController::RequestStop()
{
    // Keep changes on Stop が OFF なら、Play 中(Pause 中)に変えたオブジェクトの値を Play 開始時へ戻す。
    if (!m_keepObjectChangesOnStop && m_hasPlayStartSnapshot && m_owner.m_stageObjects != m_playStartSnapshot.objects) {
        m_owner.m_stageObjects = m_playStartSnapshot.objects;
        m_owner.RebuildStageObjectRuntime();
    }
    m_textDrag.active = false;
    m_owner.ExitEditorPlay();
    m_playing = false;
    m_playerSelected = false;
    m_editorPaused = false;
    m_pauseToEditModalOpen = false;
    m_stepFrames = 0;
    m_maxPanel = MaxPanel::None;
    m_gameViewFocused = false;
    // [一時診断] Play 中に貯めたカメラ掃査ログを書き出す。
    if (m_camProbeLogging) {
        m_camProbeLogging = false;
        const std::size_t count = m_camProbeLogLines.size();
        if (count > 0) {
            std::filesystem::create_directories("debug_output");
            std::ofstream file("debug_output/camera_probe_log.txt");
            if (file) {
                file << "frame  playerY  pivotY  pivotLag  camY  arm  target  hit  seg  stairs(...)  rectHit  dt  build  mode  edit  pieces  playerPieces  preview\n";
                int buriedFrames = 0;   // アームが下限に張り付いた = 何かに強く寄せられたフレーム
                for (const std::string& l : m_camProbeLogLines) {
                    file << l << '\n';
                    if (l.find("arm= 0.55") != std::string::npos) ++buriedFrames;
                }
                file << "----\nsamples=" << count
                     << "  framesAtMinArm=" << buriedFrames << '\n';
                AddLog(U8(u8"[StageEditer] カメラ掃査ログを debug_output/camera_probe_log.txt に保存しました (")
                       + std::to_string(count) + U8(u8" frames)。"));
            }
        }
        m_camProbeLogLines.clear();
    }
    AddLog("[StageEditer] Stop: back to edit. Piece edits kept, StageLayout.txt untouched.");
}

void StageEditorController::RequestReloadStage(StageId stageId)
{
    StageSelection::EnterStageEditorEditor(stageId);
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

void StageEditorController::AddLog(const std::string& line)
{
    AddLog(StageIssue::Level::Info, line);
}

void StageEditorController::AddLog(StageIssue::Level level, const std::string& line, int pieceId, const Vector3& focus)
{
    ConsoleLine cl;
    cl.level = level;
    cl.text = line;
    cl.pieceId = pieceId;
    cl.focus = focus;
    m_console.push_back(cl);
    if (m_console.size() > 200) {
        m_console.erase(m_console.begin(), m_console.begin() + (m_console.size() - 200));
    }
}

void StageEditorController::RunAutoHooks()
{
    auto firstStagePiece = [&]() -> BuildingPieceComponent* {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.placement.isEditable) {
                return r.component;
            }
        }
        return nullptr;
    };

    // 検証用: ギズモモード固定 + 選択(スクリーンショット用)。
    if (m_frameCounter == 20) {
        const std::string gm = EnvValue("TPS_EDITOR_GIZMO_MODE");
        if (gm == "0") m_gizmoMode = GizmoMode::Translate;
        else if (gm == "1") m_gizmoMode = GizmoMode::Rotate;
        else if (gm == "2") m_gizmoMode = GizmoMode::Scale;
        if (!gm.empty() && !m_selected) {
            m_selected = firstStagePiece();
        }
    }

    if (m_frameCounter >= 30 && !m_autoMoveDone && EnvFlagEnabled("TPS_EDITOR_AUTO_MOVE")) {
        m_autoMoveDone = true;
        const bool floorSnapTest = EnvFlagEnabled("TPS_EDITOR_AUTO_FLOORSNAP");
        if (floorSnapTest) {
            m_floorSnapEnabled = true;
        }
        m_selected = firstStagePiece();
        if (m_selected) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.position.x += 307.0f;
            p.position.z += 293.0f;
            if (floorSnapTest) {
                p.position.y += 260.0f;
            }
            ApplyPlacement(m_selected, p, "Move Gizmo", true, floorSnapTest);
            AddLog("[StageEditer] AUTO_MOVE: nudged first piece (snap applied).");
        }
    }
    if (m_frameCounter >= 34 && !m_autoRotateDone && EnvFlagEnabled("TPS_EDITOR_AUTO_ROTATE")) {
        m_autoRotateDone = true;
        m_selected = firstStagePiece();
        if (m_selected) { RotateSelected(1); AddLog("[StageEditer] AUTO_ROTATE: +90 deg."); }
    }
    if (m_frameCounter >= 38 && !m_autoScaleDone && EnvFlagEnabled("TPS_EDITOR_AUTO_SCALE")) {
        m_autoScaleDone = true;
        m_selected = firstStagePiece();
        if (m_selected) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.size.x += 120.0f;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Scale Gizmo", "");
            AddLog("[StageEditer] AUTO_SCALE: size.x +120.");
        }
    }
    if (m_frameCounter >= 42 && !m_autoAddDone && EnvFlagEnabled("TPS_EDITOR_AUTO_ADD")) {
        m_autoAddDone = true;
        PaletteAdd(BuildingType::Wall);
        AddLog("[StageEditer] AUTO_ADD done.");
    }
    if (m_frameCounter >= 46 && !m_autoDeleteDone && EnvFlagEnabled("TPS_EDITOR_AUTO_DELETE")) {
        m_autoDeleteDone = true;
        m_selected = firstStagePiece();
        if (m_selected) { DeleteSelected(); AddLog("[StageEditer] AUTO_DELETE done."); }
    }
    if (m_frameCounter >= 60 && !m_autoPlayDone && EnvFlagEnabled("TPS_EDITOR_AUTO_PLAY")) {
        m_autoPlayDone = true;
        if (!m_playing) RequestPlay();
    }
    if (m_frameCounter >= 150 && !m_autoStopDone && EnvFlagEnabled("TPS_EDITOR_AUTO_STOP")) {
        m_autoStopDone = true;
        if (m_playing) RequestStop();
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_OPEN")) {
        m_autoApplyDone = true;
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_CONFIRM")) {
        m_autoApplyDone = true;
        BuildApplyRows();
        ConfirmApply();
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_FIRST_ONLY")) {
        m_autoApplyDone = true;
        BuildApplyRows();
        for (std::size_t i = 0; i < m_applyRows.size(); ++i) {
            m_applyRows[i].checked = (i == 0);
        }
        ConfirmApply();
        AddLog("[StageEditer] AUTO_APPLY_FIRST_ONLY: applied only the first change.");
    }

#if GAME_ENABLE_DEBUG_UI
    if (!m_screenshotRequested) {
        const std::string shotName = EnvValue("TPS_EDITOR_SHOT");
        const std::string delayText = EnvValue("TPS_EDITOR_SHOT_DELAY");
        const int shotDelay = delayText.empty() ? 90 : std::max(1, std::atoi(delayText.c_str()));
        if (!shotName.empty() && m_frameCounter >= shotDelay) {
            m_owner.RequestEditorScreenshot(shotName);
            m_screenshotRequested = true;
            AddLog(std::string("[StageEditer] Screenshot requested: ") + shotName);
        }
    }
#endif
}

// =============================================================
//  F4: Undo / Redo
// =============================================================
StageEditorController::EditorSnapshot StageEditorController::CaptureSnapshot() const
{
    EditorSnapshot s;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // Play 中にプレイヤーが置いたピースは控えない(Undo でステージのピースとして復活させない)。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const auto it = m_pieceIds.find(r.component);
        if (it == m_pieceIds.end()) {
            continue;
        }
        s.pieces.emplace_back(it->second, r.placement);
    }
    s.deleted = m_deletedPieces;
    s.editablePieces = m_owner.CaptureEditablePieces();
    s.selectedId = m_selected ? PieceId(m_selected) : 0;
    s.groups = m_groups;
    for (const auto& kv : m_pieceNames) {
        s.pieceNames.emplace_back(kv.first, kv.second);
    }
    s.objects = m_owner.m_stageObjects;
    return s;
}

void StageEditorController::RestoreSnapshot(const EditorSnapshot& snap, bool includeEditablePieces)
{
    m_restoringSnapshot = true;

    if (includeEditablePieces) {
        m_owner.RestoreEditablePiecesTo(snap.editablePieces);
    }
    m_selected = nullptr;
    m_selectedGroupId = 0;
    m_markedIds.clear();
    m_gizmoDrag.active = false;
    m_bodyDragging = false;

    m_groups = snap.groups;
    m_hierarchyDirty = true;   // Undo/Redo でグループ/名前が変わり得る。Apply で書き直せるように
    m_pieceNames.clear();
    for (const auto& kv : snap.pieceNames) {
        m_pieceNames[kv.first] = kv.second;
    }

    std::unordered_map<int, BuildingPiecePlacement> want;
    for (const auto& kv : snap.pieces) {
        want[kv.first] = kv.second;
    }

    // 現存ピース: want にあれば placement を反映、無ければ削除。
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // プレイヤーが置いたピースは控えの対象外なので、Undo/Redo では触らない。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto it = want.find(id);
        if (it == want.end()) {
            toRemove.push_back(r.component);
        }
        else {
            m_owner.m_buildingManager.UpdatePiecePlacement(r.component, it->second);
            want.erase(it);
        }
    }
    for (BuildingPieceComponent* c : toRemove) {
        m_pieceIds.erase(c);
        m_owner.RemoveStagePiece(c);
    }

    // want に残ったもの = 復活が必要(削除されていたピース)。
    for (const auto& kv : want) {
        if (BuildingPieceComponent* c = m_owner.CreateStagePiece(kv.second)) {
            m_pieceIds[c] = kv.first;
        }
    }

    m_deletedPieces = snap.deleted;

    // ステージオブジェクトも戻す(値が同じなら作り直さない)。
    if (m_owner.m_stageObjects != snap.objects) {
        m_owner.m_stageObjects = snap.objects;
        m_owner.RebuildStageObjectRuntime();
    }

    if (snap.selectedId != 0) {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == snap.selectedId) {
                m_selected = r.component;
                break;
            }
        }
    }
    m_restoringSnapshot = false;
}

void StageEditorController::PushUndo()
{
    if (m_restoringSnapshot) {
        return;
    }
    m_undoStack.push_back(CaptureSnapshot());
    if (static_cast<int>(m_undoStack.size()) > kUndoLimit) {
        m_undoStack.erase(m_undoStack.begin(),
            m_undoStack.begin() + (m_undoStack.size() - kUndoLimit));
    }
    m_redoStack.clear();
}

void StageEditorController::Undo()
{
    if (m_undoStack.empty()) {
        return;
    }
    m_redoStack.push_back(CaptureSnapshot());
    const EditorSnapshot s = m_undoStack.back();
    m_undoStack.pop_back();
    // 編集モード中は編集可能ピースも復元する(根元崩壊で消えたピースを Ctrl+Z で戻せるように)。
    // Play 中は従来どおり編集可能ピース(F の穴/建てた壁)には触れない。
    RestoreSnapshot(s, /*includeEditablePieces=*/!m_playing);
    AddLog("[StageEditer] Undo.");
}

void StageEditorController::Redo()
{
    if (m_redoStack.empty()) {
        return;
    }
    m_undoStack.push_back(CaptureSnapshot());
    const EditorSnapshot s = m_redoStack.back();
    m_redoStack.pop_back();
    RestoreSnapshot(s, /*includeEditablePieces=*/!m_playing);
    AddLog("[StageEditer] Redo.");
}

// =============================================================
//  F3: Play 操作(Pause / Step / Maximize / Revert)
// =============================================================
void StageEditorController::SetEditorPaused(bool paused)
{
    if (!m_playing) {
        return;
    }
    m_editorPaused = paused;
    m_stepFrames = 0;
    if (paused) {
        m_pauseToEditModalOpen = false;   // Pause したら案内モーダルは用済み
    }
    AddLog(paused ? "[StageEditer] Paused." : "[StageEditer] Resumed.");
}

void StageEditorController::ShowToast(const std::string& text, float seconds)
{
    m_toastText = text;
    m_toastTimer = std::max(0.5f, seconds);
    AddLog(text);
}

// 編集操作の入口ガード。編集可なら true。
bool StageEditorController::GuardEditDuringPlay()
{
    if (CanEditNow()) {
        return true;
    }
    // Play 中で未 Pause。
    if (m_owner.m_editorAutoPauseOnEdit) {
        SetEditorPaused(true);
        ShowToast(U8(u8"編集のため一時停止しました（上部バーの Resume で再開）"));
        return true;   // Pause したので今フレームから編集できる
    }
    m_pauseToEditModalOpen = true;
    return false;
}

void StageEditorController::DrawPauseToEditModal()
{
    // トースト(画面上部中央に数秒)。
    if (m_toastTimer > 0.0f) {
        m_toastTimer -= ImGui::GetIO().DeltaTime;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->GetCenter().x, vp->WorkPos.y + 64.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        const ImGuiWindowFlags kToastFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
            | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##StageEditerToast", nullptr, kToastFlags)) {
            ImGui::TextUnformatted(m_toastText.c_str());
        }
        ImGui::End();
    }

    if (m_pauseToEditModalOpen) {
        ImGui::OpenPopup(U8(u8"編集するには Pause###PauseToEdit"));
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(U8(u8"編集するには Pause###PauseToEdit"), &m_pauseToEditModalOpen,
            ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(U8(u8"Play 中はステージを編集できません。"));
        ImGui::Spacing();
        ImGui::TextUnformatted(U8(u8"編集するには Pause してください。Pause 中はゲームが止まった状態で\n"
                                  u8"ギズモ / Palette / 削除が使えます。Resume で続きをプレイできます。\n"
                                  u8"完成したら Stop してから Apply To Stage で保存します。"));
        ImGui::Spacing();
        ImGui::Checkbox(U8(u8"今後、編集操作をしたら自動で Pause する"), &m_owner.m_editorAutoPauseOnEdit);
        ImGui::Separator();
        const bool doPause = ImGui::Button(U8(u8"Pause して編集する"), ImVec2(170.0f, 0.0f));
        ImGui::SameLine();
        const bool doCancel = ImGui::Button(U8(u8"キャンセル"), ImVec2(110.0f, 0.0f));
        if (doPause || doCancel) {
            if (doPause) {
                SetEditorPaused(true);
            }
            m_owner.SaveDebugSettings();   // 自動 Pause チェックの状態を保存
            m_pauseToEditModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void StageEditorController::RequestStep(int frames)
{
    if (!m_playing || !m_editorPaused) {
        return;
    }
    m_stepFrames = std::max(1, frames);
    AddLog("[StageEditer] Step " + std::to_string(m_stepFrames) + " frame(s).");
}

void StageEditorController::ToggleMaximize(MaxPanel panel)
{
    m_maxPanel = (m_maxPanel == panel) ? MaxPanel::None : panel;
}

void StageEditorController::RevertRuntimeEdit()
{
    if (!m_playing || !m_hasPlayStartSnapshot) {
        return;
    }
    PushUndo();
    RestoreSnapshot(m_playStartSnapshot, /*includeEditablePieces=*/true);
    AddLog("[StageEditer] Reverted runtime edits to Play-start layout.");
}

// Clear/GameOver リトライ時に GameScene::RestartStage から呼ばれる。
// authored 形状ピースには触れず、Play 中の壁の穴・建てた壁だけ Play 開始時点へ戻す。
void StageEditorController::RestartEditableToPlayStart()
{
    if (!m_hasPlayStartSnapshot) {
        return;
    }
    m_owner.RestoreEditablePiecesTo(m_playStartSnapshot.editablePieces);
}

bool StageEditorController::IsEditorFrozenByPause() const
{
    if (!m_playing || !m_editorPaused) {
        return false;
    }
    if (m_stepFrames > 0) {
        return false;   // Step 中は 1 フレームだけ通す
    }
    return true;
}

void StageEditorController::ConsumeStepFrameIfAny()
{
    if (m_stepFrames > 0) {
        --m_stepFrames;
    }
}

// =============================================================
//  F9: Edge Snap
// =============================================================
bool StageEditorController::TryEdgeSnap(
    BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const
{
    // Wall / Floor / Stairs のいずれも、隣の面へ寄せられるようにする。
    if (placement.type != BuildingType::Wall
        && placement.type != BuildingType::Floor
        && placement.type != BuildingType::Stairs) {
        return false;
    }
    float shx = 0.0f, shy = 0.0f, shz = 0.0f;
    PieceHalfExtent(placement, shx, shy, shz);

    bool snapped = false;
    std::string target;

    // X / Z 各軸で最も近い相手面へ寄せる。
    for (int axis = 0; axis < 2; ++axis) {
        float bestGap = m_edgeSnapDist;
        float bestNewCenter = (axis == 0) ? placement.position.x : placement.position.z;
        const BuildingPieceComponent* bestOther = nullptr;
        const float selfHalf = (axis == 0) ? shx : shz;
        const float selfCenter = (axis == 0) ? placement.position.x : placement.position.z;
        // もう片方の軸で重なっている相手だけを対象にする。
        const float selfPerpHalf = (axis == 0) ? shz : shx;
        const float selfPerpCenter = (axis == 0) ? placement.position.z : placement.position.x;

        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.placement.isEditable || !r.component || r.component == self) {
                continue;
            }
            // 見えないリスポーンゾーンの面へ、壁や床(や他のゾーン)が吸い付かないようにする。
            if (r.placement.isRespawnZone) {
                continue;
            }
            if (r.placement.type != BuildingType::Wall
                && r.placement.type != BuildingType::Floor
                && r.placement.type != BuildingType::Stairs) {
                continue;
            }
            float ohx = 0.0f, ohy = 0.0f, ohz = 0.0f;
            PieceHalfExtent(r.placement, ohx, ohy, ohz);
            const float otherHalf = (axis == 0) ? ohx : ohz;
            const float otherCenter = (axis == 0) ? r.placement.position.x : r.placement.position.z;
            const float otherPerpHalf = (axis == 0) ? ohz : ohx;
            const float otherPerpCenter = (axis == 0) ? r.placement.position.z : r.placement.position.x;

            // 垂直方向(Y)が離れていれば対象外。
            if (std::abs(placement.position.y - r.placement.position.y) > (shy + ohy + 4.0f)) {
                continue;
            }
            // 直交軸で重なっていなければ対象外。
            if (std::abs(selfPerpCenter - otherPerpCenter) > (selfPerpHalf + otherPerpHalf + 1.0f)) {
                continue;
            }

            // 4 通りの面合わせ(自 +面 to 相手 -面 / 自 -面 to 相手 +面 / 同面同士)を試す。
            const float selfPlus = selfCenter + selfHalf;
            const float selfMinus = selfCenter - selfHalf;
            const float otherPlus = otherCenter + otherHalf;
            const float otherMinus = otherCenter - otherHalf;
            const float candidates[4][2] = {
                { selfPlus, otherMinus },   // 自の右面を相手の左面へ
                { selfMinus, otherPlus },   // 自の左面を相手の右面へ
                { selfPlus, otherPlus },    // 面を揃える
                { selfMinus, otherMinus },
            };
            for (const auto& cand : candidates) {
                const float gap = std::abs(cand[0] - cand[1]);
                if (gap < bestGap) {
                    bestGap = gap;
                    bestNewCenter = selfCenter + (cand[1] - cand[0]);
                    bestOther = r.component;
                }
            }
        }

        if (bestOther) {
            if (axis == 0) {
                placement.position.x = bestNewCenter;
            }
            else {
                placement.position.z = bestNewCenter;
            }
            snapped = true;
            const auto it = m_pieceIds.find(bestOther);
            const int oid = (it != m_pieceIds.end()) ? it->second : 0;
            target = ScriptPieceName(oid) + ((axis == 0) ? " on X" : " on Z");
        }
    }

    if (snapped) {
        reason = "Edge Snap: aligned to " + target;
    }
    return snapped;
}

// =============================================================
//  F10: カメラ位置・向きの SceneView 可視化
// =============================================================
bool StageEditorController::GetGameCameraPose(Vector3& eye, Vector3& forward, float& fovY, float& aspect) const
{
    if (!m_owner.m_tpsCamera) {
        return false;
    }
    eye = m_owner.m_tpsCamera->GetPosition();
    const Vector3 look = m_owner.m_tpsCamera->GetLookat();
    forward = look - eye;
    const float len = forward.Length();
    if (len < 0.001f) {
        return false;
    }
    forward /= len;
    fovY = DirectX::XMConvertToRadians(CameraFov::GetDegrees());   // system/camera.cpp と同じ(演出のズーム込み)
    const float w = static_cast<float>(Application::GetWidth());
    const float h = static_cast<float>(Application::GetHeight());
    aspect = (h > 0.0f) ? (w / h) : (16.0f / 9.0f);
    return true;
}

void StageEditorController::DrawCameraGizmo() const
{
    if (!m_showCameraGizmo) {
        return;
    }
    Vector3 eye, forward;
    float fovY = 0.0f, aspect = 1.0f;
    if (!GetGameCameraPose(eye, forward, fovY, aspect)) {
        return;
    }

    Vector3 up(0.0f, 1.0f, 0.0f);
    Vector3 right = forward.Cross(up);
    if (right.LengthSquared() < 1e-5f) {
        right = Vector3(1.0f, 0.0f, 0.0f);
    }
    right.Normalize();
    up = right.Cross(forward);
    up.Normalize();

    const float nearD = 40.0f;
    const float farD = 1400.0f;
    const float tanY = std::tan(fovY * 0.5f);
    auto cornerAt = [&](float dist, int sx, int sy) -> Vector3 {
        const float hh = tanY * dist;
        const float hw = hh * aspect;
        return eye + forward * dist + right * (hw * static_cast<float>(sx)) + up * (hh * static_cast<float>(sy));
    };

    auto line = [](const Vector3& a, const Vector3& b, float w, const Color& col) {
        Segment s(a, b);
        s.SetWidth(w);
        s.Draw(Matrix4x4::Identity, col);
    };

    const Color frustumCol(0.35f, 0.85f, 1.0f, 0.85f);
    const Color dirCol(1.0f, 0.8f, 0.15f, 1.0f);

    const Vector3 n0 = cornerAt(nearD, -1, -1), n1 = cornerAt(nearD, 1, -1);
    const Vector3 n2 = cornerAt(nearD, 1, 1), n3 = cornerAt(nearD, -1, 1);
    const Vector3 f0 = cornerAt(farD, -1, -1), f1 = cornerAt(farD, 1, -1);
    const Vector3 f2 = cornerAt(farD, 1, 1), f3 = cornerAt(farD, -1, 1);

    line(n0, n1, 1.6f, frustumCol); line(n1, n2, 1.6f, frustumCol);
    line(n2, n3, 1.6f, frustumCol); line(n3, n0, 1.6f, frustumCol);
    line(f0, f1, 1.6f, frustumCol); line(f1, f2, 1.6f, frustumCol);
    line(f2, f3, 1.6f, frustumCol); line(f3, f0, 1.6f, frustumCol);
    line(n0, f0, 1.6f, frustumCol); line(n1, f1, 1.6f, frustumCol);
    line(n2, f2, 1.6f, frustumCol); line(n3, f3, 1.6f, frustumCol);

    // カメラ位置の小さな箱 + 向きベクトル。
    const float s = 14.0f;
    const Vector3 bx[8] = {
        eye + right * -s + up * -s + forward * -s, eye + right * s + up * -s + forward * -s,
        eye + right * s + up * s + forward * -s,   eye + right * -s + up * s + forward * -s,
        eye + right * -s + up * -s + forward * s,  eye + right * s + up * -s + forward * s,
        eye + right * s + up * s + forward * s,    eye + right * -s + up * s + forward * s,
    };
    const int be[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
    for (const auto& e : be) {
        line(bx[e[0]], bx[e[1]], 1.8f, dirCol);
    }
    line(eye, eye + forward * 400.0f, 2.4f, dirCol);
}

// =============================================================
//  F11: ステージチェック
// =============================================================
const char* StageEditorController::MarkerName(MarkerKind kind)
{
    switch (kind) {
    case MarkerKind::PlayerSpawn:  return "PlayerSpawn";
    case MarkerKind::Goal:         return "Goal";
    case MarkerKind::RespawnZone:  return "RespawnZone";
    default:                       return "None";
    }
}

void StageEditorController::PaletteAddMarker(MarkerKind kind)
{
    PushUndo();
    // マーカーは小さな床ピースとして生成し、m_pieceMarkers で種別を持つ。
    BuildingPiecePlacement p;
    p.type = BuildingType::Floor;
    p.isEditable = false;
    p.isFixedGeometry = true;
    p.isMarker = true;   // 参照点。歩ける面としては扱わない。
    p.yawQuarterTurns = 0;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.gridSize = g;

    if (kind == MarkerKind::RespawnZone) {
        // リスポーンゾーンは PlayerSpawn/Goal より大きい範囲(3x2x3マス)で始める。
        // 復活地点(respawnPoint)は範囲の底面中央を既定値にし、Inspector で個別に動かせる。
        p.isRespawnZone = true;
        p.size = Vector3(g * 3.0f, g * 2.0f, g * 3.0f);
        p.wallThickness = p.size.y;
        Vector3 pos = m_camera.target;
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        pos.y = p.size.y * 0.5f;
        p.position = pos;
        p.respawnPoint = Vector3(pos.x, 8.0f, pos.z);
    }
    else {
        p.size = Vector3(g * 0.5f, 12.0f, g * 0.5f);
        p.wallThickness = 12.0f;
        Vector3 pos = m_camera.target;
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        // PlayerSpawn / Goal が重ならないよう種別ごとに 1 セルずらす。
        if (kind == MarkerKind::Goal) {
            pos.x += g;
        }
        pos.y = p.size.y * 0.5f;
        p.position = pos;
    }

    BuildingPieceComponent* created = m_owner.CreateStagePiece(p);
    if (!created) {
        AddLog(StageIssue::Level::Warning, "[StageEditer] Marker add failed.");
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_pieceMarkers[id] = kind;
    m_changeMeta[id] = { "Object Palette", "" };
    m_selected = created;
    AddLog(std::string("[StageEditer] Added marker ") + MarkerName(kind) + ".");
}

void StageEditorController::PushMarkerOverridesToGame() const
{
    bool hasSpawn = false;
    bool hasGoal = false;
    Vector3 spawnPos(0.0f, 0.0f, 0.0f);
    Vector3 goalPos(0.0f, 0.0f, 0.0f);

    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component) {
            continue;
        }
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit == m_pieceMarkers.end() || mit->second == MarkerKind::None) {
            continue;
        }
        const Vector3 c = r.placement.position;
        // 床上面(マーカーは薄い床ピース)を基準の Y にする。
        const Vector3 world(c.x, c.y + r.placement.size.y * 0.5f, c.z);
        if (mit->second == MarkerKind::PlayerSpawn) {
            hasSpawn = true;
            spawnPos = world;
        }
        else if (mit->second == MarkerKind::Goal) {
            hasGoal = true;
            goalPos = world;
        }
    }

    m_owner.SetEditorPlayOverrides(hasSpawn, spawnPos, hasGoal, goalPos);
}

BuildingPieceComponent* StageEditorController::FindGoalMarkerPiece() const
{
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component || !r.gameObject || r.gameObject->IsDestroyRequested()) {
            continue;
        }
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit != m_pieceMarkers.end() && mit->second == MarkerKind::Goal) {
            return r.component;
        }
    }
    return nullptr;
}

void StageEditorController::SyncGoalFlagToMarker() const
{
    const BuildingPieceComponent* goal = FindGoalMarkerPiece();
    if (!goal) {
        return;
    }
    // 足場の上面 = ゴールの足元(PushMarkerOverridesToGame と同じ基準)。
    const BuildingPiecePlacement& p = goal->GetPlacement();
    m_owner.MoveGoalFlagTo(Vector3(p.position.x, p.position.y + p.size.y * 0.5f, p.position.z));
}

std::vector<StageEditorController::StageIssue> StageEditorController::RunStageCheck() const
{
    std::vector<StageIssue> issues;

    struct Box { int id; Vector3 c; float hx, hy, hz; BuildingType type; };
    std::vector<Box> boxes;
    int spawnCount = 0;
    int goalCount = 0;
    Vector3 mn(1e9f, 1e9f, 1e9f), mx(-1e9f, -1e9f, -1e9f);

    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        float hx = 0.0f, hy = 0.0f, hz = 0.0f;
        PieceHalfExtent(r.placement, hx, hy, hz);
        boxes.push_back({ id, r.placement.position, hx, hy, hz, r.placement.type });
        const Vector3& pp = r.placement.position;
        mn = Vector3(std::min(mn.x, pp.x), std::min(mn.y, pp.y), std::min(mn.z, pp.z));
        mx = Vector3(std::max(mx.x, pp.x), std::max(mx.y, pp.y), std::max(mx.z, pp.z));

        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end()) {
            if (mit->second == MarkerKind::PlayerSpawn) ++spawnCount;
            if (mit->second == MarkerKind::Goal) ++goalCount;
        }
    }

    // 浮きチェック: 底面が地面高さでも、直下の他ピースに載ってもいない、かつ
    // どのピースの鉛直スパンにも貫かれていない場合を「浮いている」とみなす。
    for (const Box& b : boxes) {
        const auto mit = m_pieceMarkers.find(b.id);
        const bool isMarker = (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None);
        if (isMarker) {
            continue;
        }
        const float bottom = b.c.y - b.hy;
        if (bottom <= m_gridPlaneY + 10.0f) {
            continue;   // 地面に接している
        }

        bool supported = false;
        for (const Box& o : boxes) {
            if (o.id == b.id) {
                continue;
            }
            // XZ で重なっているか。
            if (std::abs(b.c.x - o.c.x) > (b.hx + o.hx + 1.0f)
                || std::abs(b.c.z - o.c.z) > (b.hz + o.hz + 1.0f)) {
                continue;
            }
            const float oTop = o.c.y + o.hy;
            const float oBottom = o.c.y - o.hy;
            // 直下のピース上面に載っている、または相手の鉛直スパンが底面を貫いている。
            if ((oTop >= bottom - 12.0f && oTop <= bottom + 6.0f)
                || (oBottom <= bottom + 2.0f && oTop >= bottom - 2.0f)) {
                supported = true;
                break;
            }
        }
        if (!supported) {
            StageIssue is;
            is.level = StageIssue::Level::Warning;
            is.code = "FLOATING_PIECE";
            is.message = ScriptPieceName(b.id) + " is floating above the floor";
            is.pieceId = b.id;
            is.focus = b.c;
            is.suggestedFix = "Snap To Floor";
            issues.push_back(is);
        }
    }

    // 根元判定: ステージ形状に接続していない編集可能ピース(= 空中に浮いた建築)。
    {
        const std::vector<bool> rooted = m_owner.m_buildingManager.ComputeRootedFlags();
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size() && i < rooted.size(); ++i) {
            if (!pieces[i].component || !pieces[i].placement.isEditable || rooted[i]) {
                continue;
            }
            const int id = PieceId(pieces[i].component);
            StageIssue is;
            is.level = StageIssue::Level::Warning;
            is.code = "UNROOTED_PIECE";
            is.message = ScriptPieceName(id) + " is not connected to the stage (floating build)";
            is.pieceId = id;
            is.focus = pieces[i].placement.position;
            issues.push_back(is);
        }
    }

    auto isMarkerId = [&](int id) {
        const auto it = m_pieceMarkers.find(id);
        return it != m_pieceMarkers.end() && it->second != MarkerKind::None;
    };

    // 壁の重なり / 深い埋没(マーカー同士・マーカー絡みは対象外)。
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            const Box& a = boxes[i];
            const Box& b = boxes[j];
            if (isMarkerId(a.id) || isMarkerId(b.id)) {
                continue;
            }
            const float ox = (a.hx + b.hx) - std::abs(a.c.x - b.c.x);
            const float oy = (a.hy + b.hy) - std::abs(a.c.y - b.c.y);
            const float oz = (a.hz + b.hz) - std::abs(a.c.z - b.c.z);
            if (ox <= 1.0f || oy <= 1.0f || oz <= 1.0f) {
                continue;
            }
            if (a.type == BuildingType::Wall && b.type == BuildingType::Wall) {
                StageIssue is;
                is.level = StageIssue::Level::Warning;
                is.code = "WALL_OVERLAP";
                is.message = ScriptPieceName(a.id) + " and " + ScriptPieceName(b.id) + " overlap";
                is.pieceId = a.id;
                is.focus = (a.c + b.c) * 0.5f;
                issues.push_back(is);
            }
            else {
                const float minHalf = std::min({ a.hx, a.hz, b.hx, b.hz });
                if (std::min({ ox, oz }) > minHalf) {
                    StageIssue is;
                    is.level = StageIssue::Level::Warning;
                    is.code = "PIECE_BURIED";
                    is.message = ScriptPieceName(a.id) + " is deeply buried in " + ScriptPieceName(b.id);
                    is.pieceId = a.id;
                    is.focus = (a.c + b.c) * 0.5f;
                    issues.push_back(is);
                }
            }
        }
    }

    // 場外チェック。
    if (!boxes.empty()) {
        const float margin = std::max(1.0f, m_owner.m_buildGridSpacing) * 2.0f;
        for (const Box& b : boxes) {
            if (b.c.x < mn.x - margin || b.c.x > mx.x + margin
                || b.c.z < mn.z - margin || b.c.z > mx.z + margin) {
                StageIssue is;
                is.level = StageIssue::Level::Warning;
                is.code = "OUT_OF_STAGE";
                is.message = ScriptPieceName(b.id) + " is outside the stage bounds";
                is.pieceId = b.id;
                is.focus = b.c;
                issues.push_back(is);
            }
        }
    }

    if (spawnCount == 0) {
        StageIssue is;
        is.level = StageIssue::Level::Error;
        is.code = "NO_PLAYER_SPAWN";
        is.message = "PlayerSpawn marker is missing";
        issues.push_back(is);
    }
    if (goalCount == 0) {
        StageIssue is;
        is.level = StageIssue::Level::Error;
        is.code = "NO_GOAL";
        is.message = "Goal marker is missing";
        issues.push_back(is);
    }

    AppendObjectStageIssues(issues);
    return issues;
}

void StageEditorController::ExecuteStageCheck()
{
    m_lastIssues = RunStageCheck();
    m_stageCheckRun = true;
    if (m_lastIssues.empty()) {
        AddLog(StageIssue::Level::Info, "[StageCheck] No issues found.");
    }
    else {
        AddLog(StageIssue::Level::Warning,
            "[StageCheck] " + std::to_string(m_lastIssues.size()) + " issue(s) found.");
        for (const StageIssue& is : m_lastIssues) {
            AddLog(is.level, std::string("  [") + is.code + "] " + is.message, is.pieceId, is.focus);
        }
    }
}

void StageEditorController::ApplyStageCheckFix(int issueIndex)
{
    if (issueIndex < 0 || issueIndex >= static_cast<int>(m_lastIssues.size())) {
        return;
    }
    const StageIssue& is = m_lastIssues[issueIndex];
    if (is.suggestedFix == "Snap To Floor" && is.pieceId != 0) {
        BuildingPieceComponent* target = nullptr;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == is.pieceId) {
                target = r.component;
                break;
            }
        }
        if (target) {
            m_selected = target;
            const bool prev = m_floorSnapEnabled;
            m_floorSnapEnabled = true;
            BuildingPiecePlacement p = target->GetPlacement();
            ApplyPlacement(target, p, "Stage Check Fix", false, true);
            m_floorSnapEnabled = prev;
            AddLog("[StageCheck] Fixed: " + is.message);
        }
    }
    ExecuteStageCheck();
}

void StageEditorController::SelectAndFocusIssue(int issueIndex)
{
    if (issueIndex < 0 || issueIndex >= static_cast<int>(m_lastIssues.size())) {
        return;
    }
    const StageIssue& is = m_lastIssues[issueIndex];
    if (is.pieceId != 0) {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == is.pieceId) {
                m_selected = r.component;
                break;
            }
        }
    }
    FocusCameraOn(is.focus);
}

// =============================================================
//  スクリプト補助
// =============================================================
void StageEditorController::ScriptBuildPieceList(std::vector<BuildingPieceComponent*>& out) const
{
    out.clear();
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        out.push_back(r.component);
    }
}

std::string StageEditorController::ScriptPieceName(int id) const
{
    const auto it = m_pieceNames.find(id);
    if (it != m_pieceNames.end() && !it->second.empty()) {
        return it->second;
    }
    const auto mit = m_pieceMarkers.find(id);
    if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
        return std::string(MarkerName(mit->second)) + "_" + std::to_string(id);
    }
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && PieceId(const_cast<BuildingPieceComponent*>(r.component)) == id) {
            return std::string(TypeName(r.placement.type)) + "_" + std::to_string(id);
        }
    }
    return "Piece_" + std::to_string(id);
}

BuildingPieceComponent* StageEditorController::ScriptResolvePiece(const std::string& token) const
{
    if (token == "none") {
        return nullptr;
    }
    std::vector<BuildingPieceComponent*> list;
    ScriptBuildPieceList(list);
    if (token == "last") {
        return list.empty() ? nullptr : list.back();
    }
    if (token == "selected") {
        return m_selected;
    }
    if (token == "goal") {
        return FindGoalMarkerPiece();
    }
    if (token.rfind("id:", 0) == 0) {
        const int want = std::atoi(token.c_str() + 3);
        for (BuildingPieceComponent* c : list) {
            const auto it = m_pieceIds.find(c);
            if (it != m_pieceIds.end() && it->second == want) {
                return c;
            }
        }
        return nullptr;
    }
    if (token.rfind("name:", 0) == 0) {
        const std::string want = token.substr(5);
        for (BuildingPieceComponent* c : list) {
            const auto it = m_pieceIds.find(c);
            if (it != m_pieceIds.end() && ScriptPieceName(it->second) == want) {
                return c;
            }
        }
        return nullptr;
    }
    if (token.rfind("edit:", 0) == 0) {
        // Nth 編集可能ピース(0 始まり、-1 = 末尾)。ScriptBuildPieceList は editable を
        // 除外するため専用に走査する。
        std::vector<BuildingPieceComponent*> editables;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && r.placement.isEditable) {
                editables.push_back(r.component);
            }
        }
        int ei = std::atoi(token.c_str() + 5);
        if (ei < 0) ei += static_cast<int>(editables.size());
        if (ei >= 0 && ei < static_cast<int>(editables.size())) return editables[ei];
        return nullptr;
    }
    int idx = std::atoi(token.c_str());
    if (idx < 0) {
        idx += static_cast<int>(list.size());   // -1 = 末尾
    }
    if (idx >= 0 && idx < static_cast<int>(list.size())) {
        return list[idx];
    }
    return nullptr;
}

void StageEditorController::ScriptCaptureBaseline()
{
    std::ifstream file(m_owner.GetActiveStageLayoutFileName());
    std::stringstream ss;
    ss << file.rdbuf();
    m_scriptLayoutBaseline = ss.str();
}

namespace
{
// "pos X Y Z" / "pos_x V" ... の期待値。'*' はワイルドカード。
struct ExpectComp { bool has = false; bool wild = false; float value = 0.0f; };
bool ReadExpect(std::istringstream& args, ExpectComp& out)
{
    std::string tok;
    if (!(args >> tok)) {
        return false;
    }
    out.has = true;
    if (tok == "*") {
        out.wild = true;
        return true;
    }
    out.value = static_cast<float>(std::atof(tok.c_str()));
    return true;
}
}

std::string StageEditorController::ExecuteScriptCommand(const std::string& command, std::istringstream& args)
{
    const float kTol = 1.0f;

    // Draw の前にスクリプトが走っても id / baseline が確定しているようにする
    // (スクリプト実行フレームと描画フレームの前後関係に依存しないため)。
    EnsurePieceIdsAndBaseline();

    // ステージオブジェクト(迫る壁・テキストUI など)の操作・検証(StageEditorObjects.cpp)。
    {
        std::string objectError;
        if (ExecuteObjectScriptCommand(command, args, objectError)) {
            return objectError;
        }
    }

    // -------- 操作系 --------
    if (command == "EDITOR_EDIT") {
        return "";   // 既にエディタ内(Editing)。将来 Scene 切替をここで。
    }
    if (command == "EDITOR_PLAY") {
        if (!m_playing) RequestPlay();
        return "";
    }
    if (command == "EDITOR_STOP") {
        if (m_playing) RequestStop();
        return "";
    }
    if (command == "COLLISION_VISIBLE") {
        // 当たり判定の可視化(体 / 足場判定の円 / 頭の円 / 見た目の身長の線 / 接地面と段差の線)。
        // DebugScript と同じ書式。エディタでも効いていることを検証できるようにする。
        int body = 0, support = 0, head = 0, visualHeight = 0, stepLine = 0;
        if (!(args >> body >> support >> head)) return "COLLISION_VISIBLE: bad args";
        args >> visualHeight >> stepLine;
        m_owner.m_showPlayerCollision = body != 0;
        m_owner.m_showPlayerSupportCircle = support != 0;
        m_owner.m_showPlayerHeadCircle = head != 0;
        m_owner.m_showPlayerVisualHeightLine = visualHeight != 0;
        m_owner.m_showPlayerStepLine = stepLine != 0;
        return "";
    }
    if (command == "EDITOR_PLAYER_TELEPORT") {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_PLAYER_TELEPORT: bad args";
        if (!m_owner.m_playerObject) return "EDITOR_PLAYER_TELEPORT: no player";
        m_owner.m_playerObject->GetTransform().SetPosition(Vector3(x, y, z));
        // 歩ける面の上へ飛ばした時だけ、そこを「直近の接地面」として扱う(階段へ登れる高さの
        // 基準がワープ前の高さのままだと、飛ばした先で動けなくなるため)。空中へ飛ばした時は
        // 変えない(高い床へ下から乗れない制限を検証するテストの前提を保つ)。
        if (m_owner.m_playerGroundCollisionComponent) {
            float surfaceY = 0.0f;
            const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
            if (m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, y, z), radius, surfaceY)
                && std::abs(surfaceY - y) <= 2.0f) {
                m_owner.m_playerGroundCollisionComponent->ResetVerticalVelocity();
                m_owner.m_playerGroundCollisionComponent->SetLastGroundedY(y);
            }
        }
        return "";
    }
    if (command == "EDITOR_CAMERA_YAW") {
        float deg = 0.0f; if (!(args >> deg)) return "EDITOR_CAMERA_YAW: bad args";
        if (m_owner.m_tpsCamera) m_owner.m_tpsCamera->SetYaw(deg * 3.14159265f / 180.0f);
        return "";
    }
    if (command == "EDITOR_CAMERA_PITCH") {
        float deg = 0.0f; if (!(args >> deg)) return "EDITOR_CAMERA_PITCH: bad args";
        if (m_owner.m_tpsCamera) m_owner.m_tpsCamera->SetPitch(deg * 3.14159265f / 180.0f);
        return "";
    }
    if (command == "EDITOR_SHOW_VIEW_HELP") {
        // ツールバー「?」と同じ切り替え(SceneView の操作早見表オーバーレイ)。
        std::string v; args >> v;
        m_showViewHelp = (v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_PAUSE") {
        std::string v; args >> v;
        SetEditorPaused(v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_SET_AUTO_PAUSE") {
        std::string v; args >> v;
        m_owner.m_editorAutoPauseOnEdit = (v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_TRY_EDIT") {
        // UI の編集入口ガードを 1 回通す(自走検証用)。
        m_lastGuardEditAllowed = GuardEditDuringPlay();
        return "";
    }
    if (command == "ASSERT_CAMERA_ABOVE_FEET") {
        float maxBelow = 40.0f; args >> maxBelow;
        if (!m_owner.m_tpsCamera || !m_owner.m_playerObject) return "ASSERT_CAMERA_ABOVE_FEET: no camera/player";
        const float camY = m_owner.m_tpsCamera->GetPosition().y;
        const float feetY = m_owner.m_playerObject->GetTransform().GetPosition().y;
        return (camY >= feetY - maxBelow) ? ""
            : ("ASSERT_CAMERA_ABOVE_FEET: camY " + std::to_string(camY) + " feetY " + std::to_string(feetY));
    }
    if (command == "ASSERT_CAMERA_DIST_MIN") {
        // 注視点(Player 真上)から実カメラ位置までの距離。GetLookat() は横オフセット導入で
        // 常に最大距離になるため使えない(GetPivotPosition を使う)。
        float minDist = 40.0f; args >> minDist;
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_DIST_MIN: no camera";
        const Vector3 d = m_owner.m_tpsCamera->GetPosition() - m_owner.m_tpsCamera->GetPivotPosition();
        const float dist = d.Length();
        return (dist >= minDist - 0.5f) ? ""
            : ("ASSERT_CAMERA_DIST_MIN: dist " + std::to_string(dist));
    }
    if (command == "ASSERT_CAMERA_SHOULDER_RIGHT") {
        // 肩越しオフセットの向き検証: カメラが注視点より「カメラ右方向」へずれていること
        //  (= Player が画面左に寄る)。左手系の符号ミスを機械的に検出する。
        float minLateral = 5.0f; args >> minLateral;
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_SHOULDER_RIGHT: no camera";
        const Vector3 rel = m_owner.m_tpsCamera->GetPosition() - m_owner.m_tpsCamera->GetPivotPosition();
        const float lateral = rel.Dot(m_owner.m_tpsCamera->GetRight());
        return (lateral >= minLateral) ? ""
            : ("ASSERT_CAMERA_SHOULDER_RIGHT: lateral " + std::to_string(lateral)
                + " want >= " + std::to_string(minLateral));
    }
    if (command == "EDITOR_WALK_SURFACE_DUMP") {
        // [一時診断] x 固定・z を刻んで歩行面の高さを書き出す(階段の継ぎ目の段差調査用)。
        //  引数: x sampleY z0 z1 samples name
        float x = 0.0f, sampleY = 0.0f, z0 = 0.0f, z1 = 0.0f;
        int samples = 100;
        std::string name;
        if (!(args >> x >> sampleY >> z0 >> z1 >> samples >> name)) {
            return "EDITOR_WALK_SURFACE_DUMP: bad args";
        }
        samples = std::max(2, std::min(samples, 2000));
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        std::filesystem::create_directories("debug_output");
        std::ofstream file("debug_output/" + name + ".txt");
        if (!file) {
            return "EDITOR_WALK_SURFACE_DUMP: cannot open file";
        }
        file << "z  surfaceY  delta  ideal  lift\n";
        bool havePrev = false;
        float prevY = 0.0f;
        for (int i = 0; i < samples; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(samples - 1);
            const float z = z0 + (z1 - z0) * t;
            float surfaceY = 0.0f;
            if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, sampleY, z), radius, surfaceY)) {
                file << z << "  (none)\n";
                havePrev = false;
                continue;
            }
            const float delta = havePrev ? (surfaceY - prevY) : 0.0f;
            // 理想の 45 度斜面(z=720 で y=0 の直線)からのズレ = 底上げ量。
            const float ideal = z - 720.0f;
            char buf[160];
            std::snprintf(buf, sizeof(buf), "%8.2f  %9.3f  %+7.3f  %8.2f  %+7.3f\n",
                z, surfaceY, delta, ideal, surfaceY - ideal);
            file << buf;
            prevY = surfaceY;
            havePrev = true;
        }
        return "";
    }
    if (command == "EDITOR_CAM_PROBE_LOG_BEGIN") {
        // [一時診断] 以降 Update ごとにカメラ遮蔽掃査の内訳を貯める。
        m_camProbeLogging = true;
        m_camProbeLogLines.clear();
        return "";
    }
    if (command == "EDITOR_CAM_PROBE_LOG_END") {
        // [一時診断] 貯めた記録を debug_output/<name>.txt へ書き出す。
        std::string name; args >> name;
        if (name.empty()) name = "camera_probe_log";
        m_camProbeLogging = false;
        std::filesystem::create_directories("debug_output");
        std::ofstream file("debug_output/" + name + ".txt");
        if (!file) {
            return "EDITOR_CAM_PROBE_LOG_END: cannot open file";
        }
        file << "frame  playerY  pivotY  pivotLag  camY  arm  target  hit  seg  stairs(...)  rectHit  dt  build  mode  edit  pieces  playerPieces  preview\n";
        int skippedFrames = 0;
        int throughFrames = 0;
        for (const std::string& l : m_camProbeLogLines) {
            file << l << '\n';
            if (l.find("SKIPPED_INSIDE=0") == std::string::npos) {
                ++skippedFrames;
            }
            // 階段が掃査対象なのに1つも当たらず、かつ壁/床にも当たっていないフレーム
            if (l.find("hit=0") != std::string::npos && l.find("considered=0") == std::string::npos) {
                ++throughFrames;
            }
        }
        file << "----\nsamples=" << m_camProbeLogLines.size()
             << "  framesWithStairsSkippedInside=" << skippedFrames
             << "  framesWithNoHitDespiteStairs=" << throughFrames << '\n';
        m_camProbeLogLines.clear();
        return "";
    }
    if (command == "EDITOR_CAM_DIST_WATCH_BEGIN") {
        // 以降 Update ごとにカメラ距離の「方向反転回数」を数える(グワングワン検出用)。
        m_camDistWatching = true;
        m_camDistWatchReversals = 0;
        m_camDistWatchSamples = 0;
        m_camDistWatchLast = m_owner.m_tpsCamera ? m_owner.m_tpsCamera->GetDistance() : 0.0f;
        m_camDistWatchLastDir = 0;
        return "";
    }
    if (command == "ASSERT_CAM_DIST_REVERSALS_MAX") {
        int maxRev = 4; args >> maxRev;
        m_camDistWatching = false;
        return (m_camDistWatchReversals <= maxRev) ? ""
            : ("ASSERT_CAM_DIST_REVERSALS_MAX: reversals " + std::to_string(m_camDistWatchReversals)
                + " over " + std::to_string(m_camDistWatchSamples) + " frames");
    }
    if (command == "ASSERT_CAN_EDIT") {
        int want = 1; args >> want;
        const bool now = CanEditNow();
        return (now == (want != 0)) ? ""
            : ("ASSERT_CAN_EDIT: CanEditNow=" + std::to_string(now ? 1 : 0));
    }
    if (command == "ASSERT_GUARD_EDIT") {
        int want = 1; args >> want;
        return (m_lastGuardEditAllowed == (want != 0)) ? ""
            : ("ASSERT_GUARD_EDIT: last=" + std::to_string(m_lastGuardEditAllowed ? 1 : 0));
    }
    if (command == "ASSERT_PAUSE_MODAL") {
        int want = 1; args >> want;
        return (m_pauseToEditModalOpen == (want != 0)) ? ""
            : ("ASSERT_PAUSE_MODAL: open=" + std::to_string(m_pauseToEditModalOpen ? 1 : 0));
    }
    if (command == "EDITOR_STEP") {
        int n = 1; args >> n;
        RequestStep(n);
        return "";
    }
    if (command == "EDITOR_MAXIMIZE") {
        std::string v; args >> v;
        MaxPanel p = MaxPanel::None;
        if (v == "SceneView") p = MaxPanel::SceneView;
        else if (v == "GameView") p = MaxPanel::GameView;
        m_maxPanel = p;
        return "";
    }
    if (command == "EDITOR_REVERT_RUNTIME") {
        RevertRuntimeEdit();
        return "";
    }
    if (command == "ASSERT_MIN_FPS") {
        float want = 30.0f; args >> want;
        // Debug は最適化無しで実測 3 割ほど落ちる(30 ピースで 29 FPS)。
        // 性能の回帰を見たいのは Develop / Release なので、Debug だけ基準を緩める。
        // (このアサートは長らく dispatch から漏れて一度も実行されていなかったため、
        //  しきい値 40 は Debug で検証されたことが無かった。)
#if !defined(NDEBUG)
        want *= 0.6f;
#endif
        const float fps = ImGui::GetIO().Framerate;
        if (fps + 0.5f < want) {
            return "ASSERT_MIN_FPS: got " + std::to_string(fps) + " want " + std::to_string(want);
        }
        return "";
    }
    if (command == "EDITOR_CAM_TARGET") {
        // オービットカメラの注視点を移動する(EDITOR_PALETTE_ADD の配置位置に使う)。
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_CAM_TARGET: bad args";
        m_camera.target = Vector3(x, y, z);
        float dist = 0.0f;
        if (args >> dist && dist > 1.0f) {
            m_camera.distance = dist;   // 任意: 4 番目の引数でオービット距離も指定(スクショ検証用)
        }
        return "";
    }
    if (command == "EDITOR_FOCUS_SELECTED") {
        // F キー相当: 選択中の Object / Player へオービットカメラを滑らかに寄せる。
        if (!m_selected && !m_playerSelected && !IsObjectSelected()) return "EDITOR_FOCUS_SELECTED: nothing selected";
        FocusOrbitCameraOnSelection();
        return "";
    }
    if (command == "ASSERT_ORBIT_TARGET_NEAR") {
        float x = 0.0f, y = 0.0f, z = 0.0f, tol = 20.0f;
        if (!(args >> x >> y >> z)) return "ASSERT_ORBIT_TARGET_NEAR: bad args";
        args >> tol;
        const float d = (m_camera.target - Vector3(x, y, z)).Length();
        return (d <= tol) ? "" : ("ASSERT_ORBIT_TARGET_NEAR: dist " + std::to_string(d)
            + " target (" + std::to_string(m_camera.target.x) + ","
            + std::to_string(m_camera.target.y) + "," + std::to_string(m_camera.target.z) + ")");
    }
    if (command == "ASSERT_ORBIT_DIST_MAX") {
        float maxDist = 0.0f;
        if (!(args >> maxDist)) return "ASSERT_ORBIT_DIST_MAX: bad args";
        return (m_camera.distance <= maxDist + 0.5f) ? ""
            : ("ASSERT_ORBIT_DIST_MAX: distance " + std::to_string(m_camera.distance));
    }
    if (command == "EDITOR_RENAME") {
        // <piece> <name...> : Hierarchy のダブルクリック リネームと同じ(カスタム名を付ける)。
        std::string tok; args >> tok;
        std::string name; std::getline(args, name);
        while (!name.empty() && (name.front() == ' ' || name.front() == '"')) name.erase(name.begin());
        while (!name.empty() && (name.back() == ' ' || name.back() == '"' || name.back() == '\r')) name.pop_back();
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_RENAME: no piece for '" + tok + "'";
        const int id = PieceId(c);
        if (id == 0) return "EDITOR_RENAME: piece has no id (editable?)";
        if (name.empty()) { m_pieceNames.erase(id); }
        else { m_pieceNames[id] = name; }
        m_hierarchyDirty = true;
        return "";
    }
    if (command == "ASSERT_PIECE_NAME") {
        std::string tok; args >> tok;
        std::string want; std::getline(args, want);
        while (!want.empty() && (want.front() == ' ' || want.front() == '"')) want.erase(want.begin());
        while (!want.empty() && (want.back() == ' ' || want.back() == '"' || want.back() == '\r')) want.pop_back();
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_NAME: no piece for '" + tok + "'";
        const std::string got = PieceDisplayName(PieceId(c));
        return (got == want) ? "" : ("ASSERT_PIECE_NAME: got '" + got + "' want '" + want + "'");
    }
    if (command == "EDITOR_MARK") {
        // <piece> : 印選択(Ctrl+クリック相当)をトグルする。
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_MARK: no piece for '" + tok + "'";
        ToggleMark(PieceId(c));
        return "";
    }
    if (command == "EDITOR_GROUP_MARKED") {
        GroupMarkedPieces();
        return m_groups.empty() ? "EDITOR_GROUP_MARKED: no group created" : "";
    }
    if (command == "EDITOR_SELECT_GROUP") {
        // <index> : m_groups の N 番目(0 始まり、-1 = 末尾)を選択する。
        int gi = 0; if (!(args >> gi)) return "EDITOR_SELECT_GROUP: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "EDITOR_SELECT_GROUP: out of range";
        m_selected = nullptr;
        m_playerSelected = false;
        m_stageManagerSelected = false;
        m_selectedGroupId = m_groups[gi].id;
        return "";
    }
    if (command == "EDITOR_GROUP_MOVE") {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_GROUP_MOVE: bad args";
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) return "EDITOR_GROUP_MOVE: no group selected";
        PushUndo();
        MoveGroupBy(*g, Vector3(x, y, z));
        return "";
    }
    if (command == "EDITOR_GROUP_ROTATE") {
        int q = 1; if (!(args >> q)) return "EDITOR_GROUP_ROTATE: bad args";
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) return "EDITOR_GROUP_ROTATE: no group selected";
        PushUndo();
        RotateGroupQuarters(*g, q);
        return "";
    }
    if (command == "EDITOR_UNGROUP") {
        int gi = 0; if (!(args >> gi)) return "EDITOR_UNGROUP: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "EDITOR_UNGROUP: out of range";
        UngroupGroup(m_groups[gi].id);
        return "";
    }
    if (command == "ASSERT_GROUP_COUNT") {
        int want = 0; if (!(args >> want)) return "ASSERT_GROUP_COUNT: bad args";
        return (static_cast<int>(m_groups.size()) == want) ? ""
            : ("ASSERT_GROUP_COUNT: got " + std::to_string(m_groups.size()) + " want " + std::to_string(want));
    }
    if (command == "ASSERT_GROUP_CHILDREN") {
        int gi = 0, want = 0;
        if (!(args >> gi >> want)) return "ASSERT_GROUP_CHILDREN: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "ASSERT_GROUP_CHILDREN: out of range";
        const int got = static_cast<int>(m_groups[gi].childIds.size());
        return (got == want) ? "" : ("ASSERT_GROUP_CHILDREN: got " + std::to_string(got) + " want " + std::to_string(want));
    }
    if (command == "EDITOR_HIERARCHY_CLEAR") {
        // メモリ上のグループ / カスタム名 / 印をすべて消す(サイドカーやピースは触らない)。
        // 自走テストを、ディスクに残ったサイドカーの影響なく回すために使う。
        m_groups.clear();
        m_pieceNames.clear();
        m_markedIds.clear();
        m_selectedGroupId = 0;
        m_groupNameCounter = 0;
        return "";
    }
    if (command == "EDITOR_HIERARCHY_ROUNDTRIP") {
        // 一時ファイルへ書く → メモリのグループ/名前を消す → 読み直す(シリアライズ往復検証)。
        // 本物の StageHierarchy.txt は汚さない。
        const std::string tmp = "debug_output/hierarchy_roundtrip.txt";
        std::vector<int> rowToId;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && !r.placement.isEditable) rowToId.push_back(PieceId(r.component));
        }
        WriteStageHierarchyFile(rowToId, tmp);
        m_groups.clear();
        m_pieceNames.clear();
        m_selectedGroupId = 0;
        LoadStageHierarchyFile(tmp);
        return "";
    }
    if (command == "EDITOR_SAMPLE_PIECE") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_SAMPLE_PIECE: no piece for '" + tok + "'";
        m_scriptCamSample = c->GetPlacement().position;   // 位置サンプル置き場を流用
        m_hasCamSample = true;
        return "";
    }
    if (command == "ASSERT_PIECE_DELTA") {
        std::string tok; args >> tok;
        float dx = 0.0f, dy = 0.0f, dz = 0.0f, tol = 1.0f;
        if (!(args >> dx >> dy >> dz)) return "ASSERT_PIECE_DELTA: bad args";
        args >> tol;
        if (!m_hasCamSample) return "ASSERT_PIECE_DELTA: no sample (EDITOR_SAMPLE_PIECE first)";
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_DELTA: no piece for '" + tok + "'";
        const Vector3 got = c->GetPlacement().position - m_scriptCamSample;
        const Vector3 want(dx, dy, dz);
        if ((got - want).Length() > std::max(0.01f, tol)) {
            return "ASSERT_PIECE_DELTA: got (" + std::to_string(got.x) + ","
                + std::to_string(got.y) + "," + std::to_string(got.z) + ")";
        }
        return "";
    }
    if (command == "EDITOR_PALETTE_SPAM") {
        // Palette ボタンを N 回連打したのと同じ(渦巻き敷き詰めを含めて実経路を通る)。
        std::string t; int n = 1; args >> t >> n;
        n = std::max(1, std::min(n, 300));
        for (int i = 0; i < n; ++i) {
            if (t == "PlainWall") PaletteAdd(BuildingType::Wall, false);
            else if (t == "PlainFloor") PaletteAdd(BuildingType::Floor, false);
            else if (t == "PlainStairs") PaletteAdd(BuildingType::Stairs, false);
            else if (t == "EditableWall") PaletteAdd(BuildingType::Wall, true);
            else if (t == "EditableFloor") PaletteAdd(BuildingType::Floor, true);
            else return "EDITOR_PALETTE_SPAM: unknown type " + t;
        }
        return "";
    }
    if (command == "EDITOR_STACK_EDITABLE_WALLS") {
        // 足場セル(3,3)に、根元判定を満たす編集壁の縦積みを N 段作る(性能検証用)。
        int n = 1; args >> n;
        n = std::max(1, std::min(n, 200));
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        for (int level = 0; level < n; ++level) {
            BuildingPiecePlacement p;
            p.type = BuildingType::Wall;
            p.isEditable = true;
            p.isFixedGeometry = true;
            p.yawQuarterTurns = 0;
            p.gridSize = g;
            p.size = Vector3(g, g, m_owner.m_wallThickness);
            p.wallThickness = m_owner.m_wallThickness;
            p.gridCoord = BuildingGridCoord{ 3, level, 3 };
            p.position = m_owner.GridCoordToWallWorldPosition(p.gridCoord, 0);
            if (!m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
                return "EDITOR_STACK_EDITABLE_WALLS: level " + std::to_string(level) + " not rooted";
            }
            BuildingPieceComponent* c = m_owner.CreateStagePiece(p, true);
            if (!c) return "EDITOR_STACK_EDITABLE_WALLS: create failed";
            m_pieceIds[c] = m_nextPieceId++;
        }
        return "";
    }
    if (command == "ASSERT_PIECE_ROOTED") {
        std::string tok; args >> tok;
        int want = 1; args >> want;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_ROOTED: no piece " + tok;
        const std::vector<bool> flags = m_owner.m_buildingManager.ComputeRootedFlags();
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (pieces[i].component == c) {
                const bool rooted = (i < flags.size()) && flags[i];
                if (rooted == (want != 0)) return "";
                return "ASSERT_PIECE_ROOTED: got " + std::to_string(rooted ? 1 : 0);
            }
        }
        return "ASSERT_PIECE_ROOTED: piece not in manager";
    }
    if (command == "ASSERT_NO_SLOT_OVERLAP") {
        // 全ピースの中で、同じ type かつ位置がほぼ一致するペアが無いことを確認する。
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        const float tol = g * 0.25f;
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (!pieces[i].component) continue;
            for (std::size_t j = i + 1; j < pieces.size(); ++j) {
                if (!pieces[j].component) continue;
                if (pieces[i].placement.type != pieces[j].placement.type) continue;
                // 壁は「直交する向き同士は別スロット」というのが配置側(SlotAlreadyOccupied)の
                // 規則。アサートにこの規則が無かったため、同じ位置の直交壁を重複と誤検出していた。
                // (このアサートは dispatch から漏れていて一度も実行されていなかったので
                //  この食い違いが表面化していなかった。)
                if (pieces[i].placement.type == BuildingType::Wall) {
                    const bool axisI = (std::abs(pieces[i].placement.yawQuarterTurns) % 2) != 0;
                    const bool axisJ = (std::abs(pieces[j].placement.yawQuarterTurns) % 2) != 0;
                    if (axisI != axisJ) continue;
                }
                const Vector3 d = pieces[i].placement.position - pieces[j].placement.position;
                if (std::abs(d.x) < tol && std::abs(d.y) < tol && std::abs(d.z) < tol) {
                    return "ASSERT_NO_SLOT_OVERLAP: overlap at ("
                        + std::to_string(pieces[i].placement.position.x) + ","
                        + std::to_string(pieces[i].placement.position.y) + ","
                        + std::to_string(pieces[i].placement.position.z) + ")";
                }
            }
        }
        return "";
    }
    if (command == "EDITOR_SELECT") {
        std::string tok; args >> tok;
        m_hierarchyScrollToSelection = true;   // Hierarchy を選択行までスクロール
        if (tok == "player") {
            if (!m_owner.m_playerObject) return "EDITOR_SELECT: no player";
            m_selected = nullptr;
            m_playerSelected = true;
            m_stageManagerSelected = false;
            return "";
        }
        if (tok == "stagemanager") {
            m_selected = nullptr;
            m_playerSelected = false;
            m_stageManagerSelected = true;
            return "";
        }
        m_playerSelected = false;
        m_stageManagerSelected = false;
        m_selected = ScriptResolvePiece(tok);
        if (tok != "none" && !m_selected) {
            return "EDITOR_SELECT: no piece for '" + tok + "'";
        }
        return "";
    }
    if (command == "EDITOR_MOVE" || command == "EDITOR_MOVE_TO") {
        if (!m_selected) return command + ": no selection";
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return command + ": bad args";
        BuildingPiecePlacement p = m_selected->GetPlacement();
        if (command == "EDITOR_MOVE") {
            p.position += Vector3(x, y, z);
        }
        else {
            p.position = Vector3(x, y, z);
        }
        ApplyPlacement(m_selected, p, "Script Move", true, m_floorSnapEnabled);
        return "";
    }
    if (command == "EDITOR_ROTATE") {
        if (!m_selected) return "EDITOR_ROTATE: no selection";
        int q = 1; args >> q;
        RotateSelected(q);
        return "";
    }
    if (command == "EDITOR_SCALE") {
        if (!m_selected) return "EDITOR_SCALE: no selection";
        float sx = 0.0f, sy = 0.0f, sz = 0.0f;
        if (!(args >> sx >> sy >> sz)) return "EDITOR_SCALE: bad args";
        PushUndo();
        BuildingPiecePlacement p = m_selected->GetPlacement();
        p.size = Vector3(std::max(4.0f, sx), std::max(4.0f, sy), std::max(4.0f, sz));
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Script Scale", "");
        return "";
    }
    if (command == "EDITOR_ADD") {
        std::string t; args >> t;
        if (t == "Wall") PaletteAdd(BuildingType::Wall);
        else if (t == "Floor") PaletteAdd(BuildingType::Floor);
        else if (t == "Stairs") PaletteAdd(BuildingType::Stairs);
        else return "EDITOR_ADD: unknown type " + t;
        return "";
    }
    if (command == "EDITOR_PALETTE_ADD") {
        std::string t; args >> t;
        if (t == "PlayerSpawn") PaletteAddMarker(MarkerKind::PlayerSpawn);
        else if (t == "Goal") PaletteAddMarker(MarkerKind::Goal);
        else if (t == "RespawnZone") PaletteAddMarker(MarkerKind::RespawnZone);
        else if (t == "EditableWall") PaletteAdd(BuildingType::Wall, true);
        else if (t == "EditableFloor") PaletteAdd(BuildingType::Floor, true);
        else return "EDITOR_PALETTE_ADD: unknown marker " + t;
        return "";
    }
    if (command == "EDITOR_SET_RESPAWN") {
        if (!m_selected) return "EDITOR_SET_RESPAWN: no selection";
        BuildingPiecePlacement p = m_selected->GetPlacement();
        if (!p.isRespawnZone) return "EDITOR_SET_RESPAWN: selection is not a RespawnZone";
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_SET_RESPAWN: bad args";
        PushUndo();
        p.respawnPoint = Vector3(x, y, z);
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Script Set Respawn", "");
        return "";
    }
    if (command == "EDITOR_DROP_RESPAWN") {
        return DropSelectedRespawnPointToFloor()
            ? "" : "EDITOR_DROP_RESPAWN: no floor below (or selection is not a RespawnZone)";
    }
    if (command == "EDITOR_PICK_RAY") {
        // SceneView のクリックと同じ選択。EDITOR_PICK_RAY 始点x y z 向きx y z
        Vector3 o, d;
        if (!(args >> o.x >> o.y >> o.z >> d.x >> d.y >> d.z) || d.Length() < 0.0001f) {
            return "EDITOR_PICK_RAY: bad args";
        }
        d.Normalize();
        PickPieceAlongRay(o, d, 100000.0f);
        return "";
    }
    if (command == "EDITOR_ASSERT_GOAL_FLAG_AT") {
        // ゴールの旗の足元(と到達判定の位置)が x y z(±tol)にあるか。
        // "marker" を渡すと Goal の足場の上面と比べる。
        float x = 0.0f, y = 0.0f, z = 0.0f, tol = 1.0f;
        std::string first;
        args >> first;
        if (first == "marker") {
            const BuildingPieceComponent* goal = FindGoalMarkerPiece();
            if (!goal) return "EDITOR_ASSERT_GOAL_FLAG_AT: no goal marker";
            const BuildingPiecePlacement& gp = goal->GetPlacement();
            x = gp.position.x;
            y = gp.position.y + gp.size.y * 0.5f;
            z = gp.position.z;
        }
        else {
            std::istringstream xs(first);
            if (!(xs >> x) || !(args >> y >> z)) return "EDITOR_ASSERT_GOAL_FLAG_AT: bad args";
        }
        args >> tol;
        if (!m_owner.m_goalMarkerObject) return "EDITOR_ASSERT_GOAL_FLAG_AT: no flag";
        const Vector3 f = m_owner.m_goalMarkerObject->GetTransform().GetPosition();
        constexpr float kFlagBaseHeight = 6.0f;   // GameScene.cpp の kStageMarkerHeight と同じ(旗の台座の厚み)
        const Vector3 foot(f.x, f.y - kFlagBaseHeight * 0.5f, f.z);
        const Vector3 g = m_owner.m_goalPosition;
        const auto near3 = [&](const Vector3& v) {
            return std::abs(v.x - x) <= tol && std::abs(v.y - y) <= tol && std::abs(v.z - z) <= tol;
        };
        if (!near3(foot) || !near3(g)) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "EDITOR_ASSERT_GOAL_FLAG_AT: flag %.1f %.1f %.1f goal %.1f %.1f %.1f",
                foot.x, foot.y, foot.z, g.x, g.y, g.z);
            return buf;
        }
        return "";
    }
    if (command == "EDITOR_ASSERT_SELECTED_TYPE") {
        // 選択中のピースの種類(wall/floor/stairs/zone/none)を確かめる。
        std::string want; args >> want;
        std::string got = "none";
        if (m_selected) {
            const BuildingPiecePlacement& p = m_selected->GetPlacement();
            got = p.isRespawnZone ? "zone"
                : (p.type == BuildingType::Wall) ? "wall" : (p.type == BuildingType::Floor) ? "floor" : "stairs";
        }
        if (got != want) return "EDITOR_ASSERT_SELECTED_TYPE: expected " + want + " actual " + got;
        return "";
    }
    if (command == "EDITOR_DELETE") {
        std::string tok;
        if (args >> tok) {
            m_selected = ScriptResolvePiece(tok);
        }
        if (!m_selected) return "EDITOR_DELETE: no selection";
        DeleteSelected();
        return "";
    }
    if (command == "EDITOR_DUPLICATE") {
        if (!m_selected) return "EDITOR_DUPLICATE: no selection";
        DuplicateSelected();
        return "";
    }
    if (command == "EDITOR_UNDO") { Undo(); return ""; }
    if (command == "EDITOR_REDO") { Redo(); return ""; }
    if (command == "EDITOR_RESET") { ResetToBaseline(); return ""; }
    if (command == "EDITOR_DEBUG_CUT_WALL") {
        // 検証用: 編集壁が無ければ 1 枚生成し、中央セルに穴を開ける。
        auto firstEditable = [&]() -> BuildingPieceComponent* {
            for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
                if (r.placement.isEditable && r.component) return r.component;
            }
            return nullptr;
        };
        if (!firstEditable()) {
            BuildingPiecePlacement p;
            p.type = BuildingType::Wall;
            p.isEditable = true;
            p.isFixedGeometry = true;
            p.size = Vector3(90.0f, 90.0f, 1.0f);
            p.gridSize = 90.0f;
            p.wallThickness = 1.0f;
            p.yawQuarterTurns = 0;
            p.gridCoord = BuildingGridCoord{ 3, 0, 3 };
            p.position = Vector3(315.0f, 45.0f, 270.0f);
            m_owner.SpawnEditablePiece(p);
        }
        BuildingPieceComponent* target = firstEditable();
        if (!target) return "EDITOR_DEBUG_CUT_WALL: spawn failed";
        BuildingPiecePlacement p = target->GetPlacement();
        p.wallCells[4] = false;
        p.floorCells[0] = false;
        m_owner.m_buildingManager.UpdatePiecePlacement(target, p);
        return "";
    }
    if (command == "EDITOR_FLOOR_SNAP") {
        if (!m_selected) return "EDITOR_FLOOR_SNAP: no selection";
        const bool prev = m_floorSnapEnabled;
        m_floorSnapEnabled = true;
        BuildingPiecePlacement p = m_selected->GetPlacement();
        ApplyPlacement(m_selected, p, "Script Floor Snap", false, true);
        m_floorSnapEnabled = prev;
        return "";
    }
    if (command == "EDITOR_SNAP_SET") {
        std::string key; args >> key;
        std::string val; args >> val;
        auto onoff = [&](const std::string& s) { return s == "on" || s == "1" || s == "true"; };
        if (key == "move") { m_moveSnap = static_cast<float>(std::atof(val.c_str())); m_moveSnapEnabled = true; }
        else if (key == "floor") m_floorSnapEnabled = onoff(val);
        else if (key == "edge") {
            if (val == "on" || val == "off" || val == "1" || val == "0" || val == "true" || val == "false") m_edgeSnapEnabled = onoff(val);
            else m_edgeSnapDist = static_cast<float>(std::atof(val.c_str()));
        }
        else if (key == "grid") m_gridSnapEnabled = onoff(val);
        else if (key == "line") m_softGridSnap = onoff(val);
        else return "EDITOR_SNAP_SET: unknown key " + key;
        return "";
    }
    if (command == "EDITOR_TOGGLE") {
        std::string name; args >> name;
        std::string val; args >> val;
        const bool on = (val == "on" || val == "1" || val == "true");
        if (name == "Cam" || name == "CamGizmo" || name == "Camera") m_showCameraGizmo = on;
        else if (name == "Grid") m_showSceneGrid = on;
        else if (name == "Full") m_showFullGrid = on;
        else return "EDITOR_TOGGLE: unknown " + name;
        return "";
    }
    if (command == "EDITOR_APPLY_OPEN") {
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
        BuildApplyRows();
        m_applyRowsBuilt = true;
        return "";
    }
    if (command == "EDITOR_APPLY_CHECK") {
        std::string a; args >> a;
        if (a == "all") { for (auto& r : m_applyRows) r.checked = true; }
        else if (a == "none") { for (auto& r : m_applyRows) r.checked = false; }
        else {
            const int idx = std::atoi(a.c_str());
            std::string b; args >> b;
            const bool v = (b == "true" || b == "1");
            if (idx >= 0 && idx < static_cast<int>(m_applyRows.size())) m_applyRows[idx].checked = v;
        }
        return "";
    }
    if (command == "EDITOR_APPLY_CONFIRM") {
        if (!m_applyRowsBuilt) { BuildApplyRows(); }
        ConfirmApply();
        m_applyModalOpen = false;
        m_applyRowsBuilt = false;
        return "";
    }
    if (command == "EDITOR_APPLY_CANCEL") {
        m_applyModalOpen = false;
        m_applyRowsBuilt = false;
        AddLog("[StageEditer] Apply canceled (script).");
        return "";
    }
    if (command == "EDITOR_STAGE_CHECK") { ExecuteStageCheck(); return ""; }
    if (command == "EDITOR_STAGE_CHECK_FIX") {
        std::string a; args >> a;
        int idx = -1;
        if (!a.empty() && (std::isdigit(static_cast<unsigned char>(a[0])) || a[0] == '-')) {
            idx = std::atoi(a.c_str());
        }
        else {
            for (std::size_t i = 0; i < m_lastIssues.size(); ++i) {
                if (m_lastIssues[i].code == a) { idx = static_cast<int>(i); break; }
            }
        }
        if (idx < 0) return "EDITOR_STAGE_CHECK_FIX: no issue " + a;
        ApplyStageCheckFix(idx);
        return "";
    }
    if (command == "EDITOR_STAGE_CHECK_CLICK") {
        int idx = 0; args >> idx;
        SelectAndFocusIssue(idx);
        return "";
    }
    if (command == "EDITOR_DUMP") {
        std::string name; args >> name;
        if (name.empty()) name = "editor_dump";
        std::ofstream f("debug_output/" + name + ".txt");
        std::vector<BuildingPieceComponent*> list;
        ScriptBuildPieceList(list);
        f << "pieceCount " << list.size() << "\n";
        f << "selected " << (m_selected ? PieceId(m_selected) : -1) << "\n";
        f << "selectedPtr " << static_cast<const void*>(m_selected) << "\n";
        f << "lastPtr " << (list.empty() ? nullptr : static_cast<const void*>(list.back())) << "\n";
        f << "undoDepth " << UndoDepth() << " redoDepth " << RedoDepth() << "\n";
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto it = m_pieceIds.find(list[i]);
            const int id = (it != m_pieceIds.end()) ? it->second : -1;
            const BuildingPiecePlacement p = list[i]->GetPlacement();
            f << "  [" << i << "] id=" << id << " type=" << TypeName(p.type)
              << " pos=" << p.position.x << "," << p.position.y << "," << p.position.z
              << " ptr=" << static_cast<const void*>(list[i]) << "\n";
        }
        return "";
    }
    if (command == "EDITOR_SCREENSHOT") {
#if GAME_ENABLE_DEBUG_UI
        std::string name; args >> name;
        if (name.empty()) name = "editor_shot";
        m_owner.RequestEditorScreenshot(name);
#endif
        return "";
    }

    // -------- 検証系 --------
    if (command == "ASSERT_EDITOR_PHASE") {
        std::string want; args >> want;
        return (want == "Editing") ? "" : ("ASSERT_EDITOR_PHASE: expected Editing got " + want);
    }
    if (command == "ASSERT_EDITOR_SELECTED") {
        std::string tok; args >> tok;
        if (tok == "player") {
            return m_playerSelected ? "" : "ASSERT_EDITOR_SELECTED: player not selected";
        }
        if (tok == "none") {
            return (m_selected || m_playerSelected) ? "ASSERT_EDITOR_SELECTED: expected none" : "";
        }
        BuildingPieceComponent* want = ScriptResolvePiece(tok);
        return (want && want == m_selected) ? "" : "ASSERT_EDITOR_SELECTED: mismatch";
    }
    if (command == "ASSERT_PIECE_TRANSFORM") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_TRANSFORM: no piece " + tok;
        const BuildingPiecePlacement p = c->GetPlacement();
        std::string field;
        while (args >> field) {
            if (field == "pos") {
                ExpectComp ex, ey, ez;
                ReadExpect(args, ex); ReadExpect(args, ey); ReadExpect(args, ez);
                if (ex.has && !ex.wild && std::abs(p.position.x - ex.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.x " + std::to_string(p.position.x);
                if (ey.has && !ey.wild && std::abs(p.position.y - ey.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.y " + std::to_string(p.position.y);
                if (ez.has && !ez.wild && std::abs(p.position.z - ez.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.z " + std::to_string(p.position.z);
            }
            else if (field == "pos_x") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.x - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_x " + std::to_string(p.position.x); }
            else if (field == "pos_y") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.y - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y); }
            else if (field == "pos_z") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.z - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_z " + std::to_string(p.position.z); }
            else if (field == "pos_y<") { float v = 0.0f; args >> v; if (!(p.position.y < v)) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y) + " not < " + std::to_string(v); }
            else if (field == "pos_y>") { float v = 0.0f; args >> v; if (!(p.position.y > v)) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y) + " not > " + std::to_string(v); }
            else if (field == "yaw") { int y = 0; args >> y; if (((p.yawQuarterTurns % 4) + 4) % 4 != ((y % 4) + 4) % 4) return "ASSERT_PIECE_TRANSFORM: yaw " + std::to_string(p.yawQuarterTurns); }
            else if (field == "size") {
                ExpectComp ex, ey, ez;
                ReadExpect(args, ex); ReadExpect(args, ey); ReadExpect(args, ez);
                if (ex.has && !ex.wild && std::abs(p.size.x - ex.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.x " + std::to_string(p.size.x);
                if (ey.has && !ey.wild && std::abs(p.size.y - ey.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.y " + std::to_string(p.size.y);
                if (ez.has && !ez.wild && std::abs(p.size.z - ez.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.z " + std::to_string(p.size.z);
            }
        }
        return "";
    }
    if (command == "ASSERT_UNDO_DEPTH") {
        int n = -1; args >> n;
        return (n == UndoDepth()) ? "" : ("ASSERT_UNDO_DEPTH: expected " + std::to_string(n) + " got " + std::to_string(UndoDepth()));
    }
    if (command == "ASSERT_REDO_DEPTH") {
        int n = -1; args >> n;
        return (n == RedoDepth()) ? "" : ("ASSERT_REDO_DEPTH: expected " + std::to_string(n) + " got " + std::to_string(RedoDepth()));
    }
    if (command == "ASSERT_DIRTY_COUNT") {
        std::string a; args >> a;
        BuildApplyRows();
        const int n = static_cast<int>(m_applyRows.size());
        if (a == "*") return (n > 0) ? "" : "ASSERT_DIRTY_COUNT: expected >0 got 0";
        return (std::atoi(a.c_str()) == n) ? "" : ("ASSERT_DIRTY_COUNT: got " + std::to_string(n));
    }
    if (command == "ASSERT_APPLY_ROW") {
        int idx = 0; args >> idx;
        std::string kw; args >> kw;   // "type"
        std::string want; args >> want;
        BuildApplyRows();
        if (idx < 0 || idx >= static_cast<int>(m_applyRows.size())) return "ASSERT_APPLY_ROW: no row " + std::to_string(idx);
        const char* got = (m_applyRows[idx].type == ChangeType::Modified) ? "Modified"
            : (m_applyRows[idx].type == ChangeType::Added) ? "Added" : "Deleted";
        return (want == got) ? "" : ("ASSERT_APPLY_ROW: got " + std::string(got));
    }
    if (command == "ASSERT_LAYOUT_UNCHANGED" || command == "ASSERT_LAYOUT_CHANGED") {
        std::ifstream file(m_owner.GetActiveStageLayoutFileName());
        std::stringstream ss; ss << file.rdbuf();
        const bool same = (ss.str() == m_scriptLayoutBaseline);
        if (command == "ASSERT_LAYOUT_UNCHANGED") return same ? "" : "ASSERT_LAYOUT_UNCHANGED: file differs";
        return same ? "ASSERT_LAYOUT_CHANGED: file identical" : "";
    }
    if (command == "ASSERT_EDITOR_PAUSED") {
        int n = 0; args >> n;
        return ((n != 0) == m_editorPaused) ? "" : "ASSERT_EDITOR_PAUSED: mismatch";
    }
    if (command == "ASSERT_PANEL_MAXIMIZED") {
        std::string want; args >> want;
        const char* got = (m_maxPanel == MaxPanel::SceneView) ? "SceneView"
            : (m_maxPanel == MaxPanel::GameView) ? "GameView" : "none";
        return (want == got) ? "" : ("ASSERT_PANEL_MAXIMIZED: got " + std::string(got));
    }
    if (command == "ASSERT_OBJECT_STILL" || command == "ASSERT_OBJECT_MOVED") {
        std::string name; args >> name;
        Vector3 cur(0.0f, 0.0f, 0.0f);
        if (name == "player" && m_owner.m_playerObject) {
            cur = m_owner.m_playerObject->GetTransform().GetPosition();
        }
        const bool moved = m_hasCamSample && ((cur - m_scriptCamSample).LengthSquared() > 1.0f);
        m_scriptCamSample = cur;
        m_hasCamSample = true;
        if (command == "ASSERT_OBJECT_STILL") return moved ? "ASSERT_OBJECT_STILL: moved" : "";
        return moved ? "" : "ASSERT_OBJECT_MOVED: did not move";
    }
    if (command == "ASSERT_CAMERA_GIZMO_VISIBLE") {
        int n = 0; args >> n;
        return ((n != 0) == m_showCameraGizmo) ? "" : "ASSERT_CAMERA_GIZMO_VISIBLE: mismatch";
    }
    if (command == "ASSERT_CAMERA_GIZMO_MOVED") {
        Vector3 eye, fwd; float fv = 0.0f, asp = 1.0f;
        GetGameCameraPose(eye, fwd, fv, asp);
        const bool moved = m_hasCamSample && ((eye - m_scriptCamSample).LengthSquared() > 1.0f);
        m_scriptCamSample = eye;
        m_hasCamSample = true;
        return moved ? "" : "ASSERT_CAMERA_GIZMO_MOVED: camera did not move";
    }
    if (command == "ASSERT_STAGE_CHECK") {
        std::string op; args >> op;
        std::string rest; std::getline(args, rest);
        // 前後の空白と引用符を除去。
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '"')) rest.erase(rest.begin());
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '"' || rest.back() == '\r')) rest.pop_back();
        auto hasCode = [&](const std::string& code) {
            for (const StageIssue& is : m_lastIssues) if (is.code == code) return true;
            return false;
        };
        if (op == "has") return hasCode(rest) ? "" : ("ASSERT_STAGE_CHECK: missing " + rest);
        if (op == "not") return hasCode(rest) ? ("ASSERT_STAGE_CHECK: unexpected " + rest) : "";
        if (op == "count") return (std::atoi(rest.c_str()) == static_cast<int>(m_lastIssues.size())) ? "" : "ASSERT_STAGE_CHECK: count mismatch";
        return "ASSERT_STAGE_CHECK: bad op " + op;
    }
    if (command == "ASSERT_CONSOLE_CONTAINS") {
        std::string rest; std::getline(args, rest);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '"')) rest.erase(rest.begin());
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '"' || rest.back() == '\r')) rest.pop_back();
        for (const ConsoleLine& cl : m_console) {
            if (cl.text.find(rest) != std::string::npos) return "";
        }
        return "ASSERT_CONSOLE_CONTAINS: '" + rest + "' not in console";
    }
    if (command == "ASSERT_PIECE_EDGE_GAP") {
        std::string ta, tb; args >> ta >> tb;
        float want = 0.0f; args >> want;
        BuildingPieceComponent* a = ScriptResolvePiece(ta);
        BuildingPieceComponent* b = ScriptResolvePiece(tb);
        if (!a || !b) return "ASSERT_PIECE_EDGE_GAP: piece not found";
        const BuildingPiecePlacement pa = a->GetPlacement();
        const BuildingPiecePlacement pb = b->GetPlacement();
        float ahx = 0.0f, ahy = 0.0f, ahz = 0.0f, bhx = 0.0f, bhy = 0.0f, bhz = 0.0f;
        PieceHalfExtent(pa, ahx, ahy, ahz);
        PieceHalfExtent(pb, bhx, bhy, bhz);
        const float gapX = std::abs(pa.position.x - pb.position.x) - (ahx + bhx);
        const float gapZ = std::abs(pa.position.z - pb.position.z) - (ahz + bhz);
        // 分離軸方向の隙間(直交軸が重なっている想定)。両軸重なりなら 0。
        const float gap = std::max(0.0f, std::max(gapX, gapZ));
        return (std::abs(gap - want) <= 1.5f) ? "" : ("ASSERT_PIECE_EDGE_GAP: got " + std::to_string(gap));
    }
    if (command == "ASSERT_MARKER_EXISTS") {
        std::string want; args >> want;
        for (const auto& kv : m_pieceMarkers) {
            if (std::string(MarkerName(kv.second)) == want) return "";
        }
        return "ASSERT_MARKER_EXISTS: no " + want;
    }
    if (command == "ASSERT_PLAYER_NEAR" || command == "ASSERT_GOAL_NEAR") {
        float x = 0.0f, z = 0.0f, tol = 20.0f;
        args >> x >> z >> tol;
        Vector3 p;
        if (command == "ASSERT_PLAYER_NEAR") {
            if (!m_owner.m_playerObject) return "ASSERT_PLAYER_NEAR: no player";
            p = m_owner.m_playerObject->GetTransform().GetPosition();
        }
        else {
            p = m_owner.m_goalPosition;
        }
        const float dx = p.x - x;
        const float dz = p.z - z;
        if (dx * dx + dz * dz > tol * tol) {
            return command + ": at (" + std::to_string(p.x) + "," + std::to_string(p.z)
                + ") want (" + std::to_string(x) + "," + std::to_string(z) + ")";
        }
        return "";
    }
    if (command == "ASSERT_PLAYER_Y") {
        // プレイヤーの足元の高さが [minY, maxY] に入っているか(着地・床のすり抜けの検証用)。
        float minY = 0.0f, maxY = 0.0f;
        if (!(args >> minY >> maxY)) return "ASSERT_PLAYER_Y: bad args";
        if (!m_owner.m_playerObject) return "ASSERT_PLAYER_Y: no player";
        const float y = m_owner.m_playerObject->GetTransform().GetPosition().y;
        if (y < minY || y > maxY) {
            return "ASSERT_PLAYER_Y: y=" + std::to_string(y)
                + " want [" + std::to_string(minY) + "," + std::to_string(maxY) + "]";
        }
        return "";
    }
    if (command == "ASSERT_EDITABLE_COUNT") {
        int want = -1; args >> want;
        int n = 0;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && r.placement.isEditable) ++n;
        }
        return (n == want) ? "" : ("ASSERT_EDITABLE_COUNT: want " + std::to_string(want) + " got " + std::to_string(n));
    }
    if (command == "ASSERT_PIECE_GRID_ALIGNED") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_GRID_ALIGNED: no piece " + tok;
        const BuildingPiecePlacement p = c->GetPlacement();
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        auto onLine = [&](float v) {
            const float r = v / g;
            return std::abs(r - std::round(r)) < 0.06f;
        };
        auto onCenter = [&](float v) {
            const float r = v / g - 0.5f;
            return std::abs(r - std::round(r)) < 0.06f;
        };
        if (p.type == BuildingType::Wall) {
            const bool okZ = (((p.yawQuarterTurns % 2) + 2) % 2) == 0;   // yaw0/2: Z on line, X center
            const bool a = okZ ? (onLine(p.position.z) && onCenter(p.position.x))
                               : (onLine(p.position.x) && onCenter(p.position.z));
            return a ? "" : ("ASSERT_PIECE_GRID_ALIGNED: wall not on grid line ("
                + std::to_string(p.position.x) + "," + std::to_string(p.position.z) + ")");
        }
        // 床/階段: セル中心。
        return (onCenter(p.position.x) && onCenter(p.position.z)) ? ""
            : ("ASSERT_PIECE_GRID_ALIGNED: not cell-centered ("
                + std::to_string(p.position.x) + "," + std::to_string(p.position.z) + ")");
    }
    if (command == "ASSERT_EDITABLE_WALLS_SOLID" || command == "ASSERT_EDITABLE_WALL_HOLE") {
        bool anyHole = false;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.placement.isEditable || !r.component) {
                continue;
            }
            for (bool cell : r.placement.wallCells) if (!cell) anyHole = true;
            for (bool cell : r.placement.floorCells) if (!cell) anyHole = true;
        }
        if (command == "ASSERT_EDITABLE_WALLS_SOLID") {
            // 編集壁が 0 枚でも「穴のある壁が無い」= PASS(vacuously true)。
            return anyHole ? "ASSERT_EDITABLE_WALLS_SOLID: a wall still has a hole" : "";
        }
        return anyHole ? "" : "ASSERT_EDITABLE_WALL_HOLE: no wall has a hole";
    }
    if (command == "ASSERT_CAMERA_HEAD_ON_SCREEN") {
        // Player の頭(足元 + 当たり判定の高さ)が画面の縦方向の内側に写っていること。
        //  「下り階段の終端で腰より下しか写らない」を機械的に検出する。垂直 FOV 50 度 = 上端 +25 度。
        //  引数: 上端からの余裕(度) [頭頂の足元からの高さ]。
        //  頭頂の高さは省略時は当たり判定の高さだが、描画モデルは当たり判定より背が高い
        //  (PlayerPRS Scale 30 で実測 足元+55。当たり判定は 40)。見た目で判定したい時は明示する。
        float marginDeg = 0.0f; args >> marginDeg;
        float headHeight = m_owner.m_playerCollisionHeight;
        float headArg = 0.0f;
        if (args >> headArg) {   // 読めなかった時に 0 で上書きされないよう一時変数で受ける
            headHeight = headArg;
        }
        if (!m_owner.m_tpsCamera || !m_owner.m_playerObject) return "ASSERT_CAMERA_HEAD_ON_SCREEN: no camera/player";
        const Vector3 cam = m_owner.m_tpsCamera->GetPosition();
        const Vector3 feet = m_owner.m_playerObject->GetTransform().GetPosition();
        const Vector3 head(feet.x, feet.y + headHeight, feet.z);
        const float yaw = m_owner.m_tpsCamera->GetYaw();
        const float pitch = m_owner.m_tpsCamera->GetPitch();
        const Vector3 fwd = m_owner.m_tpsCamera->GetForward();
        const Vector3 up(-std::sin(pitch) * std::sin(yaw), std::cos(pitch), -std::sin(pitch) * std::cos(yaw));
        const Vector3 v = head - cam;
        const float deg = std::atan2(v.Dot(up), v.Dot(fwd)) * 57.2957795f;
        constexpr float kHalfFovDeg = 25.0f;
        return (deg <= kHalfFovDeg - marginDeg) ? ""
            : ("ASSERT_CAMERA_HEAD_ON_SCREEN: head at " + std::to_string(deg) + " deg (top edge "
                + std::to_string(kHalfFovDeg - marginDeg) + "), pivotY-feet="
                + std::to_string(m_owner.m_tpsCamera->GetPivotPosition().y - feet.y)
                + " arm=" + std::to_string(m_owner.m_tpsCamera->GetArmFraction()));
    }
    if (command == "ASSERT_CAMERA_NOT_UNDER_STAIRS") {
        // カメラが階段の踏み面より下(= 階段の裏側。画面がランプ裏面で塞がる)に入っていないこと。
        //  踏み面は TryGetStairsTopY と同じ理想対角線(ローカルで Y == 奥方向 A)。
        //  セルの底面より下(高い階段の下の地面など)は正当に居られるので対象外。
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_NOT_UNDER_STAIRS: no camera";
        const Vector3 cam = m_owner.m_tpsCamera->GetPosition();
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.component || r.placement.type != BuildingType::Stairs) continue;
            const float h = std::max(1.0f, r.placement.gridSize) * 0.5f;
            const Vector3 to = cam - r.placement.position;
            const float lateral = to.Dot(BuildingManager::GetWallRight(r.placement.yawQuarterTurns));
            const float along = to.Dot(BuildingManager::GetWallForward(r.placement.yawQuarterTurns));
            if (std::abs(lateral) > h || std::abs(along) > h) continue;
            if (to.y < -h) continue;
            const float treadY = r.placement.position.y + along;
            if (cam.y < treadY - 1.0f) {
                return "ASSERT_CAMERA_NOT_UNDER_STAIRS: cam (" + std::to_string(cam.x) + ","
                    + std::to_string(cam.y) + "," + std::to_string(cam.z) + ") is "
                    + std::to_string(treadY - cam.y) + " below stairs at ("
                    + std::to_string(r.placement.position.x) + "," + std::to_string(r.placement.position.y)
                    + "," + std::to_string(r.placement.position.z) + ")";
            }
        }
        return "";
    }
    if (command == "ASSERT_CAMERA_ARM_FRACTION") {
        // アームの伸び率(0..1)が範囲内にあることを確認する。
        //  1 人称は廃止したので「モデルが消えていないか」= 寄りすぎていないか を見る。
        float minFraction = 0.0f, maxFraction = 1.0f;
        if (!(args >> minFraction >> maxFraction)) {
            return "ASSERT_CAMERA_ARM_FRACTION: bad args";
        }
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_ARM_FRACTION: no camera";
        const float fraction = m_owner.m_tpsCamera->GetArmFraction();
        return (fraction >= minFraction && fraction <= maxFraction) ? ""
            : ("ASSERT_CAMERA_ARM_FRACTION: got " + std::to_string(fraction)
                + " want [" + std::to_string(minFraction) + ", " + std::to_string(maxFraction) + "]");
    }
    if (command == "ASSERT_WALK_SURFACE_Y") {
        // 指定 XZ 直下の「歩ける面」の高さが expected ± tol にあることを確認する。
        // 階段頂上 / 継ぎ目で足が浮く(+数u)・ワープする段差を回帰で防ぐ。
        float x, y, z, expected, tol;
        if (!(args >> x >> y >> z >> expected >> tol)) {
            return "ASSERT_WALK_SURFACE_Y: bad args";
        }
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        float surfaceY = 0.0f;
        if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, y, z), radius, surfaceY)) {
            return "ASSERT_WALK_SURFACE_Y: no surface at ("
                + std::to_string(x) + "," + std::to_string(z) + ")";
        }
        return (std::abs(surfaceY - expected) <= tol) ? ""
            : ("ASSERT_WALK_SURFACE_Y: got " + std::to_string(surfaceY)
                + " expected " + std::to_string(expected) + " +/- " + std::to_string(tol));
    }
    if (command == "ASSERT_WALK_SURFACE_CONTINUOUS") {
        // p0→p1 を N 分割して「歩ける面」の高さを標本化し、隣り合う標本の段差が
        // maxStep を超えないことを確認する(階段頂上・継ぎ目で足が浮く / ワープするのを回帰で防ぐ)。
        float x0, y0, z0, x1, y1, z1, maxStep;
        int samples = 12;
        if (!(args >> x0 >> y0 >> z0 >> x1 >> y1 >> z1 >> samples >> maxStep)) {
            return "ASSERT_WALK_SURFACE_CONTINUOUS: bad args";
        }
        samples = std::max(2, std::min(samples, 200));
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        bool havePrev = false;
        float prevY = 0.0f;
        float worstStep = 0.0f;
        for (int i = 0; i < samples; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(samples - 1);
            const Vector3 p(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, z0 + (z1 - z0) * t);
            float surfaceY = 0.0f;
            if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(p, radius, surfaceY)) {
                havePrev = false;   // 面が無い区間はまたいで比較しない
                continue;
            }
            if (havePrev) {
                worstStep = std::max(worstStep, std::abs(surfaceY - prevY));
            }
            prevY = surfaceY;
            havePrev = true;
        }
        return (worstStep <= maxStep) ? ""
            : ("ASSERT_WALK_SURFACE_CONTINUOUS: worst step " + std::to_string(worstStep)
                + " > " + std::to_string(maxStep));
    }

    return command + ": unknown editor command";
}
