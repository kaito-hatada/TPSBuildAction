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

// よく触る骨のすぐ押せるボタン
const char* const kQuickBones[] = {
    "mixamorig:Spine", "mixamorig:Spine2", "mixamorig:Neck", "mixamorig:Head",
    "mixamorig:RightShoulder", "mixamorig:RightArm", "mixamorig:RightForeArm", "mixamorig:RightHand",
    "mixamorig:LeftShoulder", "mixamorig:LeftArm", "mixamorig:LeftForeArm", "mixamorig:LeftHand",
};

constexpr CAnimationClip::Channel kRotChannels[3] = {
    CAnimationClip::Channel::RotX, CAnimationClip::Channel::RotY, CAnimationClip::Channel::RotZ,
};
constexpr CAnimationClip::Channel kPosChannels[3] = {
    CAnimationClip::Channel::PosX, CAnimationClip::Channel::PosY, CAnimationClip::Channel::PosZ,
};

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

void PlayerAnimationEditor::RequestOpen(const std::string& clipName, float time)
{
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
    // 初めて開いた時は畳んでおく（ほかの Debug ウィンドウの邪魔をしないように）
    ImGui::SetNextWindowCollapsed(true, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(430.0f, 620.0f), ImGuiCond_FirstUseEver);
    const bool openRequested = m_openRequested;
    if (openRequested) {
        ImGui::SetNextWindowCollapsed(false, ImGuiCond_Always);
    }
    const bool windowOpen = ImGui::Begin("Animation Editor###PlayerAnimationEditor");
    if (keepOnTop) {
        // ステージエディタは画面いっぱいのパネルを毎フレーム描くので、後ろに隠れないよう最前面に出す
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
        if (keepOnTop) {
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
        m_clipIndex = 0;
        for (int i = 0; i < static_cast<int>(clips.size()); ++i) {
            if (clips[i]->m_name == keepName) {
                m_clipIndex = i;
            }
        }
        m_status = "reloaded " + std::to_string(clips.size()) + " clip(s)";
    }
    TooltipJa(u8"保存していない変更を捨てて、ファイルから全部読み直します。");
    ImGui::Separator();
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
    ImGui::Text("Bone: %s", ShortBoneName(m_boneName).c_str());
    TooltipJa(u8"今キーを打つ骨。下のボタンか一覧から選びます。");

    int column = 0;
    for (const char* bone : kQuickBones) {
        if (column % 4 != 0) {
            ImGui::SameLine();
        }
        const bool selected = (m_boneName == bone);
        const bool hasKeys = clip.JointHasKeys(clip.FindJoint(bone));
        std::string label = ShortBoneName(bone) + (hasKeys ? "*" : "");
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.45f, 0.75f, 1.0f));
        }
        if (ImGui::SmallButton(label.c_str())) {
            m_boneName = bone;
            m_curveEditor->RequestFit();
        }
        if (selected) {
            ImGui::PopStyleColor();
        }
        ++column;
    }
    TooltipJa(u8"よく使う骨。* はキーが入っている骨です。");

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
