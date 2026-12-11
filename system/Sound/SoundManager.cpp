// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "system/Sound/SoundManager.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <future>

#include <Windows.h>

#pragma endregion

namespace {

// -----------------------------
//  相対パスでの読み込みに失敗した時、実行ファイルと同じフォルダを基準に
//  もう一度探すためのフォールバック(Visual Studio起動/exe直接起動の
//  どちらでもカレントディレクトリが異なりうるため)。
// -----------------------------
std::string ResolveExeRelativePath(const std::string& relativePath)
{
    char exePath[MAX_PATH]{};
    GetModuleFileNameA(nullptr, exePath, MAX_PATH);
    const std::filesystem::path exeDir = std::filesystem::path(exePath).parent_path();
    return (exeDir / relativePath).string();
}

}

// -----------------------------
//  ライフサイクル。
// -----------------------------
#pragma region ライフサイクル

namespace
{
// 別のスレッドで作った XAudio2 と、まとめ役の声(マスタリングボイス)。Init() で受け取る。
struct AsyncAudioInit
{
    Microsoft::WRL::ComPtr<IXAudio2> xaudio2;
    IXAudio2MasteringVoice* masteringVoice = nullptr;
};
std::future<AsyncAudioInit> g_asyncAudioInit;
}

void SoundManager::BeginInitAsync()
{
    if (m_initialized || g_asyncAudioInit.valid()) {
        return;
    }
    // ゲームのスレッドの COM の準備は、今までどおりここ(呼んだスレッド)で行う。
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    m_comInitialized = SUCCEEDED(comResult) && comResult != RPC_E_CHANGED_MODE;
    g_asyncAudioInit = std::async(std::launch::async, []() {
        AsyncAudioInit result;
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);   // XAudio2 を作るスレッドにも COM が要る
        if (SUCCEEDED(XAudio2Create(result.xaudio2.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR))) {
            if (FAILED(result.xaudio2->CreateMasteringVoice(&result.masteringVoice))) {
                result.masteringVoice = nullptr;
                result.xaudio2.Reset();
            }
        }
        return result;
    });
}

void SoundManager::Init()
{
    if (m_initialized) {
        return;
    }

    // 別のスレッドで準備を始めていれば、終わるのを待って受け取る。
    if (g_asyncAudioInit.valid()) {
        AsyncAudioInit result = g_asyncAudioInit.get();
        if (!result.xaudio2 || !result.masteringVoice) {
            OutputDebugStringA("SoundManager: async XAudio2 init failed.\n");
            return;
        }
        m_xaudio2 = result.xaudio2;
        m_masteringVoice = result.masteringVoice;
        m_initialized = true;
        return;
    }

    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    // 既に他モードでCOM初期化済み(RPC_E_CHANGED_MODE)の場合は、
    // 既存の初期化状態を尊重し、ここでの追加のCoUninitializeは行わない。
    m_comInitialized = SUCCEEDED(comResult) && comResult != RPC_E_CHANGED_MODE;

    HRESULT hr = XAudio2Create(m_xaudio2.GetAddressOf(), 0, XAUDIO2_DEFAULT_PROCESSOR);
    if (FAILED(hr)) {
        OutputDebugStringA("SoundManager: XAudio2Create failed.\n");
        return;
    }

    hr = m_xaudio2->CreateMasteringVoice(&m_masteringVoice);
    if (FAILED(hr)) {
        OutputDebugStringA("SoundManager: CreateMasteringVoice failed.\n");
        m_xaudio2.Reset();
        return;
    }

    m_initialized = true;
}

void SoundManager::Update(uint64_t deltatime)
{
    (void)deltatime;

    if (!m_initialized) {
        return;
    }

    CleanupFinishedSeVoices();
}

void SoundManager::Dispose()
{
    if (m_initialized) {
        ReleaseBgmVoice();
        m_hasCurrentBgm = false;
        m_bgmPaused = false;

        for (IXAudio2SourceVoice* voice : m_activeSeVoices) {
            if (voice) {
                voice->Stop();
                voice->DestroyVoice();
            }
        }
        m_activeSeVoices.clear();

        if (m_masteringVoice) {
            m_masteringVoice->DestroyVoice();
            m_masteringVoice = nullptr;
        }

        m_xaudio2.Reset();
        m_bgmClips.clear();
        m_seClips.clear();
        m_initialized = false;
    }

    if (m_comInitialized) {
        CoUninitialize();
        m_comInitialized = false;
    }
}

#pragma endregion

// -----------------------------
//  BGM。
// -----------------------------
#pragma region BGM

void SoundManager::PlayBGM(BgmId id, bool loop)
{
    if (!m_initialized) {
        return;
    }

    if (m_hasCurrentBgm && m_currentBgmId == id && m_bgmVoice) {
        // 同じBGMを再指定された場合は、0秒から再生し直さず継続する。
        if (m_bgmPaused) {
            ResumeBGM();
        }
        return;
    }

    const SoundClip* clip = GetOrLoadBgmClip(id);
    if (!clip || !clip->loaded) {
        // Soundファイルが無くてもゲーム全体は継続させる。
        return;
    }

    ReleaseBgmVoice();

    const WAVEFORMATEX format = BuildWaveFormat(*clip);
    const HRESULT hr = m_xaudio2->CreateSourceVoice(&m_bgmVoice, &format);
    if (FAILED(hr)) {
        m_bgmVoice = nullptr;
        return;
    }

    XAUDIO2_BUFFER buffer{};
    buffer.AudioBytes = static_cast<UINT32>(clip->pcmData.size());
    buffer.pAudioData = clip->pcmData.data();
    buffer.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;

    m_bgmVoice->SubmitSourceBuffer(&buffer);
    ApplyBgmVolume();
    m_bgmVoice->Start();

    m_currentBgmId = id;
    m_hasCurrentBgm = true;
    m_bgmPaused = false;
}

void SoundManager::StopBGM()
{
    if (m_bgmVoice) {
        m_bgmVoice->Stop(0);
        m_bgmVoice->FlushSourceBuffers();
        ReleaseBgmVoice();
    }

    // 再生位置を破棄するため、次回PlayBGMは同一IDでも最初から再生させる。
    m_hasCurrentBgm = false;
    m_bgmPaused = false;
}

void SoundManager::PauseBGM()
{
    if (m_bgmVoice && !m_bgmPaused) {
        // FlushSourceBuffersを呼ばないStopは再生位置を保持するため、
        // Startで続きから再開できる(Pause専用APIはXAudio2に存在しない)。
        m_bgmVoice->Stop(0);
        m_bgmPaused = true;
    }
}

void SoundManager::ResumeBGM()
{
    if (m_bgmVoice && m_bgmPaused) {
        m_bgmVoice->Start(0);
        m_bgmPaused = false;
    }
}

void SoundManager::SetBGMVolume(float volume01)
{
    m_bgmVolume = std::clamp(volume01, 0.0f, 1.0f);
    ApplyBgmVolume();
}

const char* SoundManager::GetBgmDisplayName(BgmId id)
{
    switch (id) {
    case BgmId::Title: return "Title";
    case BgmId::Game:  return "Game";
    }
    return "Unknown";
}

#pragma endregion

// -----------------------------
//  SE。
// -----------------------------
#pragma region SE

void SoundManager::PlaySE(SeId id)
{
    if (!m_initialized) {
        return;
    }

    const SoundClip* clip = GetOrLoadSeClip(id);
    if (!clip || !clip->loaded) {
        return;
    }

    const WAVEFORMATEX format = BuildWaveFormat(*clip);
    IXAudio2SourceVoice* voice = nullptr;
    const HRESULT hr = m_xaudio2->CreateSourceVoice(&voice, &format);
    if (FAILED(hr) || !voice) {
        return;
    }

    voice->SetVolume(m_masterVolume * m_seVolume);

    XAUDIO2_BUFFER buffer{};
    buffer.AudioBytes = static_cast<UINT32>(clip->pcmData.size());
    buffer.pAudioData = clip->pcmData.data();
    buffer.LoopCount = 0;

    voice->SubmitSourceBuffer(&buffer);
    voice->Start();

    // 鳴り終わったVoiceはUpdate側で都度破棄する(同じSEを連続再生しても
    // 互いに強制停止しないよう、呼び出しごとに新しいVoiceを使う)。
    m_activeSeVoices.push_back(voice);
}

void SoundManager::SetSEVolume(float volume01)
{
    m_seVolume = std::clamp(volume01, 0.0f, 1.0f);
}

#pragma endregion

// -----------------------------
//  音量。
// -----------------------------
#pragma region 音量

void SoundManager::SetMasterVolume(float volume01)
{
    m_masterVolume = std::clamp(volume01, 0.0f, 1.0f);
    ApplyBgmVolume();
}

#pragma endregion

// -----------------------------
//  内部処理。
// -----------------------------
#pragma region 内部処理

void SoundManager::ApplyBgmVolume()
{
    if (m_bgmVoice) {
        m_bgmVoice->SetVolume(m_masterVolume * m_bgmVolume);
    }
}

void SoundManager::ReleaseBgmVoice()
{
    if (m_bgmVoice) {
        m_bgmVoice->DestroyVoice();
        m_bgmVoice = nullptr;
    }
}

void SoundManager::CleanupFinishedSeVoices()
{
    for (auto it = m_activeSeVoices.begin(); it != m_activeSeVoices.end(); ) {
        IXAudio2SourceVoice* voice = *it;
        XAUDIO2_VOICE_STATE state{};
        voice->GetState(&state);

        if (state.BuffersQueued == 0) {
            voice->Stop();
            voice->DestroyVoice();
            it = m_activeSeVoices.erase(it);
        }
        else {
            ++it;
        }
    }
}

const SoundManager::SoundClip* SoundManager::GetOrLoadBgmClip(BgmId id)
{
    const int key = static_cast<int>(id);
    auto it = m_bgmClips.find(key);
    if (it != m_bgmClips.end()) {
        return &it->second;
    }

    SoundClip clip;
    LoadWavFile(GetBgmFilePath(id), clip);
    auto inserted = m_bgmClips.emplace(key, std::move(clip));
    return &inserted.first->second;
}

const SoundManager::SoundClip* SoundManager::GetOrLoadSeClip(SeId id)
{
    const int key = static_cast<int>(id);
    auto it = m_seClips.find(key);
    if (it != m_seClips.end()) {
        return &it->second;
    }

    SoundClip clip;
    LoadWavFile(GetSeFilePath(id), clip);
    auto inserted = m_seClips.emplace(key, std::move(clip));
    return &inserted.first->second;
}

std::string SoundManager::GetBgmFilePath(BgmId id)
{
    switch (id) {
    case BgmId::Title: return "assets/sound/bgm/bgm_title.wav";   // tools/make_title_bgm.ps1 で作った明るい曲(2026-12-04)
    case BgmId::Game:  return "assets/sound/bgm/bgm_game.wav";    // tools/make_game_bgm.ps1 で作った、タイトルに合わせた少し落ち着いた明るい曲(2026-12-11)
    }
    return "";
}

std::string SoundManager::GetSeFilePath(SeId id)
{
    switch (id) {
    case SeId::UiSelect:   return "assets/sound/se/se_action_placeholder.wav";
    case SeId::Build:      return "assets/sound/se/se_action_placeholder.wav";
    case SeId::Edit:       return "assets/sound/se/se_action_placeholder.wav";
    case SeId::Destroy:    return "assets/sound/se/se_action_placeholder.wav";
    case SeId::PlayerJump: return "assets/sound/se/se_action_placeholder.wav";
    case SeId::BuildDenied:   return "assets/sound/se/se_build_denied.wav";
    case SeId::StageBoundary: return "assets/sound/se/se_stage_boundary.wav";
    case SeId::GuideAppear:   return "assets/sound/se/se_guide_appear.wav";
    case SeId::LessonStep:    return "assets/sound/se/se_lesson_step.wav";
    case SeId::StageClear:    return "assets/sound/se/se_stage_clear.wav";
    case SeId::PlayerDown:    return "assets/sound/se/se_player_down.wav";
    case SeId::GameOver:      return "assets/sound/se/se_game_over.wav";
    case SeId::SpikeWarn:     return "assets/sound/se/se_spike_warn.wav";
    case SeId::TurretFire:    return "assets/sound/se/se_turret_fire.wav";
    case SeId::TurretHit:     return "assets/sound/se/se_turret_hit.wav";
    }
    return "";
}

WAVEFORMATEX SoundManager::BuildWaveFormat(const SoundClip& clip)
{
    WAVEFORMATEX format{};
    format.wFormatTag = WAVE_FORMAT_PCM;
    format.nChannels = clip.channels;
    format.nSamplesPerSec = clip.sampleRate;
    format.wBitsPerSample = clip.bitsPerSample;
    format.nBlockAlign = clip.blockAlign;
    format.nAvgBytesPerSec = clip.avgBytesPerSec;
    format.cbSize = 0;
    return format;
}

bool SoundManager::LoadWavFile(const std::string& filePath, SoundClip& outClip)
{
    std::ifstream file(filePath, std::ios::binary);
    if (!file) {
        file.open(ResolveExeRelativePath(filePath), std::ios::binary);
    }
    if (!file) {
        OutputDebugStringA(("SoundManager: Failed to open sound file: " + filePath + "\n").c_str());
        return false;
    }

    char riffId[4]{};
    file.read(riffId, 4);
    uint32_t riffSize = 0;
    file.read(reinterpret_cast<char*>(&riffSize), 4);
    char waveId[4]{};
    file.read(waveId, 4);

    if (std::strncmp(riffId, "RIFF", 4) != 0 || std::strncmp(waveId, "WAVE", 4) != 0) {
        OutputDebugStringA(("SoundManager: Not a RIFF/WAVE file: " + filePath + "\n").c_str());
        return false;
    }

    bool hasFormat = false;
    WAVEFORMATEX format{};
    std::vector<uint8_t> data;

    while (file && file.peek() != EOF) {
        char chunkId[4]{};
        file.read(chunkId, 4);
        uint32_t chunkSize = 0;
        file.read(reinterpret_cast<char*>(&chunkSize), 4);
        if (!file) {
            break;
        }

        if (std::strncmp(chunkId, "fmt ", 4) == 0) {
            uint16_t formatTag = 0;
            uint16_t channels = 0;
            uint32_t sampleRate = 0;
            uint32_t avgBytesPerSec = 0;
            uint16_t blockAlign = 0;
            uint16_t bitsPerSample = 0;

            file.read(reinterpret_cast<char*>(&formatTag), 2);
            file.read(reinterpret_cast<char*>(&channels), 2);
            file.read(reinterpret_cast<char*>(&sampleRate), 4);
            file.read(reinterpret_cast<char*>(&avgBytesPerSec), 4);
            file.read(reinterpret_cast<char*>(&blockAlign), 2);
            file.read(reinterpret_cast<char*>(&bitsPerSample), 2);

            format.wFormatTag = formatTag;
            format.nChannels = channels;
            format.nSamplesPerSec = sampleRate;
            format.nAvgBytesPerSec = avgBytesPerSec;
            format.nBlockAlign = blockAlign;
            format.wBitsPerSample = bitsPerSample;
            hasFormat = true;

            constexpr uint32_t kBaseFmtSize = 16;
            if (chunkSize > kBaseFmtSize) {
                file.seekg(chunkSize - kBaseFmtSize, std::ios::cur);
            }
        }
        else if (std::strncmp(chunkId, "data", 4) == 0) {
            data.resize(chunkSize);
            file.read(reinterpret_cast<char*>(data.data()), chunkSize);
        }
        else {
            file.seekg(chunkSize, std::ios::cur);
        }

        // RIFFチャンクは2バイト境界にパディングされる。
        if ((chunkSize % 2) != 0) {
            file.seekg(1, std::ios::cur);
        }
    }

    if (!hasFormat || data.empty() || format.wFormatTag != WAVE_FORMAT_PCM) {
        OutputDebugStringA(("SoundManager: Unsupported or invalid WAV data: " + filePath + "\n").c_str());
        return false;
    }

    outClip.pcmData = std::move(data);
    outClip.channels = format.nChannels;
    outClip.sampleRate = format.nSamplesPerSec;
    outClip.bitsPerSample = format.wBitsPerSample;
    outClip.blockAlign = format.nBlockAlign;
    outClip.avgBytesPerSec = format.nAvgBytesPerSec;
    outClip.loaded = true;
    return true;
}

#pragma endregion
