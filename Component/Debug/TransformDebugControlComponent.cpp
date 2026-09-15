// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "TransformDebugControlComponent.h"
#include "GameObject/Core/GameObject.h"
#include "Component/Transform/TransformComponent.h"

#include <fstream>
#include <utility>

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  このファイル内だけで使用する定数と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{
constexpr float kPi = 3.14159265358979323846f;

// -----------------------------
//  度数をラジアンへ変換する。
// -----------------------------
float DegreesToRadians(float degrees)
{
    // ImGuiで操作する度数法の値を、TransformComponent用のラジアンへ変換する。
    return degrees * kPi / 180.0f;
}

// -----------------------------
//  ラジアンを度数へ変換する。
// -----------------------------
float RadiansToDegrees(float radians)
{
    // TransformComponentが保持しているラジアン値を、ImGui表示用の度数へ変換する。
    return radians * 180.0f / kPi;
}
}

#pragma endregion
#endif

// -----------------------------
//  TransformDebugControlComponentを作成する。
// -----------------------------
TransformDebugControlComponent::TransformDebugControlComponent(
    std::string windowName,
    const Vector3& initialPosition,
    const Vector3& initialRotation,
    const Vector3& initialScale)
    : m_windowName(std::move(windowName))
    , m_initialPosition(initialPosition)
    , m_initialRotation(initialRotation)
    , m_initialScale(initialScale)
{
    // 表示Window名とReset用Transformを保持し、Scene側へDebugUIの詳細を持たせない。
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void TransformDebugControlComponent::SetSaveFileName(std::string saveFileName)
{
    m_saveFileName = std::move(saveFileName);
    m_showSavedMessage = false;
    m_showSaveFailedMessage = false;
}

void TransformDebugControlComponent::SetDebugWindowEnabled(bool enabled)
{
    m_debugWindowEnabled = enabled;
#if GAME_ENABLE_DEBUG_UI
    if (!m_debugWindowEnabled && m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }
    else if (m_debugWindowEnabled && m_debugCallbackId == 0) {
        m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
            DrawDebugWindow();
            });
    }
#endif
}

// -----------------------------
//  Reset時に戻す初期Transformを設定する。
// -----------------------------
void TransformDebugControlComponent::SetInitialTransform(
    const Vector3& initialPosition,
    const Vector3& initialRotation,
    const Vector3& initialScale)
{
    // 現在のTransformは変更せず、Reset時に戻す初期Transformだけを更新する。
    m_initialPosition = initialPosition;
    m_initialRotation = initialRotation;
    m_initialScale = initialScale;
}

// -----------------------------
//  Transformを初期値へ戻す。
// -----------------------------
void TransformDebugControlComponent::ResetTransformToInitialValue()
{
    // 所有GameObjectのTransformを、Componentが保持している初期値へ戻す。
    GameObject* gameObject = GetGameObject();
    if (!gameObject) {
        return;
    }

    TransformComponent& transform = gameObject->GetTransform();
    transform.SetPosition(m_initialPosition);
    transform.SetRotation(m_initialRotation);
    transform.SetScale(m_initialScale);
}

bool TransformDebugControlComponent::LoadTransformFromFileIfExists()
{
    if (m_saveFileName.empty()) {
        return false;
    }

    std::ifstream file(m_saveFileName);
    if (!file) {
        return false;
    }

    Vector3 position = m_initialPosition;
    Vector3 rotation = m_initialRotation;
    Vector3 scale = m_initialScale;
    std::string key;
    float value = 0.0f;
    while (file >> key >> value) {
        if (key == "PositionX") {
            position.x = value;
        }
        else if (key == "PositionY") {
            position.y = value;
        }
        else if (key == "PositionZ") {
            position.z = value;
        }
        else if (key == "RotationX") {
            rotation.x = value;
        }
        else if (key == "RotationY") {
            rotation.y = value;
        }
        else if (key == "RotationZ") {
            rotation.z = value;
        }
        else if (key == "ScaleX") {
            scale.x = value;
        }
        else if (key == "ScaleY") {
            scale.y = value;
        }
        else if (key == "ScaleZ") {
            scale.z = value;
        }
    }

    GameObject* gameObject = GetGameObject();
    if (!gameObject) {
        return false;
    }

    TransformComponent& transform = gameObject->GetTransform();
    transform.SetPosition(position);
    transform.SetRotation(rotation);
    transform.SetScale(scale);
    return true;
}

bool TransformDebugControlComponent::SaveCurrentTransformToFile()
{
    m_showSavedMessage = false;
    m_showSaveFailedMessage = false;

    if (m_saveFileName.empty()) {
        m_showSaveFailedMessage = true;
        return false;
    }

    GameObject* gameObject = GetGameObject();
    if (!gameObject) {
        m_showSaveFailedMessage = true;
        return false;
    }

    std::ofstream file(m_saveFileName);
    if (!file) {
        m_showSaveFailedMessage = true;
        return false;
    }

    const TransformComponent& transform = gameObject->GetTransform();
    const Vector3& position = transform.GetPosition();
    const Vector3& rotation = transform.GetRotation();
    const Vector3& scale = transform.GetScale();

    file << "PositionX " << position.x << '\n';
    file << "PositionY " << position.y << '\n';
    file << "PositionZ " << position.z << '\n';
    file << "RotationX " << rotation.x << '\n';
    file << "RotationY " << rotation.y << '\n';
    file << "RotationZ " << rotation.z << '\n';
    file << "ScaleX " << scale.x << '\n';
    file << "ScaleY " << scale.y << '\n';
    file << "ScaleZ " << scale.z << '\n';

    m_showSavedMessage = true;
    return true;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる初期化処理。
// -----------------------------
void TransformDebugControlComponent::OnInitialize()
{
    // DebugUIが有効な構成だけ、Transform編集Windowを登録する。
#if GAME_ENABLE_DEBUG_UI
    if (m_debugWindowEnabled && m_debugCallbackId == 0) {
        m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
            DrawDebugWindow();
            });
    }
#endif
}

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void TransformDebugControlComponent::OnUpdate(uint64_t deltatime)
{
    // Transform操作はDebugUI callback側で行うため、通常Updateでは処理しない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる描画処理。
// -----------------------------
void TransformDebugControlComponent::OnDraw(uint64_t deltatime)
{
    // このComponentは描画Componentではないため、通常Drawでは処理しない。
    (void)deltatime;
}

// -----------------------------
//  Component基底クラスから呼ばれる終了処理。
// -----------------------------
void TransformDebugControlComponent::OnShutdown()
{
    // Scene終了やGameObject破棄時に、DebugUIが古いthisを呼ばないよう登録解除する。
#if GAME_ENABLE_DEBUG_UI
    if (m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }
#endif
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

// -----------------------------
//  Transform編集用DebugUIを描画する。
// -----------------------------
void TransformDebugControlComponent::DrawDebugWindow()
{
    // 所有GameObjectのTransformだけを編集する専用Windowを表示する。
    ImGui::Begin(m_windowName.c_str());

    GameObject* gameObject = GetGameObject();
    if (!gameObject) {
        ImGui::Text("GameObject: null");
        ImGui::End();
        return;
    }

    TransformComponent& transform = gameObject->GetTransform();

    Vector3 position = transform.GetPosition();
    Vector3 rotation = transform.GetRotation();
    Vector3 scale = transform.GetScale();

    float positionValues[3] = { position.x, position.y, position.z };
    float rotationValues[3] = {
        RadiansToDegrees(rotation.x),
        RadiansToDegrees(rotation.y),
        RadiansToDegrees(rotation.z)
    };
    float scaleValues[3] = { scale.x, scale.y, scale.z };

    ImGui::Text("\xE5\xAF\xBE\xE8\xB1\xA1: %s", gameObject->GetName().c_str());

    if (ImGui::DragFloat3("\xE4\xBD\x8D\xE7\xBD\xAE", positionValues, 1.0f, -1000.0f, 1000.0f)) {
        // ImGuiで変更された位置をTransformComponentへ反映する。
        transform.SetPosition(Vector3(positionValues[0], positionValues[1], positionValues[2]));
    }

    if (ImGui::DragFloat3("\xE5\x9B\x9E\xE8\xBB\xA2", rotationValues, 1.0f, -360.0f, 360.0f)) {
        // ImGuiでは度数法で操作し、TransformComponentには既存仕様のラジアンで反映する。
        transform.SetRotation(Vector3(
            DegreesToRadians(rotationValues[0]),
            DegreesToRadians(rotationValues[1]),
            DegreesToRadians(rotationValues[2])));
    }

    if (ImGui::DragFloat3("\xE6\x8B\xA1\xE7\xB8\xAE", scaleValues, 0.1f, 0.01f, 100.0f)) {
        // 0にすると見えなくなるため、下限付きの値をTransformComponentへ反映する。
        transform.SetScale(Vector3(scaleValues[0], scaleValues[1], scaleValues[2]));
    }

    if (ImGui::Button("PRS\xE3\x82\x92\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveCurrentTransformToFile();
    }

    if (ImGui::Button("\xE5\x88\x9D\xE6\x9C\x9F\xE5\x80\xA4\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x99")) {
        // 見失った時に、Componentが保持している初期Transformへ戻す。
        ResetTransformToInitialValue();
    }

    if (m_showSavedMessage) {
        ImGui::Text("Player PRS Saved");
    }
    if (m_showSaveFailedMessage) {
        ImGui::Text("Player PRS Save Failed");
    }

    ImGui::End();
}

#pragma endregion
#endif
