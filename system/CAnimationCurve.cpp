#include "CAnimationCurve.h"
#include <algorithm>
#include <cassert>
#include <cmath>

// =============================================================
//  CAnimationCurve : 1本のスカラーカーブ（時刻 → 値）
//
//  【不変条件】
//    ・m_keys は time について常に昇順
//    ・同じ時刻のキーは 2 つ以上存在しない
//    この 2 つを壊さないことが、このクラスの全メンバの責任。
//    壊れると Evaluate() の二分探索が正しく動かなくなる。
// =============================================================

namespace {

    // -------------------------------------------------------------
    //  3次エルミート補間（段階②で使用）
    //
    //    u  = 区間内の正規化位置 (0..1)
    //    dt = 区間の長さ（秒）
    //
    //    h00(u) =  2u^3 - 3u^2 + 1
    //    h10(u) =   u^3 - 2u^2 + u
    //    h01(u) = -2u^3 + 3u^2
    //    h11(u) =   u^3 -  u^2
    //
    //  ★ 接線に dt を掛けるのを忘れないこと。
    //    接線は「値 / 秒」という単位で保存してあるので、
    //    正規化された u 空間へ持ち込むときに区間長を掛ける必要がある。
    //    ここを忘れると「キーの間隔を変えた瞬間にカーブの形が壊れる」
    //    という、実装者が必ず一度は踏むバグになる。
    // -------------------------------------------------------------
    float EvaluateHermite(const CKeyframe& k0, const CKeyframe& k1, float dt, float u)
    {
        const float u2 = u * u;
        const float u3 = u2 * u;

        const float h00 = 2.0f * u3 - 3.0f * u2 + 1.0f;
        const float h10 = u3 - 2.0f * u2 + u;
        const float h01 = -2.0f * u3 + 3.0f * u2;
        const float h11 = u3 - u2;

        return h00 * k0.value
            + h10 * dt * k0.outTangent
            + h01 * k1.value
            + h11 * dt * k1.inTangent;
    }

} // namespace


// =============================================================
//  参照系
// =============================================================

int CAnimationCurve::GetKeyCount() const
{
    return static_cast<int>(m_keys.size());
}

const CKeyframe& CAnimationCurve::GetKey(int i) const
{
    assert(i >= 0 && i < static_cast<int>(m_keys.size()) && "CAnimationCurve::GetKey : 範囲外");
    return m_keys[i];
}

// 非 const 版。値や接線を外から書き換えたあとは、
// 呼び出し側が RefreshTangents(i) を呼ぶこと（自動では追従しない）。
CKeyframe& CAnimationCurve::GetKey(int i)
{
    assert(i >= 0 && i < static_cast<int>(m_keys.size()) && "CAnimationCurve::GetKey : 範囲外");
    return m_keys[i];
}


// =============================================================
//  探索
// =============================================================

// time を挟む「左側」のキー番号を返す。
//   ・キーが無い                     → -1
//   ・time が先頭のキーより前         → -1
//   ・time が末尾のキー以降           → 最後の番号
//
// 線形探索でも書けるが、キーが増えると O(N) になる。
// std::upper_bound による二分探索で O(log N)。
int CAnimationCurve::FindSegment(float time) const
{
    if (m_keys.empty()) return -1;

    // time より「大きい」時刻を持つ最初のキーを探す
    auto it = std::upper_bound(
        m_keys.begin(), m_keys.end(), time,
        [](float t, const CKeyframe& k) { return t < k.time; });

    // その 1 つ手前が「左側のキー」
    return static_cast<int>(it - m_keys.begin()) - 1;
}

// time とほぼ同じ時刻のキーを探す。無ければ -1。
//
// ★ time の完全一致（==）で比較してはいけない。
//   float の丸め誤差で「同じつもりの時刻」が一致しないため、
//   0.5 のつもりが 0.4999999 になってキーが二重に増える事故が起きる。
int CAnimationCurve::FindKeyIndexAt(float time, float eps) const
{
    if (m_keys.empty()) return -1;

    // time 以上の最初のキー
    auto it = std::lower_bound(
        m_keys.begin(), m_keys.end(), time,
        [](const CKeyframe& k, float t) { return k.time < t; });

    const int i = static_cast<int>(it - m_keys.begin());
    const int n = static_cast<int>(m_keys.size());

    // その位置と、1 つ手前の両方を確かめる
    if (i < n && std::fabs(m_keys[i].time - time) <= eps)     return i;
    if (i > 0 && std::fabs(m_keys[i - 1].time - time) <= eps) return i - 1;

    return -1;
}


// =============================================================
//  評価
// =============================================================

float CAnimationCurve::Evaluate(float time, float defaultValue) const
{
    // キーが 1 本も無い＝このチャンネルはアニメートされていない。
    // バインドポーズの値をそのまま返す（スパース設計の要）。
    if (m_keys.empty()) return defaultValue;

    if (m_keys.size() == 1) return m_keys[0].value;

    // 範囲外はクランプ（端の値を保持する＝コンスタント外挿）
    if (time <= m_keys.front().time) return m_keys.front().value;
    if (time >= m_keys.back().time)  return m_keys.back().value;

    const int i = FindSegment(time);

    // 上のクランプを通っているので i は 0 以上、i+1 は必ず存在する。
    // 念のための保険。
    if (i < 0)                                     return m_keys.front().value;
    if (i + 1 >= static_cast<int>(m_keys.size()))  return m_keys.back().value;

    const CKeyframe& k0 = m_keys[i];
    const CKeyframe& k1 = m_keys[i + 1];

    const float dt = k1.time - k0.time;
    if (dt <= 0.0f) return k0.value;                // 0除算よけ（不変条件が守られていれば来ない）

    const float u = (time - k0.time) / dt;          // 0..1

    // 補間モードは「左側のキー」のものを見る
    // ＝ そのキーから次のキーまでを、どう繋ぐか
    switch (k0.interp)
    {
    case InterpMode::Step:
        return k0.value;

    case InterpMode::Linear:
        return k0.value + (k1.value - k0.value) * u;

    case InterpMode::Hermite:
        return EvaluateHermite(k0, k1, dt, u);
    }

    return k0.value;
}


// =============================================================
//  編集
// =============================================================

// 同時刻(±eps)にキーがあれば値を上書き、無ければ挿入する。
// 戻り値はそのキーの番号。
int CAnimationCurve::SetKey(float time, float value, float eps)
{
    // --- 既存キーの上書き ---
    const int found = FindKeyIndexAt(time, eps);
    if (found >= 0)
    {
        // 時刻は動かさない。既にそこにあるキーの位置を尊重する
        // （0.4999 と 0.5 を行き来してキーがじわじわズレるのを防ぐ）
        m_keys[found].value = value;

        // 値が変われば Auto 接線は自分と両隣で変わる
        for (int k = found - 1; k <= found + 1; ++k)
            if (k >= 0 && k < static_cast<int>(m_keys.size())) RefreshTangents(k);

        return found;
    }

    // --- 新規挿入 ---
    // 挿入位置＝ time より後ろの最初のキーの位置（昇順が保たれる）
    auto it = std::upper_bound(
        m_keys.begin(), m_keys.end(), time,
        [](float t, const CKeyframe& k) { return t < k.time; });

    const int index = static_cast<int>(it - m_keys.begin());

    CKeyframe key;
    key.time = time;
    key.value = value;

    // 補間・接線モードは隣のキーから引き継ぐ。
    // （Step に設定したカーブに続けてキーを打ったのに、
    //   新しいキーだけ Linear に戻る、という気持ち悪さを避ける）
    if (index > 0)
    {
        key.interp = m_keys[index - 1].interp;
        key.tangent = m_keys[index - 1].tangent;
    }
    else if (!m_keys.empty())
    {
        key.interp = m_keys[0].interp;
        key.tangent = m_keys[0].tangent;
    }

    m_keys.insert(m_keys.begin() + index, key);

    // 挿入したキーと、その両隣の接線を更新
    for (int k = index - 1; k <= index + 1; ++k)
        if (k >= 0 && k < static_cast<int>(m_keys.size())) RefreshTangents(k);

    return index;
}

void CAnimationCurve::RemoveKey(int index)
{
    if (index < 0 || index >= static_cast<int>(m_keys.size())) return;

    m_keys.erase(m_keys.begin() + index);

    // 削除によって新しく隣り合った 2 つを更新する。
    // 消した位置には後ろのキーが詰められているので、
    // 更新すべきは index-1 と index。
    for (int k = index - 1; k <= index; ++k)
        if (k >= 0 && k < static_cast<int>(m_keys.size())) RefreshTangents(k);
}


// =============================================================
//  接線の再計算（段階②）
//
//  ★ キーを追加・削除・移動したら、必ず
//    「自分」と「両隣」の 3 つを更新すること。
//    Auto は前後のキーに依存しているので、
//    自分だけ更新すると隣のカーブが追従せずズレる。
// =============================================================
void CAnimationCurve::RefreshTangents(int index)
{
    if (index < 0 || index >= static_cast<int>(m_keys.size())) return;

    CKeyframe& k = m_keys[index];

    const CKeyframe* prev = (index > 0)
        ? &m_keys[index - 1] : nullptr;
    const CKeyframe* next = (index + 1 < static_cast<int>(m_keys.size()))
        ? &m_keys[index + 1] : nullptr;

    switch (k.tangent)
    {
        // -------- 傾き 0。山や谷（＝折り返し点）を作りたいとき --------
    case TangentMode::Flat:
        k.inTangent = 0.0f;
        k.outTangent = 0.0f;
        break;

        // -------- 前後のキーから自動計算（Catmull-Rom） --------
    case TangentMode::Auto:
    {
        if (prev && next)
        {
            // 前後 2 点を結んだ直線の傾きを、そのまま接線にする
            const float dt = next->time - prev->time;
            k.inTangent = k.outTangent =
                (dt > 0.0f) ? (next->value - prev->value) / dt : 0.0f;
        }
        else if (next)          // 先頭のキー：次のキーへの直線の傾き
        {
            const float dt = next->time - k.time;
            k.inTangent = k.outTangent =
                (dt > 0.0f) ? (next->value - k.value) / dt : 0.0f;
        }
        else if (prev)          // 末尾のキー：前のキーからの直線の傾き
        {
            const float dt = k.time - prev->time;
            k.inTangent = k.outTangent =
                (dt > 0.0f) ? (k.value - prev->value) / dt : 0.0f;
        }
        else                    // キーが 1 本しかない
        {
            k.inTangent = k.outTangent = 0.0f;
        }
        break;
    }

    // -------- 隣のキーへ向かう直線の傾き（左右で別々） --------
    case TangentMode::Linear:
    {
        if (prev)
        {
            const float dt = k.time - prev->time;
            k.inTangent = (dt > 0.0f) ? (k.value - prev->value) / dt : 0.0f;
        }
        else
        {
            k.inTangent = 0.0f;
        }

        if (next)
        {
            const float dt = next->time - k.time;
            k.outTangent = (dt > 0.0f) ? (next->value - k.value) / dt : 0.0f;
        }
        else
        {
            k.outTangent = 0.0f;
        }
        break;
    }

    // -------- 手動。ユーザがハンドルで決めた値なので触らない --------
    case TangentMode::Free:      // in と out の連動は UI 側（ドラッグ中）で行う
    case TangentMode::Broken:    // in と out は独立
        break;
    }
}
