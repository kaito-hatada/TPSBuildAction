// -----------------------------
//  起動とロードの時間を部分ごとに測る(2026-12-05 依頼者「起動・ロードを早くしたい。まず測る」)。
//  ・Mark(名前)     : 起動の段階ごとの時間(前の Mark から・起動してから)を書く。
//  ・Scope(種類)    : シェーダー・テクスチャ・モデル・アニメ・フォントの合計時間を数える(どのスレッドからでもよい)。
//  ・Report(名前)   : それまでの合計を書いて 0 に戻す(Scene の読み込みが終わった時)。
//  書き出し先は debug_output/load_profile.txt(追記)。開発用のビルドはいつも、Release は環境変数 TPS_LOAD_PROFILE=1 の時だけ。
// -----------------------------
#pragma once

namespace LoadProfiler {

enum class Cat { Shader, Texture, Model, Clip, Font, Count };

void Mark(const char* name);
void Report(const char* label);
void Add(Cat cat, double ms);
double NowMs();

class Scope
{
public:
    explicit Scope(Cat cat) : m_cat(cat), m_start(NowMs()) {}
    ~Scope() { Add(m_cat, NowMs() - m_start); }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Cat m_cat;
    double m_start;
};

}
