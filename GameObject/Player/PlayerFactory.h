#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <string>

#include "Component/Player/PlayerAnimationComponent.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class GameObject;
class PlayerAnimationComponent;
class PlayerControllerComponent;
class PlayerGroundCollisionComponent;
class SceneBase;
class TransformDebugControlComponent;

#pragma endregion

// -----------------------------
//  Player生成時に渡す設定をまとめる。
// -----------------------------
#pragma region 生成設定

struct PlayerCreateDesc
{
    // Scene上に生成するGameObject名。検索やDebug表示で使う。
    std::string objectName = "Player";

    // Sceneが決めるPlayerの初期PRS。Rotationだけは扱いやすいよう度数で受け取る。
    Vector3 position = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 rotationDegrees = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 scale = Vector3(1.0f, 1.0f, 1.0f);

    // PlayerControllerComponentへ渡す操作設定。
    float moveSpeed = 180.0f;
    float dashSpeedMultiplier = 1.8f;
    float jumpVelocity = 327.0f;   // 最高点 90・滞空約1.1秒(重力 595 と組み)
    std::string controlCameraName = "TPSCamera";

    // Playerが乗る地面。nullptrなら地面判定Componentは追加しない。
    GameObject* groundObject = nullptr;

    // PlayerのTransform位置から足元までの高さ。モデル中心を基準にしたい時だけ調整する。
    float footOffset = 0.0f;

    // Playerへ毎秒加える下向き速度。地面判定Componentがある時だけ使う。
    float gravity = 595.0f;

    // Animation素材導入後にすぐ確認できるよう、PlayerFactoryからAnimationComponentへ渡す。
    PlayerAnimationSetupDesc animationSetup;

    // TransformDebugControlComponentの表示名。ImGuiへ渡すためUTF-8バイト列で保持する。
    std::string debugWindowName = "\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBCPRS";
};

#pragma endregion

// -----------------------------
//  Player生成後に返す参照をまとめる。
// -----------------------------
#pragma region 生成結果

struct PlayerCreateResult
{
    // Factoryが生成・追加したPlayer関連参照。所有権はSceneBase/GameObject側が持つ。
    GameObject* gameObject = nullptr;
    PlayerControllerComponent* controllerComponent = nullptr;
    PlayerGroundCollisionComponent* groundCollisionComponent = nullptr;
    PlayerAnimationComponent* animationComponent = nullptr;
    TransformDebugControlComponent* transformDebugComponent = nullptr;

    // -----------------------------
    //  生成結果が有効か確認する。
    // -----------------------------
    bool IsValid() const;
};

#pragma endregion

class PlayerFactory final
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerFactory() = delete;

#pragma endregion

// -----------------------------
//  Player生成に使用する関数をまとめる。
// -----------------------------
#pragma region 生成処理

    // -----------------------------
    //  Player GameObjectと必要なComponentをまとめて作成する。
    // -----------------------------
    static PlayerCreateResult Create(SceneBase& scene, const PlayerCreateDesc& desc);

#pragma endregion
};
