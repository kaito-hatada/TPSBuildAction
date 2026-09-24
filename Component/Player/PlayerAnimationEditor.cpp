// -----------------------------
//  自作アニメーション（キーフレーム）の編集ウィンドウ。Debug/Develop 限定。
// -----------------------------

#include "Component/Player/PlayerAnimationEditor.h"

#if GAME_ENABLE_DEBUG_UI

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <vector>

#include "Component/Player/PlayerAnimationComponent.h"
#include "system/CAnimationClip.h"
#include "system/CAnimationClipIO.h"
#include "system/CCurveEditor.h"
#include "system/imgui/imgui.h"
#include "system/imgui/imgui_internal.h"   // BringWindowToDisplayFront（ステージエディタで最前面に出す）

namespace
{
// ImGui のラベルは英語のままにして、説明だけ日本語のツールチップで出す（9/18 依頼者指定）。
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

void TooltipJa(const char8_t* text)
{
    if (!ImGui::IsItemHovered()) {
        return;
    }
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
    ImGui::TextUnformatted(U8(text));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// 表示用に "mixamorig:" を外す
std::string ShortBoneName(const std::string& name)
{
    const std::string prefix = "mixamorig:";
    return name.rfind(prefix, 0) == 0 ? name.substr(prefix.size()) : name;
}

// 骨の選び方: まず部位、次にその部位の関節（9/24 依頼者指定「頭/右腕/左腕/右足/左足 → 肩/肘/手首」）
struct JointEntry
{
    const char8_t* label;   // 画面に出す名前
    const char* bone;       // Mixamo の骨の名前
};

struct BodyPart
{
    const char8_t* label;
    std::vector<JointEntry> joints;
};

// 指は「親指1(付け根)〜3(先)」の順
std::vector<JointEntry> MakeFingerJoints(const char* side)
{
    static const std::pair<const char8_t*, const char*> kFingers[] = {
        { u8"親指", "Thumb" }, { u8"人差し指", "Index" }, { u8"中指", "Middle" }, { u8"薬指", "Ring" }, { u8"小指", "Pinky" },
    };
    static const char8_t* const kSegments[] = { u8"付け根", u8"中", u8"先" };

    // 文字列の置き場所（ラベルと骨名はポインタで持つので、プログラム終了まで残す）
    static std::vector<std::u8string> labels;
    static std::vector<std::string> bones;
    labels.reserve(64);
    bones.reserve(64);

    std::vector<JointEntry> joints;
    for (const auto& finger : kFingers) {
        for (int segment = 0; segment < 3; ++segment) {
            labels.push_back(std::u8string(finger.first) + u8"・" + kSegments[segment]);
            bones.push_back(std::string("mixamorig:") + side + "Hand" + finger.second + std::to_string(segment + 1));
            joints.push_back({ labels.back().c_str(), bones.back().c_str() });
        }
    }
    return joints;
}

const std::vector<BodyPart>& GetBodyParts()
{
    static const std::vector<BodyPart> parts = {
        { u8"頭・胴", {
            { u8"腰", "mixamorig:Hips" },
            { u8"背骨(下)", "mixamorig:Spine" },
            { u8"背骨(中)", "mixamorig:Spine1" },
            { u8"胸", "mixamorig:Spine2" },
            { u8"首", "mixamorig:Neck" },
            { u8"頭", "mixamorig:Head" },
        } },
        { u8"右腕", {
            { u8"肩(鎖骨)", "mixamorig:RightShoulder" },
            { u8"腕の付け根", "mixamorig:RightArm" },
            { u8"肘", "mixamorig:RightForeArm" },
            { u8"手首", "mixamorig:RightHand" },
        } },
        { u8"左腕", {
            { u8"肩(鎖骨)", "mixamorig:LeftShoulder" },
            { u8"腕の付け根", "mixamorig:LeftArm" },
            { u8"肘", "mixamorig:LeftForeArm" },
            { u8"手首", "mixamorig:LeftHand" },
        } },
        { u8"右足", {
            { u8"足の付け根", "mixamorig:RightUpLeg" },
            { u8"膝", "mixamorig:RightLeg" },
            { u8"足首", "mixamorig:RightFoot" },
            { u8"つま先", "mixamorig:RightToeBase" },
        } },
        { u8"左足", {
            { u8"足の付け根", "mixamorig:LeftUpLeg" },
            { u8"膝", "mixamorig:LeftLeg" },
            { u8"足首", "mixamorig:LeftFoot" },
            { u8"つま先", "mixamorig:LeftToeBase" },
        } },
        { u8"右手の指", MakeFingerJoints("Right") },
        { u8"左手の指", MakeFingerJoints("Left") },
    };
    return parts;
}

// 骨の名前から、部位と関節の番号を探す（無ければ false）
bool FindBodyPartOfBone(const std::string& bone, int& outPart, int& outJoint)
{
    const auto& parts = GetBodyParts();
    for (int p = 0; p < static_cast<int>(parts.size()); ++p) {
        for (int j = 0; j < static_cast<int>(parts[p].joints.size()); ++j) {
            if (bone == parts[p].joints[j].bone) {
                outPart = p;
                outJoint = j;
                return true;
            }
        }
    }
    return false;
}

constexpr CAnimationClip::Channel kRotChannels[3] = {
    CAnimationClip::Channel::RotX, CAnimationClip::Channel::RotY, CAnimationClip::Channel::RotZ,
};
constexpr CAnimationClip::Channel kPosChannels[3] = {
    CAnimationClip::Channel::PosX, CAnimationClip::Channel::PosY, CAnimationClip::Channel::PosZ,
};

// 2つのクリップの中身（長さなどの設定・骨・全キー）が同じか。取り消しの「変わったか」の判定に使う。
bool ClipsEqual(const CAnimationClip& a, const CAnimationClip& b)
{
    if (a.m_name != b.m_name || a.m_fps != b.m_fps || a.m_duration != b.m_duration || a.m_loop != b.m_loop
        || a.m_blendMode != b.m_blendMode || a.m_fadeInSeconds != b.m_fadeInSeconds
        || a.m_fadeOutSeconds != b.m_fadeOutSeconds || a.GetJointCount() != b.GetJointCount()) {
        return false;
    }
    for (int j = 0; j < a.GetJointCount(); ++j) {
        if (a.GetJointName(j) != b.GetJointName(j)) {
            return false;
        }
        for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c) {
            const auto ch = static_cast<CAnimationClip::Channel>(c);
            const CAnimationCurve& ca = a.Curve(j, ch);
            const CAnimationCurve& cb = b.Curve(j, ch);
            if (ca.GetKeyCount() != cb.GetKeyCount()) {
                return false;
            }
            for (int k = 0; k < ca.GetKeyCount(); ++k) {
                const CKeyframe& ka = ca.GetKey(k);
                const CKeyframe& kb = cb.GetKey(k);
                if (ka.time != kb.time || ka.value != kb.value || ka.inTangent != kb.inTangent
                    || ka.outTangent != kb.outTangent || ka.interp != kb.interp || ka.tangent != kb.tangent) {
                    return false;
                }
            }
        }
    }
    return true;
}

// 指定チャンネルに今の時刻でキーを打つ。新しいキーは滑らかにつながる Hermite + Auto にする
void SetKeySmooth(CAnimationCurve& curve, float time, float value)
{
    const bool existed = curve.FindKeyIndexAt(time) >= 0;
    const int index = curve.SetKey(time, value);
    if (!existed) {
        CKeyframe& key = curve.GetKey(index);
        key.interp = InterpMode::Hermite;
        key.tangent = TangentMode::Auto;
    }
    for (int k = index - 1; k <= index + 1; ++k) {
        if (k >= 0 && k < curve.GetKeyCount()) {
            curve.RefreshTangents(k);
        }
    }
}
}

PlayerAnimationEditor::PlayerAnimationEditor(PlayerAnimationComponent& owner)
    : m_owner(owner)
    , m_curveEditor(std::make_unique<CCurveEditor>())
{
}

PlayerAnimationEditor::~PlayerAnimationEditor() = default;

void PlayerAnimationEditor::RequestOpen(const std::string& clipName, float time, bool openBodyPartCombo)
{
    m_openBodyPartComboDelayFrames = openBodyPartCombo ? 10 : 0;
    const auto& clips = m_owner.m_customClips;
    for (int i = 0; i < static_cast<int>(clips.size()); ++i) {
        if (clips[i]->m_name == clipName) {
            m_clipIndex = i;
        }
    }
    m_time = std::max(0.0f, time);
    m_preview = true;
    m_playing = false;
    m_openRequested = true;
    m_curveEditor->RequestFit();
}

// -----------------------------
//  ウィンドウ本体。
// -----------------------------
void PlayerAnimationEditor::Draw(bool keepOnTop)
{
    // Ctrl+Z / Ctrl+Y（Ctrl+Shift+Z）: Animation Editor かカーブエディタの窓にフォーカスがある時だけ。
    // 文字の入力中（クリップ名の欄など）は、文字の取り消しに使うので動かさない。
    {
        const ImGuiIO& io = ImGui::GetIO();
        if (s_hasKeyboardFocus && io.KeyCtrl && !io.WantTextInput) {
            if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
                if (io.KeyShift) {
                    Redo();
                }
                else {
                    Undo();
                }
            }
            else if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
                Redo();
            }
        }
    }
    m_skipUndoRecordThisFrame = false;

    // このフレームの編集前の状態を控える（操作で中身が変わったら、これを取り消し用に積む）
    auto& clipList = m_owner.m_customClips;
    const int clipCountAtStart = static_cast<int>(clipList.size());
    const int clipIndexAtStart = clipList.empty() ? -1 : std::clamp(m_clipIndex, 0, clipCountAtStart - 1);
    std::unique_ptr<CAnimationClip> clipBeforeEdit;
    if (clipIndexAtStart >= 0) {
        clipBeforeEdit = std::make_unique<CAnimationClip>(*clipList[clipIndexAtStart]);
    }

    DrawWindows(keepOnTop);

    // このフレームで中身が変わっていたら、変わる前を積む（クリップを切り替えた・作った・読み直したフレームは積まない）
    if (clipBeforeEdit && !m_skipUndoRecordThisFrame
        && static_cast<int>(clipList.size()) == clipCountAtStart && m_clipIndex == clipIndexAtStart) {
        RecordUndoIfChanged(clipIndexAtStart, *clipBeforeEdit);
    }

    // どちらかの窓にキーボードのフォーカスがあるか（次のフレームの Ctrl+Z / ステージエディタの判定に使う）
    const ImGuiWindow* navWindow = ImGui::GetCurrentContext()->NavWindow;
    const ImGuiWindow* navRoot = navWindow ? navWindow->RootWindow : nullptr;
    s_hasKeyboardFocus = navRoot
        && (std::string(navRoot->Name) == "Animation Editor###PlayerAnimationEditor"
            || std::string(navRoot->Name) == "Curve Editor");
}

// -----------------------------
//  Animation Editor とカーブエディタの窓を描く。
// -----------------------------
void PlayerAnimationEditor::DrawWindows(bool keepOnTop)
{
    // 初めて開いた時は畳んでおく（ほかの Debug ウィンドウの邪魔をしないように）
    ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 620.0f), ImGuiCond_FirstUseEver);
    const bool openRequested = m_openRequested;
    if (openRequested) {
        ImGui::SetNextWindowCollapsed(false, ImGuiCond_Always);
    }
    const bool windowOpen = ImGui::Begin("Animation Editor###PlayerAnimationEditor");
    // ステージエディタは画面いっぱいのパネルを毎フレーム描くので、後ろに隠れないよう最前面に出す。
    // ただしプルダウン(▽)の一覧などが開いている間は出さない（一覧が窓の後ろに隠れて選べなくなるため）。
    const bool bringToFront = keepOnTop
        && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);
    if (bringToFront) {
        ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
    }
    if (!windowOpen) {
        ImGui::End();
        // 畳んでいる間はプレビューを止める（通常プレイの重ね再生は邪魔しない）
        if (m_owner.m_overlay.manual) {
            m_owner.StopOverlayClip();
        }
        return;
    }

    ImGui::TextDisabled("%s", U8(u8"? 項目にマウスを載せると日本語の説明が出ます"));

    DrawClipSection();

    auto& clips = m_owner.m_customClips;
    if (clips.empty()) {
        ImGui::TextDisabled("no clip. press [New]");
        ImGui::End();
        return;
    }

    m_clipIndex = std::clamp(m_clipIndex, 0, static_cast<int>(clips.size()) - 1);
    CAnimationClip& clip = *clips[m_clipIndex];

    DrawPlaybackSection(clip);
    DrawBoneSection(clip);
    DrawKeySection(clip);

    if (!m_status.empty()) {
        ImGui::Separator();
        ImGui::TextWrapped("%s", m_status.c_str());
    }

    ImGui::End();

    // 授業のカーブエディタ（別ウィンドウ）。選んでいる骨の曲線を直接直せる
    if (m_showCurveEditor) {
        // 初めて出す時は、キャラに重ならない右下に横長で置く
        const ImVec2 display = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(display.x * 0.56f, display.y * 0.60f), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(display.x * 0.42f, display.y * 0.34f), ImGuiCond_FirstUseEver);
        // 小さくなりすぎてグラフが見えなくならないように
        ImGui::SetNextWindowSizeConstraints(ImVec2(360.0f, 200.0f), ImVec2(100000.0f, 100000.0f));
        if (m_openRequested) {
            ImGui::SetNextWindowCollapsed(false, ImGuiCond_Always);
        }
        const int joint = clip.FindJoint(m_boneName);
        const CCurveEditor::Result result = m_curveEditor->Draw(clip, joint, m_time);
        if (bringToFront && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)) {
            if (ImGuiWindow* curveWindow = ImGui::FindWindowByName("Curve Editor")) {
                ImGui::BringWindowToDisplayFront(curveWindow);
            }
        }
        if (result.timeChanged) {
            m_time = result.newTime;
            m_playing = false;
        }
    }
    (void)openRequested;
    m_openRequested = false;

    ApplyPreview(m_preview ? &clip : nullptr);
}

// -----------------------------
//  クリップの選択・作成・保存・読み直し。
// -----------------------------
void PlayerAnimationEditor::DrawClipSection()
{
    auto& clips = m_owner.m_customClips;

    const char* current = clips.empty() ? "(none)" : clips[std::clamp(m_clipIndex, 0, static_cast<int>(clips.size()) - 1)]->m_name.c_str();
    if (ImGui::BeginCombo("Clip", current)) {
        for (int i = 0; i < static_cast<int>(clips.size()); ++i) {
            if (ImGui::Selectable(clips[i]->m_name.c_str(), i == m_clipIndex)) {
                m_clipIndex = i;
                m_time = 0.0f;
                m_curveEditor->RequestFit();
            }
        }
        ImGui::EndCombo();
    }
    TooltipJa(u8"編集するクリップ。assets/animation/custom/ の *.clip.txt を起動時に全部読んでいます。");

    ImGui::SetNextItemWidth(160.0f);
    ImGui::InputText("##newclip", m_newClipName, sizeof(m_newClipName));
    TooltipJa(u8"新しく作るクリップの名前（英数字）。保存するとこの名前のファイルになります。");
    ImGui::SameLine();
    if (ImGui::Button("New")) {
        std::string name = m_newClipName;
        name.erase(std::remove(name.begin(), name.end(), ' '), name.end());
        if (name.empty()) {
            m_status = "name is empty";
        }
        else {
            auto clip = std::make_unique<CAnimationClip>();
            clip->m_name = name;
            clip->m_duration = 0.5f;
            clips.push_back(std::move(clip));
            m_clipIndex = static_cast<int>(clips.size()) - 1;
            m_time = 0.0f;
            m_skipUndoRecordThisFrame = true;
            m_status = "created " + name + " (not saved yet)";
        }
    }
    TooltipJa(u8"空のクリップを作ります（まだ保存されません）。");

    if (!clips.empty()) {
        ImGui::SameLine();
        if (ImGui::Button("Save")) {
            SaveClip(*clips[m_clipIndex]);
        }
        TooltipJa(u8"今のクリップを assets/animation/custom/<名前>.clip.txt に保存します。");
    }
    ImGui::SameLine();
    if (ImGui::Button("Reload")) {
        const std::string keepName = clips.empty() ? std::string() : clips[m_clipIndex]->m_name;
        m_owner.LoadCustomClips();
        // 読み直すとクリップが作り直されるので、取り消しの履歴も消す
        ClearUndoHistory();
        m_skipUndoRecordThisFrame = true;
        m_clipIndex = 0;
        for (int i = 0; i < static_cast<int>(clips.size()); ++i) {
            if (clips[i]->m_name == keepName) {
                m_clipIndex = i;
            }
        }
        m_status = "reloaded " + std::to_string(clips.size()) + " clip(s)";
    }
    TooltipJa(u8"保存していない変更を捨てて、ファイルから全部読み直します。");

    // 取り消し / やり直し（Ctrl+Z / Ctrl+Y と同じ）
    ImGui::BeginDisabled(m_undoStack.empty());
    if (ImGui::SmallButton("Undo")) {
        Undo();
    }
    ImGui::EndDisabled();
    TooltipJa(u8"1つ前の操作を取り消します（Ctrl+Z）。この窓かカーブエディタの窓をクリックしてから押してください。");
    ImGui::SameLine();
    ImGui::BeginDisabled(m_redoStack.empty());
    if (ImGui::SmallButton("Redo")) {
        Redo();
    }
    ImGui::EndDisabled();
    TooltipJa(u8"取り消した操作をやり直します（Ctrl+Y）。");
    ImGui::SameLine();
    ImGui::TextDisabled("(%d / %d)", static_cast<int>(m_undoStack.size()), static_cast<int>(m_redoStack.size()));
    TooltipJa(u8"取り消せる回数 / やり直せる回数。ドラッグは押してから離すまでで1回です。");
    ImGui::Separator();
}

// -----------------------------
//  取り消し / やり直し。
// -----------------------------
bool PlayerAnimationEditor::Undo()
{
    auto& clips = m_owner.m_customClips;
    while (!m_undoStack.empty()) {
        UndoEntry entry = std::move(m_undoStack.back());
        m_undoStack.pop_back();
        if (entry.clipIndex < 0 || entry.clipIndex >= static_cast<int>(clips.size()) || !entry.clip) {
            continue;
        }

        // 今の状態をやり直し用に取っておいてから、戻す
        m_redoStack.push_back({ entry.clipIndex, std::make_unique<CAnimationClip>(*clips[entry.clipIndex]) });
        *clips[entry.clipIndex] = *entry.clip;
        m_clipIndex = entry.clipIndex;
        m_skipUndoRecordThisFrame = true;
        m_editGestureOpen = false;
        m_status = "undo (" + clips[entry.clipIndex]->m_name + ")";
        return true;
    }
    return false;
}

bool PlayerAnimationEditor::Redo()
{
    auto& clips = m_owner.m_customClips;
    while (!m_redoStack.empty()) {
        UndoEntry entry = std::move(m_redoStack.back());
        m_redoStack.pop_back();
        if (entry.clipIndex < 0 || entry.clipIndex >= static_cast<int>(clips.size()) || !entry.clip) {
            continue;
        }

        m_undoStack.push_back({ entry.clipIndex, std::make_unique<CAnimationClip>(*clips[entry.clipIndex]) });
        *clips[entry.clipIndex] = *entry.clip;
        m_clipIndex = entry.clipIndex;
        m_skipUndoRecordThisFrame = true;
        m_editGestureOpen = false;
        m_status = "redo (" + clips[entry.clipIndex]->m_name + ")";
        return true;
    }
    return false;
}

void PlayerAnimationEditor::RecordUndoIfChanged(int clipIndex, const CAnimationClip& before)
{
    auto& clips = m_owner.m_customClips;
    if (clipIndex < 0 || clipIndex >= static_cast<int>(clips.size())) {
        return;
    }

    const bool changed = !ClipsEqual(before, *clips[clipIndex]);
    // マウスを押している間・項目を触っている間は、同じ1回の操作として続ける
    const bool inputHeld = ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsAnyItemActive();

    if (changed && !m_editGestureOpen) {
        m_undoStack.push_back({ clipIndex, std::make_unique<CAnimationClip>(before) });
        constexpr size_t kMaxUndo = 200;
        if (m_undoStack.size() > kMaxUndo) {
            m_undoStack.erase(m_undoStack.begin());
        }
        m_redoStack.clear();   // 新しく編集したら、やり直しの履歴は消える
    }

    if (changed) {
        m_editGestureOpen = inputHeld;
    }
    else if (!inputHeld) {
        m_editGestureOpen = false;
    }
}

void PlayerAnimationEditor::ClearUndoHistory()
{
    m_undoStack.clear();
    m_redoStack.clear();
    m_editGestureOpen = false;
}

// -----------------------------
//  長さ・重ね方・プレビュー再生。
// -----------------------------
void PlayerAnimationEditor::DrawPlaybackSection(CAnimationClip& clip)
{
    ImGui::SetNextItemWidth(120.0f);
    if (ImGui::InputFloat("Duration", &clip.m_duration, 0.05f, 0.1f, "%.2f")) {
        clip.m_duration = std::clamp(clip.m_duration, 0.05f, 10.0f);
    }
    TooltipJa(u8"クリップの長さ（秒）。この時間で1回分の動きが終わります。");
    ImGui::SameLine();
    ImGui::Checkbox("Loop", &clip.m_loop);
    TooltipJa(u8"ON にすると止めるまで繰り返します。建築の腕振りのような1回の動きは OFF。");

    int blend = static_cast<int>(clip.m_blendMode);
    ImGui::RadioButton("Additive", &blend, 0);
    TooltipJa(u8"今の Mixamo の動き（歩き・待機など）に、角度のずらしを足します。歩きながら腕だけ振る時はこちら。");
    ImGui::SameLine();
    ImGui::RadioButton("Override", &blend, 1);
    TooltipJa(u8"キーを打った骨だけ、Tポーズ＋角度で置き換えます。Mixamo の動きを無視してポーズを決めたい時に使います。");
    clip.m_blendMode = static_cast<CAnimationClip::BlendMode>(blend);

    ImGui::SetNextItemWidth(90.0f);
    ImGui::DragFloat("FadeIn", &clip.m_fadeInSeconds, 0.005f, 0.0f, 1.0f, "%.2f");
    TooltipJa(u8"再生を始めた時に、効き具合を 0→1 にする時間（秒）。つなぎ目のガクッを消します。");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90.0f);
    ImGui::DragFloat("FadeOut", &clip.m_fadeOutSeconds, 0.005f, 0.0f, 1.0f, "%.2f");
    TooltipJa(u8"終わる前に、効き具合を 1→0 にする時間（秒）。");
    clip.m_fadeInSeconds = std::clamp(clip.m_fadeInSeconds, 0.0f, 1.0f);
    clip.m_fadeOutSeconds = std::clamp(clip.m_fadeOutSeconds, 0.0f, 1.0f);

    ImGui::Separator();
    ImGui::Checkbox("Preview", &m_preview);
    TooltipJa(u8"ON の間、再生ヘッドの時刻のポーズをキャラに見せます（フェードなし・効き具合 100%）。");
    ImGui::SameLine();
    if (ImGui::Button(m_playing ? "Pause" : "Play")) {
        m_playing = !m_playing;
        m_preview = true;
    }
    TooltipJa(u8"プレビューを再生 / 一時停止します。");
    ImGui::SameLine();
    if (ImGui::Button("Stop")) {
        m_playing = false;
        m_time = 0.0f;
    }
    ImGui::SameLine();
    if (ImGui::Button("Play In Game")) {
        m_preview = false;
        m_playing = false;
        m_owner.PlayOverlayClip(clip.m_name);
    }
    TooltipJa(u8"ゲーム中と同じ再生（フェードイン・アウト付き）で1回流します。建築した時と同じ見え方です。");

    if (m_playing) {
        m_time += ImGui::GetIO().DeltaTime;
        if (m_time > clip.m_duration) {
            m_time = clip.m_loop ? std::fmod(m_time, clip.m_duration) : 0.0f;
        }
    }

    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##time", &m_time, 0.0f, clip.m_duration, "t = %.3f s")) {
        m_playing = false;
        m_preview = true;
    }
    TooltipJa(u8"再生ヘッド。ドラッグするとその時刻のポーズになります。キーはこの時刻に打たれます。");

    // キーのある時刻（全部の骨）へ飛ぶボタン
    std::vector<float> keyTimes;
    clip.CollectKeyTimes(keyTimes);
    if (!keyTimes.empty()) {
        ImGui::TextDisabled("keys:");
        for (size_t i = 0; i < keyTimes.size(); ++i) {
            ImGui::SameLine();
            char label[32];
            std::snprintf(label, sizeof(label), "%.2f##kt%zu", keyTimes[i], i);
            if (ImGui::SmallButton(label)) {
                m_time = keyTimes[i];
                m_playing = false;
                m_preview = true;
            }
        }
        TooltipJa(u8"キーのある時刻。押すとその時刻へ移動します。");
    }
    ImGui::Separator();
}

// -----------------------------
//  骨の選択。
// -----------------------------
void PlayerAnimationEditor::DrawBoneSection(CAnimationClip& clip)
{
    const auto& parts = GetBodyParts();

    // 今の骨がどの部位・関節か（一覧から表に無い骨を選んだ時は、部位だけ前のまま）
    int currentPart = std::clamp(m_bodyPartIndex, 0, static_cast<int>(parts.size()) - 1);
    int currentJoint = -1;
    {
        int part = 0;
        int joint = 0;
        if (FindBodyPartOfBone(m_boneName, part, joint)) {
            currentPart = part;
            currentJoint = joint;
        }
    }
    m_bodyPartIndex = currentPart;

    // その部位のどこかにキーが入っているか（プルダウンの * 表示用）
    auto partHasKeys = [&](const BodyPart& part) {
        for (const JointEntry& joint : part.joints) {
            if (clip.JointHasKeys(clip.FindJoint(joint.bone))) {
                return true;
            }
        }
        return false;
    };
    auto withMark = [](const char8_t* label, bool hasKeys) {
        return std::string(U8(label)) + (hasKeys ? " *" : "");
    };

    // ---- 1段目: 部位 ----
    const float comboWidth = (ImGui::GetContentRegionAvail().x - 70.0f) * 0.5f;
    ImGui::SetNextItemWidth(comboWidth);
    const std::string partPreview = withMark(parts[currentPart].label, partHasKeys(parts[currentPart]));
    if (m_openBodyPartComboDelayFrames > 0 && --m_openBodyPartComboDelayFrames == 0) {
        // AI 検証用: 部位のプルダウンを開いた状態にする（BeginCombo と同じ ID の作り方）。
        // 窓を開いた直後はカーブエディタの窓が現れてフォーカスを取り、一覧が閉じてしまうので数フレーム待つ。
        ImGui::OpenPopupEx(ImHashStr("##ComboPopup", 0, ImGui::GetID("##bodypart")));
    }
    if (ImGui::BeginCombo("##bodypart", partPreview.c_str())) {
        for (int p = 0; p < static_cast<int>(parts.size()); ++p) {
            const std::string label = withMark(parts[p].label, partHasKeys(parts[p])) + "##part" + std::to_string(p);
            if (ImGui::Selectable(label.c_str(), p == currentPart)) {
                m_bodyPartIndex = p;
                // 部位を変えたら、その部位の最初の関節を選ぶ
                m_boneName = parts[p].joints.front().bone;
                m_curveEditor->RequestFit();
            }
        }
        ImGui::EndCombo();
    }
    TooltipJa(u8"動かす部位を選びます。* はキーが入っている部位です。");

    // ---- 2段目: 関節 ----
    const BodyPart& part = parts[m_bodyPartIndex];
    ImGui::SameLine();
    ImGui::SetNextItemWidth(comboWidth);
    const std::string jointPreview = (currentJoint >= 0 && m_bodyPartIndex == currentPart)
        ? withMark(part.joints[currentJoint].label, clip.JointHasKeys(clip.FindJoint(part.joints[currentJoint].bone)))
        : ShortBoneName(m_boneName);
    if (ImGui::BeginCombo("##joint", jointPreview.c_str())) {
        for (int j = 0; j < static_cast<int>(part.joints.size()); ++j) {
            const JointEntry& entry = part.joints[j];
            const std::string label = withMark(entry.label, clip.JointHasKeys(clip.FindJoint(entry.bone))) + "##joint" + std::to_string(j);
            if (ImGui::Selectable(label.c_str(), m_boneName == entry.bone)) {
                m_boneName = entry.bone;
                m_curveEditor->RequestFit();
            }
        }
        ImGui::EndCombo();
    }
    TooltipJa(u8"選んだ部位の中で、動かす関節を選びます。* はキーが入っている関節です。");
    ImGui::SameLine();
    ImGui::TextUnformatted("Bone");
    TooltipJa(u8"左: 部位 / 右: 関節。選んだ関節に下の Rot deg でキーを打ちます。");
    ImGui::TextDisabled("(%s)", ShortBoneName(m_boneName).c_str());
    TooltipJa(u8"Mixamo の骨の名前（テキストのクリップファイルにはこの名前で保存されます）。");

    if (ImGui::TreeNode("All bones")) {
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextWithHint("##bonefilter", "filter (e.g. Leg)", m_boneFilter, sizeof(m_boneFilter));
        TooltipJa(u8"骨の名前で絞り込みます（例: Leg / Hand）。");
        if (ImGui::BeginListBox("##bones", ImVec2(-1.0f, 140.0f))) {
            const std::string filter = m_boneFilter;
            for (const std::string& bone : m_owner.m_modelBoneNames) {
                if (!filter.empty() && bone.find(filter) == std::string::npos) {
                    continue;
                }
                const bool hasKeys = clip.JointHasKeys(clip.FindJoint(bone));
                const std::string label = ShortBoneName(bone) + (hasKeys ? " *" : "");
                if (ImGui::Selectable(label.c_str(), bone == m_boneName)) {
                    m_boneName = bone;
                    m_curveEditor->RequestFit();
                }
            }
            ImGui::EndListBox();
        }
        ImGui::TreePop();
    }
    ImGui::Separator();
}

// -----------------------------
//  選んだ骨の角度をスライダーで動かしてキーを打つ。
// -----------------------------
void PlayerAnimationEditor::DrawKeySection(CAnimationClip& clip)
{
    int joint = clip.FindJoint(m_boneName);
    const SRT current = clip.EvaluateJoint(m_time, joint);

    float rot[3] = { current.rot.x, current.rot.y, current.rot.z };
    ImGui::SetNextItemWidth(-60.0f);
    if (ImGui::DragFloat3("Rot deg", rot, 0.5f, -180.0f, 180.0f, "%.1f")) {
        joint = clip.FindOrAddJoint(m_boneName);
        for (int i = 0; i < 3; ++i) {
            SetKeySmooth(clip.Curve(joint, kRotChannels[i]), m_time, std::clamp(rot[i], -180.0f, 180.0f));
        }
    }
    TooltipJa(u8"骨の回転のずらし量（度）。X=前後に振る / Y=ひねる / Z=左右に振る（骨ごとに向きが違うので、動かして確かめてください）。動かすと今の時刻に自動でキーが入ります。");

    if (ImGui::TreeNode("Position / Scale")) {
        float pos[3] = { current.pos.x, current.pos.y, current.pos.z };
        ImGui::SetNextItemWidth(-60.0f);
        if (ImGui::DragFloat3("Pos cm", pos, 0.1f, -50.0f, 50.0f, "%.1f")) {
            joint = clip.FindOrAddJoint(m_boneName);
            for (int i = 0; i < 3; ++i) {
                SetKeySmooth(clip.Curve(joint, kPosChannels[i]), m_time, std::clamp(pos[i], -50.0f, 50.0f));
            }
        }
        TooltipJa(u8"骨の位置のずらし量（cm）。ふつうは腰（Hips）の上下だけに使います。");
        ImGui::TreePop();
    }

    if (ImGui::Button("Key Rot")) {
        joint = clip.FindOrAddJoint(m_boneName);
        for (int i = 0; i < 3; ++i) {
            SetKeySmooth(clip.Curve(joint, kRotChannels[i]), m_time, CAnimationClip::GetComponent(current, kRotChannels[i]));
        }
    }
    TooltipJa(u8"今の角度のまま、今の時刻にキーを打ちます（動きを止めておきたい所に使います）。");
    ImGui::SameLine();
    if (ImGui::Button("Delete Key")) {
        clip.RemoveKeysAt(m_time, joint, 0.5f / std::max(1.0f, clip.m_fps));
    }
    TooltipJa(u8"この骨の、今の時刻のキーを消します。");
    ImGui::SameLine();
    if (ImGui::Button("Clear Bone")) {
        clip.ClearJoint(joint);
    }
    TooltipJa(u8"この骨のキーを全部消します。");

    ImGui::Text("Interp all:");
    ImGui::SameLine();
    if (ImGui::SmallButton("Step")) clip.SetInterpAll(InterpMode::Step);
    ImGui::SameLine();
    if (ImGui::SmallButton("Linear")) clip.SetInterpAll(InterpMode::Linear);
    ImGui::SameLine();
    if (ImGui::SmallButton("Hermite")) clip.SetInterpAll(InterpMode::Hermite);
    TooltipJa(u8"全部のキーのつなぎ方をまとめて変えます。Step=カクカク / Linear=直線 / Hermite=滑らか。");

    ImGui::Text("Tangent all:");
    ImGui::SameLine();
    if (ImGui::SmallButton("Auto")) clip.SetTangentAll(TangentMode::Auto);
    ImGui::SameLine();
    if (ImGui::SmallButton("Flat")) clip.SetTangentAll(TangentMode::Flat);
    TooltipJa(u8"全部のキーの接線をまとめて変えます。Auto=前後から自動 / Flat=キーで一瞬止まる（行き過ぎを消す）。");

    ImGui::Checkbox("Curve Editor", &m_showCurveEditor);
    TooltipJa(u8"授業のカーブエディタを別ウィンドウで出します。キーのドラッグ、接線ハンドル、ダブルクリックでキー追加ができます。");
    ImGui::SameLine();
    ImGui::TextDisabled("total keys: %d", clip.GetTotalKeyCount());
}

// -----------------------------
//  プレビューの状態を Player の重ね再生へ反映する。
// -----------------------------
void PlayerAnimationEditor::ApplyPreview(CAnimationClip* clip)
{
    auto& overlay = m_owner.m_overlay;
    if (!clip) {
        // プレビューをやめた時だけ止める（Play In Game の再生は邪魔しない）
        if (overlay.manual) {
            m_owner.StopOverlayClip();
        }
        return;
    }

    overlay.clip = clip;
    overlay.time = std::clamp(m_time, 0.0f, clip->m_duration);
    overlay.weight = 1.0f;
    overlay.playing = false;
    overlay.fadingOut = false;
    overlay.manual = true;
}

// -----------------------------
//  assets/animation/custom/<名前>.clip.txt に保存する。
// -----------------------------
bool PlayerAnimationEditor::SaveClip(const CAnimationClip& clip)
{
    std::error_code error;
    const std::filesystem::path directory(m_owner.m_setup.customClipDirectory);
    std::filesystem::create_directories(directory, error);

    const std::string fileName = (directory / (clip.m_name + ".clip.txt")).string();
    const bool ok = CAnimationClipIO::Save(clip, fileName);
    m_status = ok ? "saved: " + fileName : "save failed: " + fileName;
    return ok;
}

#endif

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  AI 検証用: 取り消し / やり直しの仕組みを確かめて、クリップと履歴を元に戻す。
// -----------------------------
std::string PlayerAnimationEditor::RunUndoSelfTest()
{
    auto& clips = m_owner.m_customClips;
    if (clips.empty()) {
        return "no clip";
    }

    const int index = std::clamp(m_clipIndex, 0, static_cast<int>(clips.size()) - 1);
    const CAnimationClip original = *clips[index];
    std::vector<UndoEntry> savedUndo = std::move(m_undoStack);
    std::vector<UndoEntry> savedRedo = std::move(m_redoStack);
    ClearUndoHistory();

    std::string failure;
    {
        // 1回編集する（エディタの操作と同じく、変わる前を控えてから変える）
        const CAnimationClip before = *clips[index];
        const int joint = clips[index]->FindOrAddJoint("mixamorig:Head");
        clips[index]->Curve(joint, CAnimationClip::Channel::RotY).SetKey(0.1f, 33.0f);
        RecordUndoIfChanged(index, before);
        const CAnimationClip edited = *clips[index];

        // 何も変えていないフレームでは履歴が増えない
        RecordUndoIfChanged(index, *clips[index]);

        if (GetUndoCount() != 1) {
            failure = "undo count want 1 got " + std::to_string(GetUndoCount());
        }
        else if (!Undo() || !ClipsEqual(*clips[index], original)) {
            failure = "undo did not restore the clip";
        }
        else if (GetRedoCount() != 1 || !Redo() || !ClipsEqual(*clips[index], edited)) {
            failure = "redo did not re-apply the edit";
        }
        else if (!Undo() || !ClipsEqual(*clips[index], original)) {
            failure = "second undo did not restore the clip";
        }
        else if (Undo()) {
            failure = "undo worked with an empty history";
        }
    }

    // 元に戻す
    *clips[index] = original;
    m_undoStack = std::move(savedUndo);
    m_redoStack = std::move(savedRedo);
    m_editGestureOpen = false;
    return failure;
}
#endif
