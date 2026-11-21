#pragma once

// -----------------------------
//  設定画面のプレビュー用の小さな動画の再生(2026-11-21 依頼者確定)。
//  Windows の Media Foundation で mp4 を読み、1コマずつ D3D11 のテクスチャへ写す。音は出さない。最後まで来たら頭へ戻る。
//  使い方: Open(パス) → 毎フレーム Update(秒) → GetSRV() を ImGui::Image などで描く。Close() で閉じる。
// -----------------------------

#include <string>
#include <d3d11.h>
#include <wrl/client.h>

struct IMFSourceReader;

class VideoPreview
{
public:
    VideoPreview() = default;
    ~VideoPreview();
    VideoPreview(const VideoPreview&) = delete;
    VideoPreview& operator=(const VideoPreview&) = delete;

    // 開く。読めなければ false(ファイルが無い・形式が読めない)。
    bool Open(const std::wstring& path);
    void Close();
    // 経った秒数だけ進め、次のコマが来ていればテクスチャへ写す。
    void Update(float deltaSeconds);

    bool IsOpen() const { return m_reader != nullptr; }
    ID3D11ShaderResourceView* GetSRV() const { return m_srv.Get(); }
    int GetWidth() const { return m_width; }
    int GetHeight() const { return m_height; }
    // 1コマ以上写したか(台本の確かめ用)。
    int GetFramesShown() const { return m_framesShown; }
    const std::wstring& GetPath() const { return m_path; }

private:
    bool ReadNextFrame();   // 次のコマを読んでテクスチャへ写す(最後なら頭へ戻して読む)
    bool CreateTexture();

    IMFSourceReader* m_reader = nullptr;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> m_texture;
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srv;
    std::wstring m_path;
    int m_width = 0;
    int m_height = 0;
    int m_stride = 0;
    double m_playSeconds = 0.0;       // 再生を始めてから(頭へ戻るたびに 0)
    double m_nextFrameSeconds = 0.0;  // 次のコマを出す時刻
    int m_framesShown = 0;
};
