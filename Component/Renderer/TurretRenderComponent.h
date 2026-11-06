#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <memory>
#include <vector>

#include "Component/Core/Component.h"
#include "system/commontypes.h"

#pragma endregion

class Box;
class Sphere;

// -----------------------------
//  砲台(docs/砲台_仕様書.md)の見た目。台の箱と、撃つ向きへ伸びた筒の箱を描く。
//  撃つ少し前は筒の口を光らせる(予告)。この砲台が撃った弾(球)もまとめて描く。
//  見た目だけで、弾の動き・当たり判定は GameScene が持つ。
//  GameObject の Transform 位置が台の中心になる。
// -----------------------------
class TurretRenderComponent final : public Component
{
public:
    TurretRenderComponent() = default;
    ~TurretRenderComponent() override = default;

    // 撃つ向き(単位ベクトル。東西南北・真上・真下)。
    void SetDirection(const Vector3& direction) { m_direction = direction; }
    // 口の光り(0 = 光っていない、1 = 一番明るい)。
    void SetGlow(float glow) { m_glow = glow; }
    // この砲台が撃った弾の位置(GameScene が持つ一覧を毎フレーム渡す)。
    void SetBullets(const std::vector<Vector3>& bullets) { m_bullets = bullets; }
    void SetBulletRadius(float radius) { m_bulletRadius = radius; }

    bool CastsShadow() const override { return true; }

    // 台の大きさ(一辺)と筒の長さ。弾は筒の先から出る。
    static constexpr float kBaseSize = 60.0f;
    static constexpr float kBarrelLength = 36.0f;
    static constexpr float kBarrelWidth = 24.0f;

protected:
    void OnInitialize() override;
    void OnUpdate(uint64_t deltatime) override;
    void OnDraw(uint64_t deltatime) override;
    void OnShutdown() override;

private:
    std::unique_ptr<Box> m_box;
    std::unique_ptr<Sphere> m_sphere;
    Vector3 m_direction = Vector3(0.0f, 0.0f, 1.0f);
    float m_glow = 0.0f;
    float m_bulletRadius = 9.0f;
    std::vector<Vector3> m_bullets;
};
