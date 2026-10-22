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

class Box;
class Cone;

// -----------------------------
//  目印(MARKER)の「ここを見て！」の矢印と光の柱を描く Component
//  (docs/ゴールのアピール演出_仕様書.md §4)。見た目だけで、当たり判定には関わらない。
//  GameObject の Transform 位置が、目標(ゴールなど)の足元になる。
//  矢印は下向きで、先が「足元 + 高さ」に来る。光の柱は足元から空へ伸びる(半透明。最後にまとめて描く)。
// -----------------------------
class StageMarkerRenderComponent final : public Component
{
public:
    StageMarkerRenderComponent() = default;
    ~StageMarkerRenderComponent() override = default;

    void SetColor(const Color& color) { m_color = color; }
    void SetSize(float size) { m_size = size > 0.05f ? size : 0.05f; }
    void SetHeight(float height) { m_height = height; }
    void SetBob(bool bob) { m_bob = bob; }
    void SetSpin(bool spin) { m_spin = spin; }
    void SetBeam(bool beam) { m_beam = beam; }

    // 見せる/隠す。見せる時は小さい → 少し大きく → 元の大きさ(ポンと出る)、隠す時は縮んで消える。
    void SetShown(bool shown);
    // カメラ演出の③の間の強調(弾みを大きく速く・光の柱を明るく)。
    void SetEmphasis(bool emphasis) { m_emphasis = emphasis; }

    bool IsShown() const { return m_shown; }
    // 今の大きさの倍率(0 = 見えていない)。自走検証の確認用。
    float GetVisibleScale() const { return m_scale; }
    // 足元から矢印の一番上までの高さ(ゴールの方向の目印の文字を、この上に出すため)。
    float GetTopHeight() const;

    // 光の柱を最後にまとめて描く(奥行きは比べるが書かない)。GameScene::OnDrawAfterGameObjects から呼ぶ。
    static void DrawDeferredBeams();

protected:
    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:
    std::unique_ptr<Box> m_box;
    std::unique_ptr<Cone> m_cone;

    Color m_color{ 1.0f, 0.86f, 0.2f, 1.0f };
    float m_size = 1.0f;
    float m_height = 300.0f;
    bool m_bob = true;
    bool m_spin = true;
    bool m_beam = true;

    bool m_shown = false;
    bool m_emphasis = false;
    float m_scale = 0.0f;        // 今の大きさの倍率
    float m_popTime = 0.0f;      // 見せ始めてからの秒数(ポンと出る動き)
    float m_time = 0.0f;         // 弾む・回る動きの時間
    float m_bobPhase = 0.0f;
};
