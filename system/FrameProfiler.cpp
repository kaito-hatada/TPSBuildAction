// -----------------------------
//  1フレームの時間を部分ごとに測る(FrameProfiler.h の説明を参照)。
// -----------------------------
#include "system/FrameProfiler.h"

#if GAME_ENABLE_DEBUG_UI

#include "system/renderer.h"
#include "system/DebugOutputPath.h"
#include "system/FramePacing.h"
#include "system/imgui/imgui.h"
#include "system/imgui/imgui_internal.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <vector>
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

namespace FrameProfiler {
namespace {

using Clock = std::chrono::steady_clock;
constexpr int kCpuCount = static_cast<int>(Cpu::Count);
constexpr int kGpuCount = static_cast<int>(Gpu::Count);
constexpr double kWindowSeconds = 2.0;      // 表示の「直近」の長さ
constexpr double kTargetMs = 1000.0 / 60.0; // 60FPS の1フレーム
constexpr double kSpikeMs = 20.0;           // これを超えたフレームを記録する(50FPS を割ったフレーム)
constexpr int kGpuRing = 5;                 // GPU の結果は数フレーム遅れて読む
constexpr int kGpuPairs = 4;                // 1フレームに同じ部分を描く回数の上限(エディタは2回描く)

const char* JP(const char8_t* text) { return reinterpret_cast<const char*>(text); }

const char* CpuName(int i)
{
    static const char8_t* const kNames[kCpuCount] = {
        u8"入力", u8"更新", u8"  カメラ", u8"  根元判定", u8"  建築(プレビュー・判定)", u8"  ゲームの状態(ギミック)",
        u8"  GameObject", u8"描画", u8"  影", u8"  空", u8"  ゲームの UI", u8"  エディタ", u8"  物", u8"  透ける物",
        u8"ImGui を描く", u8"画面待ち(Present)", u8"待ち(画面の待ち合わせ・65FPS)" };
    return JP(kNames[i]);
}
const char* CpuKey(int i)
{
    static const char* const kKeys[kCpuCount] = {
        "Input", "Update", "Update.Camera", "Update.Root", "Update.Build", "Update.GameState", "Update.Objects",
        "Draw", "Draw.Shadow", "Draw.Sky", "Draw.GameUi", "Draw.Editor", "Draw.Objects", "Draw.AfterObjects",
        "ImGuiRender", "Present", "Wait" };
    return kKeys[i];
}
const char* GpuName(int i)
{
    static const char8_t* const kNames[kGpuCount] = { u8"影", u8"空", u8"物", u8"透ける物", u8"エディタ", u8"ImGui" };
    return JP(kNames[i]);
}
const char* GpuKey(int i)
{
    static const char* const kKeys[kGpuCount] = { "Shadow", "Sky", "Objects", "AfterObjects", "Editor", "ImGui" };
    return kKeys[i];
}

struct FrameRecord {
    std::uint64_t id = 0;
    double time = 0.0;      // 起動からの秒
    double frameMs = 0.0;   // 前のフレームの始まりからこのフレームの始まりまで
    std::array<double, kCpuCount> cpuUs{};
    std::array<double, kGpuCount> gpuUs{};
    bool gpuValid = false;
};

struct GpuFrame {
    Microsoft::WRL::ComPtr<ID3D11Query> disjoint;
    std::array<std::array<Microsoft::WRL::ComPtr<ID3D11Query>, kGpuPairs>, kGpuCount> begin;
    std::array<std::array<Microsoft::WRL::ComPtr<ID3D11Query>, kGpuPairs>, kGpuCount> end;
    std::array<int, kGpuCount> used{};
    std::uint64_t frameId = 0;
    bool pending = false;
};

struct ObjectTimes {
    double update = 0.0;
    double draw = 0.0;
};

struct State {
    Clock::time_point origin = Clock::now();
    Clock::time_point frameStart;
    bool hasFrame = false;
    std::uint64_t frameId = 0;
    std::array<Clock::time_point, kCpuCount> cpuBegin{};
    std::array<double, kCpuCount> cpuUs{};
    std::map<std::string, ObjectTimes> objects;          // このフレーム
    std::deque<FrameRecord> history;                     // 直近 kWindowSeconds
    std::map<std::string, ObjectTimes> objectWindowSum;  // 直近の区切り(2秒)の合計
    std::map<std::string, ObjectTimes> objectShownAvg;   // 表示する平均(2秒ごとに入れ替える)
    int objectWindowFrames = 0;
    double objectWindowStart = 0.0;
    bool overlay = false;
    int spikeCount = 0;
    // 台本で測る区間
    bool sessionActive = false;
    std::string sessionName;
    std::vector<FrameRecord> sessionFrames;
    std::map<std::string, ObjectTimes> sessionObjects;
    // GPU
    std::array<GpuFrame, kGpuRing> gpu;
    int gpuWrite = 0;
    int gpuCurrent = -1;
    bool gpuReady = false;
    bool gpuFailed = false;
};

State& S()
{
    static State state;
    return state;
}

double SecondsSinceOrigin(Clock::time_point t)
{
    return std::chrono::duration<double>(t - S().origin).count();
}

// 「BuildingPiece_12」→「BuildingPiece」のように、末尾の番号と区切りを外して同じ種類をまとめる。
std::string BucketName(const std::string& name)
{
    std::size_t end = name.size();
    while (end > 0 && (std::isdigit(static_cast<unsigned char>(name[end - 1])) || name[end - 1] == '_' || name[end - 1] == '#'
        || name[end - 1] == ' ' || name[end - 1] == '-')) {
        --end;
    }
    return end == 0 ? name : name.substr(0, end);
}

bool CreateGpuQueries()
{
    ID3D11Device* device = Renderer::GetDevice();
    if (!device) {
        return false;
    }
    D3D11_QUERY_DESC disjointDesc{ D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
    D3D11_QUERY_DESC stampDesc{ D3D11_QUERY_TIMESTAMP, 0 };
    for (GpuFrame& frame : S().gpu) {
        if (FAILED(device->CreateQuery(&disjointDesc, frame.disjoint.GetAddressOf()))) {
            return false;
        }
        for (int s = 0; s < kGpuCount; ++s) {
            for (int p = 0; p < kGpuPairs; ++p) {
                if (FAILED(device->CreateQuery(&stampDesc, frame.begin[s][p].GetAddressOf()))
                    || FAILED(device->CreateQuery(&stampDesc, frame.end[s][p].GetAddressOf()))) {
                    return false;
                }
            }
        }
    }
    return true;
}

FrameRecord* FindRecord(std::uint64_t id)
{
    State& st = S();
    for (auto it = st.history.rbegin(); it != st.history.rend(); ++it) {
        if (it->id == id) {
            return &*it;
        }
    }
    return nullptr;
}

FrameRecord* FindSessionRecord(std::uint64_t id)
{
    State& st = S();
    for (auto it = st.sessionFrames.rbegin(); it != st.sessionFrames.rend(); ++it) {
        if (it->id == id) {
            return &*it;
        }
    }
    return nullptr;
}

// 終わった GPU のフレームを読む(待たない。まだなら次に回す)。
void CollectGpu(GpuFrame& frame)
{
    if (!frame.pending) {
        return;
    }
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT disjoint{};
    if (context->GetData(frame.disjoint.Get(), &disjoint, sizeof(disjoint), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
        return;
    }
    frame.pending = false;
    if (disjoint.Disjoint || disjoint.Frequency == 0) {
        return;
    }
    std::array<double, kGpuCount> us{};
    for (int s = 0; s < kGpuCount; ++s) {
        for (int p = 0; p < frame.used[s]; ++p) {
            UINT64 a = 0, b = 0;
            if (context->GetData(frame.begin[s][p].Get(), &a, sizeof(a), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK
                || context->GetData(frame.end[s][p].Get(), &b, sizeof(b), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
                continue;
            }
            if (b > a) {
                us[s] += static_cast<double>(b - a) * 1000000.0 / static_cast<double>(disjoint.Frequency);
            }
        }
    }
    if (FrameRecord* record = FindRecord(frame.frameId)) {
        record->gpuUs = us;
        record->gpuValid = true;
    }
    if (FrameRecord* record = FindSessionRecord(frame.frameId)) {
        record->gpuUs = us;
        record->gpuValid = true;
    }
}

struct Stats {
    int frames = 0;
    double fps = 0.0;
    double avgMs = 0.0;
    double maxMs = 0.0;
    int over60 = 0;     // 16.7ms を超えたフレーム
    int overSpike = 0;  // 20ms を超えたフレーム
    std::array<double, kCpuCount> cpuAvg{}, cpuMax{};
    std::array<double, kGpuCount> gpuAvg{}, gpuMax{};
    int gpuFrames = 0;
};

template <typename Container>
Stats Compute(const Container& frames)
{
    Stats stats;
    double totalMs = 0.0;
    for (const FrameRecord& f : frames) {
        ++stats.frames;
        totalMs += f.frameMs;
        stats.maxMs = std::max(stats.maxMs, f.frameMs);
        stats.over60 += (f.frameMs > kTargetMs + 0.5) ? 1 : 0;
        stats.overSpike += (f.frameMs > kSpikeMs) ? 1 : 0;
        for (int i = 0; i < kCpuCount; ++i) {
            stats.cpuAvg[i] += f.cpuUs[i];
            stats.cpuMax[i] = std::max(stats.cpuMax[i], f.cpuUs[i]);
        }
        if (f.gpuValid) {
            ++stats.gpuFrames;
            for (int i = 0; i < kGpuCount; ++i) {
                stats.gpuAvg[i] += f.gpuUs[i];
                stats.gpuMax[i] = std::max(stats.gpuMax[i], f.gpuUs[i]);
            }
        }
    }
    if (stats.frames > 0) {
        stats.avgMs = totalMs / stats.frames;
        stats.fps = (totalMs > 0.0) ? 1000.0 * stats.frames / totalMs : 0.0;
        for (double& v : stats.cpuAvg) v /= stats.frames;
    }
    if (stats.gpuFrames > 0) {
        for (double& v : stats.gpuAvg) v /= stats.gpuFrames;
    }
    return stats;
}

std::vector<std::pair<std::string, ObjectTimes>> TopObjects(const std::map<std::string, ObjectTimes>& source, std::size_t count)
{
    std::vector<std::pair<std::string, ObjectTimes>> list(source.begin(), source.end());
    std::sort(list.begin(), list.end(), [](const auto& a, const auto& b) {
        return a.second.update + a.second.draw > b.second.update + b.second.draw;
    });
    if (list.size() > count) {
        list.resize(count);
    }
    return list;
}

// 重いフレームを1行で残す(どの部分が重かったか・重かった GameObject)。
void WriteSpike(const FrameRecord& record, const std::map<std::string, ObjectTimes>& objects)
{
    State& st = S();
    ++st.spikeCount;
    std::error_code ec;
    std::filesystem::create_directories(DebugOutput::Dir(), ec);
    std::ofstream file(DebugOutput::Path("frame_spikes.txt"), std::ios::app);
    if (!file) {
        return;
    }
    char head[96];
    std::snprintf(head, sizeof(head), "t=%.2fs frame=%.2fms cpu:", record.time, record.frameMs);
    file << head;
    for (int i = 0; i < kCpuCount; ++i) {
        if (record.cpuUs[i] >= 500.0) {   // 0.5ms 以上の部分だけ
            char item[64];
            std::snprintf(item, sizeof(item), " %s=%.2f", CpuKey(i), record.cpuUs[i] / 1000.0);
            file << item;
        }
    }
    file << " objects:";
    for (const auto& entry : TopObjects(objects, 3)) {
        char item[128];
        std::snprintf(item, sizeof(item), " %s=%.2f/%.2f", entry.first.c_str(), entry.second.update / 1000.0, entry.second.draw / 1000.0);
        file << item;
    }
    file << '\n';
}

// 今のモニターの更新の速さ(Hz)。取れなければ 0。
int MonitorRefreshHz()
{
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &mode)) {
        return 0;
    }
    return static_cast<int>(mode.dmDisplayFrequency);
}

bool IsRecording()
{
    return S().overlay || S().sessionActive;
}

}  // namespace

void BeginFrame()
{
    State& st = S();
    const Clock::time_point now = Clock::now();
    if (st.hasFrame) {
        FrameRecord record;
        record.id = st.frameId;
        record.time = SecondsSinceOrigin(now);
        record.frameMs = std::chrono::duration<double, std::milli>(now - st.frameStart).count();
        record.cpuUs = st.cpuUs;
        st.history.push_back(record);
        while (!st.history.empty() && st.history.front().time < record.time - kWindowSeconds) {
            st.history.pop_front();
        }
        if (st.sessionActive) {
            st.sessionFrames.push_back(record);
            for (const auto& entry : st.objects) {
                st.sessionObjects[entry.first].update += entry.second.update;
                st.sessionObjects[entry.first].draw += entry.second.draw;
            }
        }
        if (IsRecording() && record.frameMs > kSpikeMs) {
            WriteSpike(record, st.objects);
        }
        // GameObject の平均は2秒ごとに入れ替える(毎フレーム並びが変わると読めないため)。
        for (const auto& entry : st.objects) {
            st.objectWindowSum[entry.first].update += entry.second.update;
            st.objectWindowSum[entry.first].draw += entry.second.draw;
        }
        ++st.objectWindowFrames;
        if (record.time - st.objectWindowStart >= kWindowSeconds) {
            st.objectShownAvg.clear();
            for (const auto& entry : st.objectWindowSum) {
                const double n = std::max(1, st.objectWindowFrames);
                st.objectShownAvg[entry.first] = ObjectTimes{ entry.second.update / n, entry.second.draw / n };
            }
            st.objectWindowSum.clear();
            st.objectWindowFrames = 0;
            st.objectWindowStart = record.time;
        }
    }
    ++st.frameId;
    st.cpuUs.fill(0.0);
    st.objects.clear();
    st.frameStart = now;
    st.hasFrame = true;
}

void BeginGpuFrame()
{
    State& st = S();
    if (st.gpuFailed) {
        return;
    }
    if (!st.gpuReady) {
        st.gpuReady = CreateGpuQueries();
        if (!st.gpuReady) {
            st.gpuFailed = true;
            return;
        }
    }
    for (GpuFrame& frame : st.gpu) {
        CollectGpu(frame);
    }
    GpuFrame& frame = st.gpu[st.gpuWrite];
    if (frame.pending) {
        // まだ結果が出ていない(GPU が大きく遅れている)。このフレームは測らない。
        st.gpuCurrent = -1;
        return;
    }
    frame.used.fill(0);
    frame.frameId = st.frameId;
    Renderer::GetDeviceContext()->Begin(frame.disjoint.Get());
    st.gpuCurrent = st.gpuWrite;
}

void EndGpuFrame()
{
    State& st = S();
    if (st.gpuCurrent < 0) {
        return;
    }
    GpuFrame& frame = st.gpu[st.gpuCurrent];
    Renderer::GetDeviceContext()->End(frame.disjoint.Get());
    frame.pending = true;
    st.gpuWrite = (st.gpuWrite + 1) % kGpuRing;
    st.gpuCurrent = -1;
}

void BeginCpu(Cpu section)
{
    S().cpuBegin[static_cast<int>(section)] = Clock::now();
}

void EndCpu(Cpu section)
{
    State& st = S();
    const int i = static_cast<int>(section);
    st.cpuUs[i] += std::chrono::duration<double, std::micro>(Clock::now() - st.cpuBegin[i]).count();
}

void BeginGpu(Gpu section)
{
    State& st = S();
    if (st.gpuCurrent < 0) {
        return;
    }
    GpuFrame& frame = st.gpu[st.gpuCurrent];
    const int s = static_cast<int>(section);
    if (frame.used[s] >= kGpuPairs) {
        return;
    }
    Renderer::GetDeviceContext()->End(frame.begin[s][frame.used[s]].Get());
}

void EndGpu(Gpu section)
{
    State& st = S();
    if (st.gpuCurrent < 0) {
        return;
    }
    GpuFrame& frame = st.gpu[st.gpuCurrent];
    const int s = static_cast<int>(section);
    if (frame.used[s] >= kGpuPairs) {
        return;
    }
    Renderer::GetDeviceContext()->End(frame.end[s][frame.used[s]].Get());
    ++frame.used[s];
}

bool IsObjectTimingEnabled()
{
    return IsRecording();
}

void AddObjectTime(const std::string& name, bool draw, double microseconds)
{
    ObjectTimes& times = S().objects[BucketName(name)];
    (draw ? times.draw : times.update) += microseconds;
}

void ToggleOverlay()
{
    S().overlay = !S().overlay;
}

bool IsOverlayVisible()
{
    return S().overlay;
}

void SetOverlayVisible(bool visible)
{
    S().overlay = visible;
}

std::string GetSummaryLine()
{
    const Stats stats = Compute(S().history);
    char text[160];
    std::snprintf(text, sizeof(text), JP(u8"直近2秒: 平均 %.1f FPS / 最悪 %.1f ms / 60FPS を割った %d フレーム (F6 で詳しく)"),
        stats.fps, stats.maxMs, stats.over60);
    return text;
}

void DrawOverlay()
{
    State& st = S();
    if (!st.overlay) {
        return;
    }
    const Stats stats = Compute(st.history);
    ImGui::SetNextWindowPos(ImVec2(20.0f, 120.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(520.0f, 780.0f), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowBgAlpha(0.85f);
    // 出した時に選ばれた窓にならないようにする(エディタは「GameView が選ばれているか」でゲームの入力を通すため、
    // F6 で出した時に GameView から外れてゲームが止まっていた。2026-11-20 依頼者指摘)。
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoNav;
    if (!ImGui::Begin(JP(u8"FPS の計測 (F6)###FrameProfiler"), &st.overlay, kFlags)) {
        ImGui::End();
        return;
    }
    // ほかの窓(エディタの GameView など)が選ばれても隠れないように、いつも一番手前に描く(選ばれた窓は変えない)。
    ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    const ImVec4 good(0.55f, 0.95f, 0.55f, 1.0f);
    const ImVec4 bad(1.0f, 0.45f, 0.40f, 1.0f);
    ImGui::TextColored(stats.fps >= 59.0 ? good : bad, JP(u8"直近2秒: 平均 %.1f FPS  (%.2f ms)"), stats.fps, stats.avgMs);
    ImGui::TextColored(stats.maxMs <= kTargetMs + 1.0 ? good : bad, JP(u8"一番重いフレーム: %.2f ms"), stats.maxMs);
    ImGui::Text(JP(u8"16.7ms(60FPS)を超えた: %d / %d フレーム   20ms を超えた: %d"), stats.over60, stats.frames, stats.overSpike);
    ImGui::TextDisabled(JP(u8"20ms を超えたフレームは debug_output/frame_spikes.txt に記録 (%d 件)"), st.spikeCount);
    // モニターの更新の速さと、画面の出し方(system/FramePacing。2026-11-20)。
    ImGui::TextDisabled(JP(u8"モニターの更新: %d Hz / 画面の出し方: %s"), MonitorRefreshHz(),
        FramePacing::IsFlipActive() ? JP(u8"新しい方式(フリップ・待ち合わせ)") : JP(u8"今まで(65FPS の待ち)"));
    ImGui::Separator();

    // 部分ごと(棒の長さは 16.7ms に対する割合)。
    if (ImGui::BeginTable("##cpu", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(JP(u8"CPU"), ImGuiTableColumnFlags_WidthStretch, 2.2f);
        ImGui::TableSetupColumn(JP(u8"平均 ms"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(JP(u8"最大 ms"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(JP(u8"割合"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < kCpuCount; ++i) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(CpuName(i));
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", stats.cpuAvg[i] / 1000.0);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", stats.cpuMax[i] / 1000.0);
            ImGui::TableNextColumn();
            ImGui::ProgressBar(static_cast<float>(std::min(1.0, stats.cpuAvg[i] / 1000.0 / kTargetMs)), ImVec2(-1.0f, 0.0f), "");
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    if (stats.gpuFrames == 0) {
        ImGui::TextDisabled(JP(u8"GPU: 測れていない"));
    }
    else if (ImGui::BeginTable("##gpu", 4, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp)) {
        ImGui::TableSetupColumn(JP(u8"GPU"), ImGuiTableColumnFlags_WidthStretch, 2.2f);
        ImGui::TableSetupColumn(JP(u8"平均 ms"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(JP(u8"最大 ms"), ImGuiTableColumnFlags_WidthStretch, 0.8f);
        ImGui::TableSetupColumn(JP(u8"割合"), ImGuiTableColumnFlags_WidthStretch, 1.4f);
        ImGui::TableHeadersRow();
        for (int i = 0; i < kGpuCount; ++i) {
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            ImGui::TextUnformatted(GpuName(i));
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", stats.gpuAvg[i] / 1000.0);
            ImGui::TableNextColumn();
            ImGui::Text("%.2f", stats.gpuMax[i] / 1000.0);
            ImGui::TableNextColumn();
            ImGui::ProgressBar(static_cast<float>(std::min(1.0, stats.gpuAvg[i] / 1000.0 / kTargetMs)), ImVec2(-1.0f, 0.0f), "");
        }
        ImGui::EndTable();
    }
    ImGui::Separator();
    ImGui::TextUnformatted(JP(u8"重い GameObject (2秒の平均 ms。更新 / 描画)"));
    for (const auto& entry : TopObjects(st.objectShownAvg, 8)) {
        ImGui::Text("  %-28s %6.3f / %6.3f", entry.first.c_str(), entry.second.update / 1000.0, entry.second.draw / 1000.0);
    }
    ImGui::End();
}

void BeginSession(const std::string& name)
{
    State& st = S();
    st.sessionActive = true;
    st.sessionName = name;
    st.sessionFrames.clear();
    st.sessionObjects.clear();
}

bool IsSessionActive()
{
    return S().sessionActive;
}

bool EndSession(std::string& summary)
{
    State& st = S();
    if (!st.sessionActive) {
        return false;
    }
    st.sessionActive = false;
    // 最後の数フレームの GPU の結果を拾う(待たずに読めた分だけ)。
    for (GpuFrame& frame : st.gpu) {
        CollectGpu(frame);
    }
    const Stats stats = Compute(st.sessionFrames);
    std::error_code ec;
    std::filesystem::create_directories(DebugOutput::Dir(), ec);
    std::ofstream file(DebugOutput::Path("perf_" + st.sessionName + ".txt"));
    char line[256];
    std::snprintf(line, sizeof(line), "name=%s frames=%d fps=%.2f avgMs=%.3f maxMs=%.3f over16_7=%d over20=%d gpuFrames=%d monitorHz=%d\n",
        st.sessionName.c_str(), stats.frames, stats.fps, stats.avgMs, stats.maxMs, stats.over60, stats.overSpike, stats.gpuFrames,
        MonitorRefreshHz());
    file << line;
    for (int i = 0; i < kCpuCount; ++i) {
        std::snprintf(line, sizeof(line), "cpu %-18s avg=%.3f max=%.3f\n", CpuKey(i), stats.cpuAvg[i] / 1000.0, stats.cpuMax[i] / 1000.0);
        file << line;
    }
    for (int i = 0; i < kGpuCount; ++i) {
        std::snprintf(line, sizeof(line), "gpu %-18s avg=%.3f max=%.3f\n", GpuKey(i), stats.gpuAvg[i] / 1000.0, stats.gpuMax[i] / 1000.0);
        file << line;
    }
    const double n = std::max(1, stats.frames);
    for (const auto& entry : TopObjects(st.sessionObjects, 10)) {
        std::snprintf(line, sizeof(line), "object %-28s update=%.3f draw=%.3f\n", entry.first.c_str(),
            entry.second.update / n / 1000.0, entry.second.draw / n / 1000.0);
        file << line;
    }
    std::snprintf(line, sizeof(line), "fps=%.1f avg=%.2fms max=%.2fms over16.7=%d/%d", stats.fps, stats.avgMs, stats.maxMs, stats.over60, stats.frames);
    summary = line;
    return true;
}

}  // namespace FrameProfiler

#endif
