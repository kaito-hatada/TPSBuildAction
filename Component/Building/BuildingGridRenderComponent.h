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

class Segment;

#pragma endregion

class BuildingGridRenderComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    BuildingGridRenderComponent() = default;

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~BuildingGridRenderComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetVisible(bool visible);
    void SetSpacing(float spacing);
    void SetHalfLineCount(int halfLineCount);
    void SetVerticalCellCount(int verticalCellCount);
    void SetGroundY(float groundY);
    void SetColor(const Color& color);
    void SetLineWidth(float lineWidth);

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    bool IsVisible() const { return m_visible; }
    float GetSpacing() const { return m_spacing; }
    int GetHalfLineCount() const { return m_halfLineCount; }
    int GetVerticalCellCount() const { return m_verticalCellCount; }
    float GetGroundY() const { return m_groundY; }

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

    std::unique_ptr<Segment> m_lineSegment;

    bool m_visible = true;
    float m_spacing = 300.0f;
    int m_halfLineCount = 8;
    int m_verticalCellCount = 4;
    float m_groundY = 0.0f;
    float m_lineWidth = 0.002f;
    Color m_color = Color(0.15f, 0.90f, 1.00f, 1.0f);

#pragma endregion
};

