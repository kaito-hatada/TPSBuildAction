#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <string>

#include "Component/Core/Component.h"
#include "system/BuildConfig.h"
#include "system/transform.h"

#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
#endif

#pragma endregion

class TransformDebugControlComponent final : public Component
{
public:

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    TransformDebugControlComponent(
        std::string windowName,
        const Vector3& initialPosition,
        const Vector3& initialRotation,
        const Vector3& initialScale);

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    ~TransformDebugControlComponent() override = default;

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

    void SetSaveFileName(std::string saveFileName);
    void SetDebugWindowEnabled(bool enabled);
    void SetInitialTransform(
        const Vector3& initialPosition,
        const Vector3& initialRotation,
        const Vector3& initialScale);
    void ResetTransformToInitialValue();
    bool LoadTransformFromFileIfExists();
    bool SaveCurrentTransformToFile();

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    // -----------------------------
    //  DebugUIへ表示するWindow名を確認する。
    // -----------------------------
    const std::string& GetWindowName() const { return m_windowName; }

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

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

    void DrawDebugWindow();

#pragma endregion
#endif

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // DebugUIへ登録するWindow名。同じComponentを複数Objectへ使えるよう外から渡す。
    std::string m_windowName;

    // Reset時に戻すTransform。RotationはTransformComponentと同じくラジアンで保持する。
    Vector3 m_initialPosition;
    Vector3 m_initialRotation;
    Vector3 m_initialScale;
    std::string m_saveFileName;
    bool m_showSavedMessage = false;
    bool m_showSaveFailedMessage = false;
    bool m_debugWindowEnabled = true;

#if GAME_ENABLE_DEBUG_UI
    // DebugUIへ登録したcallbackを、Component終了時に安全に解除するため保持する。
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif

#pragma endregion
};
