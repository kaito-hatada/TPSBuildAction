#include "ImGuiSystem.h"
#include "DebugOutputPath.h"
#include "LoadProfiler.h"

#if GAME_ENABLE_IMGUI

#include "../Application.h"
#include "imgui/imgui.h"
#include "imgui/imgui_impl_dx11.h"
#include "imgui/imgui_impl_win32.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

namespace
{
constexpr int kHudFontCount = static_cast<int>(ImGuiSystem::HudFont::Count);

// HUD用フォントの基準ピクセルサイズ(96dpi時)。HudFont の並びと一致させる。
constexpr float kHudFontBasePixelSizes[kHudFontCount] = { 15.0f, 20.0f, 34.0f, 48.0f, 96.0f };

// HUDで使う漢字(UTF-8)。かな・英数字は範囲指定で全て焼くので、HUDの文言に
// 漢字を足した時はここにも足す(焼いていない字は「?」で表示される)。
// 置 戻 選 元 編 集 壁 床 階 段 左 右 決 定 / 串 刺 死 落 下 押(死因の表示)
// 択 開 始 終 了 建 築 使 最 初 作 ！(Title/StageSelect/StageClear のメニュー文字)
constexpr const char kHudKanjiUtf8[] =
    "\xE7\xBD\xAE\xE6\x88\xBB\xE9\x81\xB8\xE5\x85\x83\xE7\xB7\xA8\xE9\x9B\x86\xE5\xA3\x81"
    "\xE5\xBA\x8A\xE9\x9A\x8E\xE6\xAE\xB5\xE5\xB7\xA6\xE5\x8F\xB3\xE6\xB1\xBA\xE5\xAE\x9A"
    "\xE4\xB8\xB2\xE5\x88\xBA\xE6\xAD\xBB\xE8\x90\xBD\xE4\xB8\x8B\xE6\x8A\xBC"
    "\xE6\x8A\x9E\xE9\x96\x8B\xE5\xA7\x8B\xE7\xB5\x82\xE4\xBA\x86\xE5\xBB\xBA\xE7\xAF\x89"
    "\xE4\xBD\xBF\xE6\x9C\x80\xE5\x88\x9D\xE4\xBD\x9C\xEF\xBC\x81";

// テキストUIで要求された字(UTF-8)。Display フォント(96px。拡大してもぼやけにくいよう大きく焼く)は
// この字と ASCII だけを焼く。新しい字が来たら次のフレームの頭でアトラスを焼き直す。
std::string g_hudExtraGlyphText;
ImVector<ImWchar> g_hudDisplayRanges;
bool g_hudRebuildPending = false;

ImFont* g_hudFonts[kHudFontCount] = {};
float g_hudScale = 1.0f;
// ゲームのUIの大きさ(Inspector の Player > Display。2026-11-24)。g_uiUserScale は頼まれた値、
// g_uiBuiltScale は今のフォントを焼いた時の値(焼き直すまでは前の値で描き、文字と寸法をずらさない)。
float g_uiUserScale = 1.0f;
float g_uiBuiltScale = 1.0f;
float g_menuScale = 1.0f;   // メニューの倍率(UIの大きさ。ただし画面に収まるまで)
float g_hudScaleFactor = 1.0f;   // メニューを描いている間だけ、HUD の寸法と文字をメニューの倍率に合わせる割合
constexpr float kUiScaleMinValue = 0.5f;
constexpr float kUiScaleMaxValue = 2.0f;
// メニュー(ポーズ・設定・確かめる窓)の文字。倍率 1 の時は既定のフォント(18px)、ほかは 18px × 倍率で焼いた物。
ImFont* g_menuFont = nullptr;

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
    g_uiBuiltScale = g_uiUserScale;
    g_hudScale = std::clamp(static_cast<float>(GetDpiForSystem()) / 96.0f, 1.0f, 3.0f) * g_uiBuiltScale;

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
    // Scene側から RequestHudGlyphs で頼まれた字(ステージ名・説明文など)も
    // Small/Body/Large に焼いておく(これらのフォントでメニューの文字を描くため)。
    builder.AddText(g_hudExtraGlyphText.c_str());
    // BuildRanges は後ろへ足すだけなので、焼き直しの時に前回の一覧(終端の0で止まる)が残らないよう空にする。
    g_hudJapaneseRanges.clear();
    builder.BuildRanges(&g_hudJapaneseRanges);

    // Display(テキストUI)は ASCII + 要求された字だけ(大きく焼くのでアトラスを膨らませない)。
    ImFontGlyphRangesBuilder displayBuilder;
    displayBuilder.AddRanges(io.Fonts->GetGlyphRangesDefault());
    displayBuilder.AddText(g_hudExtraGlyphText.c_str());
    g_hudDisplayRanges.clear();
    displayBuilder.BuildRanges(&g_hudDisplayRanges);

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
        if (i == static_cast<int>(ImGuiSystem::HudFont::Display)) {
            cfg.GlyphRanges = g_hudDisplayRanges.Data;
        }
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
    return g_hudScale * g_hudScaleFactor;
}

void ImGuiSystem::SetUiScale(float scale)
{
    // 0.05 刻みに丸める(スライダーを動かしている間、少し動くたびに焼き直さない)。
    const float rounded = std::round(std::clamp(scale, kUiScaleMin, kUiScaleMax) * 20.0f) / 20.0f;
    if (std::abs(rounded - g_uiUserScale) < 0.001f) {
        return;
    }
    g_uiUserScale = rounded;
    g_hudRebuildPending = true;   // 次の BeginFrame で、この大きさでフォントを焼き直す
}

float ImGuiSystem::GetUiScale()
{
    return g_uiBuiltScale;
}

ImFont* ImGuiSystem::GetMenuFont()
{
    return g_menuFont;
}

float ImGuiSystem::GetMenuScale()
{
    return g_menuScale;
}

void ImGuiSystem::BeginMenuScale()
{
    // UIの大きさが画面に収まらずメニューだけ小さくしている時、メニューの中の HUD の見出し・ボタンの絵も同じだけ小さくする。
    g_hudScaleFactor = (g_uiBuiltScale > 0.0f) ? g_menuScale / g_uiBuiltScale : 1.0f;
    for (ImFont* font : g_hudFonts) {
        if (font) font->Scale = g_hudScaleFactor;
    }
}

void ImGuiSystem::EndMenuScale()
{
    g_hudScaleFactor = 1.0f;
    for (ImFont* font : g_hudFonts) {
        if (font) font->Scale = 1.0f;
    }
}

void ImGuiSystem::Init(ID3D11Device* device, ID3D11DeviceContext* context)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    // テストごとに書き出し先を分けている時(TPS_OUTPUT_DIR)は、窓の配置(imgui.ini)もそこへ書く(同時に流すテストで書き合わないように)。
    if (DebugOutput::IsRedirected()) {
        static const std::string iniPath = DebugOutput::Path("imgui.ini");
        io.IniFilename = iniPath.c_str();
    }
    // コントローラーでの ImGui の操作は使わない(ポーズ・確認・設定の CONTROLLER タブは GameScene が自分で
    // コントローラーを読む。ImGui にも渡すと A が二重に効き、別の項目まで押される。docs/コントローラー対応_仕様書.md)。
    // この印が無いと、ImGui の Win32 の部品は XInput を読まない(自走検証で本物のコントローラーも読まない)。

    ImGui::StyleColorsDark();

    BuildFontAtlas();

    ImGui_ImplWin32_Init(Application::GetWindow());
    ImGui_ImplDX11_Init(device, context);
}

// -----------------------------
//  既定フォント(DebugUI/エディタ)と HUD フォントを焼く。テキストUIの字が増えた時も
//  同じ手順で焼き直す(RequestHudGlyphs → 次の BeginFrame)。
// -----------------------------
void ImGuiSystem::BuildFontAtlas()
{
    LoadProfiler::Scope loadProfile(LoadProfiler::Cat::Font);
    ImGuiIO& io = ImGui::GetIO();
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
    g_menuFont = io.Fonts->Fonts.empty() ? nullptr : io.Fonts->Fonts[0];
    AddHudFonts(io);
    // メニューの倍率: UIの大きさ。ただしメニューは画面いっぱいに並べるので、1280×720 を基準にした画面の大きさの比までにする
    // (1600×900 なら 1.25 倍・1920×1080 なら 1.5 倍まで。それより大きいと下のボタンや一覧が画面からはみ出す)。
    {
        const float w = static_cast<float>(Application::GetWidth());
        const float h = static_cast<float>(Application::GetHeight());
        const float fit = (w > 0.0f && h > 0.0f) ? std::clamp(std::min(w / 1280.0f, h / 720.0f), kUiScaleMinValue, kUiScaleMaxValue) : 1.0f;
        g_menuScale = (g_uiBuiltScale > 1.0f) ? std::max(1.0f, std::min(g_uiBuiltScale, fit)) : g_uiBuiltScale;
    }
    // メニューの文字: メニューの倍率が 1 でなければ、既定のフォントと同じ字を 18px × 倍率で焼く(拡大してにじませない)。
    if (std::abs(g_menuScale - 1.0f) > 0.001f) {
        ImFontConfig menuCfg = cfg;
        if (ImFont* menu = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\meiryo.ttc",
                std::round(18.0f * g_menuScale), &menuCfg, io.Fonts->GetGlyphRangesJapanese())) {
            g_menuFont = menu;
        }
    }
    io.Fonts->Build();
}

void ImGuiSystem::RequestHudGlyphs(const char* utf8)
{
    if (!utf8) {
        return;
    }
    // まだ要求されていない字だけを足す(UTF-8 を1文字ずつ見る)。
    const char* p = utf8;
    while (*p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        const int len = (c < 0x80) ? 1 : ((c >> 5) == 0x6) ? 2 : ((c >> 4) == 0xE) ? 3 : ((c >> 3) == 0x1E) ? 4 : 1;
        if (c >= 0x80) {
            const std::string ch(p, p + len);
            if (g_hudExtraGlyphText.find(ch) == std::string::npos) {
                g_hudExtraGlyphText += ch;
                g_hudRebuildPending = true;
            }
        }
        for (int i = 0; i < len && *p; ++i) ++p;
    }
}

bool ImGuiSystem::IsHudGlyphRebuildPending()
{
    return g_hudRebuildPending;
}

void ImGuiSystem::BeginFrame()
{
    // テキストUIに新しい字が来ていたら、フレームの外(NewFrame の前)でアトラスを焼き直す。
    if (g_hudRebuildPending) {
        g_hudRebuildPending = false;
        ImGui_ImplDX11_InvalidateDeviceObjects();
        BuildFontAtlas();
        ImGui_ImplDX11_CreateDeviceObjects();
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    if (IsMouseInputBlocked()) {
        // ゲームを操作している間は、Win32 の部分が毎フレーム読むカーソルの位置も窓の外にする
        // (隠れたカーソルがデバッグの窓の上にあっても、ImGui がマウスを使う扱いにならないように)。
        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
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

namespace {
bool g_mouseInputBlocked = false;
}

void ImGuiSystem::SetMouseInputBlocked(bool blocked)
{
    if (blocked == g_mouseInputBlocked) {
        return;
    }
    g_mouseInputBlocked = blocked;
    if (blocked && ImGui::GetCurrentContext()) {
        // 止める前に押していたボタンが、ImGui の中で押したままにならないように離す。位置も窓の外にする。
        ImGuiIO& io = ImGui::GetIO();
        for (int button = 0; button < ImGuiMouseButton_COUNT; ++button) {
            io.AddMouseButtonEvent(button, false);
        }
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    }
}

bool ImGuiSystem::IsMouseInputBlocked()
{
    return g_mouseInputBlocked;
}

bool ImGuiSystem::IsMouseMessage(unsigned int msg)
{
    switch (msg) {
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
    case WM_MOUSELEAVE:
    case WM_NCMOUSELEAVE:
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_LBUTTONUP:
    case WM_RBUTTONDOWN: case WM_RBUTTONDBLCLK: case WM_RBUTTONUP:
    case WM_MBUTTONDOWN: case WM_MBUTTONDBLCLK: case WM_MBUTTONUP:
    case WM_XBUTTONDOWN: case WM_XBUTTONDBLCLK: case WM_XBUTTONUP:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        return true;
    default:
        return false;
    }
}

#endif
