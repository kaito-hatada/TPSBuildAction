#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Core/Component.h"
#include "system/transform.h"

#pragma endregion

class TransformComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    TransformComponent();

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~TransformComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    const Vector3& GetPosition() const { return m_srt.pos; }
    const Vector3& GetRotation() const { return m_srt.rot; }
    const Vector3& GetScale() const { return m_srt.scale; }
    const Vector3& GetPivot() const { return m_srt.pivot; }

    SRT& GetSRT() { return m_srt; }
    const SRT& GetSRT() const { return m_srt; }

    Matrix4x4 GetWorldMatrix() const;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetPosition(const Vector3& position) { m_srt.pos = position; }
    void SetRotation(const Vector3& rotation) { m_srt.rot = rotation; }
    void SetScale(const Vector3& scale) { m_srt.scale = scale; }
    void SetPivot(const Vector3& pivot) { m_srt.pivot = pivot; }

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

    // 既存system/transform.hのSRTを内部状態として再利用する。
    SRT m_srt;

#pragma endregion
};
