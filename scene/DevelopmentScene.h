#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include "../system/BuildConfig.h"
#include "../system/C3DShape.h"
#include "../system/SceneBase.h"
#include "../system/SceneClassFactory.h"

#if GAME_ENABLE_DEBUG_UI
#include "../system/DebugUI.h"
#endif

class DevelopmentCounterComponent;
class GameObject;
class GroundRenderComponent;
class StaticMeshRenderComponent;
class TransformDebugControlComponent;

class DevelopmentScene final : public SceneBase {
public:
    DevelopmentScene() = default;
    ~DevelopmentScene() override = default;

protected:
    // SceneBaseの初期化入口。最小構成用のカメラ、地面、指定モデルを生成する。
    void OnInit() override;

    // SceneBaseの更新入口。カメラ更新と検証用状態の更新を行う。
    void OnUpdate(uint64_t deltatime) override;

    // SceneBaseの描画入口。CameraManagerの行列反映とワールド軸描画を行う。
    void OnDraw(uint64_t deltatime) override;

    // SceneBaseの終了入口。DebugUIとCameraManager参照、非所有ポインタを整理する。
    void OnDispose() override;

private:
    void InitializeVisualObjects();
    void CreateDevelopmentGroundObject();
    void CreateDevelopmentModelObject();
    void ResetModelTransformToInitialValue();
    void DrawWorldAxis();

#if GAME_ENABLE_DEBUG_UI
    void DrawDebugWindow();
#endif

    // SceneBase/GameObject/Component基盤の動作確認用ポインタ。所有権はSceneBaseが持つ。
    GameObject* m_sampleObject = nullptr;
    GameObject* m_inactiveObject = nullptr;
    GameObject* m_destroyObject = nullptr;

    // 検証用Componentへの非所有参照。GameObject削除後はnullptrへ戻す。
    DevelopmentCounterComponent* m_sampleCounter = nullptr;
    DevelopmentCounterComponent* m_inactiveCounter = nullptr;

    // 最小構成で表示する地面とモデル。所有権はSceneBase/GameObject側に持たせる。
    GameObject* m_groundObject = nullptr;
    GameObject* m_modelObject = nullptr;
    GroundRenderComponent* m_groundRenderComponent = nullptr;
    StaticMeshRenderComponent* m_modelRenderComponent = nullptr;
    TransformDebugControlComponent* m_modelTransformDebugComponent = nullptr;

    bool m_hasTransform = false;
    bool m_canAddAndGetComponent = false;
    bool m_destroyRemoved = false;
    bool m_inactiveStayedStopped = true;
    bool m_canRenderStaticMeshComponent = false;
    bool m_canRenderGroundComponent = false;

    // Phase 6のCameraManager検証結果。DebugUIで状態確認するために保持する。
    bool m_hasActiveCamera = false;
    bool m_canFindDevelopmentCamera = false;

#if GAME_ENABLE_DEBUG_CAMERA
    // F1切り替えでDebugFreeCameraがActiveかどうかをDebugUIへ表示する。
    bool m_isDebugFreeCameraActive = false;
#endif

    // カメラ移動確認用のワールド軸。CarSceneと同じSegmentを使う。
    std::array<std::unique_ptr<Segment>, 3> m_axisSegments;

    // 指定FBXモデルのMeshManagerキー。
    std::string m_modelMeshId;

    bool m_visualObjectsReady = false;

    uint64_t m_elapsedTime = 0;

#if GAME_ENABLE_DEBUG_UI
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif
};

REGISTER_CLASS(DevelopmentScene)

