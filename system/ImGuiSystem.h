#pragma once

#include "BuildConfig.h"

#if GAME_ENABLE_IMGUI

#include <d3d11.h>

class ImGuiSystem
{
public:
    // ImGui本体を初期化する。
    // ReleaseでもゲームUIで使用するため、DebugUIとは分けて管理する。
    static void Init(ID3D11Device* device, ID3D11DeviceContext* context);

    // 1フレーム分のImGui描画受付を開始する。
    // SceneやGameUIでImGuiを使う前に呼び出す。
    static void BeginFrame();

    // 1フレーム分のImGui描画を確定し、DirectX11へ描画する。
    static void EndFrame();

    // ImGui本体を終了する。
    // Renderer::Dispose() より前に呼び出す。
    static void Dispose();
};

#endif
