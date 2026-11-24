// -----------------------------
//  プログラムの入口(main)。Application を作って Run を呼ぶだけ。
//  ウィンドウとメッセージのループは Application.cpp、ゲームの中身は game.cpp。
// -----------------------------

#include    "main.h"
#include    "Application.h"
#include    <filesystem>

// 提出用の形(exe の横に Data フォルダ)で起動した時は、Data を基準にファイルを読み書きする。
// assets・shader・ステージや設定の txt は今いるフォルダから読むため。Data が無い時(VS から起動など)は今までどおり。
// ほかのファイルの static な初期化(書き出し先のフォルダを作る所など)より先に動かすため、init_seg(lib) に置く。
#pragma warning(disable : 4073)
#pragma init_seg(lib)
namespace {
struct UseDataFolderIfPresent
{
    UseDataFolderIfPresent()
    {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        const std::filesystem::path dataDir = std::filesystem::path(exePath).parent_path() / L"Data";
        std::error_code ec;
        if (std::filesystem::is_directory(dataDir / L"assets", ec)) {
            SetCurrentDirectoryW(dataDir.c_str());
        }
    }
};
UseDataFolderIfPresent g_useDataFolderIfPresent;
}

// エントリーポイント
int main(void)
{

#if defined(DEBUG) || defined(_DEBUG)
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_LEAK_CHECK_DF);
#else
    HWND consoleWindow = GetConsoleWindow(); // コンソールウィンドウのハンドルを取得
    ShowWindow(consoleWindow, SW_HIDE);     // コンソールウィンドウを非表示にする
#endif//defined(DEBUG) || defined(_DEBUG)

    // アプリケーション実行
    Application app(SCREEN_WIDTH,SCREEN_HEIGHT);
    app.Run();

    return 0;
}