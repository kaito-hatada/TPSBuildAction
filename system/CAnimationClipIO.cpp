#include "CAnimationClipIO.h"
#include <algorithm>
#include <fstream>
#include <sstream>
#include <unordered_map>

namespace
{
const char* InterpToString(InterpMode mode)
{
    switch (mode) {
    case InterpMode::Step:    return "Step";
    case InterpMode::Linear:  return "Linear";
    case InterpMode::Hermite: return "Hermite";
    }
    return "Linear";
}

InterpMode InterpFromString(const std::string& s)
{
    if (s == "Step")    return InterpMode::Step;
    if (s == "Hermite") return InterpMode::Hermite;
    return InterpMode::Linear;
}

const char* TangentToString(TangentMode mode)
{
    switch (mode) {
    case TangentMode::Auto:   return "Auto";
    case TangentMode::Flat:   return "Flat";
    case TangentMode::Linear: return "Linear";
    case TangentMode::Free:   return "Free";
    case TangentMode::Broken: return "Broken";
    }
    return "Auto";
}

TangentMode TangentFromString(const std::string& s)
{
    if (s == "Flat")   return TangentMode::Flat;
    if (s == "Linear") return TangentMode::Linear;
    if (s == "Free")   return TangentMode::Free;
    if (s == "Broken") return TangentMode::Broken;
    return TangentMode::Auto;
}

int ChannelFromString(const std::string& s)
{
    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c) {
        if (s == CAnimationClip::ChannelName(static_cast<CAnimationClip::Channel>(c))) {
            return c;
        }
    }
    return -1;
}

// "key=value key=value ..." を辞書にする（先頭の語はコマンド名として返す）
std::string ParseLine(const std::string& line, std::unordered_map<std::string, std::string>& out)
{
    out.clear();
    std::istringstream stream(line);
    std::string command;
    stream >> command;

    std::string token;
    while (stream >> token) {
        const size_t eq = token.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        out[token.substr(0, eq)] = token.substr(eq + 1);
    }
    return command;
}

float ToFloat(const std::unordered_map<std::string, std::string>& kv, const char* key, float fallback)
{
    const auto it = kv.find(key);
    if (it == kv.end()) {
        return fallback;
    }
    try {
        return std::stof(it->second);
    }
    catch (...) {
        return fallback;
    }
}

std::string ToString(const std::unordered_map<std::string, std::string>& kv, const char* key, const std::string& fallback)
{
    const auto it = kv.find(key);
    return (it == kv.end()) ? fallback : it->second;
}
}

namespace CAnimationClipIO
{
bool Save(const CAnimationClip& clip, const std::string& fileName)
{
    std::ofstream file(fileName, std::ios::trunc);
    if (!file) {
        return false;
    }

    file << "# TPSBuildAction custom animation clip v1\n";
    file << "CLIP name=" << clip.m_name
        << " fps=" << clip.m_fps
        << " duration=" << clip.m_duration
        << " loop=" << (clip.m_loop ? 1 : 0)
        << " blend=" << (clip.m_blendMode == CAnimationClip::BlendMode::Override ? "Override"
                         : clip.m_blendMode == CAnimationClip::BlendMode::Hold ? "Hold" : "Additive")
        << " fadeIn=" << clip.m_fadeInSeconds
        << " fadeOut=" << clip.m_fadeOutSeconds
        << '\n';

    for (int j = 0; j < clip.GetJointCount(); ++j) {
        for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c) {
            const auto ch = static_cast<CAnimationClip::Channel>(c);
            const CAnimationCurve& curve = clip.Curve(j, ch);
            for (int k = 0; k < curve.GetKeyCount(); ++k) {
                const CKeyframe& key = curve.GetKey(k);
                file << "KEY bone=" << clip.GetJointName(j)
                    << " ch=" << CAnimationClip::ChannelName(ch)
                    << " t=" << key.time
                    << " v=" << key.value
                    << " in=" << key.inTangent
                    << " out=" << key.outTangent
                    << " interp=" << InterpToString(key.interp)
                    << " tangent=" << TangentToString(key.tangent)
                    << '\n';
            }
        }
    }
    return static_cast<bool>(file);
}

bool Load(const std::string& fileName, CAnimationClip& outClip)
{
    std::ifstream file(fileName);
    if (!file) {
        return false;
    }

    CAnimationClip clip;
    std::unordered_map<std::string, std::string> kv;
    std::string line;
    bool hasHeader = false;

    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty() || line[0] == '#') {
            continue;
        }

        const std::string command = ParseLine(line, kv);
        if (command == "CLIP") {
            hasHeader = true;
            clip.m_name = ToString(kv, "name", clip.m_name);
            clip.m_fps = std::clamp(ToFloat(kv, "fps", clip.m_fps), 1.0f, 240.0f);
            clip.m_duration = std::clamp(ToFloat(kv, "duration", clip.m_duration), 0.01f, 60.0f);
            clip.m_loop = ToFloat(kv, "loop", 0.0f) != 0.0f;
            const std::string blend = ToString(kv, "blend", "Additive");
            clip.m_blendMode = (blend == "Override") ? CAnimationClip::BlendMode::Override
                : (blend == "Hold") ? CAnimationClip::BlendMode::Hold
                : CAnimationClip::BlendMode::Additive;
            clip.m_fadeInSeconds = std::clamp(ToFloat(kv, "fadeIn", clip.m_fadeInSeconds), 0.0f, 5.0f);
            clip.m_fadeOutSeconds = std::clamp(ToFloat(kv, "fadeOut", clip.m_fadeOutSeconds), 0.0f, 5.0f);
        }
        else if (command == "KEY") {
            const std::string bone = ToString(kv, "bone", "");
            const int channel = ChannelFromString(ToString(kv, "ch", ""));
            if (bone.empty() || channel < 0) {
                continue;
            }

            const int joint = clip.FindOrAddJoint(bone);
            CAnimationCurve& curve = clip.Curve(joint, static_cast<CAnimationClip::Channel>(channel));
            const int index = curve.SetKey(ToFloat(kv, "t", 0.0f), ToFloat(kv, "v", 0.0f));
            CKeyframe& key = curve.GetKey(index);
            key.interp = InterpFromString(ToString(kv, "interp", "Linear"));
            key.tangent = TangentFromString(ToString(kv, "tangent", "Auto"));
            key.inTangent = ToFloat(kv, "in", 0.0f);
            key.outTangent = ToFloat(kv, "out", 0.0f);
        }
    }

    if (!hasHeader) {
        return false;
    }

    // 手動の接線（Free/Broken）はファイルの値のまま、自動の接線は全キーが揃ってから計算し直す
    for (int j = 0; j < clip.GetJointCount(); ++j) {
        for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c) {
            CAnimationCurve& curve = clip.Curve(j, static_cast<CAnimationClip::Channel>(c));
            for (int k = 0; k < curve.GetKeyCount(); ++k) {
                curve.RefreshTangents(k);
            }
        }
    }

    outClip = std::move(clip);
    return true;
}
}
