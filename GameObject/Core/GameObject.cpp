// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameObject/Core/GameObject.h"
#include "Component/Transform/TransformComponent.h"

#include <algorithm>
#include <cassert>

#pragma endregion

// -----------------------------
//  GameObjectを作成する。
// -----------------------------
GameObject::GameObject(std::string name, GameObjectId id)
    : m_id(id)
    , m_name(std::move(name))
{
    // GameObjectは必ずTransformComponentを1つ持つ。
    // 位置・回転・拡縮の基準を全オブジェクトで共通化するため。
    AddComponent<TransformComponent>();
    assert(m_transform && "GameObject must have TransformComponent.");
}

// -----------------------------
//  GameObjectを破棄する。
// -----------------------------
GameObject::~GameObject()
{
    // SceneBaseのDispose経由でShutdownされる想定だが、保険として未終了ならここで止める。
    Shutdown();
}

// -----------------------------
//  GameObjectを初期化する。
// -----------------------------
void GameObject::Initialize()
{
    // 初期化済みなら、ComponentのInitializeを二重実行しない。
    if (m_initialized) {
        return;
    }

    for (auto& component : m_components) {
        component->Initialize();
    }

    m_initialized = true;
}

// -----------------------------
//  GameObjectを更新する。
// -----------------------------
void GameObject::Update(uint64_t deltatime)
{
    // Active=false、未初期化、Destroy予約済みのGameObjectは更新しない。
    if (!m_initialized || !m_active || m_destroyRequested) {
        return;
    }

    for (auto& component : m_components) {
        component->Update(deltatime);
    }
}

// -----------------------------
//  GameObjectを描画する。
// -----------------------------
void GameObject::Draw(uint64_t deltatime)
{
    // Active=false、未初期化、Destroy予約済みのGameObjectは描画しない。
    if (!m_initialized || !m_active || m_destroyRequested) {
        return;
    }

    for (auto& component : m_components) {
        component->Draw(deltatime);
    }
}

// -----------------------------
//  GameObjectを影のパス(ShadowMap)用に描画する。
// -----------------------------
void GameObject::DrawShadowCasters(uint64_t deltatime)
{
    // Active=false、未初期化、Destroy予約済みのGameObjectは描画しない。
    if (!m_initialized || !m_active || m_destroyRequested) {
        return;
    }

    for (auto& component : m_components) {
        if (component->CastsShadow()) {
            // Enabled判定はComponent::Draw側で行われる。
            component->Draw(deltatime);
        }
    }
}

// -----------------------------
//  GameObjectを終了する。
// -----------------------------
void GameObject::Shutdown()
{
    // Shutdown済みなら、Componentの終了処理を二重実行しない。
    if (!m_initialized && m_components.empty()) {
        return;
    }

    // 追加順の逆順で終了する。後から追加されたComponentほど依存先になりやすいため。
    for (auto it = m_components.rbegin(); it != m_components.rend(); ++it) {
        (*it)->Shutdown();
    }

    m_components.clear();
    m_transform = nullptr;
    m_initialized = false;
}

// -----------------------------
//  GameObjectの削除を予約する。
// -----------------------------
void GameObject::Destroy()
{
    // Update中に直接削除せず、SceneBaseがUpdate後にまとめて消すための予約だけ行う。
    m_destroyRequested = true;
}

// -----------------------------
//  Componentを内部リストへ追加する。
// -----------------------------
void GameObject::AddComponentInternal(std::unique_ptr<Component> component)
{
    // nullptrを追加しないことで、Update/Draw時の余計な防御を減らす。
    if (!component) {
        return;
    }

    component->SetGameObject(this);

    if (m_initialized) {
        // 実行中に追加されたComponentも、そのフレーム以降すぐ使えるように初期化する。
        component->Initialize();
    }

    m_components.push_back(std::move(component));
}
