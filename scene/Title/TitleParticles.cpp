#include "scene/Title/TitleParticles.h"

#include <algorithm>
#include <cmath>

#include <DirectXMath.h>

float TitleRandom01(uint32_t& state)
{
    // xorshift32。0 にならないよう初めの値は 0 以外にしておく。
    if (state == 0) {
        state = 0x9E3779B9u;
    }
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return static_cast<float>(state & 0xFFFFFF) / static_cast<float>(0x1000000);
}

void TitleParticles::Clear()
{
    m_particles.clear();
}

void TitleParticles::Spawn(const Emit& emit, int count, bool world, uint32_t& randomState)
{
    // 多すぎると描くのが重くなるので上限を設ける。
    constexpr std::size_t kMaxParticles = 1500;
    for (int i = 0; i < count && m_particles.size() < kMaxParticles; ++i) {
        Particle p;
        p.position = emit.position;
        // 球の中の向きをばらつかせる(2D の時は z を使わない)。
        Vector3 dir(TitleRandom01(randomState) * 2.0f - 1.0f,
                    TitleRandom01(randomState) * 2.0f - 1.0f,
                    world ? (TitleRandom01(randomState) * 2.0f - 1.0f) : 0.0f);
        if (dir.LengthSquared() > 0.0001f) {
            dir.Normalize();
        }
        const float speed = emit.spreadSpeed * (0.35f + 0.65f * TitleRandom01(randomState));
        p.velocity = emit.velocity + dir * speed;
        p.life = std::max(0.05f, emit.life * (0.7f + 0.6f * TitleRandom01(randomState)));
        p.size = std::max(0.5f, emit.size * (0.6f + 0.8f * TitleRandom01(randomState)));
        p.gravity = emit.gravity;
        p.color = emit.color;
        p.world = world;
        p.glow = emit.additiveGlow;
        m_particles.push_back(p);
    }
}

void TitleParticles::Update(float dt)
{
    for (Particle& p : m_particles) {
        p.age += dt;
        // 3D は上が +y なので重力は引く。画面は下が +y なので足す。
        p.velocity.y += (p.world ? -p.gravity : p.gravity) * dt;
        // 空気の抵抗で少しずつ遅くする(光がふわっと止まる)。
        p.velocity *= std::max(0.0f, 1.0f - 1.6f * dt);
        p.position += p.velocity * dt;
    }
    m_particles.erase(std::remove_if(m_particles.begin(), m_particles.end(),
        [](const Particle& p) { return p.age >= p.life; }), m_particles.end());
}

void TitleParticles::Draw(ImDrawList* drawList, const Matrix4x4& view, const Matrix4x4& projection,
                          float screenWidth, float screenHeight) const
{
    if (!drawList) {
        return;
    }
    const DirectX::XMMATRIX viewM = view;
    const DirectX::XMMATRIX projM = projection;
    for (const Particle& p : m_particles) {
        ImVec2 screen(p.position.x, p.position.y);
        float sizeScale = 1.0f;
        if (p.world) {
            // カメラの後ろの粒は描かない。
            const Vector3 inView = Vector3::Transform(p.position, view);
            if (inView.z <= 1.0f) {
                continue;
            }
            DirectX::XMFLOAT3 projected;
            DirectX::XMStoreFloat3(&projected, DirectX::XMVector3Project(
                DirectX::XMVectorSet(p.position.x, p.position.y, p.position.z, 1.0f),
                0.0f, 0.0f, screenWidth, screenHeight, 0.0f, 1.0f, projM, viewM, DirectX::XMMatrixIdentity()));
            screen = ImVec2(projected.x, projected.y);
            // 遠いほど小さく(400 の距離で 1 倍)。
            sizeScale = std::clamp(400.0f / inView.z, 0.25f, 2.5f);
        }

        // 出てすぐ明るく、終わりに向かって消える(アルファを下げる)。
        const float t = std::clamp(p.age / p.life, 0.0f, 1.0f);
        const float fade = (t < 0.12f) ? (t / 0.12f) : (1.0f - (t - 0.12f) / 0.88f);
        const float alpha = std::clamp(fade, 0.0f, 1.0f) * (static_cast<float>((p.color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
        const float radius = p.size * sizeScale * (1.0f - 0.4f * t);
        const ImU32 rgb = p.color & ~IM_COL32_A_MASK;
        if (p.glow) {
            drawList->AddCircleFilled(screen, radius * 2.4f, rgb | (static_cast<ImU32>(70.0f * alpha) << IM_COL32_A_SHIFT), 12);
        }
        drawList->AddCircleFilled(screen, radius, rgb | (static_cast<ImU32>(255.0f * alpha) << IM_COL32_A_SHIFT), 10);
    }
}
