#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "Component/Core/Component.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class BuildingManager;

#pragma endregion

class PlayerBuildingCollisionComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    PlayerBuildingCollisionComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~PlayerBuildingCollisionComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetBuildingManager(const BuildingManager* buildingManager);
    void SetPlayerRadius(float radius);
    void SetPlayerHeight(float height);

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    float GetPlayerRadius() const { return m_playerRadius; }
    float GetPlayerHeight() const { return m_playerHeight; }
    bool WasResolvedLastFrame() const { return m_resolvedLastFrame; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnUpdate(uint64_t deltatime) override;

#pragma endregion

private:

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    const BuildingManager* m_buildingManager = nullptr;
    float m_playerRadius = 18.0f;
    float m_playerHeight = 120.0f;
    bool m_resolvedLastFrame = false;

#pragma endregion
};

