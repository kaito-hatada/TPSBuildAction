#pragma once

#include <cstdint>
#include <string>
#include "Component/Core/Component.h"
#include "system/commontypes.h"

class StaticMeshRenderComponent final : public Component {
public:
    // MeshManagerに登録済みのメッシュIDを受け取り、描画対象として保持する。
    explicit StaticMeshRenderComponent(std::string meshId = {});
    ~StaticMeshRenderComponent() override = default;

    // Scene側から描画対象のメッシュIDを差し替える。
    void SetMeshId(const std::string& meshId);

    // Scene側で作成済みのWorldMatrixを使って描画する。
    void SetWorldMatrixOverride(const Matrix4x4& worldMatrix);

    // TransformComponentからWorldMatrixを作る通常描画へ戻す。
    void ClearWorldMatrixOverride();

    // 現在参照しているMeshManagerキーを確認する。
    const std::string& GetMeshId() const { return m_meshId; }

    // 最後にRenderer取得へ成功したかを確認する。
    bool HasRenderer() const { return m_hasRenderer; }

protected:
    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:
    // MeshManagerに登録されているCStaticMeshRendererのキー。
    std::string m_meshId;

    // DebugUIや検証用に、最後にRendererを取得できたかを保持する。
    bool m_hasRenderer = false;

    // CarSceneの既存Quaternion行列など、Scene側で作ったWorldMatrixを使うための上書き値。
    Matrix4x4 m_worldMatrixOverride = Matrix4x4::Identity;

    // trueの間はTransformComponentではなくm_worldMatrixOverrideを描画に使う。
    bool m_useWorldMatrixOverride = false;
};
