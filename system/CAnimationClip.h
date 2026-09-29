#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "CAnimationCurve.h"
#include "transform.h"

// =============================================================
//  CAnimationClip : 自作アニメーション1本（授業のキーフレームアニメーションを移植）
//
//  授業版は「16関節 × 9チャンネル」の固定配列だったが、
//  TPSBuildAction では Mixamo のボーン（65本）を「名前」で持つ。
//  キーを打った骨だけを関節として追加するので、実メモリはごくわずか（スパース）。
//
//  値の意味（1関節 9チャンネル）
//    Pos : 位置のずらし量（cm）
//    Rot : 回転のずらし量（度。X=ピッチ / Y=ヨー / Z=ロール、骨のローカル軸）
//    Scl : 拡大率（1 = そのまま）
//  「ずらし量」をどこに足すかは BlendMode で決める（再生側で使う）。
// =============================================================
class CAnimationClip
{
public:
    enum class Channel : int
    {
        PosX, PosY, PosZ,
        RotX, RotY, RotZ,
        SclX, SclY, SclZ,
        Count               // 9
    };

    // 再生中の Mixamo の姿勢に対して、どう重ねるか
    enum class BlendMode : uint8_t
    {
        Additive = 0,   // 今の姿勢にずらし量を足す（歩きながら腕だけ振る、など）
        Override,       // 初期姿勢(Tポーズ)＋ずらし量で置き換える（キーを打った骨だけ）
        Hold,           // 腕（肩・腕・手・指）は待機の1コマ目＋ずらし量で置き換え、ほかの骨は Additive
                        // （建築の構え: 歩いても走っても腕の構えを崩さない）
    };

    static constexpr int CHANNELCOUNT = static_cast<int>(Channel::Count);    // 9

    // 関節ごとの姿勢（関節番号順）
    using Pose = std::vector<SRT>;

public:
    // ---- メタ情報（ファイルにそのまま出す）----
    std::string m_name = "clip";
    float       m_fps = 30.0f;     // 表示とスナップ用。キーの時刻は「秒」で持つ
    float       m_duration = 1.0f; // 秒
    bool        m_loop = false;
    BlendMode   m_blendMode = BlendMode::Additive;
    float       m_fadeInSeconds = 0.08f;   // 再生を始めた時に重みを 0→1 にする時間
    float       m_fadeOutSeconds = 0.12f;  // 終わる時に重みを 1→0 にする時間

public:
    // ---- 関節（ボーン名）----
    int                GetJointCount() const { return static_cast<int>(m_jointNames.size()); }
    const std::string& GetJointName(int joint) const;
    int                FindJoint(const std::string& boneName) const;      // 無ければ -1
    int                FindOrAddJoint(const std::string& boneName);

    // ---- カーブへのアクセス ----
    CAnimationCurve&       Curve(int joint, Channel ch);
    const CAnimationCurve& Curve(int joint, Channel ch) const;

    // ---- 評価 ----
    // 時刻 time の全関節の値を作る。キーが無いチャンネルは既定値（ずらし 0 / 拡大 1）。
    void Evaluate(float time, Pose& outPose) const;
    SRT  EvaluateJoint(float time, int joint) const;

    // ---- キーの打ち込み ----
    void SetKeyFromSRT(float time, int joint, const SRT& srt);   // 1関節ぶん（9ch）

    // ---- キーの削除 ----
    void RemoveKeysAt(float time, int joint, float eps = 1e-4f); // 指定関節の9ch
    void RemoveKeysAtAllJoints(float time, float eps = 1e-4f);
    void ClearJoint(int joint);
    void Clear();

    // ---- 問い合わせ（UI 用）----
    bool  HasKeyAt(float time, int joint, float eps = 1e-4f) const;
    bool  JointHasKeys(int joint) const;
    int   GetTotalKeyCount() const;
    float CalcDurationFromKeys() const;   // 最後のキーの時刻（キーが無ければ 0）

    // キーのある時刻を集めて昇順・重複なしで返す（タイムラインの◆表示用）
    // joint に関節番号を渡すとその関節だけ、-1 を渡すと全関節
    void CollectKeyTimes(std::vector<float>& outTimes, int joint = -1, float eps = 1e-4f) const;

    // 全キーの補間モード / 接線モードをまとめて変える
    void SetInterpAll(InterpMode mode);
    void SetTangentAll(TangentMode mode);

    // ---- SRT と Channel の対応（評価・キー打ち・カーブエディタ・保存で共用）----
    static SRT         DefaultSRT();
    static float       GetComponent(const SRT& srt, Channel ch);
    static void        SetComponent(SRT& srt, Channel ch, float value);
    static const char* ChannelName(Channel ch);

private:
    bool IsValidJoint(int joint) const { return joint >= 0 && joint < GetJointCount(); }

    std::vector<std::string> m_jointNames;
    std::vector<std::array<CAnimationCurve, CHANNELCOUNT>> m_curves;
};
