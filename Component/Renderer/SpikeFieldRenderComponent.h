#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class Cone;

#pragma endregion

// -----------------------------
//  指定したXZ範囲へ円錐(とげ)を等間隔に敷き詰めて描画するComponent。
//  「落ちてはいけない場所」を見た目で伝えるために使う。見た目だけで、
//  当たり判定・建築判定には一切関わらない。
//  GameObjectのTransform位置が、とげの「根元(底面)の中心」になる。
// -----------------------------
class SpikeFieldRenderComponent final : public Component
{
public:

    SpikeFieldRenderComponent();
    ~SpikeFieldRenderComponent() override = default;

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // とげを敷き詰めるXZ範囲(幅・奥行き)を設定する。
    void SetAreaSize(float sizeX, float sizeZ);

    // とげ1本の底面半径と高さを設定する。
    void SetSpikeSize(float radius, float height);

    // とげ同士の間隔を設定する。
    void SetSpacing(float spacing);

    // とげの表示色を設定する。
    void SetColor(const Color& color);

    // 1本ごとの高さのばらつき(0.0〜1.0)。0で全て同じ高さになる。
    void SetHeightVariation(float variation);

    // 上がるとげ用(docs/動く壁と上がるとげ_仕様書.md §2)。
    //  riseOffset: とげ全体を上下へずらす量(0 = 根元が GameObject の位置。マイナスで床の下へ隠す)。
    //  shake: 予告の揺れの大きさ(横へずらす量)。
    //  tipCap: 位置(x, z)ごとの、とげの先が届いてよい一番上の高さ(床の下で止める)。無ければ止めない。
    void SetRiseOffset(float riseOffset) { m_riseOffset = riseOffset; }
    void SetShake(float shake) { m_shake = shake; }
    void SetTipCap(std::function<float(float, float)> tipCap) { m_tipCap = std::move(tipCap); }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // 実際に配置されたとげの本数を確認する(自走テスト・DebugUI用)。
    std::size_t GetSpikeCount() const { return m_spikes.size(); }

    // とげの影を落とす。
    bool CastsShadow() const override { return true; }

#pragma endregion

protected:

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:

    // 1本分の配置情報。位置はGameObject基準のローカルオフセット。
    struct SpikeInstance {
        Vector3 offset{};
        float heightScale = 1.0f;
    };

    // 設定値からとげの並びを組み直す。
    void RebuildLayout();

    // 全てのとげで使い回す円錐プリミティブ。
    std::unique_ptr<Cone> m_cone;

    // 敷き詰めたとげの配置。
    std::vector<SpikeInstance> m_spikes;

    // とげを敷き詰めるXZ範囲。
    float m_areaSizeX = 270.0f;
    float m_areaSizeZ = 270.0f;

    // とげ1本の大きさ。
    float m_radius = 16.0f;
    float m_height = 46.0f;

    // とげ同士の間隔。
    float m_spacing = 45.0f;

    // 高さのばらつき(0.0〜1.0)。
    float m_heightVariation = 0.25f;

    // とげの色。金属質に見せるため明るめの灰色にする。
    Color m_color{ 0.78f, 0.80f, 0.84f, 1.0f };

    // 設定変更後にRebuildLayoutが必要かどうか。
    bool m_layoutDirty = true;

    // 上がるとげ用(SetRiseOffset / SetShake / SetTipCap)。
    float m_riseOffset = 0.0f;
    float m_shake = 0.0f;
    std::function<float(float, float)> m_tipCap;
};
