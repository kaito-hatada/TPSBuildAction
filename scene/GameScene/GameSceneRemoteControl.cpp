// -----------------------------
//  GameScene のうち、遠隔検証サーバ(TCP)から来たコマンドを実行する処理をまとめたファイル。
//  仕様: docs/TCP検証サーバ_実装仕様書.md
//
//  ここは「既存の処理を呼ぶ薄い橋渡し」に留める。検証用に別実装を作らない(CLAUDE.md §4)。
// -----------------------------
#pragma region インクルード

#include "GameScene.h"
#include "system/DebugOutputPath.h"

// GameScene が持つ unique_ptr の破棄に完全な型が要るため、Release でも読み込む。
#include "scene/StageEditor/StageEditorController.h"

#if GAME_ENABLE_DEBUG_TOOLS

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Core/GameObject.h"
#include "system/CDirectInput.h"
#include "system/Camera/TPSCamera.h"

#if GAME_ENABLE_IMGUI
#include "system/imgui/imgui.h"
#endif

#pragma endregion

namespace
{
    using Result = RemoteControlServer::Result;

    const std::string kRemoteLogDirectory = DebugOutput::Dir();
    const std::string kRemoteAnimLogPath = DebugOutput::Path("anim_log.txt");

    // 小数を短く整える(返事は1行なので桁を増やさない)。
    std::string FormatFloat(float value)
    {
        char buffer[32]{};
        std::snprintf(buffer, sizeof(buffer), "%.2f", value);
        return std::string(buffer);
    }

    std::string FormatVector(const Vector3& value)
    {
        return FormatFloat(value.x) + "," + FormatFloat(value.y) + "," + FormatFloat(value.z);
    }

    float RadiansToDegreesLocal(float radians)
    {
        return radians * 57.2957795f;
    }

    std::string ToUpperCopy(const std::string& text)
    {
        std::string result = text;
        std::transform(result.begin(), result.end(), result.begin(),
            [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        return result;
    }

    // キー名を DirectInput のキーコードへ変換する。未知の名前は -1。
    int RemoteKeyNameToCode(const std::string& rawName)
    {
        const std::string name = ToUpperCopy(rawName);
        if (name.size() == 1) {
            const char c = name[0];
            if (c >= 'A' && c <= 'Z') {
                static const int kLetters[26] = {
                    DIK_A, DIK_B, DIK_C, DIK_D, DIK_E, DIK_F, DIK_G, DIK_H, DIK_I,
                    DIK_J, DIK_K, DIK_L, DIK_M, DIK_N, DIK_O, DIK_P, DIK_Q, DIK_R,
                    DIK_S, DIK_T, DIK_U, DIK_V, DIK_W, DIK_X, DIK_Y, DIK_Z,
                };
                return kLetters[c - 'A'];
            }
            if (c >= '0' && c <= '9') {
                static const int kDigits[10] = {
                    DIK_0, DIK_1, DIK_2, DIK_3, DIK_4, DIK_5, DIK_6, DIK_7, DIK_8, DIK_9,
                };
                return kDigits[c - '0'];
            }
            return -1;
        }

        if (name == "SPACE")   { return DIK_SPACE; }
        if (name == "SHIFT")   { return DIK_LSHIFT; }
        if (name == "CTRL")    { return DIK_LCONTROL; }
        if (name == "ALT")     { return DIK_LMENU; }
        if (name == "TAB")     { return DIK_TAB; }
        if (name == "ENTER")   { return DIK_RETURN; }
        if (name == "ESC")     { return DIK_ESCAPE; }
        if (name == "UP")      { return DIK_UP; }
        if (name == "DOWN")    { return DIK_DOWN; }
        if (name == "LEFT")    { return DIK_LEFT; }
        if (name == "RIGHT")   { return DIK_RIGHT; }
        if (name == "F1")      { return DIK_F1; }
        if (name == "F2")      { return DIK_F2; }
        if (name == "F3")      { return DIK_F3; }
        if (name == "F13")     { return DIK_F13; }
        return -1;
    }

    // 行の先頭の空白を取り除く。
    std::string TrimFront(const std::string& text)
    {
        const std::size_t head = text.find_first_not_of(" \t");
        return (head == std::string::npos) ? std::string() : text.substr(head);
    }
}

// -----------------------------
//  遠隔コマンドを1フレーム分進める。
// -----------------------------
void GameScene::UpdateRemoteCommands(uint64_t deltatime)
{
    RemoteControlServer& server = RemoteControlServer::GetInstance();
    if (!server.IsRunning()) {
        return;
    }

    m_remoteDeltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
    UpdateRemoteAnimationLog();

    server.Update([this](const std::string& line, bool firstCall, std::string& reply) {
        return HandleRemoteCommand(line, firstCall, reply);
        });
}

// -----------------------------
//  コマンド1行を振り分ける。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteCommand(const std::string& line, bool firstCall, std::string& reply)
{
    std::istringstream stream(line);
    std::string command;
    stream >> command;
    command = ToUpperCopy(command);

    if (command.empty()) {
        reply = "OK";
        return Result::Done;
    }

    if (command == "PING") {
        reply = "OK";
        return Result::Done;
    }

    if (command == "GET") {
        HandleRemoteGet(stream, reply);
        return Result::Done;
    }

    if (command == "EXEC") {
        std::string rest;
        std::getline(stream, rest);
        return HandleRemoteExec(TrimFront(rest), firstCall, reply);
    }

    if (command == "KEY") {
        return HandleRemoteKey(stream, firstCall, reply);
    }

    if (command == "KEYDOWN" || command == "KEYUP") {
        std::string name;
        if (!(stream >> name)) {
            reply = "NG bad_args";
            return Result::Done;
        }
        const int code = RemoteKeyNameToCode(name);
        if (code < 0) {
            reply = "NG unknown_key";
            return Result::Done;
        }
        CDirectInput::GetInstance().SetRemoteKey(code, command == "KEYDOWN");
        reply = "OK";
        return Result::Done;
    }

    if (command == "MOUSE") {
        int deltaX = 0;
        int deltaY = 0;
        if (!(stream >> deltaX >> deltaY)) {
            reply = "NG bad_args";
            return Result::Done;
        }
        CDirectInput::GetInstance().AddRemoteMouseMove(deltaX, deltaY);
        reply = "OK";
        return Result::Done;
    }

    if (command == "CLICK") {
        return HandleRemoteClick(stream, firstCall, reply);
    }

    if (command == "SHOT") {
        return HandleRemoteShot(stream, firstCall, reply);
    }

    if (command == "ANIM") {
        return HandleRemoteAnim(stream, reply);
    }

    if (command == "LOG") {
        std::string target;
        std::string mode;
        stream >> target >> mode;
        if (ToUpperCopy(target) != "ANIM") {
            reply = "NG unknown_command";
            return Result::Done;
        }
        const bool enable = (ToUpperCopy(mode) == "ON");
        m_remoteAnimLogEnabled = enable;
        m_remoteAnimLogSeconds = 0.0f;
        if (enable) {
            std::error_code ec;
            std::filesystem::create_directories(kRemoteLogDirectory, ec);
            std::ofstream file(kRemoteAnimLogPath, std::ios::trunc);
            if (file) {
                file << "time,state,blend,elapsed,x,y,z,legmatch,overlay,ow\n";
            }
        }
        reply = enable ? std::string("OK ") + kRemoteAnimLogPath : std::string("OK");
        return Result::Done;
    }

    reply = "NG unknown_command";
    return Result::Done;
}

// -----------------------------
//  EXEC: 既存の DebugScript の1行をそのまま実行する。
//  失敗の合図は既存の仕組み(ASSERT 失敗で m_debugScriptActive が false になる)を使う。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteExec(const std::string& rest, bool firstCall, std::string& reply)
{
    (void)firstCall;

    if (rest.empty()) {
        reply = "NG empty";
        return Result::Done;
    }

    // DebugScript.txt の実行中は混ぜない。
    if (m_debugScriptActive) {
        reply = "NG script_busy";
        m_remoteExecPhase = 0;
        return Result::Done;
    }

    if (m_remoteExecPhase == 0) {
        m_debugScriptStatus.clear();
        m_debugScriptYield = false;
        m_debugScriptActive = true;
        ExecuteDebugScriptLine(rest);

        const bool failed = !m_debugScriptActive;
        m_debugScriptActive = false;

        if (failed) {
            reply = "NG " + (m_debugScriptStatus.empty() ? std::string("failed") : m_debugScriptStatus);
            return Result::Done;
        }
        if (m_debugScriptYield) {
            // 条件待ち。次のフレームで同じ行をもう一度実行する。
            m_debugScriptYield = false;
            return Result::Continue;
        }
        if (m_debugScriptWaitRemainingMicroseconds > 0 || !m_pendingScreenshotName.empty()) {
            m_remoteExecPhase = 1;
            return Result::Continue;
        }
        reply = m_debugScriptStatus.empty() ? std::string("OK") : ("OK " + m_debugScriptStatus);
        return Result::Done;
    }

    // WAIT / SCREENSHOT の完了待ち。
    if (m_debugScriptWaitRemainingMicroseconds > 0) {
        const uint64_t elapsed = static_cast<uint64_t>(m_remoteDeltaSeconds * 1000000.0f);
        m_debugScriptWaitRemainingMicroseconds =
            (elapsed < m_debugScriptWaitRemainingMicroseconds)
            ? (m_debugScriptWaitRemainingMicroseconds - elapsed)
            : 0;
        return Result::Continue;
    }
    if (!m_pendingScreenshotName.empty()) {
        return Result::Continue;
    }

    m_remoteExecPhase = 0;
    reply = m_debugScriptStatus.empty() ? std::string("OK") : ("OK " + m_debugScriptStatus);
    return Result::Done;
}

// -----------------------------
//  KEY: 指定秒だけキーを押しっぱなしにして離す。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteKey(std::istringstream& args, bool firstCall, std::string& reply)
{
    if (firstCall) {
        std::string name;
        float seconds = 0.0f;
        if (!(args >> name >> seconds)) {
            reply = "NG bad_args";
            return Result::Done;
        }
        const int code = RemoteKeyNameToCode(name);
        if (code < 0) {
            reply = "NG unknown_key";
            return Result::Done;
        }
        m_remoteKeyCode = code;
        m_remoteKeyRemainingSeconds = std::clamp(seconds, 0.0f, 30.0f);
        CDirectInput::GetInstance().SetRemoteKey(code, true);
        return Result::Continue;
    }

    m_remoteKeyRemainingSeconds -= m_remoteDeltaSeconds;
    if (m_remoteKeyRemainingSeconds > 0.0f) {
        return Result::Continue;
    }

    if (m_remoteKeyCode >= 0) {
        CDirectInput::GetInstance().SetRemoteKey(m_remoteKeyCode, false);
        m_remoteKeyCode = -1;
    }
    reply = "OK";
    return Result::Done;
}

// -----------------------------
//  CLICK: 1フレームだけボタンを押した状態にする(トリガー判定を通すため)。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteClick(std::istringstream& args, bool firstCall, std::string& reply)
{
    if (firstCall) {
        std::string name;
        args >> name;
        name = ToUpperCopy(name);
        int button = -1;
        if (name == "L" || name.empty()) { button = 0; }
        else if (name == "R")            { button = 1; }
        else if (name == "M" || name == "C") { button = 2; }
        if (button < 0) {
            reply = "NG bad_args";
            return Result::Done;
        }
        m_remoteClickButton = button;
        CDirectInput::GetInstance().SetRemoteMouseButton(button, true);
        return Result::Continue;
    }

    if (m_remoteClickButton >= 0) {
        CDirectInput::GetInstance().SetRemoteMouseButton(m_remoteClickButton, false);
        m_remoteClickButton = -1;
    }
    reply = "OK";
    return Result::Done;
}

// -----------------------------
//  SHOT: 1枚撮る / SHOT SEQ 間隔 枚数 [名前]: コマ送りで連番撮影する。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteShot(std::istringstream& args, bool firstCall, std::string& reply)
{
    if (firstCall) {
        std::string first;
        if (!(args >> first)) {
            reply = "NG bad_args";
            return Result::Done;
        }

        if (ToUpperCopy(first) == "SEQ") {
            float interval = 0.05f;
            int count = 0;
            if (!(args >> interval >> count)) {
                reply = "NG bad_args";
                return Result::Done;
            }
            std::string name;
            if (!(args >> name)) {
                name = "seq";
            }
            m_remoteSeqIntervalSeconds = std::clamp(interval, 0.0f, 5.0f);
            m_remoteSeqRemaining = std::clamp(count, 1, 60);
            m_remoteSeqIndex = 0;
            m_remoteSeqTimerSeconds = 0.0f;
            m_remoteSeqName = name;
            return Result::Continue;
        }

        m_remoteSeqRemaining = 0;
        m_pendingScreenshotName = first;
        m_remoteSeqName = first;
        return Result::Continue;
    }

    // 連番撮影。
    if (m_remoteSeqRemaining > 0) {
        if (!m_pendingScreenshotName.empty()) {
            return Result::Continue;
        }
        if (m_remoteSeqTimerSeconds > 0.0f) {
            m_remoteSeqTimerSeconds -= m_remoteDeltaSeconds;
            return Result::Continue;
        }

        char suffix[8]{};
        std::snprintf(suffix, sizeof(suffix), "_%02d", m_remoteSeqIndex + 1);
        m_pendingScreenshotName = m_remoteSeqName + suffix;
        ++m_remoteSeqIndex;
        --m_remoteSeqRemaining;
        m_remoteSeqTimerSeconds = m_remoteSeqIntervalSeconds;
        if (m_remoteSeqRemaining > 0) {
            return Result::Continue;
        }
        return Result::Continue;
    }

    if (!m_pendingScreenshotName.empty()) {
        return Result::Continue;
    }

    if (m_remoteSeqIndex > 0) {
        reply = "OK " + std::string(kRemoteLogDirectory) + "/" + m_remoteSeqName + "_01.png x"
            + std::to_string(m_remoteSeqIndex);
        m_remoteSeqIndex = 0;
        return Result::Done;
    }

    reply = m_debugScriptStatus.empty() ? std::string("OK") : ("OK " + m_debugScriptStatus);
    return Result::Done;
}

// -----------------------------
//  ANIM: アニメーションの状態を強制的に切り替える。
// -----------------------------
RemoteControlServer::Result GameScene::HandleRemoteAnim(std::istringstream& args, std::string& reply)
{
    if (!m_playerAnimationComponent) {
        reply = "NG no_player";
        return Result::Done;
    }

    std::string name;
    if (!(args >> name)) {
        reply = "NG bad_args";
        return Result::Done;
    }

    const std::string wanted = ToUpperCopy(name);
    for (int index = 0; index < static_cast<int>(PlayerAnimationState::Count); ++index) {
        const PlayerAnimationState state = static_cast<PlayerAnimationState>(index);
        if (ToUpperCopy(PlayerAnimationStateToString(state)) == wanted) {
            m_playerAnimationComponent->ChangeState(state);
            reply = std::string("OK ") + PlayerAnimationStateToString(state);
            return Result::Done;
        }
    }

    reply = "NG unknown_state";
    return Result::Done;
}

// -----------------------------
//  GET: 内部の状態を1行で返す。
// -----------------------------
bool GameScene::HandleRemoteGet(std::istringstream& args, std::string& reply)
{
    std::string what;
    args >> what;
    what = ToUpperCopy(what);

    if (what == "POS") {
        if (!m_playerObject) {
            reply = "NG no_player";
            return false;
        }
        reply = "OK " + FormatVector(m_playerObject->GetTransform().GetPosition());
        return true;
    }

    if (what == "GRID") {
        if (!m_playerObject) {
            reply = "NG no_player";
            return false;
        }
        const BuildingGridCoord coord =
            WorldPositionToGridCoord(m_playerObject->GetTransform().GetPosition(), 0, 0);
        reply = "OK " + std::to_string(coord.x) + "," + std::to_string(coord.y) + ","
            + std::to_string(coord.z);
        return true;
    }

    if (what == "INBOUNDS") {
        // 今の位置がステージの範囲(見えない壁の内側)か。範囲が効いていない時は enabled=0。
        if (!m_playerObject) {
            reply = "NG no_player";
            return false;
        }
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        const bool enabled = IsStageBoundsEnabled() && !m_stageBounds.IsEmpty();
        reply = std::string("OK ") + (m_stageBounds.ContainsPoint(p.x, p.z) ? "1" : "0")
            + " enabled=" + (enabled ? "1" : "0") + " cells=" + std::to_string(m_stageBounds.GetCellCount());
        return true;
    }

    if (what == "FPS") {
#if GAME_ENABLE_IMGUI
        reply = "OK " + FormatFloat(ImGui::GetIO().Framerate);
#else
        reply = "OK 0.00";
#endif
        return true;
    }

    if (what == "STATE") {
        const char* stateName = "Playing";
        switch (m_gameState) {
        case GameState::Clear:    stateName = "Clear";    break;
        case GameState::GameOver: stateName = "GameOver"; break;
        default:                  stateName = "Playing";  break;
        }
        const char* pieceName = "EditableWall";
        switch (m_buildPieceMode) {
        case BuildPieceMode::EditableFloor: pieceName = "EditableFloor"; break;
        case BuildPieceMode::PlainWall:     pieceName = "PlainWall";     break;
        case BuildPieceMode::PlainFloor:    pieceName = "PlainFloor";    break;
        case BuildPieceMode::PlainStairs:   pieceName = "PlainStairs";   break;
        default:                            pieceName = "EditableWall";  break;
        }
        reply = std::string("OK ") + stateName + " life=" + std::to_string(m_livesRemaining)
            + " build=" + pieceName;
        return true;
    }

    if (what == "DIFFICULTY") {
        // ゲームモード(難易度)と、その時に出すヒント。
        reply = std::string("OK ") + GetDifficultySaveName(GameSettings::GetInstance().GetDifficulty())
            + " arrow=" + (IsHintEnabled(HintKind::GuideArrow) ? "1" : "0")
            + " guide=" + (IsHintEnabled(HintKind::ControlGuide) ? "1" : "0")
            + " text=" + (IsHintEnabled(HintKind::StageText) ? "1" : "0")
            + " camera=" + (IsHintEnabled(HintKind::CameraCue) ? "1" : "0");
        return true;
    }

    if (what == "PROGRESS") {
        // ステージ進捗バー: 表示中の値と、寄せる前の目標値。
        reply = "OK " + FormatFloat(m_stageProgress01) + " target=" + FormatFloat(ComputeStageProgressTarget());
        return true;
    }

    if (what == "CAM") {
        if (!m_tpsCamera) {
            reply = "NG no_camera";
            return false;
        }
        reply = "OK " + FormatFloat(RadiansToDegreesLocal(m_tpsCamera->GetYaw())) + ","
            + FormatFloat(RadiansToDegreesLocal(m_tpsCamera->GetPitch())) + ","
            + FormatFloat(m_tpsCamera->GetDistance());
        return true;
    }

    if (what == "ANIM") {
        if (!m_playerAnimationComponent) {
            reply = "NG no_player";
            return false;
        }
        reply = std::string("OK ") + m_playerAnimationComponent->GetCurrentStateName()
            + " blend=" + FormatFloat(m_playerAnimationComponent->GetBlendRate())
            + " t=" + FormatFloat(m_playerAnimationComponent->GetStateElapsedSeconds())
            + " ready=" + (m_playerAnimationComponent->IsAnimationReady() ? "1" : "0")
            + " overlay=" + (m_playerAnimationComponent->IsOverlayPlaying()
                ? m_playerAnimationComponent->GetOverlayClipName() : std::string("none"))
            + " ow=" + FormatFloat(m_playerAnimationComponent->GetOverlayWeight())
            + " ot=" + FormatFloat(m_playerAnimationComponent->GetOverlayTime())
            + " custom=" + std::to_string(m_playerAnimationComponent->GetCustomClipCount())
            + " air=" + FormatFloat(m_playerAnimationComponent->GetAirPhase())
            + " aw=" + FormatFloat(m_playerAnimationComponent->GetAirWeight())
            + " strafe=" + FormatFloat(m_playerAnimationComponent->GetStrafeYawDegrees());
        return true;
    }

    if (what == "CLIPS") {
        if (!m_playerAnimationComponent) {
            reply = "NG no_player";
            return false;
        }
        std::string text = "OK " + std::to_string(m_playerAnimationComponent->GetLoadedClipCount())
            + "/" + std::to_string(static_cast<int>(PlayerAnimationState::Count));
        for (int index = 0; index < static_cast<int>(PlayerAnimationState::Count); ++index) {
            const PlayerAnimationState state = static_cast<PlayerAnimationState>(index);
            text += std::string(" ") + PlayerAnimationStateToString(state) + "="
                + (m_playerAnimationComponent->HasClip(state) ? "1" : "0");
        }
        reply = text;
        return true;
    }

    reply = "NG unknown_command";
    return false;
}

// -----------------------------
//  LOG ANIM: 毎フレームのアニメーション状態を記録する。
// -----------------------------
void GameScene::UpdateRemoteAnimationLog()
{
    if (!m_remoteAnimLogEnabled || !m_playerAnimationComponent) {
        return;
    }

    m_remoteAnimLogSeconds += m_remoteDeltaSeconds;

    const Vector3 position = m_playerObject
        ? m_playerObject->GetTransform().GetPosition() : Vector3{};

    std::ofstream file(kRemoteAnimLogPath, std::ios::app);
    if (!file) {
        return;
    }
    file << FormatFloat(m_remoteAnimLogSeconds) << ','
        << m_playerAnimationComponent->GetCurrentStateName() << ','
        << FormatFloat(m_playerAnimationComponent->GetBlendRate()) << ','
        << FormatFloat(m_playerAnimationComponent->GetStateElapsedSeconds()) << ','
        << FormatFloat(position.x) << ',' << FormatFloat(position.y) << ','
        << FormatFloat(position.z) << ','
        << FormatFloat(m_playerAnimationComponent->GetLegBlendMatch()) << ','
        << (m_playerAnimationComponent->IsOverlayPlaying()
            ? m_playerAnimationComponent->GetOverlayClipName() : std::string("none")) << ','
        << FormatFloat(m_playerAnimationComponent->GetOverlayWeight()) << '\n';
}

#endif // GAME_ENABLE_DEBUG_TOOLS
