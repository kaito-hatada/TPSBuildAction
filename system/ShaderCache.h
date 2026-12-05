// -----------------------------
//  シェーダーのコンパイル結果を取っておく(2026-12-05 依頼者「起動・ロードを早くしたい」)。
//  測ると起動からステージを始めるまでに 34 回・約 1.7 秒コンパイルしていた(同じシェーダーを何度も)。
//  ・同じ起動の中では、同じシェーダー(ファイル・入口・型・フラグ)は1回だけコンパイルする。
//  ・結果を shader_cache/ に .cso で残し、次の起動からは読むだけにする。
//    shader/ のどれかのファイルが .cso より新しければ(hlsl を書き換えた・#include の先を変えた)コンパイルし直す。
//    なので「hlsl を直せばビルドし直さずに変わる」のは今までどおり(起動し直すと効く)。
// -----------------------------
#pragma once

#include <d3d11.h>

namespace ShaderCache {

using CompileFunc = HRESULT(*)(const char* fileName, LPCSTR entryPoint, LPCSTR shaderModel, ID3DBlob** blobOut);

// compile はキャッシュに無い時だけ呼ぶ(本当のコンパイル)。
HRESULT CompileFromFile(const char* fileName, LPCSTR entryPoint, LPCSTR shaderModel, ID3DBlob** blobOut, CompileFunc compile);

}
