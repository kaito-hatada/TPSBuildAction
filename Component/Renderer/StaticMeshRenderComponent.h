#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

class StaticMeshRenderComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    // -----------------------------
    //  MeshManagerに登録済みのメッシュIDを受け取る。
    // -----------------------------
    explicit StaticMeshRenderComponent(std::string meshId = {});

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~StaticMeshRenderComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    // -----------------------------
    //  描画対象のメッシュIDを差し替える。
    // -----------------------------
    void SetMeshId(const std::string& meshId);

    // -----------------------------
    //  Scene側で作成済みのWorldMatrixを使って描画する。
    // -----------------------------
    void SetWorldMatrixOverride(const Matrix4x4& worldMatrix);

    // -----------------------------
    //  TransformComponentからWorldMatrixを作る通常描画へ戻す。
    // -----------------------------
    void ClearWorldMatrixOverride();

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  現在参照しているMeshManagerキーを確認する。
    // -----------------------------
    const std::string& GetMeshId() const { return m_meshId; }

    // -----------------------------
    //  最後にRenderer取得へ成功したかを確認する。
    // -----------------------------
    bool HasRenderer() const { return m_hasRenderer; }

    // 置いたモデルの影を落とす。
    bool CastsShadow() const override { return true; }

#pragma endregion

protected:

// -----------------------------
//  Component基底クラスからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

#pragma endregion

private:

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // MeshManagerに登録されているCStaticMeshRendererのキー。
    std::string m_meshId;

    // DebugUIや検証用に、最後にRendererを取得できたかを保持する。
    bool m_hasRenderer = false;

    // CarSceneの既存Quaternion行列など、Scene側で作ったWorldMatrixを使うための上書き値。
    Matrix4x4 m_worldMatrixOverride = Matrix4x4::Identity;

    // trueの間はTransformComponentではなくm_worldMatrixOverrideを描画に使う。
    bool m_useWorldMatrixOverride = false;

#pragma endregion
};
