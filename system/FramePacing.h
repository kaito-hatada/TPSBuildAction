// -----------------------------
//  フレームの出し方(2026-11-20 依頼者確定・案Y。docs/第3回審査会/FPSの計測.md §7)。
//  ・画面の作り方を、古い方式(絵1枚・BLT モデル)から「フリップモデル(絵2枚を交互に使う)＋フレームの待ち合わせ」に替える。
//    毎フレームの始まりに「次の画面の塗り替えに間に合う所まで」待つので、ゲームのペースが画面の塗り替えにそろう。
//    (古い方式では 65FPS の待ちと 60Hz の画面待ちが食い違い、時々 1フレームが 2回分の長さになっていた)
//  ・モニターの Hz に合わせて、何回の塗り替えごとに出すかを決める(60Hz→毎回、120Hz→2回に1回で 60FPS、144Hz→2回に1回で 72FPS)。
//  ・新しい方式を使わない時(切り替えでオフ・作れなかった・自走検証の透明な窓)は、今までどおり古い方式と 65FPS の待ち。
//  ・切り替えは GameSceneDebugSettings.txt の FlipPresent(Inspector の Player > Display。起動し直しで効く)。
// -----------------------------
#pragma once

#include <d3d11.h>
#include <dxgi.h>

namespace FramePacing {

// Renderer::Init の中で、デバイスと画面(スワップチェーン)を作る。新しい方式を使えない時は古い方式で作る。
// desc は古い方式の設定(新しい方式でも大きさ・形式・窓はここから取る)。
HRESULT CreateDeviceAndSwapChain(const DXGI_SWAP_CHAIN_DESC& desc, IDXGISwapChain** swapChain, ID3D11Device** device,
    D3D_FEATURE_LEVEL* featureLevel, ID3D11DeviceContext** context);
// ResizeBuffers に渡す印(作った時と同じにする必要がある)。
UINT GetSwapChainFlags();
// Present に渡す、何回の塗り替えごとに出すか(1 以上)。
UINT GetPresentInterval();
// フレームの始まりに呼ぶ。新しい方式の時は、次の画面の塗り替えに間に合う所まで待つ。
void WaitForFrame();
// 新しい方式(フリップモデル＋待ち合わせ)で動いているか。true の間は 65FPS の眠る待ちを使わない。
bool IsFlipActive();
// 切り替えで新しい方式を選んでいるか(起動した時に GameSceneDebugSettings.txt から読んだ値)。
bool IsFlipRequested();
// 起動した時に調べたモニターの Hz(取れなければ 0)。
int GetMonitorRefreshHz();

}  // namespace FramePacing
