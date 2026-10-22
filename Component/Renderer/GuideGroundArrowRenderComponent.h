#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  キャラの足元に、向かう方向(次の中継地点 → ゴール)を指す矢印を描く Component
//  (docs/できない理由とゴール矢印_仕様書.md §3.2)。見た目だけで、当たり判定には関わらない。
//  GameObject の Transform 位置がキャラの足元。「く」の字の矢印が3つ、向かう方向へ流れ続ける(半透明。最後にまとめて描く)。
// -----------------------------
class GuideGroundArrowRenderComponent final : public Component
{
public:
    GuideGroundArrowRenderComponent() = default;
    ~GuideGroundArrowRenderComponent() override = default;

    // 向かう方向(水平。長さは問わない)。
    void SetDirection(const Vector3& direction);
    // 1マスの大きさ(矢印の大きさと位置の基準)。
    void SetCellSize(float cellSize) { m_cellSize = cellSize > 1.0f ? cellSize : 1.0f; }
    void SetColor(const Color& color) { m_color = color; }
    // 見せる/隠す(すっと出て、すっと消える)。
    void SetShown(bool shown) { m_shown = shown; }

    bool IsShown() const { return m_shown; }
    // 今の濃さ(0 = 見えていない)。自走検証の確認用。
    float GetVisibleAlpha() const { return m_fade; }

    // 半透明の矢印を最後にまとめて描く(奥行きは比べるが書かない)。GameScene / エディタの描画の最後に呼ぶ。
    static void DrawDeferredArrows();

protected:
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;

private:
    Vector3 m_direction{ 0.0f, 0.0f, 1.0f };
    Color m_color{ 0.95f, 0.8f, 0.15f, 1.0f };
    float m_cellSize = 90.0f;
    bool m_shown = false;
    float m_fade = 0.0f;   // 0〜1
    float m_time = 0.0f;
};
