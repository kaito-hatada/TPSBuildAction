// -----------------------------
//  ウィンドウを作り、メッセージのループを回す。
//  メッセージが無い間は gameloop()(game.cpp)を呼び続ける = 毎フレームの更新と描画。
// -----------------------------

//-----------------------------------------------------------------------------
// Includes
//-----------------------------------------------------------------------------
#include <Windows.h>
#include <cstdint>
#include "Application.h"
#include "game.h"
#include "system/BuildConfig.h"
#include "system/CDirectInput.h"
#include "system/renderer.h"

// ImGui本体用
#if GAME_ENABLE_IMGUI
#include "system/imgui/imgui.h"
#include "system/ImGuiSystem.h"
#endif

//-----------------------------------------------------------------------------
// Constant Values.
//-----------------------------------------------------------------------------
constexpr auto ClassName = TEXT("TPSBuildAction");        //!< ウィンドウクラス名.
constexpr auto WindowName = TEXT("TPSBuildAction");        //!< ウィンドウ名.


namespace
{
void DrawStartupLoadingScreen(HWND hWnd)
{
    HDC hdc = GetDC(hWnd);
    if (hdc == nullptr) {
        return;
    }

    RECT clientRect{};
    GetClientRect(hWnd, &clientRect);

    HBRUSH backgroundBrush = CreateSolidBrush(RGB(28, 42, 76));
    FillRect(hdc, &clientRect, backgroundBrush);
    DeleteObject(backgroundBrush);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(240, 244, 252));

    HFONT font = CreateFont(
        32, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
        DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
        DEFAULT_QUALITY, DEFAULT_PITCH | FF_SWISS, TEXT("Segoe UI"));
    HFONT oldFont = static_cast<HFONT>(SelectObject(hdc, font));

    RECT textRect = clientRect;
    textRect.left += 48;
    textRect.top += 44;
    DrawText(hdc, TEXT("Loading..."), -1, &textRect, DT_LEFT | DT_TOP | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
    DeleteObject(font);
    ReleaseDC(hWnd, hdc);
}
}

//-----------------------------------------------------------------------------
// Class Static
//-----------------------------------------------------------------------------
HINSTANCE  Application::m_hInst;        //!< インスタンスハンドルです.
HWND       Application::m_hWnd;         //!< ウィンドウハンドルです.
bool (*Application::m_closeGuard)(void*) = nullptr;
void*      Application::m_closeGuardContext = nullptr;
bool       Application::m_closeRequested = false;
uint32_t   Application::m_Width;        //!< ウィンドウの横幅です.
uint32_t   Application::m_Height;       //!< ウィンドウの縦幅です.

#if GAME_ENABLE_IMGUI
// ImGuiのWin32プロシージャハンドラ(マウス対応)
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

///////////////////////////////////////////////////////////////////////////////
// Application class
///////////////////////////////////////////////////////////////////////////////

/**
 * @brief コンストラクタです.
 * @param width ウィンドウの横幅です.
 * @param height ウィンドウの縦幅です.
 * @details ウィンドウのサイズを初期化し、タイマー精度を設定します。
 */
Application::Application(uint32_t width, uint32_t height)
{
    m_Height = height;
    m_Width = width;

    timeBeginPeriod(1);
}

/**
 * @brief デストラクタです.
 * @details タイマー精度を元に戻します。
 */
Application::~Application()
{
    timeEndPeriod(1);
}

/**
 * @brief アプリケーションを実行します.
 * @details 初期化に成功した場合、メインループを開始します。
 */
void Application::Run()
{
    if (InitApp())
    {
        MainLoop();
    }

    TermApp();
}

/**
 * @brief アプリケーションの初期化を行います.
 * @return 初期化が成功した場合にtrueを返します。
 * @details ウィンドウの初期化が含まれます。
 */
bool Application::InitApp()
{
    // ウィンドウの初期化.
    if (!InitWnd())
    {
        return false;
    }

    // 正常終了.
    return true;
}

/**
 * @brief アプリケーションの終了処理を行います.
 * @details ウィンドウの終了処理が含まれます。
 */
void Application::TermApp()
{
    // ウィンドウの終了処理.
    TermWnd();
}

/**
 * @brief ウィンドウを初期化します.
 * @return 初期化に成功した場合にtrueを返します。
 * @details ウィンドウクラスの登録とウィンドウの生成を行います。
 */
bool Application::InitWnd()
{
    // モニターごとの DPI 対応を宣言する。非対応のままだと表示スケール(125% 等)で
    // Windows が論理解像度(例: 1920x1080 → 1536x864)の画像を引き伸ばして表示するため、
    // 録画には引き伸ばし前の小さい画像と実座標のマウスカーソルが記録され、カーソルがずれて見えた。
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // 起動時のウィンドウは従来と同じ見た目の大きさにする(基準サイズ × 表示スケール)。
    const UINT systemDpi = GetDpiForSystem();
    m_Width = static_cast<uint32_t>(MulDiv(static_cast<int>(m_Width), static_cast<int>(systemDpi), USER_DEFAULT_SCREEN_DPI));
    m_Height = static_cast<uint32_t>(MulDiv(static_cast<int>(m_Height), static_cast<int>(systemDpi), USER_DEFAULT_SCREEN_DPI));

    // インスタンスハンドルを取得.
    auto hInst = GetModuleHandle(nullptr);
    if (hInst == nullptr)
    {
        return false;
    }

    // ウィンドウの設定.
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hIcon = LoadIcon(hInst, IDI_APPLICATION);
    wc.hCursor = LoadCursor(hInst, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BACKGROUND);
    wc.lpszMenuName = nullptr;
    wc.lpszClassName = ClassName;
    wc.hIconSm = LoadIcon(hInst, IDI_APPLICATION);

    // ウィンドウの登録.
    if (!RegisterClassEx(&wc))
    {
        return false;
    }

    // インスタンスハンドル設定.
    m_hInst = hInst;

    // ウィンドウのサイズを設定.
    RECT rc = {};
    rc.right = static_cast<LONG>(m_Width);
    rc.bottom = static_cast<LONG>(m_Height);

    // ウィンドウサイズを調整.
    // 最小化・最大化/元に戻す・閉じるボタンを表示するため、既存のWS_SYSMENUに
    // WS_MINIMIZEBOX/WS_MAXIMIZEBOXを追加する(ドラッグでの可変リサイズは
    // 対象外のため、WS_THICKFRAMEは付けない)。
    auto style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    AdjustWindowRectExForDpi(&rc, style, FALSE, 0, systemDpi);

    // AI の自走検証で起動した時は、透明でクリックも素通りするウィンドウにしてタスクバーにも出さない
    // (依頼者の作業を邪魔しない)。隠したり画面の外に置いたりすると FPS が半分に落ちるので、画面の中に透明で置く。
    const bool automationLaunch = CDirectInput::IsAutomationLaunch();

    // ウィンドウを生成.
    m_hWnd = CreateWindowEx(
        automationLaunch ? (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT) : 0,
        ClassName,
        WindowName,
        style,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        rc.right - rc.left,
        rc.bottom - rc.top,
        nullptr,
        nullptr,
        m_hInst,
        nullptr);

    if (m_hWnd == nullptr)
    {
        return false;
    }
    if (automationLaunch) {
        SetLayeredWindowAttributes(m_hWnd, 0, 0, LWA_ALPHA);
    }

    // ウィンドウを表示.
    // AI の自走検証で起動した時は、依頼者の作業を邪魔しないよう前面に出さずフォーカスも取らない
    // (表示はしているので、描画・スクリーンショットはふつうに動く)。
    ShowWindow(m_hWnd, automationLaunch ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
    if (automationLaunch) {
        // 後ろに開いたウィンドウは Windows に省電力(実行速度を落とす)扱いにされ、FPS が落ちる。
        // 自走検証の FPS 確認がぶれないよう、このプロセスだけ省電力の対象から外す。
        PROCESS_POWER_THROTTLING_STATE throttling{};
        throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
        throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
        throttling.StateMask = 0;
        SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof(throttling));
    }

    // ウィンドウを更新.
    UpdateWindow(m_hWnd);

    // Show a first frame before heavy asset loading starts.
    DrawStartupLoadingScreen(m_hWnd);

    // ウィンドウにフォーカスを設定.
    if (!automationLaunch) {
        SetFocus(m_hWnd);
    }

    // 正常終了.
    return true;
}

/**
 * @brief ウィンドウの終了処理を行います.
 * @details ウィンドウクラスの登録解除を行います。
 */
void Application::TermWnd()
{
    // ウィンドウの登録を解除.
    if (m_hInst != nullptr)
    {
        UnregisterClass(ClassName, m_hInst);
    }

    m_hInst = nullptr;
    m_hWnd = nullptr;
}

/**
 * @brief メインループを実行します.
 * @details メッセージを処理します。WM_QUITメッセージを受け取るまで続きます。
 */
void Application::MainLoop()
{
    MSG msg = {};

    gameinit();

    while (WM_QUIT != msg.message)
    {
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE) == TRUE)
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            // ゲームループ
            gameloop();
        }
    }

    gamedispose();

}

/**
 * @brief ウィンドウプロシージャです.
 * @param hWnd ウィンドウハンドルです.
 * @param msg メッセージです.
 * @param wp WPARAM パラメータです.
 * @param lp LPARAM パラメータです.
 * @return 処理結果を返します.
 * @details ウィンドウのメッセージを処理します。
 */
LRESULT CALLBACK Application::WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp)
{
#if GAME_ENABLE_IMGUI
    // ゲームを操作している間は、マウスの知らせを ImGui に渡さない(GameView から外れないように。2026-11-20)。
    // ゲームは DirectInput でマウスを読むので、ここで止めても動きは変わらない。
    const bool skipImGui = ImGuiSystem::IsMouseInputBlocked() && ImGuiSystem::IsMouseMessage(msg);
    if (!skipImGui && ImGui_ImplWin32_WndProcHandler(hWnd, msg, wp, lp))
        return true;
#endif

    switch (msg)
    {
    case WM_CLOSE:
        // 未保存の変更がある時は閉じず、エディタに確認の窓を出してもらう。
        if (m_closeGuard && m_closeGuard(m_closeGuardContext)) {
            m_closeRequested = true;
            return 0;
        }
        break;

    case WM_DESTROY:
    {
        PostQuitMessage(0);
    }
    break;

    case WM_SIZE:
    {
        // 最小化中(SIZE_MINIMIZED)はクライアントサイズが0になるため対象外にする。
        // 最大化/元に戻す/初回作成時のサイズ変化にだけ追従してスワップチェーンを
        // 作り直す(ドラッグでの連続リサイズはWS_THICKFRAME非対応のため発生しない)。
        if (wp != SIZE_MINIMIZED) {
            const uint32_t newWidth = static_cast<uint32_t>(LOWORD(lp));
            const uint32_t newHeight = static_cast<uint32_t>(HIWORD(lp));
            if (newWidth > 0 && newHeight > 0
                && (newWidth != m_Width || newHeight != m_Height)) {
                m_Width = newWidth;
                m_Height = newHeight;
                Renderer::Resize(newWidth, newHeight);
            }
        }
    }
    break;

    case WM_DPICHANGED:
    {
        // 表示スケールの違うモニターへ移した時は、Windows が提案する大きさへ合わせる
        // (続く WM_SIZE でスワップチェーンも作り直される)。
        const RECT* suggested = reinterpret_cast<const RECT*>(lp);
        SetWindowPos(hWnd, nullptr, suggested->left, suggested->top,
            suggested->right - suggested->left, suggested->bottom - suggested->top,
            SWP_NOZORDER | SWP_NOACTIVATE);
    }
    break;

    case WM_ACTIVATE:
    {
        // ShowCursor(FALSE)はシステム全体に影響するため、他アプリへ
        // フォーカスが移った(Alt+Tab等)時は必ずカーソル表示状態へ戻す。
        if (LOWORD(wp) == WA_INACTIVE) {
            CDirectInput::GetInstance().ReleaseCursorCaptureForFocusLoss();
        }
    }
    break;

    default:
    { /* DO_NOTHING */ }
    break;
    }

    return DefWindowProc(hWnd, msg, wp, lp);
}
