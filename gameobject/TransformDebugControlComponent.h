#pragma once

#include <string>
#include "Component.h"
#include "../system/BuildConfig.h"
#include "../system/transform.h"

#if GAME_ENABLE_DEBUG_UI
#include "../system/DebugUI.h"
#endif

class TransformDebugControlComponent final : public Component {
public:
    TransformDebugControlComponent(
        std::string windowName,
        const Vector3& initialPosition,
        const Vector3& initialRotation,
        const Vector3& initialScale);
    ~TransformDebugControlComponent() override = default;

    void SetInitialTransform(
        const Vector3& initialPosition,
        const Vector3& initialRotation,
        const Vector3& initialScale);
    void ResetTransformToInitialValue();

    // DebugUIへ表示するWindow名を確認する。
    const std::string& GetWindowName() const { return m_windowName; }

protected:
    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:
#if GAME_ENABLE_DEBUG_UI
    void DrawDebugWindow();
#endif

    // DebugUIへ登録するWindow名。同じComponentを複数Objectへ使えるよう外から渡す。
    std::string m_windowName;

    // Reset時に戻すTransform。RotationはTransformComponentと同じくラジアンで保持する。
    Vector3 m_initialPosition;
    Vector3 m_initialRotation;
    Vector3 m_initialScale;

#if GAME_ENABLE_DEBUG_UI
    // DebugUIへ登録したcallbackを、Component終了時に安全に解除するため保持する。
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif
};
