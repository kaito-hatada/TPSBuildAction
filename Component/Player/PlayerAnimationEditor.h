#pragma once

// -----------------------------
//  自作アニメーション（キーフレーム）の編集ウィンドウ。Debug/Develop 限定。
//  授業のキーフレームアニメーション（CAnimationClip / CCurveEditor）を、
//  Player の Mixamo の骨に対して使えるようにしたもの。
//  クリップの中身は PlayerAnimationComponent が持ち、このクラスは画面と操作だけを受け持つ。
// -----------------------------

#include <memory>
#include <string>
#include <vector>

#include "system/BuildConfig.h"

class PlayerAnimationComponent;
class CAnimationClip;
class CCurveEditor;

#if GAME_ENABLE_DEBUG_UI

class PlayerAnimationEditor
{
public:
    explicit PlayerAnimationEditor(PlayerAnimationComponent& owner);
    ~PlayerAnimationEditor();

    // ウィンドウの Begin / End までこの中で行う。
    // keepOnTop: ステージエディタの時に true（画面いっぱいのパネルの後ろに隠れないよう最前面に出す）
    void Draw(bool keepOnTop = false);

    // 次の Draw でウィンドウを開き、クリップと再生ヘッドを選ぶ（AI 検証の台本 ANIM_EDITOR_OPEN 用）
    //  openBodyPartCombo: 部位のプルダウンも開いた状態にする（一覧が隠れないかの確認用）
    void RequestOpen(const std::string& clipName, float time, bool openBodyPartCombo = false);

    // 取り消し(Ctrl+Z) / やり直し(Ctrl+Y)。戻せた時は true。
    bool Undo();
    bool Redo();
    int GetUndoCount() const { return static_cast<int>(m_undoStack.size()); }
    int GetRedoCount() const { return static_cast<int>(m_redoStack.size()); }

    // Animation Editor かカーブエディタの窓にキーボードのフォーカスがあるか（前のフレームの状態）。
    // true の間は、ステージエディタの Ctrl+Z / Ctrl+Y を動かさない（アニメーション側の取り消しに使う）。
    static bool HasKeyboardFocus() { return s_hasKeyboardFocus; }

    // AI 検証用: 取り消し / やり直しの仕組みを、選んでいるクリップで確かめて元に戻す。失敗した時は理由を返す。
    std::string RunUndoSelfTest();

    // -----------------------------
    //  コマ（ある時刻の、全部の骨のキー）の操作（9/28 依頼者指定）。
    //  コピー / 切り取り → 貼り付けで別のコマへ写す・移す。コマを消す・チェックしたコマだけ残して消す。
    //  画面からは確認ダイアログを通してから行う。中身の変更は取り消し(Ctrl+Z)で戻せる。
    // -----------------------------
    // 指定時刻のキーを控える（cut=true なら貼り付けた時に元のコマのキーを消す）。キーが無ければ false。
    bool CopyFrame(const CAnimationClip& clip, float time, bool cut);
    // 控えたキーを targetTime に書く。書いたキーの数を返す。
    int PasteFrame(CAnimationClip& clip, float targetTime);
    // 指定した時刻のコマ（全部の骨のキー）を消す。消したキーの数を返す。
    int DeleteFrames(CAnimationClip& clip, const std::vector<float>& times);

    // AI 検証用: コマの操作と「腰」を、選んでいるクリップの写しで確かめる。失敗した時は理由を返す。
    std::string RunFrameOpsSelfTest();

    // AI 検証用: 次の Draw で、ボタンを押したのと同じコマの操作をする（copy / cut / paste / delete は確認ダイアログを出すところまで・ok / cancel でダイアログのボタン・undo で取り消し）
    void DebugRequestFrameAction(const std::string& action, float time)
    {
        m_debugFrameAction = action;
        m_debugFrameTime = time;
    }
    // AI 検証用: 編集する骨を選ぶ（例: Waist / mixamorig:RightLeg）
    void DebugSelectBone(const std::string& boneName) { m_boneName = boneName; }

private:
    void DrawWindows(bool keepOnTop);
    void DrawClipSection();
    void DrawPlaybackSection(CAnimationClip& clip);
    void DrawFrameSection(CAnimationClip& clip);

    // ← / → のコマ送り: 前(-1) / 次(+1) のキーのあるコマへ移る（端では止まる）。移ったら true。
    bool StepToKeyFrame(const CAnimationClip& clip, int direction);

    // 今の再生ヘッドの時刻（近くにキーのあるコマがあれば、そのコマの時刻に合わせる）
    float SnapToKeyTime(const CAnimationClip& clip, float time) const;
    // 確認ダイアログに出す説明を作る
    std::string DescribePaste(const CAnimationClip& clip, float targetTime) const;
    std::string DescribeDelete(const CAnimationClip& clip, const std::vector<float>& times) const;
    void DrawBoneSection(CAnimationClip& clip);
    void DrawKeySection(CAnimationClip& clip);

    // プレビューの状態を Player の重ね再生へ反映する
    void ApplyPreview(CAnimationClip* clip);

    bool SaveClip(const CAnimationClip& clip);

    // このフレームでクリップが変わっていたら、変わる前の状態を取り消し用に積む。
    // ドラッグ中は押してから離すまでを1回の操作として、最初の1回だけ積む。
    void RecordUndoIfChanged(int clipIndex, const CAnimationClip& before);
    void ClearUndoHistory();

    struct UndoEntry
    {
        int clipIndex = 0;
        std::unique_ptr<CAnimationClip> clip;
    };

    PlayerAnimationComponent& m_owner;
    std::unique_ptr<CCurveEditor> m_curveEditor;

    int m_clipIndex = 0;
    std::string m_boneName = "mixamorig:RightArm";
    int m_bodyPartIndex = 1;    // 骨の選択の1段目（部位）。1 = 右腕
    char m_boneFilter[64] = {};
    char m_newClipName[64] = "NewClip";

    bool m_preview = true;      // エディタで時間を決めてキャラに見せる
    bool m_playing = false;     // プレビューの再生中
    float m_time = 0.0f;        // 再生ヘッド（秒）
    bool m_showCurveEditor = true;
    bool m_openRequested = false;
    int m_openBodyPartComboDelayFrames = 0;   // 0 より大きい間は数えて、0 になった時に部位のプルダウンを開く（AI 検証用）
    std::string m_status;

    std::vector<UndoEntry> m_undoStack;
    std::vector<UndoEntry> m_redoStack;
    bool m_editGestureOpen = false;   // ドラッグなどの1回の操作の途中
    bool m_skipUndoRecordThisFrame = false;   // 取り消し・やり直し・クリップの作成/読み直しをしたフレーム

    // コマの控え（コピー / 切り取り）
    struct FrameKey
    {
        std::string bone;
        int channel = 0;
        float value = 0.0f;
        int interp = 0;     // InterpMode
        int tangent = 0;    // TangentMode
        float inTangent = 0.0f;
        float outTangent = 0.0f;
    };
    struct FrameClipboard
    {
        bool valid = false;
        bool cut = false;
        std::string clipName;
        float time = 0.0f;
        std::vector<FrameKey> keys;
    };
    FrameClipboard m_frameClipboard;

    // 確認ダイアログを待っている操作
    enum class FrameAction { None, Paste, Delete };
    FrameAction m_pendingFrameAction = FrameAction::None;
    float m_pendingTargetTime = 0.0f;
    std::vector<float> m_pendingDeleteTimes;
    std::string m_pendingSummary;
    bool m_openFrameConfirm = false;
    char m_frameShortcut = 0;           // Ctrl+C / X / V を押したフレーム（'C' / 'X' / 'V'）
    int m_frameStep = 0;                // ← / → を押したフレーム（-1 / +1）
    std::vector<float> m_bulkDropTimes; // 一括で消す時に「残す」のチェックを外したコマ
    std::string m_debugFrameAction;     // AI 検証用（DebugRequestFrameAction）
    float m_debugFrameTime = 0.0f;

    static inline bool s_hasKeyboardFocus = false;
};

#else

class PlayerAnimationEditor
{
public:
    static bool HasKeyboardFocus() { return false; }
};

#endif
