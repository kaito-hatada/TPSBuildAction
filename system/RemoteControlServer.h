#pragma once

// -----------------------------
//  遠隔検証サーバ(TCP)。
//  ゲームを起動したまま、外から1行のコマンドを受け取り、ゲームスレッドで実行して1行返す。
//  詳細は docs/TCP検証サーバ_実装仕様書.md を参照。
//
//  安全ゲート(4重):
//    1. #if GAME_ENABLE_DEBUG_TOOLS  … Release には1行も入らない
//    2. 環境変数 TPS_ENABLE_REMOTE=1 … 立てなければ socket すら作らない
//    3. 127.0.0.1 限定で bind      … 同じPCの外からは繋がらない
//    4. 同時接続は1本だけ          … 2本目は NG busy で即切断
// -----------------------------

#include "system/BuildConfig.h"

#if GAME_ENABLE_DEBUG_TOOLS

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class RemoteControlServer
{
public:

    // コマンド1件の進み具合。Continue を返すと次のフレームでもう一度同じ行を渡す
    // (既存の DebugScript の m_debugScriptYield と同じ考え方)。
    enum class Result
    {
        Done,
        Continue,
    };

    // line: 受け取った1行 / firstCall: このコマンドで初めて呼ばれたか / reply: 返す1行。
    using CommandHandler = std::function<Result(const std::string& line, bool firstCall, std::string& reply)>;

    RemoteControlServer(const RemoteControlServer&) = delete;
    RemoteControlServer& operator=(const RemoteControlServer&) = delete;
    RemoteControlServer(RemoteControlServer&&) = delete;
    RemoteControlServer& operator=(RemoteControlServer&&) = delete;

    static RemoteControlServer& GetInstance();

    // 環境変数 TPS_ENABLE_REMOTE=1 で起動されたか。これが false なら何も始めない。
    static bool IsEnabled();

    // 待ち受けを開始する。既に動いていれば何もしない。
    bool Start();

    // 待ち受けを終了する。接続中のクライアントも切る。
    void Stop();

    bool IsRunning() const { return m_running.load(); }
    unsigned short GetPort() const { return m_port; }

    // GameScene が生きている間だけコマンドを受け付ける。false の間は NG no_scene を返す。
    void SetSceneReady(bool ready) { m_sceneReady.store(ready); }

    // ゲームスレッドから毎フレーム呼ぶ。キューからコマンドを取り出して handler に渡す。
    void Update(const CommandHandler& handler);

private:

    RemoteControlServer() = default;
    ~RemoteControlServer();

    struct PendingCommand
    {
        std::string line;
        std::promise<std::string> reply;
        bool started = false;
    };

    void AcceptLoop();
    void ServeConnection(std::uintptr_t clientSocket);
    std::string PushAndWait(const std::string& line);

    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_stopping{ false };
    std::atomic<bool> m_sceneReady{ false };
    std::atomic<bool> m_clientActive{ false };

    std::thread m_acceptThread;
    std::thread m_clientThread;

    // winsock のヘッダをこのヘッダへ持ち込まないため SOCKET を uintptr_t で持つ。
    std::atomic<std::uintptr_t> m_listenSocket{ ~static_cast<std::uintptr_t>(0) };
    std::atomic<std::uintptr_t> m_clientSocket{ ~static_cast<std::uintptr_t>(0) };

    unsigned short m_port = 50501;

    std::mutex m_mutex;
    std::deque<std::shared_ptr<PendingCommand>> m_queue;
    std::shared_ptr<PendingCommand> m_current;
};

#endif // GAME_ENABLE_DEBUG_TOOLS
