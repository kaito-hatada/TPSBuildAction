#pragma once
#include "CommonTypes.h"
#include <cstdint>

class CTexture;

// PlainWall/PlainFloor用の実テクスチャ付きBox描画。
// 頂点ライティングシェーダー(vertexLightingVS)はそのまま使い、ピクセルシェーダーだけ
// 建築/ステージの箱専用(shader/buildingBoxPS.hlsl)に差し替えている。
// 追加でできること: テクスチャの上へ色を混ぜる(プレビューの水色・狙っているピースの赤)、
// 太陽に背を向けた面を「表と同じ色のまま暗く」する(薄い壁の裏が青白くならないように)。
struct TexturedBoxDrawParams
{
    // テクスチャ内の部分矩形(マスごとに分けて貼る時に使う)。
    Vector2 uvOffset = Vector2(0.0f, 0.0f);
    Vector2 uvScale = Vector2(1.0f, 1.0f);

    // rgb = 混ぜる色 / a = 混ぜる割合(0で無着色)。
    Color tint = Color(0.0f, 0.0f, 0.0f, 0.0f);

    // 裏面(太陽に背を向けた面)を表と同じ色のまま暗くするか。建築(木)で使う。
    bool shadeBackFace = false;
    float backFaceShade = 0.55f;

    // 建築のプレビュー用(Fortnite のような半透明の光る見た目)。光を当てず、テクスチャの明るい所を白く、
    // 暗い所を tint の色で透かして描く。hologramPivot はその境目になる明るさ。2026-11-12
    bool hologram = false;
    float hologramPivot = 0.45f;

    // 自分で光る板(タイトルの字の穴の後ろ。光を当てない)。2026-12-07
    // 板を 3x3 マスと見て、周り1マスまで含めた 5x5 マスの「開いている(=字の)マス」を glowOpenMask に持つ
    // (ビット = 行×5+列。行0 が上・列0 が左。真ん中の 3x3 がこの板)。
    // 開いていないマスに近い所(字のふち)ほど glowEdgeColor、離れると glowCoreColor。glowEdgeWidth はにじむ幅(マスの割合)。
    bool glow = false;
    uint32_t glowOpenMask = 0;
    Color glowCoreColor = Color(1.0f, 1.0f, 1.0f, 1.0f);
    Color glowEdgeColor = Color(0.4f, 0.85f, 1.0f, 1.0f);
    float glowEdgeWidth = 0.2f;
};

void TexturedBoxDrawerInit();
void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture);

// テクスチャ内の部分矩形(uvOffset〜uvOffset+uvScale)だけを貼る版。
// 建築ピースは1枚のテクスチャを3x3(壁)/2x2(床)のマスへ割り当てて
// 「1枚の板」に見せるため、マスごとに対応する範囲を指定して描く。
void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture, Vector2 uvOffset, Vector2 uvScale);

void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture, const TexturedBoxDrawParams& params);
