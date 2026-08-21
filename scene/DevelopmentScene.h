#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>
#include <cstdint>
#include <memory>
#include <string>

#include "system/BuildConfig.h"
#include "system/C3DShape.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"

#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
#endif

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class DevelopmentCounterComponent;
class GameObject;
class GroundRenderComponent;
class PlayerAnimationComponent;
class PlayerControllerComponent;
class PlayerGroundCollisionComponent;
class TPSCamera;
class TransformDebugControlComponent;

#pragma endregion

class DevelopmentScene final : public SceneBase
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    DevelopmentScene() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~DevelopmentScene() override = default;

#pragma endregion

protected:

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // -----------------------------
    //  DevelopmentSceneの初期化入口。
    // -----------------------------
    void OnInit() override;

    // -----------------------------
    //  DevelopmentSceneの更新入口。
    // -----------------------------
    void OnUpdate(uint64_t deltatime) override;

    // -----------------------------
    //  DevelopmentSceneの描画入口。
    // -----------------------------
    void OnDraw(uint64_t deltatime) override;

    // -----------------------------
    //  DevelopmentSceneの終了入口。
    // -----------------------------
    void OnDispose() override;

#pragma endregion

private:

// -----------------------------
//  Init処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

    // -----------------------------
    //  表示確認用のObjectを初期化する。
    // -----------------------------
    void InitializeVisualObjects();

    // -----------------------------
    //  開発用の地面Objectを作成する。
    // -----------------------------
    void CreateDevelopmentGroundObject();

    // -----------------------------
    //  Player用GameObjectを作成する。
    // -----------------------------
    void CreatePlayerObject();

#pragma endregion

// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

    // -----------------------------
    //  ワールド軸を描画する。
    // -----------------------------
    void DrawWorldAxis();

#if GAME_ENABLE_DEBUG_UI
    // -----------------------------
    //  DevelopmentScene用DebugUIを描画する。
    // -----------------------------
    void DrawDebugWindow();

    // -----------------------------
    //  PlayerのTransform操作UIを描画する。
    // -----------------------------
    void DrawPlayerTransformControls();
#endif

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // SceneBase/GameObject/Component基盤の動作確認用ポインタ。所有権はSceneBaseが持つ。
    GameObject* m_sampleObject = nullptr;
    GameObject* m_inactiveObject = nullptr;
    GameObject* m_destroyObject = nullptr;

    // 検証用Componentへの非所有参照。GameObject削除後はnullptrへ戻す。
    DevelopmentCounterComponent* m_sampleCounter = nullptr;
    DevelopmentCounterComponent* m_inactiveCounter = nullptr;

    // 最小構成で表示する地面とプレイヤー。所有権はSceneBase/GameObject側に持たせる。
    GameObject* m_groundObject = nullptr;
    GameObject* m_playerObject = nullptr;
    GroundRenderComponent* m_groundRenderComponent = nullptr;
    PlayerAnimationComponent* m_playerAnimationComponent = nullptr;
    PlayerControllerComponent* m_playerControllerComponent = nullptr;
    PlayerGroundCollisionComponent* m_playerGroundCollisionComponent = nullptr;
    TransformDebugControlComponent* m_playerTransformDebugComponent = nullptr;

    bool m_hasTransform = false;
    bool m_canAddAndGetComponent = false;
    bool m_destroyRemoved = false;
    bool m_inactiveStayedStopped = true;
    bool m_canRenderGroundComponent = false;
    bool m_canCreatePlayer = false;

    // Phase 6のCameraManager検証結果。DebugUIで状態確認するために保持する。
    bool m_hasActiveCamera = false;
    bool m_canFindDevelopmentCamera = false;
    bool m_canFindTPSCamera = false;
    bool m_isTPSCameraActive = false;
    TPSCamera* m_tpsCamera = nullptr;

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

#pragma endregion
};

REGISTER_CLASS(DevelopmentScene)

