#include "system/VideoPreview.h"

#include <algorithm>
#include <cstring>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>

#include "system/renderer.h"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")

namespace
{
// Media Foundation はプロセスで1回だけ始める(終わりはプロセスの終わりに任せる)。
bool EnsureMediaFoundation()
{
    static bool started = false;
    static bool ok = false;
    if (!started) {
        started = true;
        ok = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    }
    return ok;
}
}

VideoPreview::~VideoPreview()
{
    Close();
}

bool VideoPreview::Open(const std::wstring& path)
{
    Close();
    if (!EnsureMediaFoundation()) {
        return false;
    }

    IMFAttributes* attributes = nullptr;
    if (FAILED(MFCreateAttributes(&attributes, 1))) {
        return false;
    }
    // 色の変換(H.264 の YUV → BGRA)を Media Foundation にさせる。
    attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
    const HRESULT created = MFCreateSourceReaderFromURL(path.c_str(), attributes, &m_reader);
    attributes->Release();
    if (FAILED(created) || !m_reader) {
        m_reader = nullptr;
        return false;
    }

    // 映像だけ読む(音は読まない)。
    m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    m_reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);

    IMFMediaType* type = nullptr;
    if (FAILED(MFCreateMediaType(&type))) {
        Close();
        return false;
    }
    type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
    const HRESULT setType = m_reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, type);
    type->Release();
    if (FAILED(setType)) {
        Close();
        return false;
    }

    IMFMediaType* current = nullptr;
    if (FAILED(m_reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current))) {
        Close();
        return false;
    }
    UINT32 width = 0;
    UINT32 height = 0;
    MFGetAttributeSize(current, MF_MT_FRAME_SIZE, &width, &height);
    UINT32 stride = 0;
    if (FAILED(current->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride))) {
        stride = width * 4;
    }
    current->Release();
    m_width = static_cast<int>(width);
    m_height = static_cast<int>(height);
    m_stride = static_cast<int>(static_cast<INT32>(stride));
    if (m_width <= 0 || m_height <= 0 || !CreateTexture()) {
        Close();
        return false;
    }

    m_path = path;
    m_playSeconds = 0.0;
    m_nextFrameSeconds = 0.0;
    m_framesShown = 0;
    ReadNextFrame();   // 1コマ目をすぐ出す
    return true;
}

void VideoPreview::Close()
{
    if (m_reader) {
        m_reader->Release();
        m_reader = nullptr;
    }
    m_srv.Reset();
    m_texture.Reset();
    m_width = 0;
    m_height = 0;
    m_framesShown = 0;
    m_path.clear();
}

bool VideoPreview::CreateTexture()
{
    ID3D11Device* device = Renderer::GetDevice();
    if (!device) {
        return false;
    }
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(m_width);
    desc.Height = static_cast<UINT>(m_height);
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, m_texture.GetAddressOf()))) {
        return false;
    }
    return SUCCEEDED(device->CreateShaderResourceView(m_texture.Get(), nullptr, m_srv.GetAddressOf()));
}

void VideoPreview::Update(float deltaSeconds)
{
    if (!m_reader) {
        return;
    }
    m_playSeconds += std::max(0.0f, deltaSeconds);
    // 遅れた時でも1フレームに何コマも読まない(重くならないように。少し遅れて見えるだけ)。
    if (m_playSeconds >= m_nextFrameSeconds) {
        ReadNextFrame();
    }
}

bool VideoPreview::ReadNextFrame()
{
    for (int attempt = 0; attempt < 2; ++attempt) {
        DWORD flags = 0;
        LONGLONG timestamp = 0;
        IMFSample* sample = nullptr;
        const HRESULT hr = m_reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, &timestamp, &sample);
        if (FAILED(hr)) {
            return false;
        }
        if ((flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0 || !sample) {
            if (sample) {
                sample->Release();
            }
            // 最後まで来たら頭へ戻す。
            PROPVARIANT position;
            PropVariantInit(&position);
            position.vt = VT_I8;
            position.hVal.QuadPart = 0;
            m_reader->SetCurrentPosition(GUID_NULL, position);
            PropVariantClear(&position);
            m_playSeconds = 0.0;
            m_nextFrameSeconds = 0.0;
            continue;
        }

        IMFMediaBuffer* buffer = nullptr;
        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer)) && buffer) {
            BYTE* data = nullptr;
            DWORD length = 0;
            if (SUCCEEDED(buffer->Lock(&data, nullptr, &length)) && data) {
                ID3D11DeviceContext* context = Renderer::GetDeviceContext();
                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (context && SUCCEEDED(context->Map(m_texture.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
                    const int srcStride = (m_stride != 0) ? m_stride : m_width * 4;
                    const int rowBytes = m_width * 4;
                    for (int y = 0; y < m_height; ++y) {
                        // 下から上へ並んでいる(負の stride)時も上から写す。
                        const int srcRow = (srcStride > 0) ? y : (m_height - 1 - y);
                        const BYTE* src = data + static_cast<std::ptrdiff_t>(srcRow) * std::abs(srcStride);
                        if (static_cast<DWORD>((srcRow + 1) * std::abs(srcStride)) > length) {
                            break;
                        }
                        BYTE* dst = static_cast<BYTE*>(mapped.pData) + static_cast<std::size_t>(y) * mapped.RowPitch;
                        std::memcpy(dst, src, static_cast<std::size_t>(rowBytes));
                        // RGB32 の4つ目は使われていない(0 のことがある)ので、不透明にする。
                        for (int x = 0; x < m_width; ++x) {
                            dst[x * 4 + 3] = 255;
                        }
                    }
                    context->Unmap(m_texture.Get(), 0);
                    ++m_framesShown;
                }
                buffer->Unlock();
            }
            buffer->Release();
        }
        LONGLONG duration = 0;
        sample->GetSampleDuration(&duration);
        sample->Release();
        // 時刻は 100 ナノ秒単位。次のコマはこのコマの時刻 + 長さ(長さが無ければ 30 コマ/秒)。
        const double frameSeconds = (duration > 0) ? static_cast<double>(duration) / 1.0e7 : 1.0 / 30.0;
        m_nextFrameSeconds = static_cast<double>(timestamp) / 1.0e7 + frameSeconds;
        return true;
    }
    return false;
}
