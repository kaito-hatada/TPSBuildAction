// -----------------------------
//  Fortnite 寄せ(試し)。依頼者が Fortnite の動画と比べるための切り替え(2026-11-16)。
//  仕様と数字の元: docs/第3回審査会/Fortnite寄せの試し.md / Fortnite動画の研究_1116.md
//  ・大きさと速さ(フリービルドだけ): グリッドを大きくし、歩き・ダッシュを Fortnite のマス/秒に寄せる。
//  ・床を1マス先: 前を水平に見ていても、床のプレビューを1マス先に出す(TryCreateCursorFloorPlacement)。
//  ・コントローラー: 建築中に別の種類のボタンを押したら、すぐ置く(UpdateBuildSystem)。
//  起動の間だけ覚え、設定ファイルには書かない(初めは全部オフ = 今までと同じ動き)。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

GameScene::FortniteTrial& GameScene::GetFortniteTrial()
{
    // ステージを移っても(GameScene を作り直しても)オンのまま残すため、プロセスに1つだけ持つ。
    static FortniteTrial trial;
    return trial;
}

bool GameScene::IsFortniteFloorAheadActive() const
{
    return GetFortniteTrial().floorAhead && !m_isCreateStageMode;
}

bool GameScene::IsFortnitePadPlaceOnSwitchActive() const
{
    return GetFortniteTrial().padPlaceOnSwitch;
}

// -----------------------------
//  大きさと速さの試しを当てる/外す。
//  当てる時は元の値(グリッド・歩き・ダッシュ)を控え、外す時に戻す。
//  フリービルド以外はステージのピースが 90 で作られているので当てない。
// -----------------------------
void GameScene::ApplyFortniteTrial()
{
    const FortniteTrial& trial = GetFortniteTrial();
    const bool want = trial.sizeAndSpeed && IsFreeBuildStage();
    if (want) {
        if (!m_fortniteTrialApplied) {
            m_trialBaseGridSize = m_buildGridSpacing;
            m_trialBaseMoveSpeed = m_playerMoveSpeed;
            m_trialBaseSprintSpeed = m_playerSprintSpeed;
            m_fortniteTrialApplied = true;
        }
        const float grid = SnapGridSizeToMultipleOfThree(trial.gridSize);
        m_buildGridSpacing = grid;
        m_playerMoveSpeed = std::clamp(trial.walkCellsPerSecond * grid, 1.0f, 600.0f);
        m_playerSprintSpeed = std::clamp(std::max(trial.dashCellsPerSecond * grid, m_playerMoveSpeed), 1.0f, 900.0f);
    }
    else if (m_fortniteTrialApplied) {
        m_buildGridSpacing = m_trialBaseGridSize;
        m_playerMoveSpeed = m_trialBaseMoveSpeed;
        m_playerSprintSpeed = m_trialBaseSprintSpeed;
        m_fortniteTrialApplied = false;
    }
    else {
        return;   // 何も変わらない
    }
    // グリッドを変えると、置いてある自分の建築も新しい大きさになる(グリッドサイズのスライダーと同じ)。
    ApplyDebugSettings();
}

// -----------------------------
//  切り替えの欄。キャラの設定の一番上(ゲームの Player Information・エディタの Inspector の Player)に出す。
// -----------------------------
void GameScene::DrawFortniteTrialSection()
{
#if GAME_ENABLE_GAME_UI
    const auto u8s = [](const char8_t* s) { return reinterpret_cast<const char*>(s); };
    if (!ImGui::CollapsingHeader(u8s(u8"Fortnite 寄せ(試し)"), ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    FortniteTrial& trial = GetFortniteTrial();
    ImGui::TextWrapped("%s", u8s(u8"Fortnite の動画と比べるための切り替え。保存されず、起動し直すと全部オフに戻る。"));

    bool sizeChanged = ImGui::Checkbox(u8s(u8"大きさと速さ(フリービルドだけ)"), &trial.sizeAndSpeed);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"グリッドを大きくして(キャラが小さく見える)、歩き・ダッシュを Fortnite のマス/秒に寄せる。\n"
            u8"フリービルドの時だけ効く。オンの間に変えたグリッド・歩く速さ・ダッシュの速さは保存されない。"));
    }
    ImGui::Indent();
    ImGui::PushItemWidth(180.0f);
    sizeChanged |= ImGui::SliderFloat(u8s(u8"グリッド"), &trial.gridSize, 90.0f, 153.0f, "%.0f");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"114 で 壁の高さ ÷ 見た目の身長 ≒ 2.1(Fortnite と同じ)。120 以上にすると、下の1マスだけで通れてしまう。"));
    }
    sizeChanged |= ImGui::SliderFloat(u8s(u8"歩き(マス/秒)"), &trial.walkCellsPerSecond, 0.5f, 4.0f, "%.2f");
    sizeChanged |= ImGui::SliderFloat(u8s(u8"ダッシュ(マス/秒)"), &trial.dashCellsPerSecond, 0.5f, 4.0f, "%.2f");
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"Fortnite は歩き 1.07・ダッシュ 1.26 マス/秒。今のこのゲームは歩き 1.35・ダッシュ 3.6 マス/秒(グリッド 90)。"));
    }
    ImGui::PopItemWidth();
    if (m_fortniteTrialApplied) {
        ImGui::Text(u8s(u8"今: グリッド %.0f / 歩き %.0f / ダッシュ %.0f(元 %.0f / %.0f / %.0f)"),
            m_buildGridSpacing, m_playerMoveSpeed, m_playerSprintSpeed,
            m_trialBaseGridSize, m_trialBaseMoveSpeed, m_trialBaseSprintSpeed);
    }
    else if (trial.sizeAndSpeed) {
        ImGui::TextDisabled("%s", u8s(u8"フリービルドではないので、今は効いていない"));
    }
    ImGui::Unindent();
    if (sizeChanged) {
        trial.gridSize = std::clamp(trial.gridSize, 90.0f, 153.0f);
        trial.walkCellsPerSecond = std::clamp(trial.walkCellsPerSecond, 0.5f, 4.0f);
        trial.dashCellsPerSecond = std::clamp(trial.dashCellsPerSecond, 0.5f, 4.0f);
        ApplyFortniteTrial();
    }

    ImGui::Checkbox(u8s(u8"床を1マス先に出す(前を水平に見ていても)"), &trial.floorAhead);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"今は照準が床の面に当たる所に出すので、約20°下を向かないと次のマスに出ない。\n"
            u8"オンにすると、見下ろしている時は今までどおり、水平〜少し上を向いている時は1マス先に出す。"));
    }
    ImGui::Checkbox(u8s(u8"コントローラー: 建築中に別の種類を押したら、すぐ置く"), &trial.padPlaceOnSwitch);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"Fortnite(ビルダープロ・ターボ建築)と同じ。素手から押した1回目はプレビューだけ。\n"
            u8"建築中は 壁・床・階段 のどのボタンでも押せば、その種類をすぐ置く(押し続けると続けて置く)。"));
    }
    // 歩き・走りのアニメ(2026-11-17): 前のめり・腕の振り・足の運びを速さに合わせるか。保存されない(決まったら既定値にする)。
    if (m_playerAnimationComponent) {
        PlayerAnimationSetupDesc& anim = m_playerAnimationComponent->GetLocomotionSetup();
        ImGui::TextUnformatted(u8s(u8"歩き・走りのアニメ(小走り)"));
        ImGui::Indent();
        ImGui::Checkbox(u8s(u8"足の運びを動く速さに合わせる"), &anim.matchPlaybackToMoveSpeed);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(u8"再生の速さ = 実際の水平の速さ ÷ クリップが1倍で進む速さ(約 211/秒)。オフにすると前の作り(足が滑る)。"));
        }
        ImGui::PushItemWidth(180.0f);
        ImGui::SliderFloat(u8s(u8"前のめり ふだん(度)"), &anim.walkLeanDegrees, -10.0f, 30.0f, "%.1f");
        ImGui::SliderFloat(u8s(u8"前のめり 走り(度)"), &anim.dashLeanDegrees, -10.0f, 40.0f, "%.1f");
        ImGui::SliderFloat(u8s(u8"腕の振り ふだん"), &anim.walkArmSwingScale, 0.3f, 2.5f, "%.2f");
        ImGui::SliderFloat(u8s(u8"腕の振り 走り"), &anim.dashArmSwingScale, 0.3f, 2.5f, "%.2f");
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(u8"1 = クリップのまま。大きいほど腕を前後に大きく振る。"));
        }
        ImGui::PopItemWidth();
        ImGui::Text(u8s(u8"今: 速さ %.0f / 再生の速さ %.2f"),
            m_playerAnimationComponent->GetActualHorizontalSpeed(), m_playerAnimationComponent->GetCurrentPlaybackSpeed());
        ImGui::Unindent();
    }
    if (ImGui::Button(u8s(u8"全部オン"))) {
        trial.sizeAndSpeed = trial.floorAhead = trial.padPlaceOnSwitch = true;
        ApplyFortniteTrial();
    }
    ImGui::SameLine();
    if (ImGui::Button(u8s(u8"全部オフ(今までの動き)"))) {
        trial = FortniteTrial{};
        ApplyFortniteTrial();
    }
    ImGui::Separator();
#endif
}

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  台本の命令。
//  FORTNITE_TRIAL <大きさと速さ 0|1> <床を1マス先 0|1> <コントローラーですぐ置く 0|1> [グリッド]
//  ASSERT_GRID_SIZE <値> / ASSERT_SPRINT_SPEED <最小> <最大>
// -----------------------------
bool GameScene::ExecuteDebugScriptFortniteTrialCommand(const std::string& command, std::istringstream& args)
{
    if (command == "FORTNITE_TRIAL") {
        int size = 0, floor = 0, pad = 0;
        args >> size >> floor >> pad;
        FortniteTrial& trial = GetFortniteTrial();
        float grid = 0.0f;
        if (args >> grid) {
            trial.gridSize = std::clamp(grid, 90.0f, 153.0f);
        }
        trial.sizeAndSpeed = size != 0;
        trial.floorAhead = floor != 0;
        trial.padPlaceOnSwitch = pad != 0;
        ApplyFortniteTrial();
        m_debugScriptStatus = "FORTNITE_TRIAL: OK";
        return true;
    }
    if (command == "ASSERT_GRID_SIZE") {
        float want = 0.0f;
        args >> want;
        if (std::abs(m_buildGridSpacing - want) > 0.5f) {
            m_debugScriptStatus = "ASSERT_GRID_SIZE: want " + std::to_string(want) + " got " + std::to_string(m_buildGridSpacing);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_GRID_SIZE: OK";
        }
        return true;
    }
    if (command == "ANIM_MATCH_SPEED") {
        // ANIM_MATCH_SPEED 0|1 … 足の運びを動く速さに合わせるか(0 = 前の作り。再生の速さは固定)。
        int on = 1;
        args >> on;
        if (m_playerAnimationComponent) {
            m_playerAnimationComponent->GetLocomotionSetup().matchPlaybackToMoveSpeed = on != 0;
        }
        m_debugScriptStatus = "ANIM_MATCH_SPEED: OK";
        return true;
    }
    if (command == "ASSERT_CLIP_SPEED") {
        // ASSERT_CLIP_SPEED <最小> <最大> … 実際の水平の速さ ÷ 今の再生の速さ(= クリップが1倍で進む速さ)が範囲の中か。
        // 足の運びを動く速さに合わせていれば、どの速さで動いても同じ値(小走り 約 211)になる = 足が床を滑らない(2026-11-17)。
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        const float actual = m_playerAnimationComponent ? m_playerAnimationComponent->GetActualHorizontalSpeed() : 0.0f;
        const float playback = m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentPlaybackSpeed() : 0.0f;
        const float clipSpeed = (playback > 0.0001f) ? actual / playback : 0.0f;
        const std::string detail = "speed " + std::to_string(actual) + " playback " + std::to_string(playback)
            + " clip " + std::to_string(clipSpeed);
        if (clipSpeed < lo || clipSpeed > hi) {
            m_debugScriptStatus = "ASSERT_CLIP_SPEED: " + detail;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_CLIP_SPEED: OK " + detail;
        }
        return true;
    }
    if (command == "ASSERT_SPRINT_SPEED") {
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        if (m_playerSprintSpeed < lo || m_playerSprintSpeed > hi) {
            m_debugScriptStatus = "ASSERT_SPRINT_SPEED: got " + std::to_string(m_playerSprintSpeed);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_SPRINT_SPEED: OK";
        }
        return true;
    }
    return false;
}
#endif
