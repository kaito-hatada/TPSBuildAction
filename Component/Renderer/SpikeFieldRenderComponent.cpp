// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "SpikeFieldRenderComponent.h"

#include <algorithm>
#include <cmath>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/C3DShape.h"

#pragma endregion

namespace {

// -----------------------------
//  マス目位置から決まる擬似乱数(0.0〜1.0)を返す。
//  実行ごとに高さが変わらないよう、乱数ではなく添字から決める。
// -----------------------------
float SpikeHash01(int indexX, int indexZ)
{
    const float value = std::sin(static_cast<float>(indexX) * 12.9898f
        + static_cast<float>(indexZ) * 78.233f) * 43758.5453f;
    return value - std::floor(value);
}

} // namespace

// -----------------------------
//  SpikeFieldRenderComponentを作成する。
// -----------------------------
SpikeFieldRenderComponent::SpikeFieldRenderComponent()
{
    // 円錐プリミティブはInitialize時に生成する。
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  とげを敷き詰めるXZ範囲を設定する。
// -----------------------------
void SpikeFieldRenderComponent::SetAreaSize(float sizeX, float sizeZ)
{
    // 0以下だと1本も置けなくなるため、最低限の広さを保つ。
    m_areaSizeX = std::max(sizeX, 1.0f);
    m_areaSizeZ = std::max(sizeZ, 1.0f);
    m_layoutDirty = true;
}

// -----------------------------
//  とげ1本の底面半径と高さを設定する。
// -----------------------------
void SpikeFieldRenderComponent::SetSpikeSize(float radius, float height)
{
    m_radius = std::max(radius, 0.1f);
    m_height = std::max(height, 0.1f);
    m_layoutDirty = true;
}

// -----------------------------
//  とげ同士の間隔を設定する。
// -----------------------------
void SpikeFieldRenderComponent::SetSpacing(float spacing)
{
    // 間隔が0以下だと本数が発散するため下限を設ける。
    m_spacing = std::max(spacing, 1.0f);
    m_layoutDirty = true;
}

// -----------------------------
//  とげの表示色を設定する。
// -----------------------------
void SpikeFieldRenderComponent::SetColor(const Color& color)
{
    m_color = color;
}

// -----------------------------
//  1本ごとの高さのばらつきを設定する。
// -----------------------------
void SpikeFieldRenderComponent::SetHeightVariation(float variation)
{
    m_heightVariation = std::clamp(variation, 0.0f, 1.0f);
    m_layoutDirty = true;
}

#pragma endregion

// -----------------------------
//  設定値からとげの並びを組み直す。
// -----------------------------
void SpikeFieldRenderComponent::RebuildLayout()
{
    m_spikes.clear();
    m_layoutDirty = false;

    // 範囲内へ等間隔に並べる本数。最低1本は置く。
    const int countX = std::max(1, static_cast<int>(m_areaSizeX / m_spacing));
    const int countZ = std::max(1, static_cast<int>(m_areaSizeZ / m_spacing));

    // 並び全体を範囲の中央へ寄せる。
    const float stepX = m_areaSizeX / static_cast<float>(countX);
    const float stepZ = m_areaSizeZ / static_cast<float>(countZ);
    const float originX = -m_areaSizeX * 0.5f + stepX * 0.5f;
    const float originZ = -m_areaSizeZ * 0.5f + stepZ * 0.5f;

    m_spikes.reserve(static_cast<std::size_t>(countX) * static_cast<std::size_t>(countZ));

    for (int indexZ = 0; indexZ < countZ; ++indexZ) {
        for (int indexX = 0; indexX < countX; ++indexX) {
            SpikeInstance spike;
            spike.offset = Vector3(
                originX + stepX * static_cast<float>(indexX),
                0.0f,
                originZ + stepZ * static_cast<float>(indexZ));
            // 高さを少しだけばらつかせ、並びが機械的に見えないようにする。
            spike.heightScale = 1.0f - m_heightVariation * SpikeHash01(indexX, indexZ);
            m_spikes.emplace_back(spike);
        }
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void SpikeFieldRenderComponent::OnInitialize()
{
    // 既存のCone描画クラスを1つだけ持ち、全てのとげで使い回す。
    m_cone = std::make_unique<Cone>(m_radius, m_height);
    RebuildLayout();
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void SpikeFieldRenderComponent::OnUpdate(uint64_t deltatime)
{
    // とげは動かないため、更新処理は持たない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void SpikeFieldRenderComponent::OnDraw(uint64_t deltatime)
{
    // Component規約に合わせて受け取るが、とげの描画ではdelta timeを使わない。
    (void)deltatime;

    if (!m_cone) {
        // 初期化前や終了後に呼ばれても安全に抜ける。
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        // 所有GameObjectがない状態ではTransformが取れないため描画しない。
        return;
    }

    if (m_layoutDirty) {
        // 設定が変わっていたら描画前に並べ直す。
        RebuildLayout();
    }

    // GameObjectのTransform位置を、とげの根元(底面)の中心として使う。
    // Coneは底面がローカル原点、頂点が+Y方向のため、そのまま上向きのとげになる。
    const Vector3 basePosition = owner->GetTransform().GetPosition();

    for (std::size_t index = 0; index < m_spikes.size(); ++index) {
        const SpikeInstance& spike = m_spikes[index];
        const float height = m_height * spike.heightScale;
        m_cone->SetSize(m_radius, height, m_radius);
        const float x = basePosition.x + spike.offset.x;
        const float z = basePosition.z + spike.offset.z;
        float y = basePosition.y + spike.offset.y + m_riseOffset;
        // 上がるとげ: 上に床がある所は、先が床の下の面で止まる。
        if (m_tipCap) {
            const float cap = m_tipCap(x, z);
            if (y + height > cap) {
                y = cap - height;
            }
        }
        // 予告の揺れ: 1本ごとに少しずつずらして、カタカタ揺れて見えるようにする。
        const float shakeX = (m_shake > 0.0f) ? m_shake * ((index % 2 == 0) ? 1.0f : -1.0f) : 0.0f;
        const Matrix4x4 worldMatrix = Matrix4x4::CreateTranslation(x + shakeX, y, z);
        m_cone->Draw(worldMatrix, m_color);
    }
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void SpikeFieldRenderComponent::OnShutdown()
{
    // SpikeFieldRenderComponentが所有しているConeと配置情報だけを破棄する。
    m_cone.reset();
    m_spikes.clear();
    m_layoutDirty = true;
}
