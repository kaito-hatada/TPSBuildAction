#include "system/RemoteControlServer.h"

#if GAME_ENABLE_DEBUG_TOOLS

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>

#include <chrono>
#include <cstdlib>
#include <cstring>

#pragma comment(lib, "ws2_32.lib")

namespace
{
    // 1行の上限。これを超えたら NG too_long を返す。
    constexpr std::size_t kMaxLineLength = 4096;

    // 1フレームで続けて処理する即答コマンドの上限(無限ループ防止)。
    constexpr int kMaxCommandsPerFrame = 16;

    // 返事を待つ上限。ゲームが固まってもクライアントが詰まらないようにする。
    constexpr int kReplyTimeoutSeconds = 60;

    constexpr SOCKET kInvalidSocket = INVALID_SOCKET;

    SOCKET ToSocket(std::uintptr_t value)
    {
        return static_cast<SOCKET>(value);
    }

    std::uintptr_t FromSocket(SOCKET value)
    {
        return static_cast<std::uintptr_t>(value);
    }

    // 環境変数を読む。未設定なら空文字。
    std::string ReadEnvironment(const char* name)
    {
        char buffer[64]{};
        const DWORD length = GetEnvironmentVariableA(name, buffer, sizeof(buffer));
        if (length == 0 || length >= sizeof(buffer)) {
            return std::string();
        }
        return std::string(buffer, length);
    }

    void SendLine(SOCKET socketHandle, const std::string& text)
    {
        const std::string payload = text + "\n";
        int sent = 0;
        while (sent < static_cast<int>(payload.size())) {
            const int result = send(socketHandle, payload.data() + sent,
                static_cast<int>(payload.size()) - sent, 0);
            if (result <= 0) {
                return;
            }
            sent += result;
        }
    }
}

RemoteControlServer& RemoteControlServer::GetInstance()
{
    static RemoteControlServer instance;
    return instance;
}

bool RemoteControlServer::IsEnabled()
{
    static const bool enabled = (ReadEnvironment("TPS_ENABLE_REMOTE") == "1");
    return enabled;
}

RemoteControlServer::~RemoteControlServer()
{
    Stop();
}

bool RemoteControlServer::Start()
{
    if (!IsEnabled() || m_running.load()) {
        return m_running.load();
    }

    const std::string portText = ReadEnvironment("TPS_REMOTE_PORT");
    if (!portText.empty()) {
        const int value = std::atoi(portText.c_str());
        if (value > 0 && value < 65536) {
            m_port = static_cast<unsigned short>(value);
        }
    }

    WSADATA wsaData{};
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        return false;
    }

    const SOCKET listenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listenSocket == kInvalidSocket) {
        WSACleanup();
        return false;
    }

    // 127.0.0.1 限定で待ち受ける(INADDR_ANY は使わない。外部から接続させないため)。
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(m_port);
    inet_pton(AF_INET, "127.0.0.1", &address.sin_addr);

    if (bind(listenSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) == SOCKET_ERROR
        || listen(listenSocket, 2) == SOCKET_ERROR) {
        closesocket(listenSocket);
        WSACleanup();
        return false;
    }

    m_listenSocket.store(FromSocket(listenSocket));
    m_stopping.store(false);
    m_running.store(true);
    m_acceptThread = std::thread(&RemoteControlServer::AcceptLoop, this);
    return true;
}

void RemoteControlServer::Stop()
{
    if (!m_running.load()) {
        return;
    }

    m_stopping.store(true);

    const SOCKET clientSocket = ToSocket(m_clientSocket.load());
    if (clientSocket != kInvalidSocket) {
        shutdown(clientSocket, SD_BOTH);
        closesocket(clientSocket);
        m_clientSocket.store(FromSocket(kInvalidSocket));
    }

    const SOCKET listenSocket = ToSocket(m_listenSocket.load());
    if (listenSocket != kInvalidSocket) {
        closesocket(listenSocket);
        m_listenSocket.store(FromSocket(kInvalidSocket));
    }

    if (m_clientThread.joinable()) {
        m_clientThread.join();
    }
    if (m_acceptThread.joinable()) {
        m_acceptThread.join();
    }

    // 待っているコマンドがあれば返事を返してから終わる(クライアントを固めない)。
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        for (auto& command : m_queue) {
            command->reply.set_value("NG shutdown");
        }
        m_queue.clear();
    }
    if (m_current) {
        m_current->reply.set_value("NG shutdown");
        m_current.reset();
    }

    m_running.store(false);
    WSACleanup();
}

void RemoteControlServer::AcceptLoop()
{
    while (!m_stopping.load()) {
        const SOCKET listenSocket = ToSocket(m_listenSocket.load());
        if (listenSocket == kInvalidSocket) {
            break;
        }

        const SOCKET client = accept(listenSocket, nullptr, nullptr);
        if (client == kInvalidSocket) {
            break;
        }

        // 同時接続は1本だけ。2本目は NG busy で切る。
        if (m_clientActive.exchange(true)) {
            SendLine(client, "NG busy");
            closesocket(client);
            continue;
        }

        if (m_clientThread.joinable()) {
            m_clientThread.join();
        }
        m_clientSocket.store(FromSocket(client));
        m_clientThread = std::thread([this, client]() {
            ServeConnection(FromSocket(client));
            m_clientSocket.store(FromSocket(kInvalidSocket));
            m_clientActive.store(false);
        });
    }
}

void RemoteControlServer::ServeConnection(std::uintptr_t clientSocketValue)
{
    const SOCKET clientSocket = ToSocket(clientSocketValue);
    std::string buffer;
    char chunk[1024]{};

    while (!m_stopping.load()) {
        const int received = recv(clientSocket, chunk, sizeof(chunk), 0);
        if (received <= 0) {
            break;
        }
        buffer.append(chunk, static_cast<std::size_t>(received));

        bool closeConnection = false;
        std::size_t newlinePos = buffer.find('\n');
        while (newlinePos != std::string::npos) {
            std::string line = buffer.substr(0, newlinePos);
            buffer.erase(0, newlinePos + 1);
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }

            if (!line.empty()) {
                if (line.size() > kMaxLineLength) {
                    SendLine(clientSocket, "NG too_long");
                }
                else if (line == "QUIT") {
                    SendLine(clientSocket, "OK");
                    closeConnection = true;
                }
                else {
                    SendLine(clientSocket, PushAndWait(line));
                }
            }

            if (closeConnection) {
                break;
            }
            newlinePos = buffer.find('\n');
        }

        if (closeConnection || buffer.size() > kMaxLineLength * 2) {
            break;
        }
    }

    shutdown(clientSocket, SD_BOTH);
    closesocket(clientSocket);
}

std::string RemoteControlServer::PushAndWait(const std::string& line)
{
    if (!m_sceneReady.load()) {
        return "NG no_scene";
    }

    auto command = std::make_shared<PendingCommand>();
    command->line = line;
    std::future<std::string> reply = command->reply.get_future();

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_queue.push_back(command);
    }

    if (reply.wait_for(std::chrono::seconds(kReplyTimeoutSeconds)) != std::future_status::ready) {
        return "NG timeout";
    }
    return reply.get();
}

void RemoteControlServer::Update(const CommandHandler& handler)
{
    if (!m_running.load() || !handler) {
        return;
    }

    for (int processed = 0; processed < kMaxCommandsPerFrame; ++processed) {
        if (!m_current) {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_queue.empty()) {
                return;
            }
            m_current = m_queue.front();
            m_queue.pop_front();
        }

        const bool firstCall = !m_current->started;
        m_current->started = true;

        std::string reply;
        const Result result = handler(m_current->line, firstCall, reply);
        if (result == Result::Continue) {
            // 次のフレームで続きを進める。
            return;
        }

        m_current->reply.set_value(reply.empty() ? std::string("OK") : reply);
        m_current.reset();

        if (!firstCall) {
            // 複数フレーム掛かったコマンドを終えたら、そのフレームはここまでにする。
            return;
        }
    }
}

#endif // GAME_ENABLE_DEBUG_TOOLS
