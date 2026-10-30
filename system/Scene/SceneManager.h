#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include "system/IScene.h"
#include "system/noncopyable.h"

class SceneManager : NonCopyable {
    // SceneManagerが所有するSceneは常に1つだけにする。
    // 複数Sceneをmapで保持すると、古いSceneのdispose漏れやDebugUI登録残りが起きやすいため。
    static inline std::unique_ptr<IScene> m_currentScene{};

    // 現在Scene名はログ表示やデバッグ確認用に保持する。
    // 所有権はm_currentSceneだけが持つ。
    static inline std::string m_currentSceneName{};

    // Update中にSceneを即破棄しないための予約名。
    // Scene側はRequestSceneChangeを呼ぶだけにし、実際の破棄はSceneManagerが安全なタイミングで行う。
    static inline std::string m_pendingSceneName{};

    // Scene切り替え本体。旧Sceneのdispose、新Scene生成、initまでをまとめて行う。
    // 生成に失敗した場合はfalseを返し、現在Sceneは維持する。
    static bool ChangeSceneNow(const std::string& sceneName);

    // RequestSceneChangeで予約されたScene切り替えを安全なタイミングで反映する。
    static void ApplyPendingSceneChange();

    // RequestSceneChangeWithFadeで、暗くし終わったら切り替えるScene名。空なら暗くしていない。
    static inline std::string m_fadeOutSceneName{};

    // BeginFadeIn からの秒数。マイナスならフェードインしていない。
    static inline float m_fadeInElapsed = -1.0f;
    static constexpr float kFadeInSeconds = 0.4f;

    // PrepareSceneで読み込み終えた、まだ動かしていないScene。
    static inline std::unique_ptr<IScene> m_preparedScene{};
    static inline std::string m_preparedSceneName{};
    // trueなら、次の切り替えのタイミングでm_preparedSceneへ切り替える。
    static inline bool m_preparedChangeRequested = false;
    static void DiscardPreparedScene();
    static inline float m_fadeOutElapsed = 0.0f;
    static constexpr float kFadeOutSeconds = 0.35f;

public:
    static void Init();
    static void Dispose();

    // 即時にSceneを切り替える。主に初期Scene設定で使用する。
    // ゲーム中の切り替えは、基本的にRequestSceneChangeを使う。
    static bool SetCurrentScene(const std::string& sceneName);

    // Update中にSceneを直接破棄しないため、切り替え要求だけを保存する。
    static void RequestSceneChange(const std::string& sceneName);

    // 画面を黒くフェードアウトしてからSceneを切り替える(暗くしている間も今のSceneは動く)。
    // 暗くしている途中にもう一度呼ばれても、最初の要求のまま進める。
    static void RequestSceneChangeWithFade(const std::string& sceneName);

    // 真っ黒から明るくする(ステージセレクト・タイトルなど、ロード画面を挟まないSceneがOnInitで呼ぶ)。
    static void BeginFadeIn() { m_fadeInElapsed = 0.0f; }

    // 次のSceneを今のSceneを動かしたまま読み込む(initまで行う)。ロード画面が、読み込みが
    // 全部終わってからフェードするために使う。読み込みの間は描画が止まる。失敗したらfalse。
    static bool PrepareScene(const std::string& sceneName);
    // PrepareSceneで読み込み終えたSceneへ切り替える。
    static void RequestPreparedSceneChange();

    static void Update(uint64_t deltatime);
    static void Draw(uint64_t deltatime);

    // 所有権を渡さない参照用ポインタ。
    // 戻り値をdeleteしたり、長期間保持したりしないこと。
    static IScene* GetCurrentScene() { return m_currentScene.get(); }
    static const std::string& GetCurrentSceneName() { return m_currentSceneName; }
};
