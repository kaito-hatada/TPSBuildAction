#pragma once

// -----------------------------
//  StageEditer(SceneView / GameView 同時表示エディタ)本体。
//
//  GameScene のサブモードとして動作する。実行中の Scene は常に本物の GameScene で、
//  この Controller はエディタ用の追加レイヤー(2つの RenderTarget と ImGui パネル群)を
//  受け持つ。SceneView と GameView は同じ GameObject / BuildingManager を別カメラで
//  描いているだけなので、ピースを動かすと両方へ即反映される。
//
//  - SceneView : 編集用オービットカメラ。ピースの選択・移動を行う。
//  - GameView  : ゲーム用カメラ(TPSCamera)。Play 中は実際にプレイできる。
//  - Play/Stop : GameScene の GameObject 更新凍結/解除で切り替える。
//  - Apply To Stage: 明示確認後だけ StageLayout.txt へ保存する。
// -----------------------------

#include <cstdint>
#include <string>
#include <vector>

#include <d3d11.h>

#include "scene/StageSelection.h"
#include "system/CommonTypes.h"

class GameScene;
class BuildingPieceComponent;

class StageEditorController final
{
public:
    explicit StageEditorController(GameScene& owner);
    ~StageEditorController();

    StageEditorController(const StageEditorController&) = delete;
    StageEditorController& operator=(const StageEditorController&) = delete;

    // GameScene::OnUpdate / OnDraw のエディタモード分岐から呼ぶ。
    void Update(uint64_t deltatime);
    void Draw(uint64_t deltatime);

    bool IsPlaying() const { return m_playing; }

    // ImGui 入力欄編集中や GameView 非フォーカス時に、ゲーム側のアクション入力を
    // 無効化すべきか。GameScene が毎フレーム GameSettings へ渡す。
    bool IsGameInputSuppressed() const { return m_suppressGameInput; }

    // GameView パネルがフォーカスされているか。TPSCamera マウスルックのゲートに使う。
    bool IsGameViewFocused() const { return m_gameViewFocused; }

private:
    // オフスクリーン描画先(color + depth)。
    struct RenderTarget
    {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11Texture2D> depthTexture;
        ComPtr<ID3D11DepthStencilView> dsv;
        int width = 0;
        int height = 0;
    };

    // SceneView 用の編集カメラ。GameScene のカメラ系とは独立したローカル状態。
    struct OrbitCamera
    {
        Vector3 target = Vector3(0.0f, 0.0f, 0.0f);
        float yaw = 0.7f;
        float pitch = 0.62f;
        float distance = 1400.0f;
    };

    // Apply 差分表示用: エディタ操作で位置を変えたピースの記録。
    struct MovedPieceRecord
    {
        BuildingPieceComponent* piece = nullptr;
        Vector3 before = Vector3(0.0f, 0.0f, 0.0f);
        Vector3 after = Vector3(0.0f, 0.0f, 0.0f);
    };

    void DrawToolbar();
    void DrawSceneViewPanel();
    void DrawGameViewPanel();
    void DrawHierarchyPanel();
    void DrawInspectorPanel();
    void DrawConsolePanel();
    void DrawApplyModal();

    bool EnsureTarget(RenderTarget& target, int width, int height);
    void RenderWorldInto(RenderTarget& target, const Matrix4x4& view, const Matrix4x4& projection, uint64_t deltatime);
    void DrawSelectionGizmo(const BuildingPieceComponent* piece) const;

    Matrix4x4 BuildSceneViewMatrix() const;
    Matrix4x4 BuildProjectionLH(float aspect, float fovRadians) const;
    void FrameCameraToStage();

    void PickPieceAt(
        float localX, float localY,
        float imageWidth, float imageHeight,
        const Matrix4x4& view,
        const Matrix4x4& projection);

    bool RayToGroundPlane(
        float localX, float localY,
        float imageWidth, float imageHeight,
        const Matrix4x4& view,
        const Matrix4x4& projection,
        float planeY,
        Vector3& outHit) const;

    void MoveSelectedTo(const Vector3& worldPosition, bool snap);
    float GridSnapValue() const;

    void RequestPlay();
    void RequestStop();
    void RequestReloadStage(StageId stageId);
    void AddLog(const std::string& line);
    void RecordMove(BuildingPieceComponent* piece, const Vector3& before, const Vector3& after);

    GameScene& m_owner;

    RenderTarget m_sceneTarget;
    RenderTarget m_gameTarget;
    OrbitCamera m_camera;
    bool m_cameraFramed = false;

    bool m_playing = false;
    bool m_suppressGameInput = true;
    bool m_gameViewFocused = false;

    BuildingPieceComponent* m_selected = nullptr;
    bool m_draggingInSceneView = false;

    bool m_gridSnapEnabled = true;
    bool m_applyModalOpen = false;

    int m_frameCounter = 0;
    bool m_screenshotRequested = false;
    bool m_autoMoveDone = false;
    bool m_autoPlayDone = false;
    bool m_autoStopDone = false;
    bool m_autoApplyDone = false;

    std::vector<std::string> m_console;
    std::vector<MovedPieceRecord> m_movedPieces;
};
