#pragma once

// -----------------------------
//  自作アニメーション（キーフレーム）の編集ウィンドウ。Debug/Develop 限定。
//  授業のキーフレームアニメーション（CAnimationClip / CCurveEditor）を、
//  Player の Mixamo の骨に対して使えるようにしたもの。
//  クリップの中身は PlayerAnimationComponent が持ち、このクラスは画面と操作だけを受け持つ。
// -----------------------------

#include <memory>
#include <string>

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

private:
    void DrawClipSection();
    void DrawPlaybackSection(CAnimationClip& clip);
    void DrawBoneSection(CAnimationClip& clip);
    void DrawKeySection(CAnimationClip& clip);

    // プレビューの状態を Player の重ね再生へ反映する
    void ApplyPreview(CAnimationClip* clip);

    bool SaveClip(const CAnimationClip& clip);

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
};

#else

class PlayerAnimationEditor
{
};

#endif
