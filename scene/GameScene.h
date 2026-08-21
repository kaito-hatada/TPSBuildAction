#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>

#include "system/BuildConfig.h"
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

class GameObject;
class GroundRenderComponent;
class PlayerAnimationComponent;
class PlayerControllerComponent;
class PlayerGroundCollisionComponent;
class TPSCamera;
class TransformDebugControlComponent;

#pragma endregion

class GameScene final : public SceneBase
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    GameScene() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~GameScene() override = default;

#pragma endregion

protected:

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // -----------------------------
    //  本編用Sceneの初期化入口。
    // -----------------------------
    void OnInit() override;

    // -----------------------------
    //  本編用Sceneの更新入口。
    // -----------------------------
    void OnUpdate(uint64_t deltatime) override;

    // -----------------------------
    //  本編用Sceneの描画入口。
    // -----------------------------
    void OnDraw(uint64_t deltatime) override;

    // -----------------------------
    //  本編用Sceneの終了入口。
    // -----------------------------
    void OnDispose() override;

#pragma endregion

private:

// -----------------------------
//  Init処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

    // -----------------------------
    //  地面用GameObjectを作成する。
    // -----------------------------
    void CreateGroundObject();

    // -----------------------------
    //  Player用GameObjectを作成する。
    // -----------------------------
    void CreatePlayerObject();

    // -----------------------------
    //  TPSCameraを作成する。
    // -----------------------------
    void CreateTPSCamera();

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

    // -----------------------------
    //  GameScene用DebugUIを描画する。
    // -----------------------------
    void DrawDebugWindow();

#pragma endregion
#endif

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 本編Sceneで使う地面とPlayer。所有権はSceneBase/GameObject側が持つ。
    GameObject* m_groundObject = nullptr;
    GameObject* m_playerObject = nullptr;

    // 生成結果確認や後続機能の接続に使うComponent参照。所有権はGameObject側が持つ。
    GroundRenderComponent* m_groundRenderComponent = nullptr;
    PlayerAnimationComponent* m_playerAnimationComponent = nullptr;
    PlayerControllerComponent* m_playerControllerComponent = nullptr;
    PlayerGroundCollisionComponent* m_playerGroundCollisionComponent = nullptr;
    TransformDebugControlComponent* m_playerTransformDebugComponent = nullptr;

    // TPSCameraはCameraManagerが所有し、Scene側では設定変更用に非所有参照だけ持つ。
    TPSCamera* m_tpsCamera = nullptr;

#if GAME_ENABLE_DEBUG_CAMERA
    bool m_isDebugFreeCameraActive = false;
#endif

#if GAME_ENABLE_DEBUG_UI
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif

#pragma endregion
};

REGISTER_CLASS(GameScene)
