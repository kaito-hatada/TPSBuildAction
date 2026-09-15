#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "Component/Core/Component.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class TransformComponent;

#pragma endregion

class GameObject final
{
public:

// -----------------------------
//  型定義をまとめる。
// -----------------------------
#pragma region 型定義

    using GameObjectId = uint64_t;

#pragma endregion

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    GameObject(std::string name, GameObjectId id);

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~GameObject();

#pragma endregion

// -----------------------------
//  コピーとムーブの制御をまとめる。
// -----------------------------
#pragma region コピー制御

    GameObject(const GameObject&) = delete;
    GameObject& operator=(const GameObject&) = delete;
    GameObject(GameObject&&) noexcept = default;
    GameObject& operator=(GameObject&&) noexcept = default;

#pragma endregion

// -----------------------------
//  GameObjectの基本処理をまとめる。
// -----------------------------
#pragma region 基本処理

    void Initialize();
    void Update(uint64_t deltatime);
    void Draw(uint64_t deltatime);
    // ShadowMapの影パス専用。CastsShadow()がtrueのComponentだけ描画する。
    void DrawShadowCasters(uint64_t deltatime);
    void Shutdown();

    void Destroy();

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    bool IsDestroyRequested() const { return m_destroyRequested; }

    bool IsActive() const { return m_active; }

    GameObjectId GetId() const { return m_id; }
    const std::string& GetName() const { return m_name; }

    TransformComponent& GetTransform() { return *m_transform; }
    const TransformComponent& GetTransform() const { return *m_transform; }

    std::size_t GetComponentCount() const { return m_components.size(); }

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetActive(bool active) { m_active = active; }

#pragma endregion

// -----------------------------
//  Componentを追加・取得する関数をまとめる。
// -----------------------------
#pragma region Component処理

    template<class T, class... Args>
    T* AddComponent(Args&&... args)
    {
        // Component継承型だけを追加できるようにし、GameObjectの所有境界を守る。
        static_assert(std::is_base_of_v<Component, T>, "T must derive from Component.");

        if (auto* existing = GetComponent<T>()) {
            // Phase 5では同一型Componentは1つだけにする。
            // 既存Componentを返すことで、重複所有と終了処理漏れを避ける。
            return existing;
        }

        auto component = std::make_unique<T>(std::forward<Args>(args)...);
        T* result = component.get();
        AddComponentInternal(std::move(component));

        if constexpr (std::is_same_v<T, TransformComponent>) {
            // TransformComponentはGameObjectの基準姿勢なので、高速に参照できるよう保持する。
            m_transform = result;
        }

        return result;
    }

    template<class T>
    T* GetComponent()
    {
        // 型でComponentを検索する。Phase 5はComponent数が少ない前提なので線形探索で十分にする。
        static_assert(std::is_base_of_v<Component, T>, "T must derive from Component.");

        for (auto& component : m_components) {
            if (auto* target = dynamic_cast<T*>(component.get())) {
                return target;
            }
        }
        return nullptr;
    }

    template<class T>
    const T* GetComponent() const
    {
        // constなScene確認やDebug表示からもComponentを参照できるようにする。
        static_assert(std::is_base_of_v<Component, T>, "T must derive from Component.");

        for (const auto& component : m_components) {
            if (auto* target = dynamic_cast<const T*>(component.get())) {
                return target;
            }
        }
        return nullptr;
    }

    template<class T>
    bool HasComponent() const
    {
        // 存在確認用の薄いラッパー。呼び出し側でnullptr比較を毎回書かなくて済むようにする。
        return GetComponent<T>() != nullptr;
    }

#pragma endregion

private:

// -----------------------------
//  Component管理の内部処理をまとめる。
// -----------------------------
#pragma region 内部処理

    void AddComponentInternal(std::unique_ptr<Component> component);

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // SceneBaseが発行する一意ID。名前が重複しても内部識別できるようにする。
    GameObjectId m_id = 0;

    // DebugUIや検索で使う人間向けの名前。
    std::string m_name;

    // falseの間はUpdate/Drawを止める。ShutdownはActiveに関係なく行う。
    bool m_active = true;

    // Update中に直接削除しないための予約フラグ。
    bool m_destroyRequested = false;

    // Initialize/Shutdownの二重呼び出しを避けるための状態。
    bool m_initialized = false;

    // TransformComponentは必ず1つだけ持ち、m_componentsにも所有させる。
    TransformComponent* m_transform = nullptr;

    // Componentの所有権はGameObjectだけが持つ。
    std::vector<std::unique_ptr<Component>> m_components;

#pragma endregion
};
