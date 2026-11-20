#pragma once

#include "BuildConfig.h"

#if GAME_ENABLE_IMGUI

#include <d3d11.h>

struct ImFont;

class ImGuiSystem
{
public:
    // -----------------------------
    //  ゲームHUD用フォント。HUDの文字は表示するピクセルサイズそのままで焼いたフォントで描き、
    //  18pxのフォントを拡大して描いた時のにじみ(低解像度に見える問題)を防ぐ。
    //  Small=キーキャップ/スロット名, Body=操作ガイド, Large=タイマー値, Title=Clear/GameOver見出し。
    //  Large/Title は英数字だけを焼いている(日本語を出す場合は Small/Body を使う)。
    // -----------------------------
    //  Display=テキストUI(96px。ASCII と RequestHudGlyphs で頼まれた字だけ焼く)。
    enum class HudFont { Small, Body, Large, Title, Display, Count };

    // テキストUIで使う字を Display フォントへ焼くよう頼む。新しい字があれば次の BeginFrame で焼き直す。
    static void RequestHudGlyphs(const char* utf8);
    static bool IsHudGlyphRebuildPending();

    // 焼いたHUDフォントを返す(読み込み失敗時はnullptr)。描画サイズは必ず font->FontSize を使う。
    static ImFont* GetHudFont(HudFont font);

    // HUDの寸法に掛けるDPI倍率(96dpi=1.0)。HUDフォントもこの倍率で焼いてある。
    static float GetHudScale();

    // ImGui本体を初期化する。
    // ReleaseでもゲームUIで使用するため、DebugUIとは分けて管理する。
    static void Init(ID3D11Device* device, ID3D11DeviceContext* context);

    // 1フレーム分のImGui描画受付を開始する。
    // SceneやGameUIでImGuiを使う前に呼び出す。
    static void BeginFrame();

    // 1フレーム分のImGui描画を確定し、DirectX11へ描画する。
    static void EndFrame();

    // ImGui本体を終了する。
    // Renderer::Dispose() より前に呼び出す。
    static void Dispose();

    // ゲームを操作している間(カーソルを隠してカメラを動かしている間)は、マウスの知らせ(クリック・ホイール・位置)を
    // ImGui に渡さない(2026-11-20)。隠れたカーソルのクリックが ImGui に届くと「何もない所のクリック」として
    // 選ばれた窓が外れ、エディタの GameView から外れてゲームが止まっていた。止め始めた時は、押したままの扱いを離す。
    static void SetMouseInputBlocked(bool blocked);
    static bool IsMouseInputBlocked();
    // ウィンドウの知らせがマウスの物か(Application::WndProc で、止めている間は ImGui に渡さない)。
    static bool IsMouseMessage(unsigned int msg);

private:
    static void BuildFontAtlas();
};

#endif
