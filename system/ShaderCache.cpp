#include "system/ShaderCache.h"

#include <windows.h>

#include <d3dcompiler.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace ShaderCache {
namespace {
std::mutex g_mutex;
std::map<std::string, std::vector<unsigned char>> g_memory;   // この起動でコンパイル・読み込みした物

constexpr const char* kCacheDir = "shader_cache";

#if defined(DEBUG) || defined(_DEBUG)
constexpr const char* kFlagTag = "dbg";   // Debug はデバッグ情報付きでコンパイルするので別に取っておく
#else
constexpr const char* kFlagTag = "rel";
#endif

// shader/ の中で一番新しいファイルの時刻(#include の先を変えた時もコンパイルし直すため)。起動の間は1回だけ調べる。
std::filesystem::file_time_type NewestSourceTime(const std::string& fileName)
{
    static std::map<std::string, std::filesystem::file_time_type> s_newest;
    std::error_code ec;
    const std::filesystem::path dir = std::filesystem::path(fileName).parent_path();
    const std::string key = dir.string();
    auto it = s_newest.find(key);
    if (it != s_newest.end()) {
        return it->second;
    }
    std::filesystem::file_time_type newest = std::filesystem::last_write_time(fileName, ec);
    for (const auto& entry : std::filesystem::directory_iterator(dir.empty() ? std::filesystem::path(".") : dir, ec)) {
        if (!entry.is_regular_file(ec)) {
            continue;
        }
        const auto t = entry.last_write_time(ec);
        if (!ec && t > newest) {
            newest = t;
        }
    }
    s_newest[key] = newest;
    return newest;
}

std::string CachePath(const std::string& key)
{
    std::string name = key;
    for (char& c : name) {
        if (c == '/' || c == '\\' || c == ':' || c == '|' || c == '.') {
            c = '_';
        }
    }
    return std::string(kCacheDir) + "/" + name + ".cso";
}

HRESULT MakeBlob(const std::vector<unsigned char>& bytes, ID3DBlob** blobOut)
{
    HRESULT hr = D3DCreateBlob(bytes.size(), blobOut);
    if (SUCCEEDED(hr)) {
        std::memcpy((*blobOut)->GetBufferPointer(), bytes.data(), bytes.size());
    }
    return hr;
}
}

HRESULT CompileFromFile(const char* fileName, LPCSTR entryPoint, LPCSTR shaderModel, ID3DBlob** blobOut, CompileFunc compile)
{
    *blobOut = nullptr;
    const std::string key = std::string(fileName) + "|" + entryPoint + "|" + shaderModel + "|" + kFlagTag;
    std::lock_guard<std::mutex> lock(g_mutex);

    // 1. この起動でもう作った物
    auto it = g_memory.find(key);
    if (it != g_memory.end()) {
        return MakeBlob(it->second, blobOut);
    }

    // 2. 前の起動で残した .cso(shader/ のどのファイルより新しい時だけ使う)
    const std::string cachePath = CachePath(key);
    std::error_code ec;
    if (std::filesystem::exists(cachePath, ec)
        && std::filesystem::last_write_time(cachePath, ec) >= NewestSourceTime(fileName)) {
        std::ifstream in(cachePath, std::ios::binary);
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        if (!bytes.empty()) {
            g_memory[key] = bytes;
            return MakeBlob(bytes, blobOut);
        }
    }

    // 3. コンパイルして、覚えておく・ファイルに残す
    const HRESULT hr = compile(fileName, entryPoint, shaderModel, blobOut);
    if (FAILED(hr) || *blobOut == nullptr) {
        return hr;
    }
    const auto* data = static_cast<const unsigned char*>((*blobOut)->GetBufferPointer());
    std::vector<unsigned char> bytes(data, data + (*blobOut)->GetBufferSize());
    // 別の名前に書いてから名前を変える(テストで2つ同時に起動しても、書きかけのファイルを読まないように)。
    std::filesystem::create_directories(kCacheDir, ec);
    const std::string tempPath = cachePath + ".tmp" + std::to_string(GetCurrentProcessId());
    {
        std::ofstream out(tempPath, std::ios::binary | std::ios::trunc);
        if (out) {
            out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        }
    }
    std::filesystem::rename(tempPath, cachePath, ec);
    if (ec) {
        std::filesystem::remove(tempPath, ec);
    }
    g_memory[key] = std::move(bytes);
    return hr;
}

}
