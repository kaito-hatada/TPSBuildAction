#pragma once

#include <vector>
#include <functional>
//#include "../Application.h"

#include "BuildConfig.h"

// DebugUIの描画でImGuiの関数を使う。
#if GAME_ENABLE_DEBUG_UI
#include "imgui/imgui.h"
#endif

class DebugUI {
public:
    using DebugCallbackId = unsigned int;

    // SceneなどがDebugUI描画処理を登録する。
    // 戻り値のIDは、Scene破棄時に登録解除するために保存する。
    static DebugCallbackId RedistDebugFunction(std::function<void(void)> f);
    
    // 登録済みのDebugUI描画処理をID指定で解除する。
    static void RemoveDebugFunction(DebugCallbackId id);

    // 登録済みのDebugUI描画処理を全て解除する。
    static void ClearDebugFunction(); 

    static void Render();

    // "Debug Information" ウィンドウ(FPS表示)の表示/非表示。
    // StageEditer は自前レイアウト内へ FPS を出すため、エディタ中はこれを false にして
    // グローバルの浮遊ウィンドウを抑止する。登録済みコールバックの描画には影響しない。
    static void SetInfoWindowVisible(bool visible);

private:
    struct DebugCallback {
        DebugCallbackId id = 0;
        std::function<void(void)> function;
    };

    static std::vector<DebugCallback> m_debugFunctions;
    static DebugCallbackId m_nextDebugCallbackId;
    static bool m_infoWindowVisible;
};




