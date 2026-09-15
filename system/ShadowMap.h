#pragma once

#include "commontypes.h"
#include "BuildConfig.h"
#include <d3d11.h>
#include <wrl/client.h>

// 平行光源(Renderer の Light.Direction)1枚の影。
// 毎フレーム、カメラの行列を送る前に BeginPass → 影を落とす物を描く → EndPass の順で呼ぶ。
class ShadowMap
{
public:
    struct Settings
    {
        bool  enabled       = true;
        int   mapSize       = 2048;    // 1024 / 2048 / 4096
        float halfExtent    = 1100.0f; // 影を作る範囲(中心から±、ワールド単位)
        float lightDistance = 2500.0f; // 中心から光の視点までの距離(ステージの高さより十分大きく)
        float depthBias     = 0.0010f; // PS: 比較する深度から引く(ライト空間 0〜1)
        float slopeBias     = 2.0f;    // ラスタライザの SlopeScaledDepthBias
        float normalOffset  = 1.5f;    // PS: 法線方向へずらす距離(ワールド単位)
        float strength      = 0.75f;   // 影の濃さ。1 で直接光を完全に消す
        float edgeFade      = 0.9f;    // 範囲の外周のどこから影を薄くし始めるか(0〜1)
    };

    static bool Init();
    static void Dispose();
    static Settings& GetSettings();

    // 影のパスを始める。無効なら b7 を「影なし」にして false を返す(何も描かない)。
    static bool BeginPass(const Vector3& focus);
    // 元の RT/ビューポート/ラスタライザへ戻し、t1 / s1 / b7 をセットする。
    static void EndPass();
    // 影を使わない状態にする(GameScene を抜ける時)。
    static void DisableSampling();

    static bool IsInPass();
    static ID3D11ShaderResourceView* GetSRV();   // DebugUI の確認表示用

#if GAME_ENABLE_DEBUG_UI
    // 自動テスト用: 最後に作った影で、worldPos が影の中か(GPU から読み戻して比べる)。
    static bool DebugIsPointShadowed(const Vector3& worldPos);
#endif
};
