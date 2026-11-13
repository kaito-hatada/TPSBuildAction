// -----------------------------
//  空と雲を描く(shader/skyPS.hlsl)。
//  雲のノイズは毎フレーム計算すると重いので、起動時に1回だけ画像へ焼いて使う。
// -----------------------------

#include "SkyRenderer.h"
#include "renderer.h"
#include "dx11helper.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <vector>

namespace
{
    bool s_cloudsEnabled = false;

    // 雲のノイズを焼いた画像(端がつながる)。毎フレーム計算すると画面全体で重いので、起動時に1回だけ作る。
    constexpr int kCloudTextureSize = 512;
    constexpr int kCloudBaseCells = 8;   // 画像1枚にノイズのマスがいくつ入るか(skyPS.hlsl の「8」と同じ)
    constexpr int kCloudOctaves = 5;

    float CloudHash(int x, int y)
    {
        const float s = std::sin(static_cast<float>(x) * 127.1f + static_cast<float>(y) * 311.7f) * 43758.5453f;
        return s - std::floor(s);
    }

    // period ごとにつながるノイズ。
    float CloudNoise(float x, float y, int period)
    {
        const int xi = static_cast<int>(std::floor(x));
        const int yi = static_cast<int>(std::floor(y));
        float fx = x - static_cast<float>(xi);
        float fy = y - static_cast<float>(yi);
        fx = fx * fx * (3.0f - 2.0f * fx);
        fy = fy * fy * (3.0f - 2.0f * fy);
        const int x0 = ((xi % period) + period) % period;
        const int y0 = ((yi % period) + period) % period;
        const int x1 = (x0 + 1) % period;
        const int y1 = (y0 + 1) % period;
        const float a = CloudHash(x0 + period * 31, y0) * (1.0f - fx) + CloudHash(x1 + period * 31, y0) * fx;
        const float b = CloudHash(x0 + period * 31, y1) * (1.0f - fx) + CloudHash(x1 + period * 31, y1) * fx;
        return a * (1.0f - fy) + b * fy;
    }

    ComPtr<ID3D11ShaderResourceView> s_cloudSrv;
    ComPtr<ID3D11SamplerState>       s_cloudSampler;

    bool CreateCloudTexture(ID3D11Device* device)
    {
        std::vector<unsigned char> pixels(static_cast<std::size_t>(kCloudTextureSize) * kCloudTextureSize);
        for (int y = 0; y < kCloudTextureSize; ++y) {
            for (int x = 0; x < kCloudTextureSize; ++x) {
                float value = 0.0f;
                float amplitude = 0.5f;
                int period = kCloudBaseCells;
                for (int octave = 0; octave < kCloudOctaves; ++octave) {
                    const float scale = static_cast<float>(period) / static_cast<float>(kCloudTextureSize);
                    value += amplitude * CloudNoise(static_cast<float>(x) * scale, static_cast<float>(y) * scale, period);
                    amplitude *= 0.5f;
                    period *= 2;
                }
                pixels[static_cast<std::size_t>(y) * kCloudTextureSize + x] =
                    static_cast<unsigned char>(std::clamp(value, 0.0f, 1.0f) * 255.0f);
            }
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = kCloudTextureSize;
        desc.Height = kCloudTextureSize;
        desc.MipLevels = 0;   // 全部のミップ(遠くの雲がちらつかないように)
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))
            || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, s_cloudSrv.GetAddressOf()))) {
            return false;
        }
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->UpdateSubresource(texture.Get(), 0, nullptr, pixels.data(), kCloudTextureSize, 0);
        context->GenerateMips(s_cloudSrv.Get());

        D3D11_SAMPLER_DESC samplerDesc{};
        samplerDesc.Filter = D3D11_FILTER_ANISOTROPIC;
        samplerDesc.MaxAnisotropy = 4;
        samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
        return SUCCEEDED(device->CreateSamplerState(&samplerDesc, s_cloudSampler.GetAddressOf()));
    }

    // HLSL(skyPS.hlsl の SkyBuffer)と同じ並び。
    struct SkyConstants
    {
        Matrix4x4 invViewProj;
        Vector4   sunDirection;
    };

    ComPtr<ID3D11VertexShader>    s_vertexShader;
    ComPtr<ID3D11PixelShader>     s_pixelShader;
    ComPtr<ID3D11Buffer>          s_constantBuffer;
    ComPtr<ID3D11RasterizerState> s_rasterizerState;
    bool s_ready = false;
}

bool SkyRenderer::Init()
{
    ID3D11Device* device = Renderer::GetDevice();
    if (!device) {
        return false;
    }

    ComPtr<ID3DBlob> vsBlob;
    ComPtr<ID3DBlob> psBlob;
    if (FAILED(CompileShaderFromFile("shader/skyVS.hlsl", "main", "vs_5_0", vsBlob.GetAddressOf()))
        || FAILED(device->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, s_vertexShader.GetAddressOf()))) {
        return false;
    }
    if (FAILED(CompileShaderFromFile("shader/skyPS.hlsl", "main", "ps_5_0", psBlob.GetAddressOf()))
        || FAILED(device->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, s_pixelShader.GetAddressOf()))) {
        return false;
    }

    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = sizeof(SkyConstants);
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&bufferDesc, nullptr, s_constantBuffer.GetAddressOf()))) {
        return false;
    }

    // 画面全体の三角形1枚なので、面の向きで消されないようカリングしない。
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_NONE;
    rasterizerDesc.DepthClipEnable = TRUE;
    if (FAILED(device->CreateRasterizerState(&rasterizerDesc, s_rasterizerState.GetAddressOf()))) {
        return false;
    }

    if (!CreateCloudTexture(device)) {
        return false;
    }

    s_ready = true;
    return true;
}

void SkyRenderer::Dispose()
{
    s_ready = false;
    s_cloudSampler.Reset();
    s_cloudSrv.Reset();
    s_rasterizerState.Reset();
    s_constantBuffer.Reset();
    s_pixelShader.Reset();
    s_vertexShader.Reset();
}

void SkyRenderer::SetCloudsEnabled(bool enabled)
{
    s_cloudsEnabled = enabled;
}

void SkyRenderer::Draw(const Matrix4x4& view, const Matrix4x4& projection)
{
    if (!s_ready) {
        return;
    }
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();

    SkyConstants constants{};
    const Matrix4x4 viewProjection = view * projection;
    constants.invViewProj = viewProjection.Invert().Transpose();
    const LIGHT light = Renderer::GetLight();
    Vector3 towardSun(-light.Direction.x, -light.Direction.y, -light.Direction.z);
    towardSun.Normalize();
    // w = 雲を流す時間(秒)。マイナスなら雲を描かない。
    static const auto s_startTime = std::chrono::steady_clock::now();
    const float cloudTime = std::chrono::duration<float>(std::chrono::steady_clock::now() - s_startTime).count();
    constants.sunDirection = Vector4(towardSun.x, towardSun.y, towardSun.z, s_cloudsEnabled ? cloudTime : -1.0f);
    context->UpdateSubresource(s_constantBuffer.Get(), 0, nullptr, &constants, 0, 0);
    context->PSSetConstantBuffers(8, 1, s_constantBuffer.GetAddressOf());
    context->PSSetShaderResources(4, 1, s_cloudSrv.GetAddressOf());
    context->PSSetSamplers(4, 1, s_cloudSampler.GetAddressOf());

    // 後の描画に影響しないよう、変える状態を控えて最後に戻す(シェーダーは各 Drawer が毎回セットする)。
    D3D11_PRIMITIVE_TOPOLOGY prevTopology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
    context->IAGetPrimitiveTopology(&prevTopology);
    ComPtr<ID3D11InputLayout> prevLayout;
    context->IAGetInputLayout(prevLayout.GetAddressOf());
    ComPtr<ID3D11RasterizerState> prevRasterizer;
    context->RSGetState(prevRasterizer.GetAddressOf());

    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(s_vertexShader.Get(), nullptr, 0);
    context->PSSetShader(s_pixelShader.Get(), nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->RSSetState(s_rasterizerState.Get());
    Renderer::SetDepthEnable(false);

    context->Draw(3, 0);

    Renderer::SetDepthEnable(true);
    context->RSSetState(prevRasterizer.Get());
    context->IASetInputLayout(prevLayout.Get());
    context->IASetPrimitiveTopology(prevTopology);
}
