#include "DebugUI.h"
#include <algorithm>

std::vector<DebugUI::DebugCallback> DebugUI::m_debugFunctions;
DebugUI::DebugCallbackId DebugUI::m_nextDebugCallbackId = 1;
bool DebugUI::m_infoWindowVisible = true;
bool DebugUI::m_allVisible = true;

void DebugUI::SetAllVisible(bool visible) {
    m_allVisible = visible;
}

bool DebugUI::IsAllVisible() {
    return m_allVisible;
}

void DebugUI::SetInfoWindowVisible(bool visible) {
    m_infoWindowVisible = visible;
}

// 登録ごとに一意なIDを発行する。
// Scene側はこのIDを保存し、dispose時に登録解除する。
DebugUI::DebugCallbackId DebugUI::RedistDebugFunction(std::function<void(void)> f) {
    const DebugCallbackId id = m_nextDebugCallbackId++;
    m_debugFunctions.push_back({ id, std::move(f) });
    return id;
}

// 指定IDのコールバックだけを解除する。
// Scene破棄後に古いthisを参照しないようにするため。
void DebugUI::RemoveDebugFunction(DebugCallbackId id){
    std::erase_if(m_debugFunctions, [id](const DebugCallback& callback) {
        return callback.id == id;
        });
}

// Scene全体を破棄する時など、登録済みDebugUIをまとめて消す。
void DebugUI::ClearDebugFunction(){
    m_debugFunctions.clear();
}

void DebugUI::Render() {
    // 資料用のスクリーンショット中は DebugUI を丸ごと出さない(ゲーム画面だけを写す)。
    if (!m_allVisible) {
        return;
    }

    // ImGuiのフレーム開始・終了はImGuiSystemが担当する。

    // ウィンドウとデバッグ情報の描画(StageEditer 中は抑止 = 自前パネルへ表示)
    if (m_infoWindowVisible) {
        ImGui::Begin("Debug Information");
        ImGuiIO& io = ImGui::GetIO();
        ImGui::Text("Application average %.3f ms/frame (%.1f FPS)", 1000.0f / io.Framerate, io.Framerate);
        ImGui::End();
    }

    // デバッグ関数の実行
    for (auto& callback : m_debugFunctions)
    {
        if (callback.function) {
            callback.function();
        }
    }
}

