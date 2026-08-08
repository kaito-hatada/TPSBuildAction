#pragma once

#include <cstdint>

class GameObject;

class Component {
public:
    explicit Component(GameObject* owner = nullptr);
    virtual ~Component() = default;

    void Initialize();
    void Update(uint64_t deltatime);
    void Draw(uint64_t deltatime);
    void Shutdown();

    bool IsEnabled() const { return m_enabled; }
    void SetEnabled(bool enabled) { m_enabled = enabled; }

    bool IsInitialized() const { return m_initialized; }

    GameObject* GetGameObject() { return m_gameObject; }
    const GameObject* GetGameObject() const { return m_gameObject; }

protected:
    virtual void OnInitialize() {}
    virtual void OnUpdate(uint64_t deltatime) {}
    virtual void OnDraw(uint64_t deltatime) {}
    virtual void OnShutdown() {}

private:
    friend class GameObject;

    void SetGameObject(GameObject* owner);

    // ComponentはGameObjectに所有されるため、ここでは非所有ポインタだけを保持する。
    GameObject* m_gameObject = nullptr;

    // 無効化されたComponentはUpdate/Drawだけ止め、Shutdownは必ず通す。
    bool m_enabled = true;

    // Initialize/Shutdownの二重呼び出しを避けるための状態。
    bool m_initialized = false;
};
