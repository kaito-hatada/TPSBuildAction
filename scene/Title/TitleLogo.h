#pragma once

// -----------------------------
//  タイトルのロゴ「LOVE & PIECE」と副題「― Reach the Builzon ―」。
//  文字は小さなマス(建築のピース)の集まりで、マスが画面の外から曲線(ベジェ)で飛んできて、
//  ばねのように弾んではまる。「&」はハートの形。そろうと光が文字の上を走る。
//  終わりにばらけて、また組み上がる(タイトル画面を止めない)。
//  docs/タイトル画面_仕様書.md §2-5
// -----------------------------

#include <cstdint>
#include <vector>

#include "system/commontypes.h"
#include "system/imgui/imgui.h"

class TitleParticles;

class TitleLogo
{
public:
    void Init(uint32_t& randomState);
    // 1周の初めに呼ぶ。マスを外へ戻して、また飛んでこさせる。
    void Restart(uint32_t& randomState);
    // 1周の終わりに呼ぶ。マスをばらけさせる。
    void BeginScatter(uint32_t& randomState);
    void Update(float dt, TitleParticles& particles, uint32_t& randomState,
                float screenWidth, float screenHeight, float centerY);
    // centerY はロゴの真ん中の高さ(px)。
    void Draw(ImDrawList* drawList, float screenWidth, float screenHeight, float centerY) const;

    // 副題(字を焼く一覧に足すため外からも読む)。
    static const char* GetSubtitle();

private:
    struct Cell
    {
        int col = 0;              // ロゴ全体の中の列(マス)
        int row = 0;              // 行(上が 0)
        bool heart = false;       // 「&」のハートのマス
        // 飛んでくる曲線(ロゴの中の位置からのずれ。単位はマスの大きさ)。
        Vector3 startOffset;
        Vector3 controlOffset;
        float delay = 0.0f;       // 飛び始めるまでの秒数
        float flight = 0.7f;      // 飛んでいる秒数
        bool arrived = false;
        // ばらける時の動き(マスの大きさの単位)。
        Vector3 scatterPos;
        Vector3 scatterVel;
        float spin = 0.0f;
        float angle = 0.0f;
    };

    void BuildCells();
    // マスの今の位置(マスの単位。ロゴの中の位置からのずれ)と大きさの倍率。
    void GetCellPose(const Cell& cell, Vector3& offset, float& scale, float& alpha) const;

    std::vector<Cell> m_cells;
    int m_columns = 0;
    int m_rows = 7;
    float m_time = 0.0f;          // 組み上がり始めてからの秒数
    bool m_scattering = false;
    float m_scatterTime = 0.0f;
};
