// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Core/Component.h"

#pragma endregion

// -----------------------------
//  Componentの所属先GameObjectを設定する。
// -----------------------------
Component::Component(GameObject* owner)
    : m_gameObject(owner)
{
    // 所属GameObjectは生成直後にGameObject側から設定し直されることもある。
}

// -----------------------------
//  Componentを初期化する。
// -----------------------------
void Component::Initialize()
{
    // すでに初期化済みなら、派生ComponentのOnInitializeを二重実行しない。
    if (m_initialized) {
        return;
    }

    OnInitialize();
    m_initialized = true;
}

// -----------------------------
//  Componentを更新する。
// -----------------------------
void Component::Update(uint64_t deltatime)
{
    // 未初期化または無効状態のComponentは更新しない。
    if (!m_initialized || !m_enabled) {
        return;
    }

    OnUpdate(deltatime);
}

// -----------------------------
//  Componentを描画する。
// -----------------------------
void Component::Draw(uint64_t deltatime)
{
    // 未初期化または無効状態のComponentは描画しない。
    if (!m_initialized || !m_enabled) {
        return;
    }

    OnDraw(deltatime);
}

// -----------------------------
//  Componentを終了する。
// -----------------------------
void Component::Shutdown()
{
    // Shutdownの二重呼び出しを防ぎ、終了処理の順番を安定させる。
    if (!m_initialized) {
        return;
    }

    OnShutdown();
    m_initialized = false;
}

// -----------------------------
//  GameObjectから所属先を設定する。
// -----------------------------
void Component::SetGameObject(GameObject* owner)
{
    // 所属先の差し替えはGameObjectだけが行う。
    // Component側では所有権を持たず、参照先として使うだけにする。
    m_gameObject = owner;
}
