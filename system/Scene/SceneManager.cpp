#include "system/Scene/SceneManager.h"
#include "system/Scene/SceneClassFactory.h"

#include <algorithm>

#include "Application.h"
#include "system/PresentationMode.h"
#include "system/LoadProfiler.h"
#include "system/imgui/imgui.h"

namespace
{
// 起動・ロードの時間を測る: Scene を切り替えた後、最初に描いたフレームを1回だけ書く(LoadProfiler)。
std::string g_loadProfileFirstFrameScene;

void MarkSceneInitialized(const std::string& sceneName, const char* how)
{
    const std::string label = std::string(how) + " " + sceneName;
    LoadProfiler::Mark(label.c_str());
    LoadProfiler::Report(label.c_str());
    g_loadProfileFirstFrameScene = sceneName;
}
}

bool SceneManager::ChangeSceneNow(const std::string& sceneName)
{
    if (sceneName.empty()) {
        // 空文字で切り替えると「Sceneなし」状態になりやすいので拒否する。
        return false;
    }

    auto nextScene = SceneClassFactory::getInstance().create(sceneName);
    if (!nextScene) {
        // 未登録Scene名や生成失敗時は、現在Sceneを維持する。
        return false;
    }

    // 切り替わったらフェードアウトは終わり。別のSceneへ行くなら、読み込み済みのSceneは使わない。
    // フェードインは、新しいSceneがOnInitで頼んだ時だけ行う。
    m_fadeOutSceneName.clear();
    m_fadeInElapsed = -1.0f;
    DiscardPreparedScene();

    if (m_currentScene) {
        // unique_ptrのresetだけに頼らず、Scene固有の終了処理を先に呼ぶ。
        // DebugUI登録解除やリソース解放は各Sceneのdisposeに集約する。
        m_currentScene->dispose();
        m_currentScene.reset();
    }

    // 新Sceneのinitが終わってから現在Sceneとして採用する。
    // これにより、初期化前SceneをUpdate/Drawしてしまう事故を避ける。
    nextScene->init();
    m_currentScene = std::move(nextScene);
    m_currentSceneName = sceneName;
    MarkSceneInitialized(sceneName, "init");
    return true;
}

void SceneManager::DiscardPreparedScene()
{
    m_preparedChangeRequested = false;
    if (m_preparedScene) {
        m_preparedScene->dispose();
        m_preparedScene.reset();
    }
    m_preparedSceneName.clear();
}

bool SceneManager::PrepareScene(const std::string& sceneName)
{
    DiscardPreparedScene();
    if (sceneName.empty()) {
        return false;
    }
    auto nextScene = SceneClassFactory::getInstance().create(sceneName);
    if (!nextScene) {
        return false;
    }
    nextScene->init();
    m_preparedScene = std::move(nextScene);
    m_preparedSceneName = sceneName;
    MarkSceneInitialized(sceneName, "prepare");
    return true;
}

void SceneManager::RequestPreparedSceneChange()
{
    m_preparedChangeRequested = true;
}

void SceneManager::ApplyPendingSceneChange()
{
    if (m_preparedChangeRequested && m_preparedScene) {
        // 読み込み済みなので、古いSceneを片付けて入れ替えるだけ。
        m_preparedChangeRequested = false;
        m_pendingSceneName.clear();
        m_fadeOutSceneName.clear();
        if (m_currentScene) {
            m_currentScene->dispose();
        }
        m_currentScene = std::move(m_preparedScene);
        m_currentSceneName = m_preparedSceneName;
        m_preparedSceneName.clear();
        return;
    }

    if (m_pendingSceneName.empty()) {
        return;
    }

    const std::string nextSceneName = m_pendingSceneName;

    // 切り替え処理中に同じ予約が再利用されないよう、先に空にする。
    // ChangeSceneNowに失敗した場合でも、失敗した予約を毎フレーム繰り返さない。
    m_pendingSceneName.clear();
    ChangeSceneNow(nextSceneName);
}

void SceneManager::Init()
{
    // ゲーム開始時に前回実行の状態が残らないよう、Scene管理状態を初期化する。
    m_currentScene.reset();
    m_currentSceneName.clear();
    m_pendingSceneName.clear();
    m_fadeOutSceneName.clear();
    m_preparedScene.reset();
    m_preparedSceneName.clear();
    m_preparedChangeRequested = false;
}

void SceneManager::Dispose()
{
    // 終了処理中は新しいSceneへ切り替えないため、予約を破棄する。
    m_pendingSceneName.clear();
    DiscardPreparedScene();

    if (m_currentScene) {
        // disposeは必ず1回だけ呼び、その後unique_ptrを破棄する。
        m_currentScene->dispose();
        m_currentScene.reset();
    }

    m_currentSceneName.clear();
}

bool SceneManager::SetCurrentScene(const std::string& sceneName)
{
    // 即時切り替えを優先するため、保留中のScene切り替え要求は破棄する。
    m_pendingSceneName.clear();
    return ChangeSceneNow(sceneName);
}

void SceneManager::RequestSceneChange(const std::string& sceneName)
{
    // Update中にSceneを直接破棄しないため、名前だけ保存する。
    m_pendingSceneName = sceneName;
}

void SceneManager::RequestSceneChangeWithFade(const std::string& sceneName)
{
    if (!m_fadeOutSceneName.empty()) {
        return;
    }
    m_fadeOutSceneName = sceneName;
    m_fadeOutElapsed = 0.0f;
}

void SceneManager::Update(uint64_t deltatime)
{
    // 前フレームまでに予約された切り替えを、現在SceneのUpdate前に適用する。
    ApplyPendingSceneChange();

    if (m_currentScene) {
        // 審査会モードの「ゆっくり再生」。ゲーム中だけ時間を遅くする(画面の切り替えのフェードは今の速さのまま)。
        uint64_t sceneDeltatime = deltatime;
        const float timeScale = PresentationMode::GetTimeScale();
        if (timeScale < 1.0f && m_currentSceneName == "GameScene") {
            sceneDeltatime = static_cast<uint64_t>(static_cast<double>(deltatime) * std::clamp(timeScale, 0.05f, 1.0f));
        }
        m_currentScene->update(sceneDeltatime);
    }

    if (m_fadeInElapsed >= 0.0f) {
        m_fadeInElapsed += std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 1.0f / 30.0f);
        if (m_fadeInElapsed >= kFadeInSeconds) {
            m_fadeInElapsed = -1.0f;
        }
    }

    if (!m_fadeOutSceneName.empty()) {
        // 重い1フレームでフェードを飛ばさないよう、1フレームで進める時間に上限を付ける。
        m_fadeOutElapsed += std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 1.0f / 30.0f);
        if (m_fadeOutElapsed >= kFadeOutSeconds) {
            RequestSceneChange(m_fadeOutSceneName);
        }
    }

    // Sceneのupdate中にRequestSceneChangeされた場合は、update後に切り替える。
    ApplyPendingSceneChange();
}

void SceneManager::Draw(uint64_t deltatime)
{
    // Scene未設定でもクラッシュしないよう、存在確認してから描画する。
    if (m_currentScene) {
        m_currentScene->draw(deltatime);
    }
    if (!g_loadProfileFirstFrameScene.empty() && g_loadProfileFirstFrameScene == m_currentSceneName) {
        LoadProfiler::Mark(("first frame " + g_loadProfileFirstFrameScene).c_str());
        LoadProfiler::Report(("first frame " + g_loadProfileFirstFrameScene).c_str());
        g_loadProfileFirstFrameScene.clear();
    }

    float blackness = -1.0f;
    if (!m_fadeOutSceneName.empty()) {
        blackness = std::clamp(m_fadeOutElapsed / kFadeOutSeconds, 0.0f, 1.0f);
    }
    else if (m_fadeInElapsed >= 0.0f) {
        blackness = 1.0f - std::clamp(m_fadeInElapsed / kFadeInSeconds, 0.0f, 1.0f);
    }
    if (blackness >= 0.0f) {
        // ゆっくり始まりゆっくり終わる(smoothstep)。
        const float x = blackness;
        const float alpha = x * x * (3.0f - 2.0f * x);
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0.0f, 0.0f),
            ImVec2(static_cast<float>(Application::GetWidth()), static_cast<float>(Application::GetHeight())),
            IM_COL32(0, 0, 0, static_cast<int>(alpha * 255.0f)));
    }
}
