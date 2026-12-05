// -----------------------------
//  テクスチャ(画像)の読み込み。
//  読む時に縮小版(ミップマップ)を 1x1 まで作る(遠くの床や壁のちらつきを防ぐ)。
// -----------------------------

#include	<iostream>
#include	<fstream>
#include	"CTexture.h"
#include	"LoadProfiler.h"
#include	"stb_image.h"
#include	"renderer.h"

// 縮小版(ミップマップ)を 1x1 まで全部作ったテクスチャにする(2026-11-05)。
// 縮小版が無いと、遠くの床や壁で 1 ピクセルにテクスチャの何十ピクセルも詰め込まれ、
// 動くたびに拾う点が変わってちらつく。サンプラーは異方性フィルタなので、縮小版があればそのまま効く。
static bool CreateTextureWithMips(const unsigned char* pixels, int width, int height, ComPtr<ID3D11ShaderResourceView>& srv)
{
	ID3D11Device* device = Renderer::GetDevice();
	ID3D11DeviceContext* context = Renderer::GetDeviceContext();

	D3D11_TEXTURE2D_DESC desc{};
	desc.Width = width;
	desc.Height = height;
	desc.MipLevels = 0;			// 0 = 1x1 まで全部の縮小版
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;	// GenerateMips に必要
	desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

	ComPtr<ID3D11Texture2D> texture;
	if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf()))) {
		return false;
	}
	// 元の大きさ(レベル 0)だけ書き込み、残りの縮小版は GPU に作らせる。
	context->UpdateSubresource(texture.Get(), 0, nullptr, pixels, static_cast<UINT>(width) * 4, 0);
	if (FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, srv.ReleaseAndGetAddressOf()))) {
		return false;
	}
	context->GenerateMips(srv.Get());
	return true;
}

// u8対応
bool CTexture::Load(const std::u8string& filename)
{
	LoadProfiler::Scope loadProfile(LoadProfiler::Cat::Texture);
	std::filesystem::path filepath = filename;
	m_texname = filepath.string();  // UTF-8として保持

	std::ifstream ifs(filepath, std::ios::binary | std::ios::ate);
	if (!ifs) {
		std::cerr << "Failed to open file: " << filepath << std::endl;
		return false;
	}

	std::streamsize size = ifs.tellg();
	ifs.seekg(0, std::ios::beg);

	std::vector<unsigned char> buffer(size);
	if (!ifs.read(reinterpret_cast<char*>(buffer.data()), size)) {
		std::cerr << "Failed to read file: " << filepath << std::endl;
		return false;
	}

	unsigned char* pixels = stbi_load_from_memory(
		buffer.data(), static_cast<int>(buffer.size()),
		&m_width, &m_height, &m_bpp, STBI_rgb_alpha);

	if (!pixels) {
		std::cerr << "Failed to decode image: " << filepath << std::endl;
		return false;
	}

	// 縮小版(ミップマップ)まで作る(遠くでちらつかないように)。
	const bool ok = CreateTextureWithMips(pixels, m_width, m_height, m_srv);
	stbi_image_free(pixels);
	return ok;
}

// テクスチャをロード
bool CTexture::Load(const std::string& filename)
{
	LoadProfiler::Scope loadProfile(LoadProfiler::Cat::Texture);
	bool sts = true;


	// 画像読み込み
//	pixels = stbi_load(filename.c_str(), &m_width, &m_height, &m_bpp, 4);
//	if (pixels == nullptr) {
//		std::cout << filename.c_str() << " Load error " << std::endl;

		// u8文字文字列に　2025/7/12 by suzuki.tomoki
		std::u8string u8s(filename.begin(),filename.end());
		sts =Load(u8s);
		if (sts == false) {
			return false;
		}
		return true;
//	}

/*
// テクスチャ2Dリソース生成
	ComPtr<ID3D11Texture2D> pTexture;

	D3D11_TEXTURE2D_DESC desc;
	ZeroMemory(&desc, sizeof(desc));

	desc.Width = m_width;
	desc.Height = m_height;
	desc.MipLevels = 1;
	desc.ArraySize = 1;
	desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;			// RGBA
	desc.SampleDesc.Count = 1;
	desc.Usage = D3D11_USAGE_DEFAULT;
	desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	desc.CPUAccessFlags = 0;

	D3D11_SUBRESOURCE_DATA subResource{};
	subResource.pSysMem = pixels;
	subResource.SysMemPitch = desc.Width * 4;			// RGBA = 4 bytes per pixel
	subResource.SysMemSlicePitch = 0;

	ID3D11Device* device = Renderer::GetDevice();

	HRESULT hr = device->CreateTexture2D(&desc, &subResource, pTexture.GetAddressOf());
	if (FAILED(hr)) {
		stbi_image_free(pixels);
		return false;
	}

	// SRV生成
	hr = device->CreateShaderResourceView(pTexture.Get(), nullptr, m_srv.GetAddressOf());
	if (FAILED(hr)) {
		stbi_image_free(pixels);
		return false;
	}

	// ピクセルイメージ解放
	stbi_image_free(pixels);

	return true;


*/
}

// テクスチャをメモリからロード
bool CTexture::LoadFromFemory(const unsigned char* Data,int len) {

	bool sts = true;
	unsigned char* pixels;

	// 画像読み込み
	pixels = stbi_load_from_memory(Data, 
		len, 
		&m_width, 
		&m_height, 
		&m_bpp, 
		STBI_rgb_alpha);

	if (pixels == nullptr) {
		return false;
	}

	// 縮小版(ミップマップ)まで作る(遠くでちらつかないように)。
	const bool ok = CreateTextureWithMips(pixels, m_width, m_height, m_srv);
	stbi_image_free(pixels);
	return ok;
}

// テクスチャをGPUにセット
void CTexture::SetGPU()
{
	ID3D11DeviceContext* devicecontext = Renderer::GetDeviceContext();
	devicecontext->PSSetShaderResources(0, 1, m_srv.GetAddressOf());
}
