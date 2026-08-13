#pragma once

#include "Component/Core/Component.h"
#include "system/transform.h"

class TransformComponent final : public Component {
public:
    TransformComponent();
    ~TransformComponent() override = default;

    const Vector3& GetPosition() const { return m_srt.pos; }
    void SetPosition(const Vector3& position) { m_srt.pos = position; }

    const Vector3& GetRotation() const { return m_srt.rot; }
    void SetRotation(const Vector3& rotation) { m_srt.rot = rotation; }

    const Vector3& GetScale() const { return m_srt.scale; }
    void SetScale(const Vector3& scale) { m_srt.scale = scale; }

    const Vector3& GetPivot() const { return m_srt.pivot; }
    void SetPivot(const Vector3& pivot) { m_srt.pivot = pivot; }

    SRT& GetSRT() { return m_srt; }
    const SRT& GetSRT() const { return m_srt; }

    Matrix4x4 GetWorldMatrix() const;

protected:
    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:
    // 既存system/transform.hのSRTを内部状態として再利用する。
    SRT m_srt;
};
