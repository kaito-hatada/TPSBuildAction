#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <d3d11.h>

#include "scene/StageSelection.h"
#include "system/CommonTypes.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

class StageEditorScene final : public SceneBase
{
public:
    StageEditorScene() = default;
    ~StageEditorScene() override = default;

protected:
    void OnInit() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnDispose() override;

private:
    struct StageEntry
    {
        const char* displayName = "";
        StageId stageId = StageId::Tutorial;
        const char* description = "";
    };

    struct PreviewTarget
    {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> renderTargetView;
        ComPtr<ID3D11ShaderResourceView> shaderResourceView;
        ComPtr<ID3D11Texture2D> depthTexture;
        ComPtr<ID3D11DepthStencilView> depthStencilView;
        int width = 0;
        int height = 0;
    };

    struct PreviewPiece
    {
        int type = 0;
        Vector3 position = Vector3(0.0f, 0.0f, 0.0f);
        Vector3 size = Vector3(1.0f, 1.0f, 1.0f);
        int yawQuarterTurns = 0;
    };

    static constexpr int kStageCount = 2;

    void DrawTopToolbarWindow();
    void DrawSceneSelectWindow();
    void DrawSceneViewWindow();
    void DrawGameSceneWindow();
    void DrawHierarchyWindow();
    void DrawInspectorWindow();
    void DrawObjectPaletteWindow();
    void DrawConsoleWindow();

    void StartRuntimePlay();
    bool PrepareRuntimeLayoutCopy();
    void AddConsoleLine(const std::string& line);
    const StageEntry& GetSelectedStage() const;
    void InvalidatePreviewLayout();
    void LoadPreviewLayoutIfNeeded();
    bool EnsurePreviewTarget(PreviewTarget& target, int width, int height);
    void RenderPreviewTarget(PreviewTarget& target, bool sceneView, int width, int height);
    void DrawPreviewGeometry(bool sceneView, float aspectRatio);
    void DrawViewportTexture(PreviewTarget& target, bool sceneView, const char* emptyMessage, float reservedHeight);
    void DrawPreviewGrid(float span, float step);

    std::array<StageEntry, kStageCount> m_stages{};
    int m_selectedStageIndex = 0;
    bool m_gridVisible = true;
    bool m_moveSnapEnabled = true;
    bool m_rotateSnapEnabled = true;
    bool m_floorSnapEnabled = true;
    bool m_edgeSnapEnabled = true;
    bool m_pendingAutoPlayForDebug = false;
    int m_gridSize = 10;
    float m_moveSnap = 10.0f;
    float m_rotateSnap = 15.0f;
    std::array<std::string, 8> m_consoleLines{};
    int m_consoleLineCount = 0;
    bool m_previewLayoutDirty = true;
    std::vector<PreviewPiece> m_previewPieces;
    PreviewTarget m_sceneViewTarget;
    PreviewTarget m_gameSceneTarget;
};

REGISTER_CLASS(StageEditorScene)
