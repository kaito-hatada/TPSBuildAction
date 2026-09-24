#include "CAnimationClip.h"
#include <algorithm>
#include <cmath>

// =============================================================
//  関節（ボーン名）
// =============================================================

const std::string& CAnimationClip::GetJointName(int joint) const
{
    static const std::string kEmpty;
    return IsValidJoint(joint) ? m_jointNames[joint] : kEmpty;
}

int CAnimationClip::FindJoint(const std::string& boneName) const
{
    for (int j = 0; j < GetJointCount(); ++j) {
        if (m_jointNames[j] == boneName) {
            return j;
        }
    }
    return -1;
}

int CAnimationClip::FindOrAddJoint(const std::string& boneName)
{
    const int found = FindJoint(boneName);
    if (found >= 0) {
        return found;
    }
    m_jointNames.push_back(boneName);
    m_curves.emplace_back();
    return GetJointCount() - 1;
}

// =============================================================
//  カーブへのアクセス
//  範囲外は空のカーブを返す（授業版の assert の代わり。ゲーム中に落とさない）
// =============================================================

CAnimationCurve& CAnimationClip::Curve(int joint, Channel ch)
{
    static CAnimationCurve dummy;
    if (!IsValidJoint(joint)) {
        dummy = CAnimationCurve{};
        return dummy;
    }
    return m_curves[joint][static_cast<int>(ch)];
}

const CAnimationCurve& CAnimationClip::Curve(int joint, Channel ch) const
{
    static const CAnimationCurve dummy;
    if (!IsValidJoint(joint)) {
        return dummy;
    }
    return m_curves[joint][static_cast<int>(ch)];
}

// =============================================================
//  SRT と Channel の対応（対応表は 1 つだけ）
// =============================================================

SRT CAnimationClip::DefaultSRT()
{
    SRT srt;
    srt.pos = Vector3(0.0f, 0.0f, 0.0f);
    srt.rot = Vector3(0.0f, 0.0f, 0.0f);
    srt.scale = Vector3(1.0f, 1.0f, 1.0f);
    return srt;
}

float CAnimationClip::GetComponent(const SRT& s, Channel ch)
{
    switch (ch)
    {
    case Channel::PosX: return s.pos.x;
    case Channel::PosY: return s.pos.y;
    case Channel::PosZ: return s.pos.z;
    case Channel::RotX: return s.rot.x;
    case Channel::RotY: return s.rot.y;
    case Channel::RotZ: return s.rot.z;
    case Channel::SclX: return s.scale.x;
    case Channel::SclY: return s.scale.y;
    case Channel::SclZ: return s.scale.z;
    default: break;
    }
    return 0.0f;
}

void CAnimationClip::SetComponent(SRT& s, Channel ch, float v)
{
    switch (ch)
    {
    case Channel::PosX: s.pos.x = v; break;
    case Channel::PosY: s.pos.y = v; break;
    case Channel::PosZ: s.pos.z = v; break;
    case Channel::RotX: s.rot.x = v; break;
    case Channel::RotY: s.rot.y = v; break;
    case Channel::RotZ: s.rot.z = v; break;
    case Channel::SclX: s.scale.x = v; break;
    case Channel::SclY: s.scale.y = v; break;
    case Channel::SclZ: s.scale.z = v; break;
    default: break;
    }
}

const char* CAnimationClip::ChannelName(Channel ch)
{
    static const char* names[CHANNELCOUNT] = {
        "PosX", "PosY", "PosZ",
        "RotX", "RotY", "RotZ",
        "SclX", "SclY", "SclZ",
    };
    const int i = static_cast<int>(ch);
    return (i >= 0 && i < CHANNELCOUNT) ? names[i] : "?";
}

// =============================================================
//  評価
// =============================================================

SRT CAnimationClip::EvaluateJoint(float time, int joint) const
{
    SRT out = DefaultSRT();
    if (!IsValidJoint(joint)) {
        return out;
    }

    // 9チャンネルを機械的に回す。キーが 1 本も無いカーブは既定値をそのまま返す
    for (int c = 0; c < CHANNELCOUNT; ++c)
    {
        const Channel ch = static_cast<Channel>(c);
        const float def = GetComponent(out, ch);
        SetComponent(out, ch, m_curves[joint][c].Evaluate(time, def));
    }
    return out;
}

void CAnimationClip::Evaluate(float time, Pose& outPose) const
{
    outPose.resize(m_jointNames.size());
    for (int j = 0; j < GetJointCount(); ++j) {
        outPose[j] = EvaluateJoint(time, j);
    }
}

// =============================================================
//  キーの打ち込み・削除
// =============================================================

void CAnimationClip::SetKeyFromSRT(float time, int joint, const SRT& srt)
{
    if (!IsValidJoint(joint)) return;

    for (int c = 0; c < CHANNELCOUNT; ++c)
    {
        const Channel ch = static_cast<Channel>(c);
        const int index = m_curves[joint][c].SetKey(time, GetComponent(srt, ch));
        // SetKey は自分と両隣の接線を更新済み
        (void)index;
    }
}

void CAnimationClip::RemoveKeysAt(float time, int joint, float eps)
{
    if (!IsValidJoint(joint)) return;

    for (int c = 0; c < CHANNELCOUNT; ++c)
    {
        const int idx = m_curves[joint][c].FindKeyIndexAt(time, eps);
        if (idx >= 0) m_curves[joint][c].RemoveKey(idx);
    }
}

void CAnimationClip::RemoveKeysAtAllJoints(float time, float eps)
{
    for (int j = 0; j < GetJointCount(); ++j) RemoveKeysAt(time, j, eps);
}

void CAnimationClip::ClearJoint(int joint)
{
    if (!IsValidJoint(joint)) return;
    for (int c = 0; c < CHANNELCOUNT; ++c) m_curves[joint][c] = CAnimationCurve{};
}

void CAnimationClip::Clear()
{
    m_jointNames.clear();
    m_curves.clear();
}

// =============================================================
//  問い合わせ（UI 用）
// =============================================================

bool CAnimationClip::HasKeyAt(float time, int joint, float eps) const
{
    if (!IsValidJoint(joint)) return false;

    for (int c = 0; c < CHANNELCOUNT; ++c)
        if (m_curves[joint][c].FindKeyIndexAt(time, eps) >= 0) return true;

    return false;
}

bool CAnimationClip::JointHasKeys(int joint) const
{
    if (!IsValidJoint(joint)) return false;

    for (int c = 0; c < CHANNELCOUNT; ++c)
        if (!m_curves[joint][c].Empty()) return true;

    return false;
}

int CAnimationClip::GetTotalKeyCount() const
{
    int total = 0;
    for (const auto& joint : m_curves)
        for (const auto& curve : joint)
            total += curve.GetKeyCount();

    return total;
}

float CAnimationClip::CalcDurationFromKeys() const
{
    float last = 0.0f;
    for (const auto& joint : m_curves)
    {
        for (const auto& curve : joint)
        {
            const int n = curve.GetKeyCount();
            if (n > 0) last = std::max(last, curve.GetKey(n - 1).time);
        }
    }
    return last;
}

// キーのある時刻を集めて、昇順・重複なしにして返す。
void CAnimationClip::CollectKeyTimes(std::vector<float>& outTimes, int joint, float eps) const
{
    outTimes.clear();

    const int jbegin = (joint < 0) ? 0 : joint;
    const int jend = (joint < 0) ? GetJointCount() : joint + 1;
    if (jbegin < 0 || jend > GetJointCount()) return;

    for (int j = jbegin; j < jend; ++j)
        for (int c = 0; c < CHANNELCOUNT; ++c)
        {
            const CAnimationCurve& curve = m_curves[j][c];
            for (int k = 0; k < curve.GetKeyCount(); ++k)
                outTimes.push_back(curve.GetKey(k).time);
        }

    std::sort(outTimes.begin(), outTimes.end());

    // ソート済みなので、eps 以内を等しいとみなせば、ほぼ同じ時刻のキーを 1 つにまとめられる
    auto it = std::unique(outTimes.begin(), outTimes.end(),
        [eps](float a, float b) { return std::fabs(a - b) <= eps; });

    outTimes.erase(it, outTimes.end());
}

void CAnimationClip::SetInterpAll(InterpMode mode)
{
    for (auto& joint : m_curves)
        for (auto& curve : joint)
            for (int k = 0; k < curve.GetKeyCount(); ++k)
                curve.GetKey(k).interp = mode;
}

// 全キーの接線モードをまとめて変える。
// 1 周目で全部のモードを決めてから、2 周目で接線を計算する（Auto は隣のキーに依存するため）
void CAnimationClip::SetTangentAll(TangentMode mode)
{
    for (auto& joint : m_curves)
        for (auto& curve : joint)
        {
            for (int k = 0; k < curve.GetKeyCount(); ++k)
                curve.GetKey(k).tangent = mode;

            for (int k = 0; k < curve.GetKeyCount(); ++k)
                curve.RefreshTangents(k);
        }
}
