#pragma once

// -----------------------------
//  タイトル画面の光の粒(パーティクル)。
//  ピースがはまった時の光・崩れた時の木くず・ロゴのきらめきに使う。
//  粒は 3D の位置(ワールド)か画面の位置で持ち、描く時は画面へ写して
//  ImGui の丸で描く(色の透け具合=アルファで、出てから消えるまでを表す)。
//  授業の課題 No.08「パーティクル表現」「アルファブレンディング」。
// -----------------------------

#include <cstdint>
#include <vector>

#include "system/commontypes.h"
#include "system/imgui/imgui.h"

class TitleParticles
{
public:
    struct Emit
    {
        Vector3 position;          // 出る所(3D はワールド・2D は画面の px。z は使わない)
        Vector3 velocity;          // 初めの速さ(1秒あたり)
        float   spreadSpeed = 0.0f; // 向きをばらつかせる速さ
        float   life = 0.8f;       // 消えるまでの秒数
        float   size = 4.0f;       // 半径(px)
        float   gravity = 0.0f;    // 下向きの加速(3D は上が +y・2D は下が +y)
        ImU32   color = IM_COL32(255, 255, 255, 255);
        bool    additiveGlow = true; // 外側にうすい光の輪を重ねる
    };

    void Clear();
    // 粒を count 個出す。world=true なら 3D の位置、false なら画面の位置。
    void Spawn(const Emit& emit, int count, bool world, uint32_t& randomState);
    void Update(float dt);
    // view・projection は 3D の粒を画面へ写すための行列。
    void Draw(ImDrawList* drawList, const Matrix4x4& view, const Matrix4x4& projection,
              float screenWidth, float screenHeight) const;
    std::size_t GetCount() const { return m_particles.size(); }

private:
    struct Particle
    {
        Vector3 position;
        Vector3 velocity;
        float age = 0.0f;
        float life = 1.0f;
        float size = 4.0f;
        float gravity = 0.0f;
        ImU32 color = 0;
        bool world = false;
        bool glow = true;
    };

    std::vector<Particle> m_particles;
};

// 0〜1 の乱数(xorshift。タイトル画面の演出だけで使う)。
float TitleRandom01(uint32_t& state);
