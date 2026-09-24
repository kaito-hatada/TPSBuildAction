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

private:
    void DrawWindows(bool keepOnTop);
    void DrawClipSection();
    void DrawPlaybackSection(CAnimationClip& clip);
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

    static inline bool s_hasKeyboardFocus = false;
};

#else

class PlayerAnimationEditor
{
public:
    static bool HasKeyboardFocus() { return false; }
};

#endif
