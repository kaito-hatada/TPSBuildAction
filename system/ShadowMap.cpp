// -----------------------------
//  影(シャドウマップ)。光から見た深さを画像に描き、本番の描画でそれと比べて影を付ける。
//  呼ぶ順番は ShadowMap.h。
// -----------------------------

#include "ShadowMap.h"
#include "renderer.h"

#include <algorithm>
#include <cmath>

namespace
{
    // C++ 側の並び。HLSL(vertexLightingPS.hlsl の ShadowBuffer)と一致させる。
    struct ShadowConstants
    {
        Matrix4x4 lightViewProj;   // 転置して送る(Renderer::SetViewMatrix と同じ規約。HLSL は mul(v, M))
        Vector4   params0;         // x = enabled(0/1), y = depthBias, z = normalOffset, w = strength
        Vector4   params1;         // x = 1 テクセルの UV 幅, y = edgeFade, zw = 未使用
    };

    ShadowMap::Settings s_settings;
    bool s_inPass = false;
    int  s_createdMapSize = 0;

    ComPtr<ID3D11Texture2D>            s_texture;
    ComPtr<ID3D11DepthStencilView>     s_dsv;
    ComPtr<ID3D11ShaderResourceView>   s_srv;
    ComPtr<ID3D11SamplerState>         s_comparisonSampler;
    ComPtr<ID3D11Buffer>               s_constantBuffer;

    // 影を使う世界(worldPos)からライト空間への変換。HLSL 側と同じ mul(v, M) の規約なので、
    // CPU 側でそのまま Vector4::Transform に使える(転置前の行列)。
    Matrix4x4 s_lightViewProjForCpu;

    // BeginPass で控え、EndPass で戻す元の描画状態。
    ComPtr<ID3D11RenderTargetView> s_savedRTV;
    ComPtr<ID3D11DepthStencilView> s_savedDSV;
    D3D11_VIEWPORT                 s_savedViewport{};
    ComPtr<ID3D11RasterizerState>  s_savedRasterizerState;

    bool CreateSizedResources(int mapSize)
    {
        ID3D11Device* device = Renderer::GetDevice();
        if (!device || mapSize <= 0) {
            return false;
        }

        s_srv.Reset();
        s_dsv.Reset();
        s_texture.Reset();

        D3D11_TEXTURE2D_DESC textureDesc{};
        textureDesc.Width = static_cast<UINT>(mapSize);
        textureDesc.Height = static_cast<UINT>(mapSize);
        textureDesc.MipLevels = 1;
        textureDesc.ArraySize = 1;
        textureDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        textureDesc.SampleDesc.Count = 1;
        textureDesc.SampleDesc.Quality = 0;
        textureDesc.Usage = D3D11_USAGE_DEFAULT;
        textureDesc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device->CreateTexture2D(&textureDesc, nullptr, s_texture.GetAddressOf()))) {
            return false;
        }

        D3D11_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
        dsvDesc.Format = DXGI_FORMAT_D32_FLOAT;
        dsvDesc.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        if (FAILED(device->CreateDepthStencilView(s_texture.Get(), &dsvDesc, s_dsv.GetAddressOf()))) {
            return false;
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = DXGI_FORMAT_R32_FLOAT;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        srvDesc.Texture2D.MipLevels = 1;
        if (FAILED(device->CreateShaderResourceView(s_texture.Get(), &srvDesc, s_srv.GetAddressOf()))) {
            return false;
        }

        s_createdMapSize = mapSize;
        return true;
    }
}

bool ShadowMap::Init()
{
    ID3D11Device* device = Renderer::GetDevice();
    if (!device) {
        return false;
    }

    if (!CreateSizedResources(s_settings.mapSize)) {
        return false;
    }

    D3D11_SAMPLER_DESC samplerDesc{};
    samplerDesc.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplerDesc.AddressU = D3D11_TEXTURE_ADDRESS_BORDER;
    samplerDesc.AddressV = D3D11_TEXTURE_ADDRESS_BORDER;
    samplerDesc.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    samplerDesc.BorderColor[0] = 1.0f;
    samplerDesc.BorderColor[1] = 1.0f;
    samplerDesc.BorderColor[2] = 1.0f;
    samplerDesc.BorderColor[3] = 1.0f;
    samplerDesc.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    samplerDesc.MaxLOD = D3D11_FLOAT32_MAX;
    if (FAILED(device->CreateSamplerState(&samplerDesc, s_comparisonSampler.GetAddressOf()))) {
        return false;
    }

    D3D11_BUFFER_DESC bufferDesc{};
    bufferDesc.ByteWidth = sizeof(ShadowConstants);
    bufferDesc.Usage = D3D11_USAGE_DEFAULT;
    bufferDesc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&bufferDesc, nullptr, s_constantBuffer.GetAddressOf()))) {
        return false;
    }

    // 影を使わない Scene でも同じ PS を使うため、起動時に必ず「影なし」で1回セットしておく。
    DisableSampling();

    return true;
}

void ShadowMap::Dispose()
{
    s_savedRasterizerState.Reset();
    s_savedDSV.Reset();
    s_savedRTV.Reset();
    s_constantBuffer.Reset();
    s_comparisonSampler.Reset();
    s_srv.Reset();
    s_dsv.Reset();
    s_texture.Reset();
    s_createdMapSize = 0;
    s_inPass = false;
}

ShadowMap::Settings& ShadowMap::GetSettings()
{
    return s_settings;
}

bool ShadowMap::BeginPass(const Vector3& focus)
{
    if (!s_settings.enabled) {
        DisableSampling();
        return false;
    }

    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    if (!context) {
        return false;
    }

    if (s_settings.mapSize != s_createdMapSize) {
        if (!CreateSizedResources(s_settings.mapSize)) {
            return false;
        }
    }

    // 前のフレームで t1 に付けたままのものを外す(付けたまま DSV にすると D3D が勝手に外して警告になる)。
    ID3D11ShaderResourceView* nullSrv = nullptr;
    context->PSSetShaderResources(1, 1, &nullSrv);

    // 今の RTV/DSV・ビューポート・ラスタライザを控える。
    s_savedRTV.Reset();
    s_savedDSV.Reset();
    context->OMGetRenderTargets(1, s_savedRTV.GetAddressOf(), s_savedDSV.GetAddressOf());
    UINT viewportCount = 1;
    context->RSGetViewports(&viewportCount, &s_savedViewport);
    s_savedRasterizerState.Reset();
    context->RSGetState(s_savedRasterizerState.GetAddressOf());

    // 影のパス用ラスタライザ(SlopeScaledDepthBias は DebugUI から変わりうるので毎回作り直す)。
    ComPtr<ID3D11RasterizerState> shadowRasterizerState;
    D3D11_RASTERIZER_DESC rasterizerDesc{};
    rasterizerDesc.FillMode = D3D11_FILL_SOLID;
    rasterizerDesc.CullMode = D3D11_CULL_BACK;
    rasterizerDesc.DepthClipEnable = TRUE;
    rasterizerDesc.SlopeScaledDepthBias = s_settings.slopeBias;
    rasterizerDesc.DepthBias = 0;
    Renderer::GetDevice()->CreateRasterizerState(&rasterizerDesc, shadowRasterizerState.GetAddressOf());

    // ライトの行列: 光の向きは固定なので、回転だけのビューで focus をライト空間へ移し、
    // テクセル単位に丸めて戻す(=スナップ後の中心)。中心を動かしてもちらつかない。
    Vector3 dir(Renderer::GetLight().Direction.x, Renderer::GetLight().Direction.y, Renderer::GetLight().Direction.z);
    dir.Normalize();
    const Vector3 up(0.0f, 1.0f, 0.0f);

    Matrix4x4 rotationOnlyView = DirectX::XMMatrixLookAtLH(Vector3::Zero, dir, up);
    Matrix4x4 rotationOnlyViewInv = rotationOnlyView.Invert();

    Vector3 focusInLightSpace = Vector3::Transform(focus, rotationOnlyView);
    const float texel = (2.0f * s_settings.halfExtent) / static_cast<float>(s_settings.mapSize);
    if (texel > 0.0f) {
        focusInLightSpace.x = std::round(focusInLightSpace.x / texel) * texel;
        focusInLightSpace.y = std::round(focusInLightSpace.y / texel) * texel;
    }
    const Vector3 snappedCenter = Vector3::Transform(focusInLightSpace, rotationOnlyViewInv);

    const Matrix4x4 lightView = DirectX::XMMatrixLookAtLH(snappedCenter - dir * s_settings.lightDistance, snappedCenter, up);
    const Matrix4x4 lightProjection = DirectX::XMMatrixOrthographicLH(
        2.0f * s_settings.halfExtent, 2.0f * s_settings.halfExtent,
        1.0f, s_settings.lightDistance * 2.0f);

    s_lightViewProjForCpu = lightView * lightProjection;

    context->OMSetRenderTargets(0, nullptr, s_dsv.Get());
    context->ClearDepthStencilView(s_dsv.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    D3D11_VIEWPORT shadowViewport{};
    shadowViewport.Width = static_cast<FLOAT>(s_settings.mapSize);
    shadowViewport.Height = static_cast<FLOAT>(s_settings.mapSize);
    shadowViewport.MinDepth = 0.0f;
    shadowViewport.MaxDepth = 1.0f;
    context->RSSetViewports(1, &shadowViewport);
    context->RSSetState(shadowRasterizerState.Get());
    Renderer::SetDepthEnable(true);

    Matrix4x4 view = lightView;
    Matrix4x4 projection = lightProjection;
    Renderer::SetViewMatrix(&view);
    Renderer::SetProjectionMatrix(&projection);

    s_inPass = true;
    return true;
}

void ShadowMap::EndPass()
{
    if (!s_inPass) {
        return;
    }
    s_inPass = false;

    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->OMSetRenderTargets(1, s_savedRTV.GetAddressOf(), s_savedDSV.Get());
    context->RSSetViewports(1, &s_savedViewport);
    context->RSSetState(s_savedRasterizerState.Get());
    s_savedRTV.Reset();
    s_savedDSV.Reset();
    s_savedRasterizerState.Reset();

    ShadowConstants constants{};
    constants.lightViewProj = s_lightViewProjForCpu.Transpose();
    constants.params0 = Vector4(1.0f, s_settings.depthBias, s_settings.normalOffset, s_settings.strength);
    constants.params1 = Vector4(1.0f / static_cast<float>(s_settings.mapSize), s_settings.edgeFade, 0.0f, 0.0f);
    context->UpdateSubresource(s_constantBuffer.Get(), 0, nullptr, &constants, 0, 0);

    context->PSSetConstantBuffers(7, 1, s_constantBuffer.GetAddressOf());
    context->PSSetShaderResources(1, 1, s_srv.GetAddressOf());
    context->PSSetSamplers(1, 1, s_comparisonSampler.GetAddressOf());
}

void ShadowMap::DisableSampling()
{
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    if (!context || !s_constantBuffer) {
        return;
    }

    ShadowConstants constants{};
    constants.params0 = Vector4(0.0f, s_settings.depthBias, s_settings.normalOffset, s_settings.strength);
    constants.params1 = Vector4(1.0f / static_cast<float>(std::max(1, s_settings.mapSize)), s_settings.edgeFade, 0.0f, 0.0f);
    context->UpdateSubresource(s_constantBuffer.Get(), 0, nullptr, &constants, 0, 0);
    context->PSSetConstantBuffers(7, 1, s_constantBuffer.GetAddressOf());

    ID3D11ShaderResourceView* nullSrv = nullptr;
    context->PSSetShaderResources(1, 1, &nullSrv);
}

bool ShadowMap::IsInPass()
{
    return s_inPass;
}

ID3D11ShaderResourceView* ShadowMap::GetSRV()
{
    return s_srv.Get();
}

#if GAME_ENABLE_DEBUG_UI
bool ShadowMap::DebugIsPointShadowed(const Vector3& worldPos)
{
    if (!s_settings.enabled || !s_texture) {
        return false;
    }

    ID3D11Device* device = Renderer::GetDevice();
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    if (!device || !context) {
        return false;
    }

    Vector4 clip = Vector4::Transform(Vector4(worldPos.x, worldPos.y, worldPos.z, 1.0f), s_lightViewProjForCpu);
    if (clip.w == 0.0f) {
        return false;
    }
    clip.x /= clip.w;
    clip.y /= clip.w;
    clip.z /= clip.w;

    const float u = clip.x * 0.5f + 0.5f;
    const float v = -clip.y * 0.5f + 0.5f;
    if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f || clip.z > 1.0f) {
        // 影を作る範囲の外 = 日なた扱い。
        return false;
    }

    D3D11_TEXTURE2D_DESC desc{};
    s_texture->GetDesc(&desc);

    D3D11_TEXTURE2D_DESC stagingDesc = desc;
    stagingDesc.Usage = D3D11_USAGE_STAGING;
    stagingDesc.BindFlags = 0;
    stagingDesc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    stagingDesc.MiscFlags = 0;

    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&stagingDesc, nullptr, staging.GetAddressOf()))) {
        return false;
    }
    context->CopyResource(staging.Get(), s_texture.Get());

    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        return false;
    }

    const int px = std::clamp(static_cast<int>(u * static_cast<float>(desc.Width)), 0, static_cast<int>(desc.Width) - 1);
    const int py = std::clamp(static_cast<int>(v * static_cast<float>(desc.Height)), 0, static_cast<int>(desc.Height) - 1);
    const auto* row = reinterpret_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(py) * mapped.RowPitch;
    const float storedDepth = reinterpret_cast<const float*>(row)[px];

    context->Unmap(staging.Get(), 0);

    const float depth = clip.z - s_settings.depthBias;
    return depth > storedDepth;
}
#endif
