#include "SkyRenderer.h"
#include "renderer.h"
#include "dx11helper.h"

#include <chrono>

namespace
{
    bool s_cloudsEnabled = false;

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

    s_ready = true;
    return true;
}

void SkyRenderer::Dispose()
{
    s_ready = false;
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
