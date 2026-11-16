// -----------------------------
//  自走検証の書き出し先(2026-11-16)。
//  テストを同時に流しても書き合わないように、環境変数 TPS_OUTPUT_DIR があればそこへ書く。
//  無ければ今までどおり debug_output。依頼者のふだんの起動では環境変数を立てないので変わらない。
// -----------------------------
#pragma once
#include <cstdlib>
#include <filesystem>
#include <string>

namespace DebugOutput {

// 環境変数の値(無ければ空)。
inline std::string GetEnv(const char* key)
{
    char* value = nullptr;
    std::size_t length = 0;
    std::string result;
    if (_dupenv_s(&value, &length, key) == 0 && value != nullptr) {
        result = value;
    }
    std::free(value);
    return result;
}

// テストごとの書き出し先に分けているか(TPS_OUTPUT_DIR がある)。
inline bool IsRedirected()
{
    static const bool redirected = !GetEnv("TPS_OUTPUT_DIR").empty();
    return redirected;
}

// 書き出し先のフォルダ(末尾の / は付けない)。初めて呼んだ時に作る。
inline const std::string& Dir()
{
    static const std::string dir = [] {
        std::string d = GetEnv("TPS_OUTPUT_DIR");
        if (d.empty()) {
            d = "debug_output";
        }
        while (!d.empty() && (d.back() == '/' || d.back() == '\\')) {
            d.pop_back();
        }
        std::error_code ec;
        std::filesystem::create_directories(d, ec);
        return d;
    }();
    return dir;
}

// 書き出し先のファイルのパス。
inline std::string Path(const std::string& name)
{
    return Dir() + "/" + name;
}

}  // namespace DebugOutput
