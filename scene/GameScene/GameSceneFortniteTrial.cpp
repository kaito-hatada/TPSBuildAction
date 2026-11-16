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
