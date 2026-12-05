#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <wrl/client.h>
#include <xaudio2.h>

#include "system/Sound/SoundTypes.h"
#include "system/noncopyable.h"

#pragma endregion

using Microsoft::WRL::ComPtr;

// -----------------------------
//  ゲーム全体で共有するSound管理。
//  SceneManagerと同じApplication直下のライフサイクルで初期化/終了処理を行い、
//  Sceneが破棄・再生成されてもBGMが途切れないようにする(Scene側はSoundの
//  内部実装を知らず、PlayBGM/PlaySEを呼ぶだけでよい)。
// -----------------------------
class SoundManager : NonCopyable
{
public:

// -----------------------------
//  ライフサイクル。
// -----------------------------
#pragma region ライフサイクル

    static void Init();
    // XAudio2 の準備(約 0.3 秒)を別のスレッドで始める(2026-12-05 依頼者「起動を早く」)。
    // 起動の最初に呼び、Init() で終わるのを待って受け取る。呼ばなければ Init() が今までどおりその場で準備する。
    static void BeginInitAsync();
    static void Update(uint64_t deltatime);
    static void Dispose();
    static bool IsInitialized() { return m_initialized; }

#pragma endregion

// -----------------------------
//  BGM。
// -----------------------------
#pragma region BGM

    // 指定IDが現在再生中のBGMと同じ場合は再生を継続し、0秒から再生し直さない
    // (Scene遷移をまたいでも同じBGMなら途切れない)。一時停止中なら再開する。
    static void PlayBGM(BgmId id, bool loop = true);
    static void StopBGM();
    static void PauseBGM();
    static void ResumeBGM();

    static void SetBGMVolume(float volume01);
    static float GetBGMVolume() { return m_bgmVolume; }
    static bool IsBgmPlaying() { return m_bgmVoice != nullptr && !m_bgmPaused; }
    static bool IsBgmPaused() { return m_bgmPaused; }
    static bool HasCurrentBgm() { return m_hasCurrentBgm; }
    static BgmId GetCurrentBgmId() { return m_currentBgmId; }
    static const char* GetBgmDisplayName(BgmId id);

#pragma endregion

// -----------------------------
//  SE。
// -----------------------------
#pragma region SE

    // 呼び出すたびに新しい再生インスタンスを使うため、同じSEを短時間に
    // 複数回鳴らしても互いに強制停止しない(BGMも止めない)。
    static void PlaySE(SeId id);

    static void SetSEVolume(float volume01);
    static float GetSEVolume() { return m_seVolume; }

#pragma endregion

// -----------------------------
//  音量。
// -----------------------------
#pragma region 音量

    static void SetMasterVolume(float volume01);
    static float GetMasterVolume() { return m_masterVolume; }

#pragma endregion

private:

    // -----------------------------
    //  読み込み済みのSoundデータ(PCM)を保持する。
    // -----------------------------
    struct SoundClip
    {
        std::vector<uint8_t> pcmData;
        uint16_t channels = 0;
        uint32_t sampleRate = 0;
        uint16_t bitsPerSample = 0;
        uint16_t blockAlign = 0;
        uint32_t avgBytesPerSec = 0;
        bool loaded = false;
    };

    static bool LoadWavFile(const std::string& filePath, SoundClip& outClip);
    static WAVEFORMATEX BuildWaveFormat(const SoundClip& clip);
    static void ApplyBgmVolume();
    static void ReleaseBgmVoice();
    static void CleanupFinishedSeVoices();
    static const SoundClip* GetOrLoadBgmClip(BgmId id);
    static const SoundClip* GetOrLoadSeClip(SeId id);
    static std::string GetBgmFilePath(BgmId id);
    static std::string GetSeFilePath(SeId id);

    static inline bool m_initialized = false;
    static inline bool m_comInitialized = false;

    static inline ComPtr<IXAudio2> m_xaudio2{};
    static inline IXAudio2MasteringVoice* m_masteringVoice = nullptr;

    // BGMは常に1つだけ再生する(同時に複数BGMを鳴らす仕様は今回不要)。
    static inline IXAudio2SourceVoice* m_bgmVoice = nullptr;
    static inline BgmId m_currentBgmId = BgmId::Title;
    static inline bool m_hasCurrentBgm = false;
    static inline bool m_bgmPaused = false;

    // SEは同時再生に対応するため、再生中のVoiceを配列で管理し、
    // 鳴り終わったものをUpdateで都度破棄する。
    static inline std::vector<IXAudio2SourceVoice*> m_activeSeVoices{};

    static inline std::unordered_map<int, SoundClip> m_bgmClips{};
    static inline std::unordered_map<int, SoundClip> m_seClips{};

    static inline float m_masterVolume = 1.0f;
    static inline float m_bgmVolume = 0.7f;
    static inline float m_seVolume = 0.9f;
};
