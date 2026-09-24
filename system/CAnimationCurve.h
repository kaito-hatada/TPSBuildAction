#pragma once
#include <cstdint>
#include <vector>

// 「このキーから次のキーまでを、どう繋ぐか」。左側のキーの値を見る
enum class InterpMode : uint8_t {
    Step = 0,       // 【①】次のキーの直前まで値を保持（カクカク）
    Linear = 1,     // 【①】直線で繋ぐ
    Hermite = 2,    // 【②】3次エルミート曲線（接線を使う）
};

// 接線モード（②で使用。UIが接線を自動計算するためのヒント）
enum class TangentMode : uint8_t {
    Auto = 0,  // 前後のキーから自動計算（Catmull-Rom）
    Flat,      // 傾き 0（山や谷を作りたいとき）
    Linear,    // 隣のキーへ向かう直線の傾き
    Free,      // 手動。in と out を連動（曲線が滑らか）
    Broken,    // 手動。in と out を独立（曲線が折れる）
};

struct CKeyframe {
    float time = 0.0f;         // 秒
    float value = 0.0f;         // このチャンネルの値（角度なら度、位置なら距離）
    float inTangent = 0.0f;    // 【②】左側の傾き（値/秒）
    float outTangent = 0.0f;    // 【②】右側の傾き（値/秒）
    InterpMode  interp = InterpMode::Linear;
    TangentMode tangent = TangentMode::Auto;
};

class CAnimationCurve {
    std::vector<CKeyframe> m_keys;   // 不変条件: time について昇順、同時刻のキーは無い
public:
    bool  Empty() const { 
        return m_keys.empty(); 
    }

    int   GetKeyCount() const;
    const CKeyframe& GetKey(int i) const;
    CKeyframe& GetKey(int i);

    // 値の評価。キーが無ければ defaultValue をそのまま返す（スパース対応）
    float Evaluate(float time, float defaultValue) const;

    // 同時刻(±eps)にキーがあれば上書き、無ければ挿入。戻り値は挿入位置
    int   SetKey(float time, float value, float eps = 1e-4f);
    void  RemoveKey(int index);
    int   FindKeyIndexAt(float time, float eps = 1e-4f) const;   // 無ければ -1

    // time を挟む「左側」のキー番号。time が先頭より前なら -1、末尾以降なら最後の番号
    int   FindSegment(float time) const;
    void  RefreshTangents(int index);   // 【②】Auto/Flat/Linear の再計算（自分と両隣）
};