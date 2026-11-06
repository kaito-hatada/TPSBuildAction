// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerGroundCollisionComponent.h"

#include <algorithm>

#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"

#pragma endregion

namespace
{
// 下り階段の継ぎ目・小さな段差で支持面が下がった時、この高さ以内なら
// 自由落下させず支持面へ吸着させる(これより大きい落差は通常の落下)。
constexpr float kStepDownStickHeight = 24.0f;
// 支持面へ吸着させる時の最大降下速度[u/s]。段差ぶんを数十msで詰める。
constexpr float kStepDownStickSpeed = 420.0f;
}

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

// -----------------------------
//  当たり判定に使う地面Objectを設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetGroundObject(GameObject* groundObject)
{
    // SceneやFactoryから、Playerが乗る地面Objectを差し替えられるようにする。
    m_groundObject = groundObject;
    m_isGrounded = false;
}

// -----------------------------
//  Playerの基準位置から足元までの高さを設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetFootOffset(float footOffset)
{
    // 足元補正は0以上に丸め、Playerの基準位置が地面より下へ潜らないようにする。
    m_footOffset = std::max(0.0f, footOffset);
}

// -----------------------------
//  Playerへ毎秒加える下向き速度を設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetGravity(float gravity)
{
    // 重力は正の値で受け取り、内部ではYを下げる方向へ使う。
    m_gravity = std::max(0.0f, gravity);
}

// -----------------------------
//  Floor/Stairsの上に乗れるようにするため、建築物管理を設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetBuildingManager(const BuildingManager* buildingManager)
{
    m_buildingManager = buildingManager;
}

// -----------------------------
//  Floor/Stairsとの当たり判定に使うPlayerの半径を設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetPlayerRadius(float radius)
{
    m_playerRadius = std::max(1.0f, radius);
}

// -----------------------------
//  足場判定(Floor/Stairsの上面を掴む判定)だけに使う余裕を設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetFootSupportMargin(float margin)
{
    m_footSupportMargin = std::max(0.0f, margin);
}

// -----------------------------
//  Floor/Stairsの下面判定に使うPlayerの高さを設定する。
// -----------------------------
void PlayerGroundCollisionComponent::SetPlayerHeight(float height)
{
    m_playerHeight = std::max(1.0f, height);
}

// -----------------------------
//  接地中ならジャンプ用の上方向速度を設定する。
// -----------------------------
bool PlayerGroundCollisionComponent::RequestJump(float jumpVelocity)
{
    // 空中や地面未設定時はジャンプを受け付けず、二段ジャンプを防ぐ。
    if (!m_isGrounded || jumpVelocity <= 0.0f) {
        return false;
    }

    m_verticalVelocity = jumpVelocity;
    m_isGrounded = false;
    m_fellFromLedge = false;
    return true;
}

void PlayerGroundCollisionComponent::ResetVerticalVelocity()
{
    m_verticalVelocity = 0.0f;
    m_fellFromLedge = false;
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerGroundCollisionComponent::OnUpdate(uint64_t deltatime)
{
    // m_isGrounded は前フレームの結果を保持したまま。ここで参照してから false へ戻す。
    const bool wasGroundedLastFrame = m_isGrounded;
    m_isGrounded = false;
    if (wasGroundedLastFrame) {
        m_fellFromLedge = true;
    }

    GameObject* owner = GetGameObject();
    if (!owner || !m_groundObject) {
        return;
    }

    const float deltaSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);
    TransformComponent& playerTransform = owner->GetTransform();
    const Vector3 previousPlayerPosition = playerTransform.GetPosition();
    Vector3 playerPosition = previousPlayerPosition;

    // 重力でPlayerを下へ動かし、地面判定で止める。
    m_verticalVelocity -= m_gravity * deltaSeconds;
    playerPosition.y += m_verticalVelocity * deltaSeconds;
    playerTransform.SetPosition(playerPosition);

    if (m_buildingManager && m_verticalVelocity > 0.0f
        && m_buildingManager->ResolvePlayerCeilingCollision(playerPosition, previousPlayerPosition, m_playerRadius, m_playerHeight)) {
        playerTransform.SetPosition(playerPosition);
        m_verticalVelocity = 0.0f;
    }

    // 素の地面と、Floor/Stairsの上面のうち高い方を支持面として扱う。
    bool hasSupport = false;
    float supportTopY = 0.0f;

    if (IsInsideGroundXZ(*m_groundObject)) {
        supportTopY = CalculateGroundTopY(*m_groundObject);
        hasSupport = true;
    }

    if (m_buildingManager) {
        float floorTopY = 0.0f;
        // 接地していたフレームは今までどおり(小さな段差を歩いて登れる)。
        const bool fellFromLedge = !wasGroundedLastFrame && m_fellFromLedge;
        if (m_buildingManager->TryGetFloorSupportTopYAlongMovement(previousPlayerPosition, playerPosition, m_footSupportMargin, m_lastGroundedY, false, fellFromLedge, floorTopY)) {
            if (!hasSupport || floorTopY > supportTopY) {
                supportTopY = floorTopY;
                hasSupport = true;
            }
        }
    }

    // 動く壁の板の上面も、床と同じ足場として扱う。
    if (m_extraSupport) {
        float extraTopY = 0.0f;
        if (m_extraSupport(previousPlayerPosition, playerPosition, m_footSupportMargin, extraTopY)) {
            if (!hasSupport || extraTopY > supportTopY) {
                supportTopY = extraTopY;
                hasSupport = true;
            }
        }
    }

    if (!hasSupport) {
        return;
    }

    // 注: 階段の上の床をすり抜ける問題(9/16 依頼者指定 ⑤)は、ここで支持面を頭打ちにすると
    // 「頭が床にめり込んだまま前進して階段の下へ落ちる」ため、
    // BuildingManager::ResolvePlayerCollision の「頭の高さの床の板は体でぶつかる」判定で止める。

    const float playerFootY = playerPosition.y - m_footOffset;

    if (playerFootY <= supportTopY) {
        // 足元が支持面以下に入った時だけ、Playerを上へ押し戻す。
        playerPosition.y = supportTopY + m_footOffset;
        playerTransform.SetPosition(playerPosition);
        m_verticalVelocity = 0.0f;
        m_isGrounded = true;
        m_lastGroundedY = supportTopY;
    }
    else if (wasGroundedLastFrame && m_verticalVelocity <= 0.0f
        && (playerFootY - supportTopY) <= kStepDownStickHeight) {
        // 直前まで接地しており、支持面がわずかに下がっただけ(下り階段の継ぎ目・
        // 階段⇔床の切り替え・小さな段差)。自由落下でピョコッと跳ねさせず、
        // 支持面へ一定速度で滑らかに吸着させる。カメラが段差を感じなくなる。
        const float maxDropThisFrame = kStepDownStickSpeed * deltaSeconds;
        const float newFootY = std::max(supportTopY, playerFootY - maxDropThisFrame);
        playerPosition.y = newFootY + m_footOffset;
        playerTransform.SetPosition(playerPosition);
        m_verticalVelocity = 0.0f;
        m_isGrounded = true;
        m_lastGroundedY = supportTopY;
    }
}

// -----------------------------
//  空中にいて、直近の接地面と届き先の中間より高い位置にいる時だけ、
//  正面のPlain Floor/Stairsへよじ登る。
// -----------------------------
bool PlayerGroundCollisionComponent::RequestClimb()
{
    // 接地中はよじ登り不要。地面が無ければ判定できない。
    if (m_isGrounded || !m_buildingManager) {
        return false;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return false;
    }

    const Vector3 playerPosition = owner->GetTransform().GetPosition();

    float targetTopY = 0.0f;
    if (!m_buildingManager->TryGetFloorSupportTopY(playerPosition, m_footSupportMargin, m_lastGroundedY, true, targetTopY)) {
        return false;
    }

    // ジャンプ単体で届く高さなら、よじ登りを使わせる必要はない。
    if (targetTopY <= m_lastGroundedY) {
        return false;
    }

    // 「壁の半分より上」を、直近の接地面から届き先までの中間点として扱う。
    const float halfwayY = (m_lastGroundedY + targetTopY) * 0.5f;
    if (playerPosition.y < halfwayY) {
        return false;
    }

    TransformComponent& playerTransform = owner->GetTransform();
    Vector3 newPosition = playerPosition;
    newPosition.y = targetTopY + m_footOffset;
    playerTransform.SetPosition(newPosition);

    m_verticalVelocity = 0.0f;
    m_isGrounded = true;
    m_lastGroundedY = targetTopY;
    return true;
}

// -----------------------------
//  更新処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  Playerが地面のXZ範囲内にいるか確認する。
// -----------------------------
bool PlayerGroundCollisionComponent::IsInsideGroundXZ(const GameObject& groundObject) const
{
    const GameObject* owner = GetGameObject();
    if (!owner) {
        return false;
    }

    const auto* groundRender = groundObject.GetComponent<GroundRenderComponent>();
    if (!groundRender) {
        return false;
    }

    const Vector3 playerPosition = owner->GetTransform().GetPosition();
    const Vector3 groundPosition = groundObject.GetTransform().GetPosition();
    const Vector3 groundSize = groundRender->GetSize();

    const float halfWidth = groundSize.x * 0.5f;
    const float halfDepth = groundSize.z * 0.5f;

    // 地面の矩形範囲内だけ、床として扱う。
    return playerPosition.x >= groundPosition.x - halfWidth
        && playerPosition.x <= groundPosition.x + halfWidth
        && playerPosition.z >= groundPosition.z - halfDepth
        && playerPosition.z <= groundPosition.z + halfDepth;
}

// -----------------------------
//  地面の上面Y座標を計算する。
// -----------------------------
float PlayerGroundCollisionComponent::CalculateGroundTopY(const GameObject& groundObject) const
{
    const auto* groundRender = groundObject.GetComponent<GroundRenderComponent>();
    if (!groundRender) {
        return groundObject.GetTransform().GetPosition().y;
    }

    // GroundRenderComponentは中心位置と高さで描画しているため、上面Yを計算する。
    return groundObject.GetTransform().GetPosition().y + groundRender->GetSize().y * 0.5f;
}

#pragma endregion
