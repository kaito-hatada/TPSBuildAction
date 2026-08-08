#include "TransformDebugControlComponent.h"
#include "GameObject.h"
#include "TransformComponent.h"

#include <utility>

#if GAME_ENABLE_DEBUG_UI
namespace {
constexpr float kPi = 3.14159265358979323846f;

float DegreesToRadians(float degrees)
{
    // ImGuiで操作する度数法の値を、TransformComponent用のラジアンへ変換する。
    return degrees * kPi / 180.0f;
}

float RadiansToDegrees(float radians)
{
    // TransformComponentが保持しているラジアン値を、ImGui表示用の度数へ変換する。
    return radians * 180.0f / kPi;
}
}
#endif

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

void TransformDebugControlComponent::OnInitialize()
{
    // DebugUIが有効な構成だけ、Transform編集Windowを登録する。
#if GAME_ENABLE_DEBUG_UI
    if (m_debugCallbackId == 0) {
        m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
            DrawDebugWindow();
            });
    }
#endif
}

void TransformDebugControlComponent::OnUpdate(uint64_t deltatime)
{
    // Transform操作はDebugUI callback側で行うため、通常Updateでは処理しない。
    (void)deltatime;
}

void TransformDebugControlComponent::OnDraw(uint64_t deltatime)
{
    // このComponentは描画Componentではないため、通常Drawでは処理しない。
    (void)deltatime;
}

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

    ImGui::Text("Object: %s", gameObject->GetName().c_str());

    if (ImGui::DragFloat3("Position", positionValues, 1.0f, -1000.0f, 1000.0f)) {
        // ImGuiで変更された位置をTransformComponentへ反映する。
        transform.SetPosition(Vector3(positionValues[0], positionValues[1], positionValues[2]));
    }

    if (ImGui::DragFloat3("Rotation", rotationValues, 1.0f, -360.0f, 360.0f)) {
        // ImGuiでは度数法で操作し、TransformComponentには既存仕様のラジアンで反映する。
        transform.SetRotation(Vector3(
            DegreesToRadians(rotationValues[0]),
            DegreesToRadians(rotationValues[1]),
            DegreesToRadians(rotationValues[2])));
    }

    if (ImGui::DragFloat3("Scale", scaleValues, 0.1f, 0.01f, 100.0f)) {
        // 0にすると見えなくなるため、下限付きの値をTransformComponentへ反映する。
        transform.SetScale(Vector3(scaleValues[0], scaleValues[1], scaleValues[2]));
    }

    if (ImGui::Button("Reset")) {
        // 見失った時に、Componentが保持している初期Transformへ戻す。
        ResetTransformToInitialValue();
    }

    ImGui::End();
}
#endif
