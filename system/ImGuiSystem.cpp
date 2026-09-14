#include "ImGuiSystem.h"

#if GAME_ENABLE_IMGUI

#include "../Application.h"
#include "imgui/imgui.h"
#include "imgui/imgui_impl_dx11.h"
#include "imgui/imgui_impl_win32.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <vector>

namespace
{
constexpr int kHudFontCount = static_cast<int>(ImGuiSystem::HudFont::Count);

// HUD用フォントの基準ピクセルサイズ(96dpi時)。HudFont の並びと一致させる。
constexpr float kHudFontBasePixelSizes[kHudFontCount] = { 15.0f, 20.0f, 34.0f, 48.0f };

// HUDで使う漢字(UTF-8)。かな・英数字は範囲指定で全て焼くので、HUDの文言に
// 漢字を足した時はここにも足す(焼いていない字は「?」で表示される)。
// 置 戻 選 元 編 集 壁 床 階 段 左 右 決 定 / 串 刺 死 落 下(死因の表示)
constexpr const char kHudKanjiUtf8[] =
    "\xE7\xBD\xAE\xE6\x88\xBB\xE9\x81\xB8\xE5\x85\x83\xE7\xB7\xA8\xE9\x9B\x86\xE5\xA3\x81"
    "\xE5\xBA\x8A\xE9\x9A\x8E\xE6\xAE\xB5\xE5\xB7\xA6\xE5\x8F\xB3\xE6\xB1\xBA\xE5\xAE\x9A"
    "\xE4\xB8\xB2\xE5\x88\xBA\xE6\xAD\xBB\xE8\x90\xBD\xE4\xB8\x8B";

ImFont* g_hudFonts[kHudFontCount] = {};
float g_hudScale = 1.0f;

// ImFontConfig::GlyphRanges と TTF データは Atlas が生きている間参照されるため、静的に保持する。
ImVector<ImWchar> g_hudJapaneseRanges;
std::vector<char> g_hudFontData;

bool LoadHudFontFile(const char* path)
{
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return false;
    }
    g_hudFontData.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    return g_hudFontData.size() > 12;
}

// TTC(複数書体入り)の書体数を返す。単体TTFなら1。
int GetTtcFaceCount(const std::vector<char>& data)
{
    if (data.size() < 12 || data[0] != 't' || data[1] != 't' || data[2] != 'c' || data[3] != 'f') {
        return 1;
    }
    const auto byteAt = [&data](std::size_t i) { return static_cast<unsigned int>(static_cast<unsigned char>(data[i])); };
    return static_cast<int>((byteAt(8) << 24) | (byteAt(9) << 16) | (byteAt(10) << 8) | byteAt(11));
}

// HUD用フォントを「表示するサイズそのまま」で焼く。拡大描画をしないので、
// オーバーサンプリングはせず、字送りを整数ピクセルへ揃えてテクセルとピクセルを1:1にする(にじみ防止)。
void AddHudFonts(ImGuiIO& io)
{
    g_hudScale = std::clamp(static_cast<float>(GetDpiForSystem()) / 96.0f, 1.0f, 3.0f);

    // 太字(メイリオ UI Bold = meiryob.ttc の3番目)の方が3D背景の上で読みやすい。無ければ通常のメイリオ。
    int faceIndex = 0;
    if (LoadHudFontFile("C:\\Windows\\Fonts\\meiryob.ttc")) {
        faceIndex = GetTtcFaceCount(g_hudFontData) > 2 ? 2 : 0;
    }
    else if (!LoadHudFontFile("C:\\Windows\\Fonts\\meiryo.ttc")) {
        return;
    }

    ImFontGlyphRangesBuilder builder;
    builder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    static const ImWchar kKanaRanges[] = { 0x3000, 0x30FF, 0 };
    builder.AddRanges(kKanaRanges);
    builder.AddText(kHudKanjiUtf8);
    builder.BuildRanges(&g_hudJapaneseRanges);

    for (int i = 0; i < kHudFontCount; ++i) {
        ImFontConfig cfg;
        cfg.FontData = g_hudFontData.data();
        cfg.FontDataSize = static_cast<int>(g_hudFontData.size());
        cfg.FontDataOwnedByAtlas = false;
        cfg.FontNo = faceIndex;
        cfg.SizePixels = std::round(kHudFontBasePixelSizes[i] * g_hudScale);
        cfg.OversampleH = 1;
        cfg.OversampleV = 1;
        cfg.PixelSnapH = true;
        // Large は死因の表示(「串刺しになって死んだ」など)に使うため日本語も焼く。Title は英数字のみ。
        const bool japanese = (i == static_cast<int>(ImGuiSystem::HudFont::Small))
            || (i == static_cast<int>(ImGuiSystem::HudFont::Body))
            || (i == static_cast<int>(ImGuiSystem::HudFont::Large));
        cfg.GlyphRanges = japanese ? g_hudJapaneseRanges.Data : io.Fonts->GetGlyphRangesDefault();
        g_hudFonts[i] = io.Fonts->AddFont(&cfg);
    }

    // AddFont は所有していないTTFデータを Atlas 側へコピーするため、読み込み用のバッファは解放してよい。
    std::vector<char>().swap(g_hudFontData);
}
}

ImFont* ImGuiSystem::GetHudFont(HudFont font)
{
    const int index = static_cast<int>(font);
    return (index >= 0 && index < kHudFontCount) ? g_hudFonts[index] : nullptr;
}

float ImGuiSystem::GetHudScale()
{
    return g_hudScale;
}

void ImGuiSystem::Init(ID3D11Device* device, ID3D11DeviceContext* context)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;

    ImGui::StyleColorsDark();

    io.Fonts->Clear();

    ImFontConfig cfg;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.MergeMode = false;

    // 日本語を表示するため、Windows標準のメイリオフォントを登録する。
    io.Fonts->AddFontFromFileTTF(
        "C:\\Windows\\Fonts\\meiryo.ttc",
        18.0f,
        &cfg,
        io.Fonts->GetGlyphRangesJapanese()
    );
    // 上の18pxは DebugUI/エディタ用の既定フォント(1番目に登録したものが既定になる)。
    // HUDはこれを拡大せず、専用サイズで焼いたフォントを使う。
    AddHudFonts(io);
    io.Fonts->Build();

    ImGui_ImplWin32_Init(Application::GetWindow());
    ImGui_ImplDX11_Init(device, context);
}

void ImGuiSystem::BeginFrame()
{
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void ImGuiSystem::EndFrame()
{
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}

void ImGuiSystem::Dispose()
{
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

#endif
