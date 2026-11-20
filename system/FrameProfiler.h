// -----------------------------
//  1フレームの時間を部分ごとに測る(2026-11-19 依頼者確定。docs/第3回審査会/FPSの計測.md)。
//  ・CPU: 入力・更新(カメラ・根元判定・建築・ゲームの状態・GameObject)・描画(影・空・UI・物・透ける物)・ImGui・画面待ち・65FPS の待ち。
//  ・GPU: 影・空・物・透ける物・エディタ・ImGui(D3D11 のタイムスタンプ。数フレーム遅れて読む)。
//  ・GameObject は名前(末尾の番号を除く)ごとに、更新と描画の時間をまとめる。
//  ・F6 で表示、20ms を超えたフレームは debug_output/frame_spikes.txt に内訳を残す(表示中・台本で測っている間だけ)。
//  ・台本の PERF_BEGIN / PERF_END で、その間の平均・最悪・内訳を debug_output/perf_<名前>.txt に書く。
//  Debug / Develop だけ(GAME_ENABLE_DEBUG_UI)。Release では何もしない。
// -----------------------------
#pragma once

#include "system/BuildConfig.h"

#include <cstdint>
#include <string>

namespace FrameProfiler {

// CPU で測る部分。親(Update / Draw)は子を含んだ時間。
enum class Cpu : int {
    Input,
    Update,
    UpdateCamera,
    UpdateRoot,
    UpdateBuild,
    UpdateGameState,
    UpdateObjects,
    Draw,
    DrawShadow,
    DrawSky,
    DrawGameUi,
    DrawEditor,
    DrawObjects,
    DrawAfterObjects,
    ImGuiRender,
    Present,
    Wait,
    Count
};

// GPU で測る部分。
enum class Gpu : int {
    Shadow,
    Sky,
    Objects,
    AfterObjects,
    Editor,
    ImGuiRender,
    Count
};

#if GAME_ENABLE_DEBUG_UI

// フレームの始まり(gameloop の先頭)。前のフレームを締めて記録する。
void BeginFrame();
// GPU のフレーム(描画の前後。Renderer::Begin の前と Present の前)。
void BeginGpuFrame();
void EndGpuFrame();

void BeginCpu(Cpu section);
void EndCpu(Cpu section);
void BeginGpu(Gpu section);
void EndGpu(Gpu section);

// GameObject ごとの時間を測るか(表示中・台本で測っている間だけ)。
bool IsObjectTimingEnabled();
void AddObjectTime(const std::string& name, bool draw, double microseconds);

// F6 の表示。
void ToggleOverlay();
bool IsOverlayVisible();
void SetOverlayVisible(bool visible);
void DrawOverlay();
// エディタの Debug Information に出す1行(直近2秒の平均 FPS・最悪 ms・60FPS を割ったフレーム数)。
std::string GetSummaryLine();

// 台本で測る区間。EndSession は書いたファイルの要約を返す。
void BeginSession(const std::string& name);
bool EndSession(std::string& summary);
bool IsSessionActive();

struct CpuScope {
    explicit CpuScope(Cpu section) : m_section(section) { BeginCpu(section); }
    ~CpuScope() { EndCpu(m_section); }
    Cpu m_section;
};
struct GpuScope {
    explicit GpuScope(Gpu section) : m_section(section) { BeginGpu(section); }
    ~GpuScope() { EndGpu(m_section); }
    Gpu m_section;
};

#else

inline void BeginFrame() {}
inline void BeginGpuFrame() {}
inline void EndGpuFrame() {}
inline void BeginCpu(Cpu) {}
inline void EndCpu(Cpu) {}
inline void BeginGpu(Gpu) {}
inline void EndGpu(Gpu) {}
inline bool IsObjectTimingEnabled() { return false; }
inline void AddObjectTime(const std::string&, bool, double) {}
inline void ToggleOverlay() {}
inline bool IsOverlayVisible() { return false; }
inline void SetOverlayVisible(bool) {}
inline void DrawOverlay() {}
inline std::string GetSummaryLine() { return std::string(); }
inline void BeginSession(const std::string&) {}
inline bool EndSession(std::string&) { return false; }
inline bool IsSessionActive() { return false; }
struct CpuScope { explicit CpuScope(Cpu) {} };
struct GpuScope { explicit GpuScope(Gpu) {} };

#endif

}  // namespace FrameProfiler
