#pragma once
#include <array>
#include "imgui/imgui.h"      // ImVec2 / ImDrawList
#include "CAnimationClip.h"

// =============================================================
//  CCurveEditor : 段階② カーブエディタ
//
//  ImGui の DrawList だけで作った自前のグラフ編集画面。
//  外部ライブラリ（ImPlot など）は使わない。
//  「座標変換」「当たり判定」「ドラッグ状態の管理」という
//  GUI プログラミングの基礎が全部入っている題材なので、
//  自分で書くこと自体に学習価値がある。
//
//  ★ このクラスはクリップを編集するだけで、スケルトンには触らない。
//    「編集した」という事実だけを Result で呼び出し側に返す。
// =============================================================
class CCurveEditor
{
public:
    // 1フレーム分の操作結果。シーン側がこれを見て動きを決める
    struct Result
    {
        bool  timeChanged = false;   // 再生ヘッドを動かした
        float newTime     = 0.0f;
        bool  curveEdited = false;   // キーや接線を編集した（ポーズの再評価が必要）
    };

    CCurveEditor();

    // ウィンドウの Begin / End までこの中で行う
    Result Draw(CAnimationClip& clip, int joint, float currentTime);

    void RequestFit() { m_fitRequested = true; }

private:
    using Channel = CAnimationClip::Channel;

    // ---- 座標変換（カーブ空間 ⇔ 画面）----
    ImVec2 ToScreen(float t, float v) const;
    void   ToCurve(const ImVec2& s, float& outT, float& outV) const;
    float  PixelsToTime(float px) const;
    float  PixelsToValue(float px) const;

    // ---- 描画の部品 ----
    void DrawToolbar(CAnimationClip& clip, int joint, Result& result);
    void DrawGrid(const CAnimationClip& clip);
    void DrawCurves(const CAnimationClip& clip, int joint);
    void DrawKeysAndHandles(CAnimationClip& clip, int joint);
    void DrawPlayhead(float currentTime);

    // ---- 操作 ----
    void HandleInput(CAnimationClip& clip, int joint, float currentTime, Result& result);
    bool HitTestKey(const CAnimationClip& clip, int joint, const ImVec2& mouse,
                    int& outChannel, int& outKey) const;
    void MoveSelectedKey(CAnimationClip& clip, int joint, float newTime, float newValue);

    void FitView(const CAnimationClip& clip, int joint);

private:
    // ---- 表示範囲（カーブ空間）----
    float m_timeMin = 0.0f;
    float m_timeMax = 2.0f;
    float m_valMin  = -1.0f;
    float m_valMax  =  1.0f;

    // ---- 画面上の描画領域（毎フレーム更新）----
    ImVec2 m_plotPos { 0, 0 };
    ImVec2 m_plotSize{ 1, 1 };

    // ---- 表示するチャンネル ----
    std::array<bool, CAnimationClip::CHANNELCOUNT> m_visible{};

    // ---- 選択とドラッグ ----
    enum class Drag { None, Key, TangentIn, TangentOut, Playhead };
    Drag m_drag       = Drag::None;
    int  m_selChannel = -1;
    int  m_selKey     = -1;

    bool m_fitRequested = true;
    bool m_snapToFrame  = true;
};
