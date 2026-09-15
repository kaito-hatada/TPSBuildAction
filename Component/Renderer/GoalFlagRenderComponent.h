#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <memory>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class Box;

#pragma endregion

// -----------------------------
//  ゴールの目印を「旗」として描画するComponent。見た目だけで、ゴール判定には関わらない
//  (判定は GameScene の m_goalPosition / m_goalReachRadius)。
//  GameObjectのTransform位置 = 足元の台座(板)の中心。台座の上に竿を立て、竿の先に布を付ける。
// -----------------------------
class GoalFlagRenderComponent final : public Component
{
public:

    GoalFlagRenderComponent();
    ~GoalFlagRenderComponent() override = default;

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // 台座(板)の一辺と厚み。
    void SetBaseSize(float size, float height);

    // 竿の高さ(台座の上面から)。
    void SetPoleHeight(float height);

    // 布の幅と高さ。
    void SetClothSize(float width, float height);

    // 布が伸びる向き(Y軸回りの回転、ラジアン)。0 で布は +X 方向へ伸びる。
    void SetFacingYaw(float yawRadians);

    void SetBaseColor(const Color& color);
    void SetPoleColor(const Color& color);
    void SetClothColor(const Color& color);

#pragma endregion

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // ゴールの旗の影を落とす。
    bool CastsShadow() const override { return true; }

#pragma endregion

protected:

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:

    // 台座・竿・布・竿の先の飾りで使い回す箱。
    std::unique_ptr<Box> m_box;

    float m_baseSize = 48.0f;
    float m_baseHeight = 6.0f;
    float m_poleHeight = 130.0f;
    float m_poleThickness = 5.0f;
    float m_clothWidth = 56.0f;
    float m_clothHeight = 34.0f;
    float m_clothThickness = 2.0f;
    float m_facingYaw = 0.0f;

    // 布の揺れ用の経過時間(秒)。
    float m_time = 0.0f;

    Color m_baseColor{ 0.95f, 0.80f, 0.15f, 1.0f };
    Color m_poleColor{ 0.92f, 0.92f, 0.95f, 1.0f };
    Color m_clothColor{ 0.90f, 0.20f, 0.18f, 1.0f };
};
