#include "scene/StageEditorController.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>

#include <DirectXMath.h>

#include "Application.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"
#include "scene/GameScene.h"
#include "scene/LoadingScene.h"
#include "system/BuildConfig.h"
#include "system/C3DShape.h"
#include "system/CameraManager.h"
#include "system/renderer.h"
#include "system/utility.h"
#include "system/imgui/imgui.h"

namespace
{
// SceneView / GameView パネルの下部に確保する操作UI用の高さ。
constexpr float kSceneViewReservedHeight = 96.0f;
constexpr float kGameViewReservedHeight = 44.0f;

// LH パースペクティブの共通パラメータ(engine の Camera::Draw に合わせる)。
constexpr float kNearPlane = 1.0f;
constexpr float kFarPlane = 12000.0f;

const char* StageDisplayName(StageId stageId)
{
    return (stageId == StageId::FreeBuild) ? "FreeBuild" : "Tutorial";
}

// 通常起動には一切影響しない、自走検証専用の環境変数フック。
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

// 壁は yaw で footprint の X/Z が入れ替わる。選択枠用の軸平行半径を返す。
void PieceHalfExtent(const BuildingPiecePlacement& placement, float& halfX, float& halfY, float& halfZ)
{
    const bool rotateRightAngle = (std::abs(placement.yawQuarterTurns) % 2) != 0;
    halfX = (rotateRightAngle ? placement.size.z : placement.size.x) * 0.5f;
    halfY = placement.size.y * 0.5f;
    halfZ = (rotateRightAngle ? placement.size.x : placement.size.z) * 0.5f;
}
}

StageEditorController::StageEditorController(GameScene& owner)
    : m_owner(owner)
{
    AddLog("[StageEditer] Ready. SceneView / GameView are two windows onto the same scene.");
    AddLog("[StageEditer] Edit Scene is protected until Apply To Stage is confirmed.");
}

StageEditorController::~StageEditorController() = default;

// -----------------------------
//  更新: エディタ操作の状態だけを進める(GameObject の更新凍結は GameScene 側が制御)。
// -----------------------------
void StageEditorController::Update(uint64_t deltatime)
{
    (void)deltatime;

    const ImGuiIO& io = ImGui::GetIO();
    // Play 中で GameView にフォーカスがあり、かつ ImGui がキーボードを奪っていない時だけ
    // ゲーム側の入力を通す。それ以外(エディタ編集中/入力欄編集中)は抑制する。
    m_suppressGameInput = !m_playing || !m_gameViewFocused || io.WantCaptureKeyboard;

    ++m_frameCounter;

    // 通常起動では無効な自走検証フック(環境変数を明示的に立てた時だけ動く)。
    if (m_frameCounter >= 40 && !m_autoMoveDone && EnvFlagEnabled("TPS_EDITOR_AUTO_MOVE")) {
        m_autoMoveDone = true;
        for (const BuildingPieceRecord& record : m_owner.m_buildingManager.GetPieces()) {
            if (!record.placement.isEditable) {
                m_selected = record.component;
                break;
            }
        }
        if (m_selected) {
            const Vector3 p = m_selected->GetPlacement().position;
            MoveSelectedTo(Vector3(p.x + 300.0f, p.y, p.z + 300.0f), false);
            AddLog("[StageEditer] AUTO_MOVE: nudged first stage piece by (+300, 0, +300).");
        }
    }
    if (m_frameCounter >= 60 && !m_autoPlayDone && EnvFlagEnabled("TPS_EDITOR_AUTO_PLAY")) {
        m_autoPlayDone = true;
        if (!m_playing) {
            RequestPlay();
        }
    }
    if (m_frameCounter >= 150 && !m_autoStopDone && EnvFlagEnabled("TPS_EDITOR_AUTO_STOP")) {
        m_autoStopDone = true;
        if (m_playing) {
            RequestStop();
        }
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_OPEN")) {
        m_autoApplyDone = true;
        m_applyModalOpen = true;
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_CONFIRM")) {
        m_autoApplyDone = true;
        const bool ok = m_owner.SaveStageLayout();
        AddLog(ok ? "[StageEditer] AUTO_APPLY_CONFIRM: StageLayout.txt written."
                  : "[StageEditer] AUTO_APPLY_CONFIRM: save failed.");
        m_movedPieces.clear();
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

// -----------------------------
//  描画: SceneView / GameView を各 RenderTarget へ描き、ImGui パネルへ出す。
// -----------------------------
void StageEditorController::Draw(uint64_t deltatime)
{
    if (!m_cameraFramed) {
        FrameCameraToStage();
    }

    DrawToolbar();
    DrawSceneViewPanel();
    DrawGameViewPanel();
    DrawHierarchyPanel();
    DrawInspectorPanel();
    DrawConsolePanel();
    DrawApplyModal();

    (void)deltatime;
}

// -----------------------------
//  RenderTarget(color + depth)の生成・サイズ追従。
// -----------------------------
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
    if (FAILED(device->CreateTexture2D(&colorDesc, nullptr, target.texture.GetAddressOf()))) {
        target = RenderTarget{};
        return false;
    }
    if (FAILED(device->CreateRenderTargetView(target.texture.Get(), nullptr, target.rtv.GetAddressOf()))) {
        target = RenderTarget{};
        return false;
    }
    if (FAILED(device->CreateShaderResourceView(target.texture.Get(), nullptr, target.srv.GetAddressOf()))) {
        target = RenderTarget{};
        return false;
    }

    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = static_cast<UINT>(width);
    depthDesc.Height = static_cast<UINT>(height);
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(device->CreateTexture2D(&depthDesc, nullptr, target.depthTexture.GetAddressOf()))) {
        target = RenderTarget{};
        return false;
    }
    if (FAILED(device->CreateDepthStencilView(target.depthTexture.Get(), nullptr, target.dsv.GetAddressOf()))) {
        target = RenderTarget{};
        return false;
    }
    return true;
}

// -----------------------------
//  指定の view/projection で所有 GameObject を RenderTarget へ描く。
//  現在の RenderTarget / viewport を退避し、描画後に必ず戻す。
// -----------------------------
void StageEditorController::RenderWorldInto(
    RenderTarget& target,
    const Matrix4x4& view,
    const Matrix4x4& projection,
    uint64_t deltatime)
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

    m_owner.DrawGameObjectsForEditor(deltatime);

    if (&target == &m_sceneTarget && m_selected) {
        DrawSelectionGizmo(m_selected);
    }

    context->OMSetRenderTargets(1, &prevRtv, prevDsv);
    if (viewportCount > 0) {
        context->RSSetViewports(viewportCount, prevViewports);
    }
    if (prevRtv) {
        prevRtv->Release();
    }
    if (prevDsv) {
        prevDsv->Release();
    }
}

// -----------------------------
//  選択ピースの外枠(ワイヤー箱)を SceneView へ重ね描きする。
// -----------------------------
void StageEditorController::DrawSelectionGizmo(const BuildingPieceComponent* piece) const
{
    if (!piece) {
        return;
    }

    const BuildingPiecePlacement& placement = piece->GetPlacement();
    float halfX = 0.0f;
    float halfY = 0.0f;
    float halfZ = 0.0f;
    PieceHalfExtent(placement, halfX, halfY, halfZ);

    const Vector3 c = placement.position;
    const float margin = 6.0f;
    halfX += margin;
    halfY += margin;
    halfZ += margin;

    const Vector3 corners[8] = {
        Vector3(c.x - halfX, c.y - halfY, c.z - halfZ),
        Vector3(c.x + halfX, c.y - halfY, c.z - halfZ),
        Vector3(c.x + halfX, c.y - halfY, c.z + halfZ),
        Vector3(c.x - halfX, c.y - halfY, c.z + halfZ),
        Vector3(c.x - halfX, c.y + halfY, c.z - halfZ),
        Vector3(c.x + halfX, c.y + halfY, c.z - halfZ),
        Vector3(c.x + halfX, c.y + halfY, c.z + halfZ),
        Vector3(c.x - halfX, c.y + halfY, c.z + halfZ),
    };
    const int edges[12][2] = {
        {0,1},{1,2},{2,3},{3,0},
        {4,5},{5,6},{6,7},{7,4},
        {0,4},{1,5},{2,6},{3,7},
    };
    const Color lineColor(1.0f, 0.78f, 0.12f, 1.0f);
    for (const auto& edge : edges) {
        Segment segment(corners[edge[0]], corners[edge[1]]);
        segment.SetWidth(3.0f);
        segment.Draw(Matrix4x4::Identity, lineColor);
    }
}

Matrix4x4 StageEditorController::BuildSceneViewMatrix() const
{
    const float cp = std::cos(m_camera.pitch);
    const Vector3 direction(cp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), cp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + direction * m_camera.distance;
    return DirectX::XMMatrixLookAtLH(eye, m_camera.target, Vector3(0.0f, 1.0f, 0.0f));
}

Matrix4x4 StageEditorController::BuildProjectionLH(float aspect, float fovRadians) const
{
    aspect = std::max(0.1f, aspect);
    return DirectX::XMMatrixPerspectiveFovLH(fovRadians, aspect, kNearPlane, kFarPlane);
}

// -----------------------------
//  ステージ全体を収める初期構図を作る。
// -----------------------------
void StageEditorController::FrameCameraToStage()
{
    const auto& pieces = m_owner.m_buildingManager.GetPieces();
    if (pieces.empty()) {
        m_camera.target = Vector3(0.0f, 45.0f, 0.0f);
        m_camera.distance = 1400.0f;
        m_cameraFramed = true;
        return;
    }

    Vector3 minPosition = pieces.front().placement.position;
    Vector3 maxPosition = pieces.front().placement.position;
    for (const BuildingPieceRecord& record : pieces) {
        const Vector3& p = record.placement.position;
        minPosition = Vector3(std::min(minPosition.x, p.x), std::min(minPosition.y, p.y), std::min(minPosition.z, p.z));
        maxPosition = Vector3(std::max(maxPosition.x, p.x), std::max(maxPosition.y, p.y), std::max(maxPosition.z, p.z));
    }

    m_camera.target = (minPosition + maxPosition) * 0.5f;
    const Vector3 extent = maxPosition - minPosition;
    m_camera.distance = std::max(600.0f, std::max(extent.x, extent.z) * 1.3f + 500.0f);
    m_cameraFramed = true;
}

float StageEditorController::GridSnapValue() const
{
    if (!m_gridSnapEnabled) {
        return 1.0f;
    }
    return std::max(1.0f, m_owner.m_buildGridSpacing);
}

// -----------------------------
//  選択ピースを worldPosition へ移動する(XZ のみ、Y は保持)。
// -----------------------------
void StageEditorController::MoveSelectedTo(const Vector3& worldPosition, bool snap)
{
    if (!m_selected) {
        return;
    }

    BuildingPiecePlacement placement = m_selected->GetPlacement();
    const Vector3 before = placement.position;

    Vector3 next = worldPosition;
    next.y = before.y;
    if (snap) {
        const float g = GridSnapValue();
        next.x = std::round(next.x / g) * g;
        next.z = std::round(next.z / g) * g;
    }

    if ((next - before).LengthSquared() < 0.0001f) {
        return;
    }

    placement.position = next;
    m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, placement);
    RecordMove(m_selected, before, next);
}

// -----------------------------
//  SceneView パネル内クリック位置からピースを1つ選ぶ。
// -----------------------------
void StageEditorController::PickPieceAt(
    float localX, float localY,
    float imageWidth, float imageHeight,
    const Matrix4x4& view,
    const Matrix4x4& projection)
{
    const Vector3 nearPoint = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageWidth, imageHeight, 0.0f, 1.0f,
        projection, view, Matrix4x4::Identity);
    const Vector3 farPoint = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageWidth, imageHeight, 0.0f, 1.0f,
        projection, view, Matrix4x4::Identity);

    Vector3 direction = farPoint - nearPoint;
    const float length = direction.Length();
    if (length < 0.0001f) {
        return;
    }
    direction /= length;

    BuildingPieceRecord* hit = m_owner.m_buildingManager.FindPieceAlongRay(nearPoint, direction, length + 1.0f);
    m_selected = hit ? hit->component : nullptr;
    if (hit) {
        AddLog(std::string("[StageEditer] Selected: ") + (hit->gameObject ? hit->gameObject->GetName() : "piece"));
    }
}

// -----------------------------
//  SceneView パネル内マウス位置から、指定 Y の水平面との交点を求める。
// -----------------------------
bool StageEditorController::RayToGroundPlane(
    float localX, float localY,
    float imageWidth, float imageHeight,
    const Matrix4x4& view,
    const Matrix4x4& projection,
    float planeY,
    Vector3& outHit) const
{
    const Vector3 nearPoint = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageWidth, imageHeight, 0.0f, 1.0f,
        projection, view, Matrix4x4::Identity);
    const Vector3 farPoint = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageWidth, imageHeight, 0.0f, 1.0f,
        projection, view, Matrix4x4::Identity);

    const Vector3 direction = farPoint - nearPoint;
    if (std::abs(direction.y) < 0.0001f) {
        return false;
    }

    const float t = (planeY - nearPoint.y) / direction.y;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    outHit = nearPoint + direction * t;
    return true;
}

// -----------------------------
//  上部ツールバー: Scene 選択 / Play / Stop / Apply / スナップ。
// -----------------------------
void StageEditorController::DrawToolbar()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, 52.0f), ImGuiCond_Always);
    ImGui::Begin("##StageEditerToolbar", nullptr, flags);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("STAGE EDITER");
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    StageId current = m_owner.m_currentStageId;
    ImGui::SetNextItemWidth(160.0f);
    if (ImGui::BeginCombo("Scene", StageDisplayName(current))) {
        const StageId options[] = { StageId::Tutorial, StageId::FreeBuild };
        for (StageId option : options) {
            const bool selected = (option == current);
            if (ImGui::Selectable(StageDisplayName(option), selected) && option != current) {
                RequestReloadStage(option);
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    ImGui::BeginDisabled(m_playing);
    if (ImGui::Button("Play", ImVec2(72.0f, 0.0f))) {
        RequestPlay();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(!m_playing);
    if (ImGui::Button("Stop", ImVec2(72.0f, 0.0f))) {
        RequestStop();
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    if (ImGui::Button("Apply To Stage", ImVec2(130.0f, 0.0f))) {
        m_applyModalOpen = true;
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::Checkbox("Grid Snap", &m_gridSnapEnabled);
    ImGui::SameLine();
    ImGui::TextDisabled(m_playing ? "PLAYING" : "EDIT (frozen)");

    ImGui::End();
}

// -----------------------------
//  SceneView パネル(編集用オービットカメラ)。
// -----------------------------
void StageEditorController::DrawSceneViewPanel()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float leftWidth = 236.0f;
    const float rightWidth = 288.0f;
    const float centerX = leftWidth + 16.0f;
    const float centerWidth = screenWidth - centerX - rightWidth - 16.0f;
    const float centerTop = 58.0f;
    const float sceneHeight = (screenHeight - centerTop - 12.0f) * 0.56f;

    ImGui::SetNextWindowPos(ImVec2(centerX, centerTop), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(centerWidth, sceneHeight), ImGuiCond_FirstUseEver);
    ImGui::Begin("SceneView###StageEditerSceneView");

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageWidth = std::max(64, static_cast<int>(avail.x));
    const int imageHeight = std::max(64, static_cast<int>(avail.y - kSceneViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageWidth), static_cast<float>(imageHeight));

    const Matrix4x4 view = BuildSceneViewMatrix();
    const Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(42.0f));

    EnsureTarget(m_sceneTarget, imageWidth, imageHeight);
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

    if (hovered) {
        const float wheel = ImGui::GetIO().MouseWheel;
        if (wheel != 0.0f) {
            m_camera.distance = std::clamp(m_camera.distance * (1.0f - wheel * 0.12f), 120.0f, 8000.0f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 0.0f)) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            m_camera.yaw -= delta.x * 0.01f;
            m_camera.pitch = std::clamp(m_camera.pitch + delta.y * 0.01f, -1.45f, 1.45f);
        }
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 0.0f)) {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            const float cp = std::cos(m_camera.yaw);
            const float sp = std::sin(m_camera.yaw);
            const Vector3 right(cp, 0.0f, -sp);
            const Vector3 up(0.0f, 1.0f, 0.0f);
            const float panScale = m_camera.distance * 0.0016f;
            m_camera.target += right * (-delta.x * panScale) + up * (delta.y * panScale);
        }

        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            PickPieceAt(localX, localY, imageSize.x, imageSize.y, view, projection);
            m_draggingInSceneView = (m_selected != nullptr);
        }
    }

    if (m_draggingInSceneView && m_selected && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f)) {
        Vector3 hit;
        if (RayToGroundPlane(localX, localY, imageSize.x, imageSize.y, view, projection,
                m_selected->GetPlacement().position.y, hit)) {
            MoveSelectedTo(hit, m_gridSnapEnabled);
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_draggingInSceneView = false;
    }

    ImGui::Separator();
    ImGui::TextDisabled("LMB: select / drag move   RMB: orbit   MMB: pan   Wheel: zoom");
    if (m_selected) {
        const Vector3& p = m_selected->GetPlacement().position;
        ImGui::Text("Selected pos: %.1f, %.1f, %.1f", p.x, p.y, p.z);
    }
    else {
        ImGui::TextDisabled("No piece selected");
    }

    ImGui::End();
}

// -----------------------------
//  GameView パネル(実ゲームカメラ・Play 中は実プレイ)。
// -----------------------------
void StageEditorController::DrawGameViewPanel()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float leftWidth = 236.0f;
    const float rightWidth = 288.0f;
    const float centerX = leftWidth + 16.0f;
    const float centerWidth = screenWidth - centerX - rightWidth - 16.0f;
    const float centerTop = 58.0f;
    const float sceneHeight = (screenHeight - centerTop - 12.0f) * 0.56f;
    const float gameTop = centerTop + sceneHeight + 8.0f;
    const float gameHeight = screenHeight - gameTop - 12.0f;

    ImGui::SetNextWindowPos(ImVec2(centerX, gameTop), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(centerWidth, gameHeight), ImGuiCond_FirstUseEver);
    ImGui::Begin("GameView###StageEditerGameView");

    m_gameViewFocused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int imageWidth = std::max(64, static_cast<int>(avail.x));
    const int imageHeight = std::max(64, static_cast<int>(avail.y - kGameViewReservedHeight));
    const ImVec2 imageSize(static_cast<float>(imageWidth), static_cast<float>(imageHeight));

    const Vector3 eye = CameraManager::GetActiveCameraPosition();
    const Vector3 lookAt = CameraManager::GetActiveCameraLookat();
    Matrix4x4 view = DirectX::XMMatrixLookAtLH(eye, lookAt, Vector3(0.0f, 1.0f, 0.0f));
    Matrix4x4 projection = BuildProjectionLH(imageSize.x / imageSize.y, DirectX::XMConvertToRadians(45.0f));

    EnsureTarget(m_gameTarget, imageWidth, imageHeight);
    RenderWorldInto(m_gameTarget, view, projection, 0);

    if (m_gameTarget.srv) {
        ImGui::Image(reinterpret_cast<ImTextureID>(m_gameTarget.srv.Get()), imageSize);
    }
    else {
        ImGui::Dummy(imageSize);
    }

    ImGui::Separator();
    if (!m_playing) {
        ImGui::TextDisabled("Press Play to control the character here.");
    }
    else if (m_gameViewFocused) {
        ImGui::TextDisabled("PLAYING - WASD / Jump / RMB look. Click SceneView to keep editing.");
    }
    else {
        ImGui::TextDisabled("Click this panel to control the character.");
    }

    ImGui::End();
}

// -----------------------------
//  Hierarchy: StageLayout ピース一覧(選択可能)。
// -----------------------------
void StageEditorController::DrawHierarchyPanel()
{
    const float screenHeight = static_cast<float>(Application::GetHeight());
    ImGui::SetNextWindowPos(ImVec2(8.0f, 58.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(236.0f, (screenHeight - 70.0f) * 0.55f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Hierarchy###StageEditerHierarchy");

    ImGui::Text("%s", StageDisplayName(m_owner.m_currentStageId));
    ImGui::Separator();

    const auto& pieces = m_owner.m_buildingManager.GetPieces();
    int index = 0;
    for (const BuildingPieceRecord& record : pieces) {
        if (record.placement.isEditable) {
            continue;
        }
        const char* typeName =
            (record.placement.type == BuildingType::Wall) ? "Wall"
            : (record.placement.type == BuildingType::Floor) ? "Floor"
            : "Stairs";
        char label[96];
        std::snprintf(label, sizeof(label), "%s##piece%d", typeName, index++);
        const bool selected = (record.component == m_selected);
        if (ImGui::Selectable(label, selected)) {
            m_selected = record.component;
        }
    }
    if (index == 0) {
        ImGui::TextDisabled("(no stage pieces)");
    }

    ImGui::End();
}

// -----------------------------
//  Inspector: 選択ピースの Transform(Position のみ編集可能)。
// -----------------------------
void StageEditorController::DrawInspectorPanel()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    ImGui::SetNextWindowPos(ImVec2(screenWidth - 296.0f, 58.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(288.0f, screenHeight - 70.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Inspector###StageEditerInspector");

    if (!m_selected) {
        ImGui::TextDisabled("No piece selected");
        ImGui::End();
        return;
    }

    const BuildingPiecePlacement& placement = m_selected->GetPlacement();
    ImGui::Text("Type  : %s",
        (placement.type == BuildingType::Wall) ? "Wall"
        : (placement.type == BuildingType::Floor) ? "Floor" : "Stairs");
    ImGui::Text("Size  : %.0f x %.0f x %.0f", placement.size.x, placement.size.y, placement.size.z);
    ImGui::Text("Yaw   : %d", placement.yawQuarterTurns);
    ImGui::Separator();

    float position[3] = { placement.position.x, placement.position.y, placement.position.z };
    if (ImGui::DragFloat3("Position", position, 1.0f)) {
        BuildingPiecePlacement moved = placement;
        const Vector3 before = moved.position;
        moved.position = Vector3(position[0], position[1], position[2]);
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, moved);
        RecordMove(m_selected, before, moved.position);
    }
    if (ImGui::Button("Snap To Grid")) {
        const float g = GridSnapValue();
        const Vector3 before = m_selected->GetPlacement().position;
        BuildingPiecePlacement moved = m_selected->GetPlacement();
        moved.position.x = std::round(before.x / g) * g;
        moved.position.z = std::round(before.z / g) * g;
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, moved);
        RecordMove(m_selected, before, moved.position);
    }

    ImGui::End();
}

// -----------------------------
//  Console / Debug ログ。
// -----------------------------
void StageEditorController::DrawConsolePanel()
{
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float top = 58.0f + (screenHeight - 70.0f) * 0.55f + 8.0f;
    ImGui::SetNextWindowPos(ImVec2(8.0f, top), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(236.0f, screenHeight - top - 12.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("Console / Debug###StageEditerConsole");

    for (const std::string& line : m_console) {
        ImGui::TextWrapped("%s", line.c_str());
    }
    if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 4.0f) {
        ImGui::SetScrollHereY(1.0f);
    }

    ImGui::End();
}

// -----------------------------
//  Apply To Stage 確認モーダル。確定時だけ StageLayout.txt へ保存する。
// -----------------------------
void StageEditorController::DrawApplyModal()
{
    if (m_applyModalOpen) {
        ImGui::OpenPopup("Apply To Stage - Confirm");
    }

    if (ImGui::BeginPopupModal("Apply To Stage - Confirm", &m_applyModalOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Write StageEditer changes to the Edit Scene (StageLayout.txt).");
        ImGui::Separator();
        ImGui::Text("Target Edit Scene : %s", StageDisplayName(m_owner.m_currentStageId));
        ImGui::Text("Moved pieces      : %d", static_cast<int>(m_movedPieces.size()));
        ImGui::Separator();

        if (m_movedPieces.empty()) {
            ImGui::TextDisabled("No StageEditer edits to apply.");
        }
        else {
            for (const MovedPieceRecord& record : m_movedPieces) {
                ImGui::BulletText("Before : %.1f / %.1f / %.1f", record.before.x, record.before.y, record.before.z);
                ImGui::Text("        After  : %.1f / %.1f / %.1f", record.after.x, record.after.y, record.after.z);
                ImGui::Text("        Delta  : %+.1f / %+.1f / %+.1f",
                    record.after.x - record.before.x,
                    record.after.y - record.before.y,
                    record.after.z - record.before.z);
                ImGui::Separator();
            }
        }

        if (ImGui::Button("Apply To Stage", ImVec2(150.0f, 0.0f))) {
            const bool ok = m_owner.SaveStageLayout();
            AddLog(ok
                ? "[StageEditer] Apply To Stage completed. StageLayout.txt updated."
                : "[StageEditer] Apply failed: StageLayout.txt was not written.");
            if (ok) {
                m_movedPieces.clear();
            }
            m_applyModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            AddLog("[StageEditer] Apply canceled. StageLayout.txt was not changed.");
            m_applyModalOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

void StageEditorController::RequestPlay()
{
    m_owner.EnterEditorPlay();
    m_playing = true;
    AddLog("[StageEditer] Play: running the selected scene in GameView.");
}

void StageEditorController::RequestStop()
{
    m_owner.ExitEditorPlay();
    m_playing = false;
    m_gameViewFocused = false;
    AddLog("[StageEditer] Stop: back to edit. Piece edits kept, StageLayout.txt untouched.");
}

void StageEditorController::RequestReloadStage(StageId stageId)
{
    StageSelection::EnterStageEditorEditor(stageId);
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

void StageEditorController::AddLog(const std::string& line)
{
    m_console.push_back(line);
    if (m_console.size() > 200) {
        m_console.erase(m_console.begin(), m_console.begin() + (m_console.size() - 200));
    }
}

// -----------------------------
//  同じピースの移動は 1 レコードに畳み込む(before は最初の値を保持)。
// -----------------------------
void StageEditorController::RecordMove(BuildingPieceComponent* piece, const Vector3& before, const Vector3& after)
{
    for (MovedPieceRecord& record : m_movedPieces) {
        if (record.piece == piece) {
            record.after = after;
            return;
        }
    }
    m_movedPieces.push_back(MovedPieceRecord{ piece, before, after });
}
