// -----------------------------
//  演出だけで使うカメラ(ステージ開始でゴールを見せる、など)。
//  キー(位置・注視点・着く時刻)の並びをなめらかにつないで動く。説明は CueCamera.h。
// -----------------------------

#include "system/Camera/CueCamera.h"

#include <algorithm>

namespace
{
float SmoothStep01(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * (3.0f - 2.0f * x);
}

// Catmull-Rom(キーの点を必ず通る曲線)。p1→p2 の区間を t(0..1)で求める。
Vector3 CatmullRom(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3, float t)
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return (p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2
        + (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f;
}
}

void CueCamera::SetKeys(const std::vector<Key>& keys)
{
    m_keys = keys;
    // 時刻は前のキーより後にそろえる(同じ時刻のキーは少しだけずらす)。
    for (std::size_t i = 1; i < m_keys.size(); ++i) {
        m_keys[i].time = std::max(m_keys[i].time, m_keys[i - 1].time + 0.001f);
    }
    Evaluate(0.0f);
}

float CueCamera::GetDuration() const
{
    return m_keys.empty() ? 0.0f : m_keys.back().time;
}

void CueCamera::Evaluate(float seconds)
{
    if (m_keys.empty()) {
        return;
    }
    if (m_keys.size() == 1 || seconds <= m_keys.front().time) {
        m_position = m_keys.front().position;
        m_lookat = m_keys.front().lookat;
        return;
    }
    if (seconds >= m_keys.back().time) {
        m_position = m_keys.back().position;
        m_lookat = m_keys.back().lookat;
        return;
    }
    std::size_t i = 0;
    while (i + 1 < m_keys.size() && seconds > m_keys[i + 1].time) {
        ++i;
    }
    const Key& k1 = m_keys[i];
    const Key& k2 = m_keys[i + 1];
    const Key& k0 = (i > 0) ? m_keys[i - 1] : k1;
    const Key& k3 = (i + 2 < m_keys.size()) ? m_keys[i + 2] : k2;
    const float span = std::max(0.001f, k2.time - k1.time);
    // 区間ごとに着く時に減速する(止まる所で急に止まらない)。
    const float t = SmoothStep01((seconds - k1.time) / span);
    m_position = CatmullRom(k0.position, k1.position, k2.position, k3.position, t);
    m_lookat = k1.lookat + (k2.lookat - k1.lookat) * t;
}
