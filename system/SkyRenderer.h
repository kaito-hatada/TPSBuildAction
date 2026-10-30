#pragma once

#include "commontypes.h"

// 画面全体に空(地平線→真上のグラデーションと太陽)を描く。
// 世界を描く前、描画先を塗りつぶした直後に呼ぶ。深度は書かないので、後から描く物が必ず手前に出る。
class SkyRenderer
{
public:
    static bool Init();
    static void Dispose();
    static void Draw(const Matrix4x4& view, const Matrix4x4& projection);
    // 地平線より下に雲海を描くか(雲の上に浮かぶステージ用)。
    static void SetCloudsEnabled(bool enabled);
};
