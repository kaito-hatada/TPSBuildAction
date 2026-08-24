#pragma once
#include "CommonTypes.h"

class CTexture;

// PlainWall/PlainFloor用の実テクスチャ付きBox描画。
// 頂点ライティングシェーダー(vertexLightingVS/PS)は元々Material.TextureEnableで
// テクスチャサンプリングに対応済みのため、それをそのまま流用する
// (BoxDrawerはTextureEnable=FALSE固定で使っているため触らず、こちらは新規に用意する)。
void TexturedBoxDrawerInit();
void TexturedBoxDrawerDraw(Matrix4x4 mtx, Color col, CTexture& texture);
