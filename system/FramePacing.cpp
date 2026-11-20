// -----------------------------
//  フレームの出し方(FramePacing.h の説明を参照)。
// -----------------------------
#include "system/FramePacing.h"

#include "system/CDirectInput.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <windows.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#pragma comment(lib, "dxgi.lib")

namespace FramePacing {
namespace {

bool g_flipActive = false;
bool g_flipRequested = true;
UINT g_swapChainFlags = 0;
UINT g_presentInterval = 1;
int g_monitorHz = 0;
HANDLE g_frameLatencyWaitable = nullptr;

// GameSceneDebugSettings.txt の FlipPresent(無ければ 1 = 新しい方式)。デバイスを作る前に読むので、ここで直接読む。
bool ReadFlipRequested()
{
    std::ifstream file("GameSceneDebugSettings.txt");
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream stream(line);
        std::string key;
        float value = 1.0f;
        if ((stream >> key >> value) && key == "FlipPresent") {
            return value != 0.0f;
        }
    }
    return true;
}

// 窓があるモニターの Hz(取れなければ 0)。
int QueryMonitorRefreshHz(HWND window)
{
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!monitor || !GetMonitorInfoW(monitor, &info)) {
        return 0;
    }
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (!EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        return 0;
    }
    // 0 と 1 は「ハードの決まりの値」の意味なので Hz として使わない。
    return (mode.dmDisplayFrequency > 1) ? static_cast<int>(mode.dmDisplayFrequency) : 0;
}

// 古い方式(今まで)でデバイスと画面を作る。
HRESULT CreateLegacy(const DXGI_SWAP_CHAIN_DESC& desc, IDXGISwapChain** swapChain, ID3D11Device** device,
    D3D_FEATURE_LEVEL* featureLevel, ID3D11DeviceContext** context)
{
    DXGI_SWAP_CHAIN_DESC copy = desc;
    return D3D11CreateDeviceAndSwapChain(
        nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &copy, swapChain, device, featureLevel, context);
}

}  // namespace

HRESULT CreateDeviceAndSwapChain(const DXGI_SWAP_CHAIN_DESC& desc, IDXGISwapChain** swapChain, ID3D11Device** device,
    D3D_FEATURE_LEVEL* featureLevel, ID3D11DeviceContext** context)
{
    g_flipRequested = ReadFlipRequested();
    g_monitorHz = QueryMonitorRefreshHz(desc.OutputWindow);
    if (g_monitorHz > 0) {
        const int interval = static_cast<int>(std::lround(static_cast<double>(g_monitorHz) / 60.0));
        g_presentInterval = static_cast<UINT>(std::clamp(interval, 1, 4));
    }

    // 自走検証の窓は透明な特別な窓(レイヤード・ウィンドウ)で、フリップモデルに対応していないので古い方式のまま。
    // 確かめ用: 環境変数 TPS_FORCE_FLIP_IN_TEST=1 なら、自走検証でも新しい方式を作ってみる(作れなければ古い方式へ戻る)。
    char* force = nullptr;
    std::size_t forceLength = 0;
    const bool forceInTest = _dupenv_s(&force, &forceLength, "TPS_FORCE_FLIP_IN_TEST") == 0 && force != nullptr && force[0] == '1';
    std::free(force);
    if (!g_flipRequested || (CDirectInput::IsAutomationLaunch() && !forceInTest)) {
        return CreateLegacy(desc, swapChain, device, featureLevel, context);
    }

    // デバイスだけ先に作る。
    Microsoft::WRL::ComPtr<ID3D11Device> newDevice;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> newContext;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, newDevice.GetAddressOf(), featureLevel, newContext.GetAddressOf());
    if (FAILED(hr)) {
        return CreateLegacy(desc, swapChain, device, featureLevel, context);
    }

    // デバイスを作ったアダプタの工場(Factory2)から、フリップモデルの画面を作る。
    Microsoft::WRL::ComPtr<IDXGIDevice1> dxgiDevice;
    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
    Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain2;
    DXGI_SWAP_CHAIN_DESC1 desc1{};
    desc1.Width = desc.BufferDesc.Width;
    desc1.Height = desc.BufferDesc.Height;
    desc1.Format = desc.BufferDesc.Format;
    desc1.SampleDesc.Count = 1;
    desc1.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc1.BufferCount = 2;
    desc1.Scaling = DXGI_SCALING_STRETCH;
    desc1.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc1.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc1.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
    const bool created = SUCCEEDED(newDevice.As(&dxgiDevice))
        && SUCCEEDED(dxgiDevice->GetAdapter(adapter.GetAddressOf()))
        && SUCCEEDED(adapter->GetParent(IID_PPV_ARGS(factory.GetAddressOf())))
        && SUCCEEDED(factory->CreateSwapChainForHwnd(newDevice.Get(), desc.OutputWindow, &desc1, nullptr, nullptr,
            swapChain1.GetAddressOf()))
        && SUCCEEDED(swapChain1.As(&swapChain2))
        && SUCCEEDED(swapChain2->SetMaximumFrameLatency(1));
    if (!created) {
        // 作れなかった時は古い方式で作り直す(デバイスも作り直す)。
        newContext.Reset();
        newDevice.Reset();
        return CreateLegacy(desc, swapChain, device, featureLevel, context);
    }

    // Alt+Enter で全画面に切り替えない(今までも使っていない。フリップモデルの全画面は別の扱いが要るため)。
    factory->MakeWindowAssociation(desc.OutputWindow, DXGI_MWA_NO_ALT_ENTER);

    g_frameLatencyWaitable = swapChain2->GetFrameLatencyWaitableObject();
    g_swapChainFlags = desc1.Flags;
    g_flipActive = true;
    *swapChain = swapChain1.Detach();
    *device = newDevice.Detach();
    *context = newContext.Detach();
    return S_OK;
}

UINT GetSwapChainFlags()
{
    return g_swapChainFlags;
}

UINT GetPresentInterval()
{
    return g_presentInterval;
}

void WaitForFrame()
{
    if (!g_flipActive || !g_frameLatencyWaitable) {
        return;
    }
    // 1秒で諦める(窓を動かしている間・最小化の間に止まりきらないように)。
    WaitForSingleObjectEx(g_frameLatencyWaitable, 1000, TRUE);
}

bool IsFlipActive()
{
    return g_flipActive;
}

bool IsFlipRequested()
{
    return g_flipRequested;
}

int GetMonitorRefreshHz()
{
    return g_monitorHz;
}

}  // namespace FramePacing
