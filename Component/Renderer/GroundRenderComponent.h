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

class GroundRenderComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    GroundRenderComponent();

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~GroundRenderComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // -----------------------------
    //  地面として描画する直方体のサイズを設定する。
    // -----------------------------
    void SetSize(const Vector3& size);

    // -----------------------------
    //  地面の表示色を設定する。
    // -----------------------------
    void SetColor(const Color& color);

    // -----------------------------
    //  地面を描くか(当たり判定の範囲としては使い続ける)。
    // -----------------------------
    void SetVisible(bool visible) { m_visible = visible; }
    bool IsVisible() const { return m_visible; }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在設定されている地面サイズを確認する。
    // -----------------------------
    const Vector3& GetSize() const { return m_size; }

    // -----------------------------
    //  現在設定されている地面色を確認する。
    // -----------------------------
    const Color& GetColor() const { return m_color; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

#pragma endregion

private:

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 既存のBox描画を使い、薄い直方体を地面として表示する。
    std::unique_ptr<Box> m_groundBox;

    // 地面の幅・高さ・奥行き。高さは薄くして床として見せる。
    Vector3 m_size{ 600.0f, 4.0f, 600.0f };

    // 地面の色。モデルが見やすいよう暗めの緑灰色にする。
    Color m_color{ 0.25f, 0.32f, 0.26f, 1.0f };

    bool m_visible = true;

#pragma endregion
};
