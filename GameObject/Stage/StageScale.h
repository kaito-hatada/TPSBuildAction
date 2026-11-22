#pragma once

// -----------------------------
//  ステージの大きさの倍率(2026-11-22 依頼者確定。docs/第3回審査会/ステージの倍率.md)。
//  ステージのファイル(配置と objects)は、いつも「グリッド 90・1段の高さ 90」の数で書く。
//  読み込む時に、横(x・z)は 今のグリッド ÷ 90、縦(y)は 今の1段の高さ ÷ 90 を掛けて置き、
//  保存する時は逆に割ってから書く(どのグリッドで調整しても、ファイルの数はずれない)。
//  倍率を掛ける数は、全部この1か所の関数を通す(通らない数が残らないように)。
// -----------------------------

#include <string>

#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Stage/StageObjects.h"

namespace StageScale
{
constexpr float kAuthoredGrid = 90.0f;   // ステージのファイルを作った時のグリッド
constexpr float kAuthoredRise = 90.0f;   // ステージのファイルを作った時の1段の高さ

struct Factor
{
    float h = 1.0f;   // 横(x・z)
    float v = 1.0f;   // 縦(y)
    bool snap = false;   // true = 掛けた後をファイルの数(小数4桁)へ丸める(Inverse で作る。ファイルへ戻す時)

    bool IsIdentity() const;
    Factor Inverse() const;
    bool operator==(const Factor& other) const;
    bool operator!=(const Factor& other) const { return !(*this == other); }
    // 位置(x・z は横、y は縦)。
    Vector3 Point(const Vector3& p) const;
};

// 今のグリッドと1段の高さから倍率を作る。
Factor FromGrid(float gridSize, float levelHeight);

// ステージのピース1つ。種類ごとに、マスの大きさに合わせる(床・壁の厚みはそのまま)。
//  壁: 位置・幅(横)・高さ(縦)。床: 上面の高さを縦で合わせ、厚みはそのまま。階段: 位置・幅・奥行き。
//  復活の範囲(印)は箱として全部の向きに掛け、復活地点も掛ける。
void ScalePlacement(BuildingPiecePlacement& placement, const Factor& factor);

// ステージオブジェクトの全部の位置・長さ・高さ・速さ(秒で測る時間・画面の位置・文字の大きさ・マスの番号は変えない)。
void ScaleObjects(StageObjectSet& set, const Factor& factor);

// やることリストの行の条件(done)の中の「area:x,y,z..x,y,z」の箱だけを掛ける(| でつないだほかの条件はそのまま)。
std::string ScaleDoneText(const std::string& done, const Factor& factor);
}
