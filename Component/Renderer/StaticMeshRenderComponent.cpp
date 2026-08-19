// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "StaticMeshRenderComponent.h"
#include "GameObject/Core/GameObject.h"
#include "Component/Transform/TransformComponent.h"
#include "system/CShader.h"
#include "system/CStaticMeshRenderer.h"
#include "system/MeshManager.h"
#include "system/renderer.h"

#include <utility>

#pragma endregion

// -----------------------------
//  StaticMeshRenderComponentを作成する。
// -----------------------------
StaticMeshRenderComponent::StaticMeshRenderComponent(std::string meshId)
    : m_meshId(std::move(meshId))
{
    // 描画対象のMeshManagerキーだけを受け取り、実リソースの所有権はMeshManagerに残す。
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  描画対象のメッシュIDを差し替える。
// -----------------------------
void StaticMeshRenderComponent::SetMeshId(const std::string& meshId)
{
    // Scene側から表示モデルを差し替えられるよう、MeshManagerキーだけを更新する。
    m_meshId = meshId;
    m_hasRenderer = false;
}

// -----------------------------
//  Scene側で作成済みのWorldMatrixを使って描画する。
// -----------------------------
void StaticMeshRenderComponent::SetWorldMatrixOverride(const Matrix4x4& worldMatrix)
{
    // Scene側で作った行列を保持し、既存描画と同じ姿勢でComponent描画できるようにする。
    m_worldMatrixOverride = worldMatrix;
    m_useWorldMatrixOverride = true;
}

// -----------------------------
//  TransformComponentからWorldMatrixを作る通常描画へ戻す。
// -----------------------------
void StaticMeshRenderComponent::ClearWorldMatrixOverride()
{
    // 通常のGameObject Transform描画へ戻すため、上書き行列の使用を止める。
    m_useWorldMatrixOverride = false;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void StaticMeshRenderComponent::OnInitialize()
{
    // 初期化時点でRendererが登録済みか確認し、DebugUIで状態を見られるようにする。
    m_hasRenderer = !m_meshId.empty()
        && MeshManager::getRenderer<CStaticMeshRenderer>(m_meshId) != nullptr;
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void StaticMeshRenderComponent::OnUpdate(uint64_t deltatime)
{
    // 静的メッシュは今の段階では更新処理を持たない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void StaticMeshRenderComponent::OnDraw(uint64_t deltatime)
{
    // Draw入口の形をComponent規約に合わせる。静的メッシュ描画ではdelta timeを使わない。
    (void)deltatime;

    if (m_meshId.empty()) {
        // 描画対象が未設定なら何も描かない。
        m_hasRenderer = false;
        return;
    }

    auto* renderer = MeshManager::getRenderer<CStaticMeshRenderer>(m_meshId);
    if (!renderer) {
        // MeshManagerにRendererがない場合は安全に描画をスキップする。
        m_hasRenderer = false;
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        // Component単体で使われた場合でも落ちないよう、所有者がない時は描画しない。
        m_hasRenderer = false;
        return;
    }

    CShader* shader = ShaderManager::Get<CShader>("Shader3D");
    if (shader) {
        // CarScene/DevelopmentSceneと同じ3D用Shaderを使って描画する。
        shader->SetGPU();
    }

    Matrix4x4 worldMatrix = m_useWorldMatrixOverride
        ? m_worldMatrixOverride
        : owner->GetTransform().GetWorldMatrix();
    Renderer::SetWorldMatrix(&worldMatrix);
    renderer->Draw();

    m_hasRenderer = true;
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void StaticMeshRenderComponent::OnShutdown()
{
    // MeshManagerが所有するリソースは破棄せず、このComponentの参照状態だけをリセットする。
    m_hasRenderer = false;
}

