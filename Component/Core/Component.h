#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class GameObject;

#pragma endregion

class Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    explicit Component(GameObject* owner = nullptr);

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    virtual ~Component() = default;

#pragma endregion

// -----------------------------
//  Componentの基本処理をまとめる。
// -----------------------------
#pragma region 基本処理

    void Initialize();
    void Update(uint64_t deltatime);
    void Draw(uint64_t deltatime);
    void Shutdown();

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    bool IsEnabled() const { return m_enabled; }
    bool IsInitialized() const { return m_initialized; }

    GameObject* GetGameObject() { return m_gameObject; }
    const GameObject* GetGameObject() const { return m_gameObject; }

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetEnabled(bool enabled) { m_enabled = enabled; }

#pragma endregion

// -----------------------------
//  影(ShadowMap)関連の処理をまとめる。
// -----------------------------
#pragma region 影

    // 影のパス(ShadowMap)で描くか。影を落とすComponentだけtrueを返す。
    virtual bool CastsShadow() const { return false; }

#pragma endregion

protected:

// -----------------------------
//  派生Componentが必要に応じて実装する処理をまとめる。
// -----------------------------
#pragma region 派生処理

    virtual void OnInitialize() {}
    virtual void OnUpdate(uint64_t deltatime) {}
    virtual void OnDraw(uint64_t deltatime) {}
    virtual void OnShutdown() {}

#pragma endregion

private:

// -----------------------------
//  GameObjectだけが使用する関数をまとめる。
// -----------------------------
#pragma region 内部処理

    friend class GameObject;

    void SetGameObject(GameObject* owner);

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // ComponentはGameObjectに所有されるため、ここでは非所有ポインタだけを保持する。
    GameObject* m_gameObject = nullptr;

    // 無効化されたComponentはUpdate/Drawだけ止め、Shutdownは必ず通す。
    bool m_enabled = true;

    // Initialize/Shutdownの二重呼び出しを避けるための状態。
    bool m_initialized = false;

#pragma endregion
};
