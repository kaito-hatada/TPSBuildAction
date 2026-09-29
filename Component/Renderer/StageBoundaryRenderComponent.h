#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <memory>
#include <vector>

#include "Component/Core/Component.h"
#include "GameObject/Stage/StageBounds.h"
#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class Box;
class GameObject;

#pragma endregion

// -----------------------------
//  ステージの範囲の外周(見えない壁)を、プレイヤーがぶつかった時だけ赤い格子の板で見せるComponent。
//  見た目だけで、当たり判定は PlayerBuildingCollisionComponent が StageBounds を見て行う。
//  通路は狭く常に外周の近くにいるため、常時は出さず、ぶつかった直後(Flash)だけ近くの辺に出す。
// -----------------------------
class StageBoundaryRenderComponent final : public Component
{
public:

    StageBoundaryRenderComponent() = default;
    ~StageBoundaryRenderComponent() override = default;

    void SetBounds(const StageBounds* bounds) { m_bounds = bounds; }
    void SetTarget(const GameObject* target) { m_target = target; }

    // ぶつかった瞬間に呼ぶ。しばらくの間、近くの外周を光らせる。
    void Flash();

    float GetFlashAlpha() const { return m_flash; }

protected:

    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:

    const StageBounds* m_bounds = nullptr;
    const GameObject* m_target = nullptr;
    std::unique_ptr<Box> m_box;
    std::vector<StageBounds::Edge> m_edges;
    // 1.0 で一番濃く、時間で 0 へ薄れる。
    float m_flash = 0.0f;
};
