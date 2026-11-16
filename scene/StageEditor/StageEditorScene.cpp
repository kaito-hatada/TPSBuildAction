#include "scene/StageEditor/StageEditorScene.h"
#include "system/DebugOutputPath.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "Application.h"
#include "scene/LoadingScene.h"
#include "system/C3DShape.h"
#include "system/imgui/imgui.h"
#include "system/renderer.h"

namespace
{
constexpr const char* kEditStageLayoutFileName = "StageLayout.txt";
const std::string kRuntimeLayoutDirectory = DebugOutput::Dir();
constexpr const char* kAutoPlayEnvVar = "TPS_STAGE_EDITER_AUTO_PLAY";
bool s_autoPlayConsumed = false;

const char* GetStageIdName(StageId stageId)
{
    switch (stageId) {
    case StageId::FreeBuild:
        return "FreeBuild";
    case StageId::Tutorial:
    default:
        return "Tutorial";
    }
}

bool IsAutoPlayEnabledByEnvironment()
{
    if (s_autoPlayConsumed) {
        return false;
    }

    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, kAutoPlayEnvVar);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    if (enabled) {
        s_autoPlayConsumed = true;
    }
    return enabled;
}
}

void StageEditorScene::OnInit()
{
    m_stages[0] = StageEntry{ "Tutorial", StageId::Tutorial, "Goal and time-limit stage." };
    m_stages[1] = StageEntry{ "FreeBuild", StageId::FreeBuild, "Build/Edit check stage without goal timer." };
    m_selectedStageIndex = 0;
    StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
    StageSelection::ClearStageEditerRuntime();

    AddConsoleLine("[StageEditer] Ready.");
    AddConsoleLine("[StageEditer] Edit Scene is protected until Play/Apply.");
    m_pendingAutoPlayForDebug = IsAutoPlayEnabledByEnvironment();
}

void StageEditorScene::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    if (m_pendingAutoPlayForDebug) {
        m_pendingAutoPlayForDebug = false;
        StartRuntimePlay();
    }
}

void StageEditorScene::OnDraw(uint64_t deltatime)
{
    (void)deltatime;

    LoadPreviewLayoutIfNeeded();

    ImGui::GetBackgroundDrawList()->AddRectFilled(
        ImVec2(0.0f, 0.0f),
        ImVec2(static_cast<float>(Application::GetWidth()), static_cast<float>(Application::GetHeight())),
        IM_COL32(18, 22, 34, 255));

    DrawTopToolbarWindow();
    DrawSceneViewWindow();
    DrawGameSceneWindow();
    DrawHierarchyWindow();
    DrawInspectorWindow();
    DrawObjectPaletteWindow();
    DrawConsoleWindow();
}

void StageEditorScene::OnDispose()
{
    m_sceneViewTarget = PreviewTarget{};
    m_gameSceneTarget = PreviewTarget{};
}

void StageEditorScene::DrawTopToolbarWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    constexpr float toolbarHeight = 58.0f;
    constexpr ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoCollapse;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, toolbarHeight), ImGuiCond_Always);
    ImGui::Begin("##StageEditerTopToolbar", nullptr, flags);

    ImGui::Text("TPS STAGE EDITER");
    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    if (ImGui::Button("Edit", ImVec2(72.0f, 0.0f))) {
        StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
        AddConsoleLine(std::string("[StageEditer] Editing: ") + GetSelectedStage().displayName);
    }
    ImGui::SameLine();
    if (ImGui::Button("Play", ImVec2(72.0f, 0.0f))) {
        StartRuntimePlay();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(true);
    ImGui::Button("Stop", ImVec2(72.0f, 0.0f));
    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();

    ImGui::SetNextItemWidth(180.0f);
    const char* preview = GetSelectedStage().displayName;
    if (ImGui::BeginCombo("Current Scene", preview)) {
        for (int i = 0; i < kStageCount; ++i) {
            const bool selected = (i == m_selectedStageIndex);
            if (ImGui::Selectable(m_stages[i].displayName, selected)) {
                m_selectedStageIndex = i;
                StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
                InvalidatePreviewLayout();
                AddConsoleLine(std::string("[StageEditer] Edit target changed: ") + GetSelectedStage().displayName);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::SameLine();
    ImGui::TextDisabled("|");
    ImGui::SameLine();
    ImGui::BeginDisabled(true);
    ImGui::Button("New", ImVec2(58.0f, 0.0f));
    ImGui::SameLine();
    ImGui::Button("Open", ImVec2(58.0f, 0.0f));
    ImGui::SameLine();
    ImGui::Button("Save", ImVec2(58.0f, 0.0f));
    ImGui::SameLine();
    ImGui::Button("Undo", ImVec2(58.0f, 0.0f));
    ImGui::SameLine();
    ImGui::Button("Redo", ImVec2(58.0f, 0.0f));
    ImGui::EndDisabled();

    ImGui::End();
}

void StageEditorScene::DrawSceneSelectWindow()
{
    ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(330.0f, 170.0f), ImGuiCond_FirstUseEver);
    ImGui::Begin("StageEditer - Scene Select");

    const char* preview = GetSelectedStage().displayName;
    if (ImGui::BeginCombo("Current Scene", preview)) {
        for (int i = 0; i < kStageCount; ++i) {
            const bool selected = (i == m_selectedStageIndex);
            if (ImGui::Selectable(m_stages[i].displayName, selected)) {
                m_selectedStageIndex = i;
                StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
                AddConsoleLine(std::string("[StageEditer] Edit target changed: ") + GetSelectedStage().displayName);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }

    ImGui::TextWrapped("%s", GetSelectedStage().description);
    if (ImGui::Button("Edit", ImVec2(92.0f, 0.0f))) {
        StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
        AddConsoleLine(std::string("[StageEditer] Editing: ") + GetSelectedStage().displayName);
    }
    ImGui::SameLine();
    if (ImGui::Button("Play", ImVec2(92.0f, 0.0f))) {
        StartRuntimePlay();
    }
    ImGui::SameLine();
    ImGui::BeginDisabled(true);
    ImGui::Button("Stop", ImVec2(92.0f, 0.0f));
    ImGui::EndDisabled();

    ImGui::End();
}

void StageEditorScene::DrawSceneViewWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float toolbarHeight = 58.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float mainTop = toolbarHeight + gap;
    const float mainBottom = screenHeight - bottomHeight - margin - gap;
    const float mainHeight = std::max(260.0f, mainBottom - mainTop);
    const float leftWidth = std::clamp(screenWidth * 0.16f, 220.0f, 300.0f);
    const float rightWidth = std::clamp(screenWidth * 0.24f, 320.0f, 430.0f);
    const float centerX = margin + leftWidth + gap;
    const float centerWidth = std::max(500.0f, screenWidth - centerX - rightWidth - gap - margin);
    const float sceneHeight = std::max(220.0f, mainHeight * 0.53f);

    ImGui::SetNextWindowPos(ImVec2(centerX, mainTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(centerWidth, sceneHeight), ImGuiCond_Appearing);
    ImGui::Begin("SceneView");

    ImGui::Text("Edit Scene: %s", GetSelectedStage().displayName);
    ImGui::SameLine();
    ImGui::TextDisabled("Scene camera");
    DrawViewportTexture(m_sceneViewTarget, true, "SceneView render target is not ready.", 76.0f);
    ImGui::Separator();
    ImGui::Checkbox("Grid", &m_gridVisible);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::InputInt("Grid Size", &m_gridSize);
    m_gridSize = std::clamp(m_gridSize, 1, 500);
    ImGui::SameLine();
    ImGui::Checkbox("Move Snap", &m_moveSnapEnabled);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::InputFloat("Move", &m_moveSnap);
    ImGui::Checkbox("Rotate Snap", &m_rotateSnapEnabled);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(72.0f);
    ImGui::InputFloat("Rotate", &m_rotateSnap);
    ImGui::SameLine();
    ImGui::Checkbox("Snap To Floor", &m_floorSnapEnabled);
    ImGui::SameLine();
    ImGui::Checkbox("Edge Snap", &m_edgeSnapEnabled);

    ImGui::End();
}

void StageEditorScene::DrawGameSceneWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float toolbarHeight = 58.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float mainTop = toolbarHeight + gap;
    const float mainBottom = screenHeight - bottomHeight - margin - gap;
    const float mainHeight = std::max(260.0f, mainBottom - mainTop);
    const float leftWidth = std::clamp(screenWidth * 0.16f, 220.0f, 300.0f);
    const float rightWidth = std::clamp(screenWidth * 0.24f, 320.0f, 430.0f);
    const float centerX = margin + leftWidth + gap;
    const float centerWidth = std::max(500.0f, screenWidth - centerX - rightWidth - gap - margin);
    const float sceneHeight = std::max(220.0f, mainHeight * 0.53f);
    const float gameTop = mainTop + sceneHeight + gap;
    const float gameHeight = std::max(160.0f, mainBottom - gameTop);

    ImGui::SetNextWindowPos(ImVec2(centerX, gameTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(centerWidth, gameHeight), ImGuiCond_Appearing);
    ImGui::Begin("GameScene");

    ImGui::Text("Runtime Scene: %s", GetSelectedStage().displayName);
    ImGui::SameLine();
    ImGui::TextDisabled("Game camera preview");
    DrawViewportTexture(m_gameSceneTarget, false, "GameScene render target is not ready.", 34.0f);
    ImGui::Text("Runtime layout copy: %s",
        StageSelection::GetRuntimeStageLayoutFileName().empty()
            ? "<none>"
            : StageSelection::GetRuntimeStageLayoutFileName().c_str());
    ImGui::SameLine();
    if (ImGui::Button("Play Selected Scene", ImVec2(180.0f, 0.0f))) {
        StartRuntimePlay();
    }

    ImGui::End();
}

void StageEditorScene::DrawHierarchyWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float toolbarHeight = 58.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float mainTop = toolbarHeight + gap;
    const float mainBottom = screenHeight - bottomHeight - margin - gap;
    const float mainHeight = std::max(260.0f, mainBottom - mainTop);
    const float hierarchyWidth = std::clamp(screenWidth * 0.16f, 220.0f, 300.0f);

    ImGui::SetNextWindowPos(ImVec2(margin, mainTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(hierarchyWidth, mainHeight), ImGuiCond_Appearing);
    ImGui::Begin("Hierarchy");
    ImGui::Text("%s", GetSelectedStage().displayName);
    ImGui::BulletText("Main Camera");
    ImGui::BulletText("PlayerSpawn");
    ImGui::BulletText("Goal");
    ImGui::BulletText("Ground");
    ImGui::BulletText("StageLayout Pieces");
    ImGui::End();
}

void StageEditorScene::DrawInspectorWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float toolbarHeight = 58.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float mainTop = toolbarHeight + gap;
    const float mainBottom = screenHeight - bottomHeight - margin - gap;
    const float mainHeight = std::max(260.0f, mainBottom - mainTop);
    const float inspectorWidth = std::clamp(screenWidth * 0.24f, 320.0f, 430.0f);
    const float inspectorX = screenWidth - margin - inspectorWidth;

    ImGui::SetNextWindowPos(ImVec2(inspectorX, mainTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(inspectorWidth, mainHeight), ImGuiCond_Appearing);
    ImGui::Begin("Inspector");
    ImGui::Text("Selected Object");
    ImGui::Separator();
    ImGui::TextDisabled("None");
    ImGui::TextWrapped("Position / Rotation / Scale editing will mark only edited fields dirty.");
    ImGui::End();
}

void StageEditorScene::DrawObjectPaletteWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float paletteWidth = std::clamp(screenWidth * 0.16f, 220.0f, 300.0f);
    const float bottomTop = screenHeight - bottomHeight - margin;

    ImGui::SetNextWindowPos(ImVec2(margin, bottomTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(paletteWidth, bottomHeight), ImGuiCond_Appearing);
    ImGui::Begin("Object / Asset Palette");
    ImGui::BulletText("Ground");
    ImGui::BulletText("Wall");
    ImGui::BulletText("Floor");
    ImGui::BulletText("Stairs");
    ImGui::BulletText("PlayerSpawn");
    ImGui::BulletText("Goal");
    ImGui::End();
}

void StageEditorScene::DrawConsoleWindow()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    const float margin = 14.0f;
    const float gap = 12.0f;
    const float bottomHeight = std::clamp(screenHeight * 0.22f, 150.0f, 230.0f);
    const float paletteWidth = std::clamp(screenWidth * 0.16f, 220.0f, 300.0f);
    const float consoleX = margin + paletteWidth + gap;
    const float consoleWidth = std::max(520.0f, screenWidth - consoleX - margin);
    const float bottomTop = screenHeight - bottomHeight - margin;

    ImGui::SetNextWindowPos(ImVec2(consoleX, bottomTop), ImGuiCond_Appearing);
    ImGui::SetNextWindowSize(ImVec2(consoleWidth, bottomHeight), ImGuiCond_Appearing);
    ImGui::Begin("Console / Debug");
    for (int i = 0; i < m_consoleLineCount; ++i) {
        ImGui::TextWrapped("%s", m_consoleLines[static_cast<std::size_t>(i)].c_str());
    }
    ImGui::End();
}

void StageEditorScene::StartRuntimePlay()
{
    StageSelection::SetSelectedStageId(GetSelectedStage().stageId);
    if (!PrepareRuntimeLayoutCopy()) {
        AddConsoleLine("[StageEditer] Runtime Scene copy failed.");
        return;
    }

    AddConsoleLine(std::string("[StageEditer] Play Runtime Scene: ") + GetSelectedStage().displayName);
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

bool StageEditorScene::PrepareRuntimeLayoutCopy()
{
    namespace fs = std::filesystem;

    std::error_code ec;
    fs::create_directories(kRuntimeLayoutDirectory, ec);
    if (ec) {
        return false;
    }

    const std::string runtimePath =
        std::string(kRuntimeLayoutDirectory) + "/stage_editer_runtime_" + GetStageIdName(GetSelectedStage().stageId) + ".txt";

    if (fs::exists(kEditStageLayoutFileName)) {
        fs::copy_file(kEditStageLayoutFileName, runtimePath, fs::copy_options::overwrite_existing, ec);
        if (ec) {
            return false;
        }
    }
    else {
        std::ofstream emptyRuntime(runtimePath);
        if (!emptyRuntime) {
            return false;
        }
    }

    StageSelection::BeginStageEditerRuntime(GetSelectedStage().stageId, runtimePath);
    return true;
}

void StageEditorScene::AddConsoleLine(const std::string& line)
{
    if (m_consoleLineCount < static_cast<int>(m_consoleLines.size())) {
        m_consoleLines[static_cast<std::size_t>(m_consoleLineCount++)] = line;
        return;
    }

    for (std::size_t i = 1; i < m_consoleLines.size(); ++i) {
        m_consoleLines[i - 1] = m_consoleLines[i];
    }
    m_consoleLines.back() = line;
}

const StageEditorScene::StageEntry& StageEditorScene::GetSelectedStage() const
{
    return m_stages[static_cast<std::size_t>(std::clamp(m_selectedStageIndex, 0, kStageCount - 1))];
}

void StageEditorScene::InvalidatePreviewLayout()
{
    m_previewLayoutDirty = true;
}

void StageEditorScene::LoadPreviewLayoutIfNeeded()
{
    if (!m_previewLayoutDirty) {
        return;
    }

    m_previewPieces.clear();
    std::ifstream file(kEditStageLayoutFileName);
    if (!file) {
        AddConsoleLine("[StageEditer] StageLayout.txt was not found. Preview uses default floor only.");
        m_previewLayoutDirty = false;
        return;
    }

    PreviewPiece piece;
    while (file >> piece.type
        >> piece.position.x >> piece.position.y >> piece.position.z
        >> piece.size.x >> piece.size.y >> piece.size.z
        >> piece.yawQuarterTurns) {
        piece.type = std::clamp(piece.type, 0, 2);
        piece.size.x = std::max(1.0f, piece.size.x);
        piece.size.y = std::max(1.0f, piece.size.y);
        piece.size.z = std::max(1.0f, piece.size.z);
        m_previewPieces.push_back(piece);
    }

    AddConsoleLine("[StageEditer] Preview loaded from StageLayout.txt.");
    m_previewLayoutDirty = false;
}

bool StageEditorScene::EnsurePreviewTarget(PreviewTarget& target, int width, int height)
{
    width = std::max(64, width);
    height = std::max(64, height);
    if (target.shaderResourceView && target.renderTargetView && target.depthStencilView
        && target.width == width && target.height == height) {
        return true;
    }

    target = PreviewTarget{};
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
    colorDesc.SampleDesc.Quality = 0;
    colorDesc.Usage = D3D11_USAGE_DEFAULT;
    colorDesc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    HRESULT hr = device->CreateTexture2D(&colorDesc, nullptr, target.texture.GetAddressOf());
    if (FAILED(hr)) {
        target = PreviewTarget{};
        return false;
    }

    hr = device->CreateRenderTargetView(target.texture.Get(), nullptr, target.renderTargetView.GetAddressOf());
    if (FAILED(hr)) {
        target = PreviewTarget{};
        return false;
    }

    hr = device->CreateShaderResourceView(target.texture.Get(), nullptr, target.shaderResourceView.GetAddressOf());
    if (FAILED(hr)) {
        target = PreviewTarget{};
        return false;
    }

    D3D11_TEXTURE2D_DESC depthDesc{};
    depthDesc.Width = static_cast<UINT>(width);
    depthDesc.Height = static_cast<UINT>(height);
    depthDesc.MipLevels = 1;
    depthDesc.ArraySize = 1;
    depthDesc.Format = DXGI_FORMAT_D32_FLOAT;
    depthDesc.SampleDesc.Count = 1;
    depthDesc.SampleDesc.Quality = 0;
    depthDesc.Usage = D3D11_USAGE_DEFAULT;
    depthDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL;

    hr = device->CreateTexture2D(&depthDesc, nullptr, target.depthTexture.GetAddressOf());
    if (FAILED(hr)) {
        target = PreviewTarget{};
        return false;
    }

    hr = device->CreateDepthStencilView(target.depthTexture.Get(), nullptr, target.depthStencilView.GetAddressOf());
    if (FAILED(hr)) {
        target = PreviewTarget{};
        return false;
    }

    return true;
}

void StageEditorScene::RenderPreviewTarget(PreviewTarget& target, bool sceneView, int width, int height)
{
    if (!EnsurePreviewTarget(target, width, height)) {
        return;
    }

    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    if (!context) {
        return;
    }

    ID3D11RenderTargetView* previousRenderTarget = nullptr;
    ID3D11DepthStencilView* previousDepthStencil = nullptr;
    context->OMGetRenderTargets(1, &previousRenderTarget, &previousDepthStencil);

    UINT viewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT previousViewports[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    context->RSGetViewports(&viewportCount, previousViewports);

    ID3D11ShaderResourceView* nullShaderResourceView = nullptr;
    context->PSSetShaderResources(0, 1, &nullShaderResourceView);

    ID3D11RenderTargetView* renderTargetView = target.renderTargetView.Get();
    context->OMSetRenderTargets(1, &renderTargetView, target.depthStencilView.Get());

    D3D11_VIEWPORT viewport{};
    viewport.TopLeftX = 0.0f;
    viewport.TopLeftY = 0.0f;
    viewport.Width = static_cast<float>(target.width);
    viewport.Height = static_cast<float>(target.height);
    viewport.MinDepth = 0.0f;
    viewport.MaxDepth = 1.0f;
    context->RSSetViewports(1, &viewport);

    const float clearColor[4] = { 0.065f, 0.075f, 0.095f, 1.0f };
    context->ClearRenderTargetView(renderTargetView, clearColor);
    context->ClearDepthStencilView(target.depthStencilView.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    Renderer::SetDepthEnable(true);
    Renderer::SetBlendState(BS_ALPHABLEND);
    DrawPreviewGeometry(sceneView, static_cast<float>(target.width) / static_cast<float>(target.height));

    context->OMSetRenderTargets(1, &previousRenderTarget, previousDepthStencil);
    if (viewportCount > 0) {
        context->RSSetViewports(viewportCount, previousViewports);
    }

    if (previousRenderTarget) {
        previousRenderTarget->Release();
    }
    if (previousDepthStencil) {
        previousDepthStencil->Release();
    }
}

void StageEditorScene::DrawPreviewGeometry(bool sceneView, float aspectRatio)
{
    Vector3 minPosition(0.0f, 0.0f, 0.0f);
    Vector3 maxPosition(900.0f, 180.0f, 1100.0f);
    if (!m_previewPieces.empty()) {
        minPosition = m_previewPieces.front().position;
        maxPosition = m_previewPieces.front().position;
        for (const PreviewPiece& piece : m_previewPieces) {
            minPosition.x = std::min(minPosition.x, piece.position.x);
            minPosition.y = std::min(minPosition.y, piece.position.y);
            minPosition.z = std::min(minPosition.z, piece.position.z);
            maxPosition.x = std::max(maxPosition.x, piece.position.x);
            maxPosition.y = std::max(maxPosition.y, piece.position.y);
            maxPosition.z = std::max(maxPosition.z, piece.position.z);
        }
    }

    const Vector3 center(
        (minPosition.x + maxPosition.x) * 0.5f,
        45.0f,
        (minPosition.z + maxPosition.z) * 0.5f);
    const float spanX = std::max(600.0f, maxPosition.x - minPosition.x + 360.0f);
    const float spanZ = std::max(600.0f, maxPosition.z - minPosition.z + 360.0f);
    const float span = std::max(spanX, spanZ);

    const Vector3 eye = sceneView
        ? Vector3(center.x - span * 0.55f, span * 0.78f, center.z - span * 0.62f)
        : Vector3(center.x - span * 0.48f, 135.0f, minPosition.z - span * 0.34f);
    const Vector3 target = sceneView
        ? center
        : Vector3(center.x, 55.0f, center.z + span * 0.22f);

    Matrix4x4 view = Matrix4x4::CreateLookAt(eye, target, Vector3(0.0f, 1.0f, 0.0f));
    Matrix4x4 projection = Matrix4x4::CreatePerspectiveFieldOfView(
        sceneView ? PI * 0.24f : PI * 0.30f,
        std::max(0.1f, aspectRatio),
        1.0f,
        6000.0f);
    Renderer::SetViewMatrix(&view);
    Renderer::SetProjectionMatrix(&projection);

    if (m_gridVisible) {
        DrawPreviewGrid(span, static_cast<float>(std::max(1, m_gridSize)));
    }

    Box groundBox(spanX, 6.0f, spanZ);
    groundBox.Draw(
        Matrix4x4::CreateTranslation(center.x, -5.0f, center.z),
        Color(0.22f, 0.26f, 0.24f, 1.0f));

    for (const PreviewPiece& piece : m_previewPieces) {
        const Color color = (piece.type == 0)
            ? Color(0.50f, 0.56f, 0.62f, 1.0f)
            : (piece.type == 1)
                ? Color(0.28f, 0.48f, 0.70f, 1.0f)
                : Color(0.68f, 0.56f, 0.34f, 1.0f);
        Box pieceBox(piece.size.x, piece.size.y, piece.size.z);
        const Matrix4x4 world =
            Matrix4x4::CreateRotationY(static_cast<float>(piece.yawQuarterTurns) * PI * 0.5f)
            * Matrix4x4::CreateTranslation(piece.position);
        pieceBox.Draw(world, color);
    }

    Box spawnBox(34.0f, 68.0f, 34.0f);
    spawnBox.Draw(Matrix4x4::CreateTranslation(90.0f, 34.0f, 90.0f), Color(0.10f, 0.85f, 0.95f, 1.0f));
    Box goalBox(46.0f, 92.0f, 46.0f);
    goalBox.Draw(Matrix4x4::CreateTranslation(585.0f, 46.0f, 1035.0f), Color(0.95f, 0.78f, 0.18f, 1.0f));

}

void StageEditorScene::DrawViewportTexture(
    PreviewTarget& target,
    bool sceneView,
    const char* emptyMessage,
    float reservedHeight)
{
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float maxWidth = std::max(64.0f, available.x);
    const float maxHeight = std::max(64.0f, available.y - reservedHeight);
    const ImVec2 imageSize(maxWidth, maxHeight);

    RenderPreviewTarget(
        target,
        sceneView,
        static_cast<int>(std::round(imageSize.x)),
        static_cast<int>(std::round(imageSize.y)));

    if (target.shaderResourceView) {
        ImGui::Image(
            reinterpret_cast<ImTextureID>(target.shaderResourceView.Get()),
            imageSize,
            ImVec2(0.0f, 0.0f),
            ImVec2(1.0f, 1.0f));
    }
    else {
        ImGui::Dummy(imageSize);
        ImGui::TextWrapped("%s", emptyMessage);
    }
}

void StageEditorScene::DrawPreviewGrid(float span, float step)
{
    const float halfSpan = std::max(300.0f, span * 0.6f);
    const int lineCount = static_cast<int>(std::ceil(halfSpan / step));
    const float length = static_cast<float>(lineCount) * step * 2.0f;
    const Color majorColor(0.16f, 0.42f, 0.60f, 0.55f);
    const Color minorColor(0.20f, 0.26f, 0.32f, 0.38f);

    for (int i = -lineCount; i <= lineCount; ++i) {
        const float coordinate = static_cast<float>(i) * step;
        const Color color = (i % 5 == 0) ? majorColor : minorColor;
        Segment xLine(
            Vector3(-halfSpan, 0.25f, coordinate),
            Vector3(halfSpan, 0.25f, coordinate));
        xLine.Draw(Matrix4x4::Identity, color);

        Segment zLine(
            Vector3(coordinate, 0.25f, -halfSpan),
            Vector3(coordinate, 0.25f, halfSpan));
        zLine.Draw(Matrix4x4::Identity, color);
    }
}
