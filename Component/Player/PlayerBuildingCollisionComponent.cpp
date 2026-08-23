// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "Component/Player/PlayerBuildingCollisionComponent.h"

#include <algorithm>

#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Core/GameObject.h"

#pragma endregion

// -----------------------------
//  外部から値を設定する関数をまとめる。
// -----------------------------
#pragma region 値設定

void PlayerBuildingCollisionComponent::SetBuildingManager(const BuildingManager* buildingManager)
{
    m_buildingManager = buildingManager;
    m_resolvedLastFrame = false;
}

void PlayerBuildingCollisionComponent::SetPlayerRadius(float radius)
{
    m_playerRadius = std::max(1.0f, radius);
}

void PlayerBuildingCollisionComponent::SetPlayerHeight(float height)
{
    m_playerHeight = std::max(1.0f, height);
}

#pragma endregion

// -----------------------------
//  Component基底クラスから呼ばれる更新処理。
// -----------------------------
void PlayerBuildingCollisionComponent::OnUpdate(uint64_t deltatime)
{
    (void)deltatime;
    m_resolvedLastFrame = false;

    if (!m_buildingManager) {
        return;
    }

    GameObject* owner = GetGameObject();
    if (!owner) {
        return;
    }

    Vector3 position = owner->GetTransform().GetPosition();
    if (m_buildingManager->ResolvePlayerCollision(position, m_playerRadius, m_playerHeight)) {
        owner->GetTransform().SetPosition(position);
        m_resolvedLastFrame = true;
    }
}

