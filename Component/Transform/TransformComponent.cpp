// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Transform/TransformComponent.h"

#pragma endregion

// -----------------------------
//  TransformComponentを作成する。
// -----------------------------
TransformComponent::TransformComponent()
{
    // SRTのデフォルト値をそのまま使う。scale=1、位置/回転/pivot=0から開始する。
}

// -----------------------------
//  WorldMatrixを取得する。
// -----------------------------
Matrix4x4 TransformComponent::GetWorldMatrix() const
{
    // 既存SRTの行列生成を使い、TransformComponent側では表現を増やさない。
    return m_srt.GetMatrix();
}

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void TransformComponent::OnInitialize()
{
    // Phase 5ではTransform初期化時の追加処理はまだ持たない。
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void TransformComponent::OnUpdate(uint64_t deltatime)
{
    // Phase 5ではTransform単体の自動更新は行わない。引数は将来の補間処理用に残す。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void TransformComponent::OnDraw(uint64_t deltatime)
{
    // TransformComponent自体は描画しない。Renderer系Component追加時に参照される想定。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void TransformComponent::OnShutdown()
{
    // 外部リソースを持たないため、終了時に解放するものはない。
}
