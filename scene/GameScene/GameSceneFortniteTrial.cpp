// -----------------------------
//  Fortnite 寄せ(試し)。依頼者が Fortnite の動画と比べるための切り替え(2026-11-16)。
//  仕様と数字の元: docs/第3回審査会/Fortnite寄せの試し.md / Fortnite動画の研究_1116.md
//  ・大きさと速さ(フリービルド・チュートリアル・ステージ1): グリッドを大きくし、歩き・ダッシュを Fortnite のマス/秒に寄せる。
//  ・床を1マス先: 前を水平に見ていても、床のプレビューを1マス先に出す(TryCreateCursorFloorPlacement)。
//  ・コントローラー: 建築中に別の種類のボタンを押したら、すぐ置く(UpdateBuildSystem)。
//  起動の間だけ覚え、設定ファイルには書かない(初めは全部オフ = 今までと同じ動き)。
//  GameScene の一部。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"
#include "system/FrameProfiler.h"
#include <functional>

#if GAME_ENABLE_IMGUI
// 台本の WIN_CLICK raw で使う(Application.cpp と同じ宣言)。
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
#endif

using namespace GameSceneInternal;

namespace
{
// 直前の FOOT_TRACK の「足の合い方」(ASSERT_FOOT_MATCH で見る。2026-12-11)。
float g_lastFootMatch = 0.0f;
// 直前の ASSERT_ARM_SWING で測った、体の前のめり(腰→首の向き。モデルの中で マイナスが前)の平均(2026-12-11)。
float g_lastTorsoLean = 0.0f;
// 試しのグリッドの範囲(2026-11-17 依頼者「一応広げてください。基本は 153」)。
constexpr float kTrialGridMin = 90.0f;
constexpr float kTrialGridMax = 300.0f;
// 壁の高さ ÷ 幅 の範囲(2026-11-21。Fortnite は 0.75)。
constexpr float kTrialWallHeightMin = 0.5f;
constexpr float kTrialWallHeightMax = 1.0f;

// 台本の ASSERT_POSE_STILL: 数えている間の状態(何フレーム見たか・ポーズが前のフレームと同じだったフレーム数)。
struct PoseTrack
{
    bool active = false;
    int framesLeft = 0;
    int still = 0;
    int counted = 0;
    Matrix4x4 last;
    // なめらかさ: 1フレームの動き(手の位置の差)が、前のフレームの動きからどれだけ変わったかの合計 ÷ 動きの合計。
    // 一定の速さで動けば 0 に近く、近いキーに飛ぶ(動く・止まるをくり返す)と大きい。
    Vector3 lastDelta;
    bool hasDelta = false;
    float sumJerk = 0.0f;
    float sumMove = 0.0f;
};
PoseTrack g_poseTrack;
}

GameScene::FortniteTrial& GameScene::GetFortniteTrial()
{
    // ステージを移っても(GameScene を作り直しても)オンのまま残すため、プロセスに1つだけ持つ。
    static FortniteTrial trial;
    return trial;
}

// -----------------------------
//  設定ファイル(GameSceneDebugSettings.txt)の読み書き。保存は Apply To Stage(ほかの Player の値と同じ。2026-11-18 依頼者確定)。
//  起動した時は保存したオン/オフをそのまま使う(大きさと速さはフリービルド・チュートリアル・ステージ1 で効く)。
//  自走検証の起動では読まずに初めの値(全部オフ)のままにする: テストは依頼者の設定ファイルを写して流すので、
//  保存した試しがオンだとテストの動きが変わってしまう。試しを確かめる台本は FORTNITE_TRIAL で切り替える。
// -----------------------------
bool GameScene::LoadFortniteTrialSetting(const std::string& key, float value)
{
    const bool automation = CDirectInput::IsAutomationLaunch();
    FortniteTrial& trial = GetFortniteTrial();
    const auto flag = [&](bool& target) { if (!automation) target = value != 0.0f; };
    const auto number = [&](float& target, float lo, float hi) { if (!automation) target = std::clamp(value, lo, hi); };
    if (key == "FortniteTrialSizeAndSpeed") { flag(trial.sizeAndSpeed); return true; }
    if (key == "FortniteTrialGrid") { number(trial.gridSize, kTrialGridMin, kTrialGridMax); return true; }
    if (key == "FortniteTrialWalkCells") { number(trial.walkCellsPerSecond, 0.5f, 4.0f); return true; }
    if (key == "FortniteTrialDashCells") { number(trial.dashCellsPerSecond, 0.5f, 4.0f); return true; }
    if (key == "FortniteTrialWallHeight") { number(trial.wallHeightRatio, kTrialWallHeightMin, kTrialWallHeightMax); return true; }
    if (key == "FortniteTrialFloorAhead") { flag(trial.floorAhead); return true; }
    if (key == "FortniteTrialPadPlace") { flag(trial.padPlaceOnSwitch); return true; }
    if (key == "AnimMatchSpeed") { flag(m_animMatchSpeed); return true; }
    if (key == "AnimMoveClipSet") {
        if (!automation) {
            const int set = static_cast<int>(value);
            m_animMoveClipSet = PlayerAnimationComponent::IsMoveClipSetAvailable(set) ? set : 0;
        }
        return true;
    }
    if (key == "AnimWalkLean") { number(m_animWalkLean, -10.0f, 30.0f); return true; }
    if (key == "AnimDashLean") { number(m_animDashLean, -10.0f, 40.0f); return true; }
    // 肘の振りが無い(11/22 までの)ファイルは、肩と同じ値にする(今までと同じ見た目)。肘の行は肩の行の後に書く。
    if (key == "AnimWalkSwing") { number(m_animWalkSwing, 0.0f, 2.5f); number(m_animWalkElbowSwing, 0.0f, 2.5f); return true; }
    if (key == "AnimDashSwing") { number(m_animDashSwing, 0.0f, 2.5f); number(m_animDashElbowSwing, 0.0f, 2.5f); return true; }
    if (key == "AnimBackLean") { number(m_animBackLean, -20.0f, 30.0f); return true; }
    if (key == "AnimBackSwing") { number(m_animBackSwing, 0.0f, 2.5f); return true; }
    if (key == "AnimWalkElbowSwing") { number(m_animWalkElbowSwing, 0.0f, 2.5f); return true; }
    if (key == "AnimDashElbowSwing") { number(m_animDashElbowSwing, 0.0f, 2.5f); return true; }
    if (key == "AnimBackElbowSwing") { number(m_animBackElbowSwing, 0.0f, 2.5f); return true; }
    return false;
}

void GameScene::AppendFortniteTrialSettingsText(std::ostream& out) const
{
    const FortniteTrial& trial = GetFortniteTrial();
    out << "FortniteTrialSizeAndSpeed " << (trial.sizeAndSpeed ? 1 : 0) << '\n';
    out << "FortniteTrialGrid " << trial.gridSize << '\n';
    out << "FortniteTrialWalkCells " << trial.walkCellsPerSecond << '\n';
    out << "FortniteTrialDashCells " << trial.dashCellsPerSecond << '\n';
    out << "FortniteTrialWallHeight " << trial.wallHeightRatio << '\n';
    out << "FortniteTrialFloorAhead " << (trial.floorAhead ? 1 : 0) << '\n';
    out << "FortniteTrialPadPlace " << (trial.padPlaceOnSwitch ? 1 : 0) << '\n';
    out << "AnimMatchSpeed " << (m_animMatchSpeed ? 1 : 0) << '\n';
    out << "AnimMoveClipSet " << m_animMoveClipSet << '\n';
    out << "AnimWalkLean " << m_animWalkLean << '\n';
    out << "AnimDashLean " << m_animDashLean << '\n';
    out << "AnimWalkSwing " << m_animWalkSwing << '\n';
    out << "AnimDashSwing " << m_animDashSwing << '\n';
    // 肘の行は肩の行の後に書く(読む時、肩の行が肘にも同じ値を入れてから、肘の行で上書きする)。
    out << "AnimBackLean " << m_animBackLean << '\n';
    out << "AnimBackSwing " << m_animBackSwing << '\n';
    out << "AnimWalkElbowSwing " << m_animWalkElbowSwing << '\n';
    out << "AnimDashElbowSwing " << m_animDashElbowSwing << '\n';
    out << "AnimBackElbowSwing " << m_animBackElbowSwing << '\n';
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
//  フリービルドと、objects を使うステージ(チュートリアル・ステージ1)で当てる。ステージはグリッド 90 の数で書いてあり、
//  ステージの倍率でグリッドに合わせて置く(2026-11-22。docs/第3回審査会/ステージの倍率.md)。プロトタイプには当てない。
//  applySettings = false は OnInit の初め(ステージを置く前)用で、グリッドと速さの数だけ変える。
// -----------------------------
void GameScene::ApplyFortniteTrial(bool applySettings)
{
#if GAME_ENABLE_DEBUG_UI
    // 自走検証: TPS_TEST_GRID=<グリッド>[,<壁の高さの割合>] なら、大きさの試しをオンにして始める(速さはマス/秒で今と同じ。
    // 台本の WALK の秒数がどのグリッドでも同じマス数になるように)。ステージの倍率の確かめ用。
    if (!applySettings && CDirectInput::IsAutomationLaunch()) {
        const std::string value = DebugOutput::GetEnv("TPS_TEST_GRID");
        if (!value.empty()) {
            FortniteTrial& testTrial = GetFortniteTrial();
            float grid = 90.0f;
            float ratio = 1.0f;
            if (sscanf_s(value.c_str(), "%f,%f", &grid, &ratio) >= 1) {
                const float baseGrid = std::max(1.0f, m_buildGridSpacing);
                testTrial.sizeAndSpeed = true;
                testTrial.gridSize = std::clamp(grid, kTrialGridMin, kTrialGridMax);
                testTrial.wallHeightRatio = std::clamp(ratio, kTrialWallHeightMin, kTrialWallHeightMax);
                testTrial.walkCellsPerSecond = m_playerMoveSpeed / baseGrid;
                testTrial.dashCellsPerSecond = m_playerSprintSpeed / baseGrid;
            }
        }
    }
#endif
    const FortniteTrial& trial = GetFortniteTrial();
    const bool trialStage = IsFreeBuildStage()
        || (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesObjectsFile);
    const bool want = trial.sizeAndSpeed && trialStage;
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
        // 壁の高さ = 幅 × 割合(Fortnite は 0.75)。床を積む間隔・階段の登る高さも同じだけ低くなる。
        m_buildLevelRatio = std::clamp(trial.wallHeightRatio, kTrialWallHeightMin, kTrialWallHeightMax);
    }
    else if (m_fortniteTrialApplied) {
        m_buildGridSpacing = m_trialBaseGridSize;
        m_playerMoveSpeed = m_trialBaseMoveSpeed;
        m_playerSprintSpeed = m_trialBaseSprintSpeed;
        m_buildLevelRatio = 1.0f;
        m_fortniteTrialApplied = false;
    }
    else {
        return;   // 何も変わらない
    }
    if (!applySettings) {
        NormalizeBuildingGridSettings();   // ステージを置く前: 1段の高さなどの数だけ決める
        return;
    }
    // グリッドを変えると、置いてある自分の建築も新しい大きさになる(グリッドサイズのスライダーと同じ)。
    // ステージの倍率が変わったら、ステージもその場で合わせる(ApplyDebugSettings の中の RebuildStageForScale)。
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
    ImGui::TextWrapped("%s", u8s(u8"Fortnite の動画と比べるための切り替え。ほかの Player の値と同じく Apply To Stage で保存し、次の起動でもそのまま使う。"));

    bool sizeChanged = ImGui::Checkbox(u8s(u8"大きさと速さ(フリービルド・チュートリアル・ステージ1)"), &trial.sizeAndSpeed);
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", u8s(u8"グリッドを大きくして(キャラが小さく見える)、歩き・ダッシュを Fortnite のマス/秒に寄せる。\n"
            u8"フリービルドと、チュートリアル・ステージ1 で効く(ステージはグリッドに合わせて大きさが変わる)。オンの間も、ふだんのグリッド・歩く速さ・ダッシュの速さ(Movement の欄・建築の窓)は元の値のまま保存する。"));
    }
    // 数値は「項目名」「スライダー」「直接入力」の2段(当たり判定の欄と同じ形。2026-11-17 依頼者指定)。
    //  enterOnly: 直接入力は Enter で決めた時だけ反映する(グリッドは打っている途中の値で建築を作り直さないように)。
    const auto sliderAndInput = [&](const char8_t* label, const char* id, float* value, float lo, float hi,
        const char* format, float step, float stepFast, const char8_t* tip, bool enterOnly) {
        ImGui::TextUnformatted(u8s(label));
        if (tip && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(tip));
        }
        bool edited = ImGui::SliderFloat((std::string("##") + id + "Slider").c_str(), value, lo, hi, format);
        if (tip && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(tip));
        }
        edited |= ImGui::InputFloat((std::string("##") + id + "Input").c_str(), value, step, stepFast, format,
            enterOnly ? ImGuiInputTextFlags_EnterReturnsTrue : ImGuiInputTextFlags_None);
        if (tip && ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(tip));
        }
        if (edited) {
            *value = std::clamp(*value, lo, hi);
        }
        return edited;
    };

    ImGui::Indent();
    ImGui::PushItemWidth(220.0f);
    sizeChanged |= sliderAndInput(u8"グリッド", "TrialGrid", &trial.gridSize, kTrialGridMin, kTrialGridMax, "%.0f", 3.0f, 30.0f,
        u8"114 で 壁の高さ ÷ 見た目の身長 ≒ 2.1、153 で 壁の幅 ÷ 身長 ≒ 2.8(Fortnite と同じ)。3 の倍数に丸める。\n"
        u8"編集1マス(グリッド ÷ 3)が体の判定の高さ(Torso Top)以上になると、下の1マスだけで通れてしまう。", true);
    sizeChanged |= sliderAndInput(u8"歩き(マス/秒)", "TrialWalk", &trial.walkCellsPerSecond, 0.5f, 4.0f, "%.2f", 0.01f, 0.1f,
        u8"Fortnite は 1.07 マス/秒。今のこのゲームは 1.35 マス/秒(グリッド 90・歩き 121)。", false);
    sizeChanged |= sliderAndInput(u8"ダッシュ(マス/秒)", "TrialDash", &trial.dashCellsPerSecond, 0.5f, 4.0f, "%.2f", 0.01f, 0.1f,
        u8"Fortnite は 1.26 マス/秒。今のこのゲームは 3.6 マス/秒(グリッド 90・ダッシュ 324)。", false);
    sizeChanged |= sliderAndInput(u8"壁の高さ(幅に対する割合)", "TrialWallHeight", &trial.wallHeightRatio,
        kTrialWallHeightMin, kTrialWallHeightMax, "%.2f", 0.01f, 0.05f,
        u8"壁の高さ = グリッド × この割合。Fortnite は 0.75(幅 512・高さ 384)。1.00 で今までと同じ正方形。\n"
        u8"床を積む間隔・階段の登る高さも同じだけ低くなり、階段の傾きは緩くなる。編集の縦のマスは 壁の高さ ÷ 3。", false);
    ImGui::PopItemWidth();
    if (m_fortniteTrialApplied) {
        ImGui::Text(u8s(u8"今: グリッド %.0f / 歩き %.0f / ダッシュ %.0f(元 %.0f / %.0f / %.0f)"),
            m_buildGridSpacing, m_playerMoveSpeed, m_playerSprintSpeed,
            m_trialBaseGridSize, m_trialBaseMoveSpeed, m_trialBaseSprintSpeed);
        ImGui::Text(u8s(u8"今: 壁の高さ %.1f(編集の縦の1マス %.1f)"), m_buildLevelHeight, m_buildLevelHeight / 3.0f);
    }
    else if (trial.sizeAndSpeed) {
        ImGui::TextDisabled("%s", u8s(u8"フリービルドではないので、今は効いていない"));
    }
    ImGui::Unindent();
    if (sizeChanged) {
        trial.gridSize = std::clamp(trial.gridSize, kTrialGridMin, kTrialGridMax);
        trial.walkCellsPerSecond = std::clamp(trial.walkCellsPerSecond, 0.5f, 4.0f);
        trial.dashCellsPerSecond = std::clamp(trial.dashCellsPerSecond, 0.5f, 4.0f);
        trial.wallHeightRatio = std::clamp(trial.wallHeightRatio, kTrialWallHeightMin, kTrialWallHeightMax);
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
    // 歩き・走りのアニメ(2026-11-17): 前のめり・腕の振り・足の運びを速さに合わせるか。ほかの値と同じく Apply To Stage で保存(2026-11-18)。
    if (m_playerAnimationComponent) {
        ImGui::TextUnformatted(u8s(u8"歩き・走りのアニメ"));
        ImGui::Indent();
        // 移動のアニメの組(2026-12-11 依頼者「比べられるように」)。選ぶとその場でクリップを読み直す。
        {
            ImGui::PushItemWidth(220.0f);
            if (ImGui::BeginCombo(u8s(u8"移動のアニメ"), PlayerAnimationComponent::GetMoveClipSetName(m_animMoveClipSet))) {
                for (int set = 0; set < PlayerAnimationComponent::GetMoveClipSetCount(); ++set) {
                    if (!PlayerAnimationComponent::IsMoveClipSetAvailable(set)) {
                        continue;
                    }
                    if (ImGui::Selectable(PlayerAnimationComponent::GetMoveClipSetName(set), set == m_animMoveClipSet)) {
                        m_animMoveClipSet = set;
                        ApplyPlayerDebugParameters();
                    }
                }
                ImGui::EndCombo();
            }
            ImGui::PopItemWidth();
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", u8s(u8"前・横へ動く時と後ろへ動く時のクリップ。\n"
                    u8"Mixamo 小走り / Mixamo 歩き / UE 小走り(12/10 までの作り。UE の素材なので提出物には使わない。比べる用)。\n"
                    u8"Release はいつも Mixamo(UE は選べない)。タイトル画面はいつも初めの組。"));
            }
        }
        ImGui::Checkbox(u8s(u8"足の運びを動く速さに合わせる"), &m_animMatchSpeed);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", u8s(u8"再生の速さ = 実際の水平の速さ ÷ クリップが1倍で進む速さ(前 約 150/秒・後ろ 約 171/秒)。オフにすると前の作り(足が滑る)。"));
        }
        ImGui::PushItemWidth(220.0f);
        constexpr const char8_t* kLeanTip = u8"上体を前に倒す角度(度)。背骨3本に等分して足す。マイナスで後ろへ反る。";
        constexpr const char8_t* kSwingTip = u8"肩(上腕)の振り。1 = クリップのまま・0 = 振らない。大きいほど腕を前後に大きく振る。";
        constexpr const char8_t* kElbowTip = u8"肘(前腕)の振り。1 = クリップのまま・0 = 振らない。肩を 0 にしても、肘から先は振れる。";
        sliderAndInput(u8"前のめり ふだん(度)", "AnimLeanWalk", &m_animWalkLean, -10.0f, 30.0f, "%.1f", 0.5f, 5.0f, kLeanTip, false);
        sliderAndInput(u8"前のめり 走り(度)", "AnimLeanDash", &m_animDashLean, -10.0f, 40.0f, "%.1f", 0.5f, 5.0f, kLeanTip, false);
        sliderAndInput(u8"前のめり 後ろ(度)", "AnimLeanBack", &m_animBackLean, -20.0f, 30.0f, "%.1f", 0.5f, 5.0f, kLeanTip, false);
        sliderAndInput(u8"肩の振り ふだん", "AnimSwingWalk", &m_animWalkSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kSwingTip, false);
        sliderAndInput(u8"肘の振り ふだん", "AnimElbowWalk", &m_animWalkElbowSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kElbowTip, false);
        sliderAndInput(u8"肩の振り 走り", "AnimSwingDash", &m_animDashSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kSwingTip, false);
        sliderAndInput(u8"肘の振り 走り", "AnimElbowDash", &m_animDashElbowSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kElbowTip, false);
        sliderAndInput(u8"肩の振り 後ろ", "AnimSwingBack", &m_animBackSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kSwingTip, false);
        sliderAndInput(u8"肘の振り 後ろ", "AnimElbowBack", &m_animBackElbowSwing, 0.0f, 2.5f, "%.2f", 0.05f, 0.25f, kElbowTip, false);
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
    const auto failWith = [this](const std::string& message) {
        m_debugScriptStatus = message;
        m_debugScriptActive = false;
    };
    // ---- 建築のボタンの長押しで置く・編集の視点(2026-11-19)----
    if (command == "BUILD_SETTINGS") {
        // BUILD_SETTINGS <長押しで置く 1|0> [秒] … 設定の「建築のボタンの長押し」と、置くまでの秒数(ファイルには書かない)。
        int holdPlace = 1;
        float seconds = m_buildHoldPlaceSeconds;
        args >> holdPlace >> seconds;
        GameSettings::GetInstance().SetBuildHoldPlace(holdPlace != 0);
        m_buildHoldPlaceSeconds = std::clamp(seconds, 0.05f, 0.5f);
        m_debugScriptStatus = "BUILD_SETTINGS: OK";
        return true;
    }
    if (command == "EDIT_VIEW") {
        // EDIT_VIEW Fortnite|Cursor … 設定の「編集の視点」(ファイルには書かない)。
        std::string name;
        args >> name;
        GameSettings::GetInstance().SetFortniteEditView(name != "Cursor");
        m_debugScriptStatus = "EDIT_VIEW: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_HOVER") {
        // ASSERT_EDIT_HOVER <マス番号 1〜9(床は1〜4)|0> … 今狙っているマス(0 = どのマスも狙っていない)。
        int want = 0;
        args >> want;
        int cell = -1;
        TryGetEditCellFromAim(cell);
        if (cell + 1 != want) failWith("ASSERT_EDIT_HOVER: want " + std::to_string(want) + " got " + std::to_string(cell + 1));
        else m_debugScriptStatus = "ASSERT_EDIT_HOVER: OK";
        return true;
    }
    if (command == "SET_PLAYER_BODY") {
        // SET_PLAYER_BODY <胴の上端> [胴と脚の半径] … 体の当たり判定の高さ・太さを変える(ファイルには書かない。2026-11-21)。
        float torsoTop = m_playerCollisionHeight;
        float radius = m_playerCollisionRadius;
        args >> torsoTop >> radius;
        m_playerCollisionHeight = std::clamp(torsoTop, 1.0f, 300.0f);
        m_playerCollisionRadius = std::clamp(radius, 1.0f, 120.0f);
        m_playerLegRadius = m_playerCollisionRadius;
        ApplyPlayerDebugParameters();
        m_debugScriptStatus = "SET_PLAYER_BODY: OK";
        return true;
    }
    // ---- FPS の計測(2026-11-19。system/FrameProfiler)----
    if (command == "PERF_BEGIN") {
        // PERF_BEGIN <名前> … ここから PERF_END までの、フレームの時間の平均・最悪・部分ごとの内訳を測る。
        // (下の SET_PLAYER_BODY は、依頼者の設定に左右されずに体の大きさで確かめる命令。2026-11-21)
        std::string name = "perf";
        args >> name;
        FrameProfiler::BeginSession(name);
        m_debugScriptStatus = "PERF_BEGIN: " + name;
        return true;
    }
    if (command == "PERF_END") {
        // PERF_END … 測り終えて debug_output/perf_<名前>.txt に書く。
        std::string summary;
        if (!FrameProfiler::EndSession(summary)) {
            failWith("PERF_END: no PERF_BEGIN");
        }
        else {
            m_debugScriptStatus = "PERF_END: " + summary;
        }
        return true;
    }
    if (command == "PERF_OVERLAY") {
        // PERF_OVERLAY 1|0 … F6 の表示を出す・消す(撮影用)。
        int on = 1;
        args >> on;
        FrameProfiler::SetOverlayVisible(on != 0);
        m_debugScriptStatus = "PERF_OVERLAY: OK";
        return true;
    }
    if (command == "ASSERT_IMGUI_MOUSE_BLOCKED") {
        // ASSERT_IMGUI_MOUSE_BLOCKED 1|0 … マウスの知らせを ImGui に渡さない状態か(遊んでいる間は 1。2026-11-20)。
        int want = 1;
        args >> want;
        const bool blocked = ImGuiSystem::IsMouseInputBlocked();
        if (blocked != (want != 0)) failWith("ASSERT_IMGUI_MOUSE_BLOCKED: got " + std::string(blocked ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_IMGUI_MOUSE_BLOCKED: OK";
        return true;
    }
    if (command == "WIN_CLICK") {
        // WIN_CLICK <x> <y> [raw] … ウィンドウの (x, y)(クライアント座標)へ、本物と同じ左クリックの知らせを送る(2026-11-20)。
        // ふつうは入口(Application::WndProc)を通る。raw を付けると入口の止めを通さず ImGui へ直接渡す(直す前の動きの再現)。
        int x = 0, y = 0;
        std::string mode;
        args >> x >> y >> mode;
        const HWND hwnd = Application::GetWindow();
        const LPARAM pos = MAKELPARAM(x, y);
        if (mode == "raw") {
            ImGui_ImplWin32_WndProcHandler(hwnd, WM_MOUSEMOVE, 0, pos);
            ImGui_ImplWin32_WndProcHandler(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
            ImGui_ImplWin32_WndProcHandler(hwnd, WM_LBUTTONUP, 0, pos);
        }
        else {
            SendMessage(hwnd, WM_MOUSEMOVE, 0, pos);
            SendMessage(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, pos);
            SendMessage(hwnd, WM_LBUTTONUP, 0, pos);
        }
        m_debugScriptStatus = "WIN_CLICK: OK";
        return true;
    }
    if (command == "ASSERT_DASH_ACTIVE") {
        // ASSERT_DASH_ACTIVE 0|1 … ダッシュが続いているか(後ろへ歩いている間・左右の持ち替えの一瞬も含む。2026-11-19)。
        int want = 0;
        args >> want;
        const bool active = m_playerControllerComponent && m_playerControllerComponent->IsDashActive();
        if (active != (want != 0)) failWith("ASSERT_DASH_ACTIVE: got " + std::string(active ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_DASH_ACTIVE: OK";
        return true;
    }
    if (command == "ASSERT_BUILD_PRESS") {
        // ASSERT_BUILD_PRESS 1|0 … 建築のボタンの長押しを数えている途中か(押し始めの記録があるか)。外れた時は今の値を出す。
        int want = 1;
        args >> want;
        const bool active = m_buildPressAction != InputAction::Count;
        const std::string detail = std::string(active ? "1" : "0") + " seconds " + std::to_string(m_buildPressSeconds)
            + " placed " + (m_buildPressPlaced ? "1" : "0") + " pad " + (m_buildPressIsPad ? "1" : "0")
            + " frame " + std::to_string(m_cameraFrameSeconds);
        if (active != (want != 0)) failWith("ASSERT_BUILD_PRESS: got " + detail);
        else m_debugScriptStatus = "ASSERT_BUILD_PRESS: OK " + detail;
        return true;
    }
    if (command == "ASSERT_CAMERA_LOOK") {
        // ASSERT_CAMERA_LOOK 1|0 … マウス・右スティックでカメラが回る状態か。
        int want = 1;
        args >> want;
        const bool look = m_tpsCamera && m_tpsCamera->IsMouseLookEnabled();
        if (look != (want != 0)) failWith("ASSERT_CAMERA_LOOK: got " + std::string(look ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_CAMERA_LOOK: OK";
        return true;
    }
    if (command == "DASH_SETTINGS") {
        // DASH_SETTINGS <切り替え 1|押している間 0> <揺れ 1|0> … ダッシュの入力と揺れの設定(ファイルには書かない。2026-11-17)。
        int toggle = 1, bob = 1;
        args >> toggle >> bob;
        GameSettings::GetInstance().SetDashToggle(toggle != 0);
        GameSettings::GetInstance().SetDashCameraBob(bob != 0);
        int fov = 1;   // 3つ目(省略可): ダッシュで視野を広げる(2026-12-04)
        if (args >> fov) {
            GameSettings::GetInstance().SetDashFov(fov != 0);
        }
        m_debugScriptStatus = "DASH_SETTINGS: OK";
        return true;
    }
    if (command == "ASSERT_MOVE_SPEED") {
        // ASSERT_MOVE_SPEED <最小> <最大> … 今の水平の速さ(1秒あたり。グリッド 90 の数で書き、横の倍率を掛けて比べる。2026-12-04)。
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        const float h = m_stageScale.h;
        const float v = m_playerAnimationComponent ? m_playerAnimationComponent->GetActualHorizontalSpeed() : 0.0f;
        std::ofstream(DebugOutput::Path("anim_check.txt"), std::ios::app) << "ASSERT_MOVE_SPEED " << v << std::endl;
        if (v < lo * h || v > hi * h) failWith("ASSERT_MOVE_SPEED: " + std::to_string(v));
        else m_debugScriptStatus = "ASSERT_MOVE_SPEED: OK " + std::to_string(v);
        return true;
    }
    if (command == "ASSERT_DASH_BOB") {
        // ASSERT_DASH_BOB 1|0 … ダッシュのカメラの揺れが効いているか(効き具合 0.9 以上 / 0)。
        // 効いている時は、揺れの角度が片側の角度より大きくないことも見る。
        int want = 1;
        args >> want;
        const float offsetDeg = m_tpsCamera ? m_tpsCamera->GetViewPitchOffset() * 57.2957795f : 0.0f;
        const bool active = m_dashBobWeight >= 0.9f;
        const bool off = m_dashBobWeight <= 0.0001f && std::abs(offsetDeg) < 0.0001f;
        const bool ok = (want != 0) ? (active && std::abs(offsetDeg) <= m_dashBobDegrees + 0.001f) : off;
        const std::string detail = "weight " + std::to_string(m_dashBobWeight) + " offset " + std::to_string(offsetDeg);
        if (!ok) {
            m_debugScriptStatus = "ASSERT_DASH_BOB: " + detail;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_DASH_BOB: OK " + detail;
        }
        return true;
    }
    if (command == "ASSERT_PIECE_SIZE") {
        // ASSERT_PIECE_SIZE <Wall|Floor|Stairs> x y z <幅> … そのマスの建築の幅(size.x)が値どおりで、
        // 中心の位置もそのグリッドの大きさのマスの所にあるか(床・階段。グリッドを変えた時の作り直しの確かめ。2026-11-17)。
        std::string typeName;
        BuildingGridCoord coord{};
        float width = 0.0f;
        args >> typeName >> coord.x >> coord.y >> coord.z >> width;
        const BuildingType type = (typeName == "Floor") ? BuildingType::Floor
            : (typeName == "Stairs") ? BuildingType::Stairs : BuildingType::Wall;
        const BuildingPieceRecord* record = m_buildingManager.FindPieceAtGrid(type, coord);
        std::string error;
        if (!record) {
            error = "no piece";
        }
        else if (std::abs(record->placement.size.x - width) > 0.5f) {
            error = "width " + std::to_string(record->placement.size.x);
        }
        else if (type != BuildingType::Wall
            && (std::abs(record->placement.position.x - (coord.x + 0.5f) * width) > 0.5f
                || std::abs(record->placement.position.z - (coord.z + 0.5f) * width) > 0.5f)) {
            error = "pos " + std::to_string(record->placement.position.x) + "," + std::to_string(record->placement.position.z);
        }
        if (!error.empty()) {
            m_debugScriptStatus = "ASSERT_PIECE_SIZE: " + typeName + " " + error;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_PIECE_SIZE: OK";
        }
        return true;
    }
    if (command == "FORTNITE_TRIAL") {
        int size = 0, floor = 0, pad = 0;
        args >> size >> floor >> pad;
        FortniteTrial& trial = GetFortniteTrial();
        float grid = 0.0f;
        if (args >> grid) {
            trial.gridSize = std::clamp(grid, kTrialGridMin, kTrialGridMax);
        }
        // 5つ目 = 壁の高さ(幅に対する割合)。書かなければ今の値(初め 0.75)。
        float wallRatio = 0.0f;
        if (args >> wallRatio) {
            trial.wallHeightRatio = std::clamp(wallRatio, kTrialWallHeightMin, kTrialWallHeightMax);
        }
        trial.sizeAndSpeed = size != 0;
        trial.floorAhead = floor != 0;
        trial.padPlaceOnSwitch = pad != 0;
        ApplyFortniteTrial();
        m_debugScriptStatus = "FORTNITE_TRIAL: OK";
        return true;
    }
    if (command == "ASSERT_WALL_HEIGHT") {
        // ASSERT_WALL_HEIGHT <高さ> … 今の1段の高さ(壁の高さ)。
        float want = 0.0f;
        args >> want;
        if (std::abs(m_buildLevelHeight - want) > 0.5f) {
            m_debugScriptStatus = "ASSERT_WALL_HEIGHT: want " + std::to_string(want) + " got " + std::to_string(m_buildLevelHeight);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_WALL_HEIGHT: OK";
        }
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
    if (command == "ANIM_INTERP") {
        // ANIM_INTERP 0|1 … アニメのキーの間を補間するか(0 = 11/20 までの、近いキーのポーズに飛ぶ動き。比べる用)。
        int on = 1;
        args >> on;
        PlayerAnimationComponent::SetKeyInterpolation(on != 0);
        m_debugScriptStatus = std::string("ANIM_INTERP: ") + (on != 0 ? "on" : "off");
        return true;
    }
    if (command == "FOOT_TRACK") {
        // FOOT_TRACK <フレーム数> <名前> [滑りの最大(%)] … 足(足首・つま先)の世界での位置を毎フレーム foot_<名前>.txt へ書く(2026-11-23)。
        // 足が着いている間(足首がその足の一番低い所 + 0.8 以内)に、つま先が体の進む向きへ動いた分 ÷ 体が進んだ分 = 滑り。
        // 足の運びが遅いとプラス(足が体と一緒に進む)、速いとマイナス。3つ目を書くと、左右どちらかの滑りがそれを超えたら失敗。
        // 5つ目(4つ目を使わない時は -1)を書くと、1歩の長さ(体が進んだ距離 ÷ 足が着いた回数)がそれより短ければ失敗。
        struct FootSample { Vector3 body, lf, rf, lt, rt; };
        static std::ofstream s_out;
        static std::vector<FootSample> s_samples;
        static int s_left = 0;
        int frames = 120;
        std::string name = "track";
        float maxSlidePercent = -1.0f;
        float minSlidePercent = -1.0f;   // 4つ目: 左右の大きい方がこれより小さければ失敗(前の値で滑ることを確かめる用)
        args >> frames >> name;
        if (!(args >> maxSlidePercent)) {
            maxSlidePercent = -1.0f;
        }
        if (!(args >> minSlidePercent)) {
            minSlidePercent = -1.0f;
        }
        if (s_left <= 0) {
            s_out.close();
            s_out.open(DebugOutput::Path("foot_" + name + ".txt"), std::ios::trunc);
            s_out << "frame state speed playback clipframe px pz yaw lfx lfy lfz rfx rfy rfz ltx lty ltz rtx rty rtz\n";
            s_samples.clear();
            s_left = std::max(2, frames);
        }
        if (m_playerAnimationComponent && m_playerObject) {
            FootSample s;
            m_playerAnimationComponent->GetBoneWorldPosition("mixamorig:LeftFoot", s.lf);
            m_playerAnimationComponent->GetBoneWorldPosition("mixamorig:RightFoot", s.rf);
            m_playerAnimationComponent->GetBoneWorldPosition("mixamorig:LeftToeBase", s.lt);
            m_playerAnimationComponent->GetBoneWorldPosition("mixamorig:RightToeBase", s.rt);
            const TransformComponent& tr = m_playerObject->GetTransform();
            s.body = tr.GetPosition();
            s_samples.push_back(s);
            s_out << s_samples.size() - 1 << ' ' << m_playerAnimationComponent->GetCurrentStateName()
                << ' ' << m_playerAnimationComponent->GetActualHorizontalSpeed()
                << ' ' << m_playerAnimationComponent->GetCurrentPlaybackSpeed()
                << ' ' << m_playerAnimationComponent->GetCurrentClipFrame()
                << ' ' << s.body.x << ' ' << s.body.z << ' ' << tr.GetRotation().y
                << ' ' << s.lf.x << ' ' << s.lf.y << ' ' << s.lf.z << ' ' << s.rf.x << ' ' << s.rf.y << ' ' << s.rf.z
                << ' ' << s.lt.x << ' ' << s.lt.y << ' ' << s.lt.z << ' ' << s.rt.x << ' ' << s.rt.y << ' ' << s.rt.z << '\n';
        }
        --s_left;
        if (s_left > 0) {
            --m_debugScriptIndex;
            m_debugScriptYield = true;
            m_debugScriptStatus = "FOOT_TRACK " + name;
            return true;
        }
        s_out.close();
        // 左右の足の滑り(%)
        float slide[2] = { 0.0f, 0.0f };
        for (int side = 0; side < 2; ++side) {
            float lowest = 1.0e9f;
            for (const FootSample& s : s_samples) {
                lowest = std::min(lowest, side == 0 ? s.lf.y : s.rf.y);
            }
            float along = 0.0f;
            float moved = 0.0f;
            for (std::size_t i = 1; i < s_samples.size(); ++i) {
                const FootSample& a = s_samples[i - 1];
                const FootSample& b = s_samples[i];
                if ((side == 0 ? b.lf.y : b.rf.y) > lowest + 0.8f) {
                    continue;
                }
                const Vector3 toe = (side == 0) ? (b.lt - a.lt) : (b.rt - a.rt);
                Vector3 body = b.body - a.body;
                body.y = 0.0f;
                const float len = body.Length();
                if (len < 1.0e-4f) {
                    continue;
                }
                along += (toe.x * body.x + toe.z * body.z) / len;
                moved += len;
            }
            slide[side] = (moved > 1.0e-3f) ? along / moved * 100.0f : 0.0f;
        }
        // 1歩の長さ = 体が進んだ距離 ÷ 足が着いた回数(左右の足の高さが、その足の高さの幅の下 1/4 へ入った回数。2026-12-04)
        int touchdowns = 0;
        for (int side = 0; side < 2; ++side) {
            float lo = 1.0e9f;
            float hi = -1.0e9f;
            for (const FootSample& s : s_samples) {
                const float y = (side == 0) ? s.lf.y : s.rf.y;
                lo = std::min(lo, y);
                hi = std::max(hi, y);
            }
            const float threshold = lo + (hi - lo) * 0.25f;
            bool down = false;
            for (const FootSample& s : s_samples) {
                const float y = (side == 0) ? s.lf.y : s.rf.y;
                if (y < threshold && !down) {
                    ++touchdowns;
                    down = true;
                }
                else if (y > threshold) {
                    down = false;
                }
            }
        }
        float travelled = 0.0f;
        for (std::size_t i = 1; i < s_samples.size(); ++i) {
            Vector3 d = s_samples[i].body - s_samples[i - 1].body;
            d.y = 0.0f;
            travelled += d.Length();
        }
        const float stride = (touchdowns > 0) ? travelled / static_cast<float>(touchdowns) : 0.0f;
        // 足の合い方(2026-12-11) = 足が着いている間に、つま先が体に対して後ろへ動く速さ ÷ 体の進む速さ(左右の平均)。
        //  1 で足が地面に止まっている。1 より小さいと足の運びが遅い(足が体と一緒に進む)。
        //  上の滑りは「足首が一番低い所 + 0.8」で着いているかを見るので、足を低く運ぶ歩きのクリップでは振り出しの足も
        //  着いていることになり、値が効かなかった(Mixamo の歩きでクリップの速さを変えても 約 90% のまま)。
        //  こちらは体に対して後ろへ動いているコマ(=着いている足)の速さの中ほど(遅い方から 60% の真ん中)を使う。
        //  合う「クリップの速さ」= 今の値 × この比。
        float footMatch[2] = { 0.0f, 0.0f };
        for (int side = 0; side < 2; ++side) {
            std::vector<float> backward;
            for (std::size_t i = 1; i < s_samples.size(); ++i) {
                const FootSample& a = s_samples[i - 1];
                const FootSample& b = s_samples[i];
                Vector3 body = b.body - a.body;
                body.y = 0.0f;
                const float len = body.Length();
                if (len < 1.0e-3f) {
                    continue;
                }
                const Vector3 rel = ((side == 0) ? (b.lt - b.body) - (a.lt - a.body) : (b.rt - b.body) - (a.rt - a.body));
                const float along = (rel.x * body.x + rel.z * body.z) / (len * len);
                if (along < 0.0f) {
                    backward.push_back(-along);
                }
            }
            if (!backward.empty()) {
                std::sort(backward.begin(), backward.end(), std::greater<float>());
                const std::size_t count = std::max<std::size_t>(1, backward.size() * 6 / 10);
                footMatch[side] = backward[count / 2];
            }
        }
        g_lastFootMatch = (footMatch[0] + footMatch[1]) * 0.5f;
        char detail[160];
        sprintf_s(detail, "slide L %.0f%% R %.0f%% stride %.1f match %.2f", slide[0], slide[1], stride, g_lastFootMatch);
        const float bigger = std::max(std::abs(slide[0]), std::abs(slide[1]));
        std::ofstream(DebugOutput::Path("anim_check.txt"), std::ios::app) << "FOOT_TRACK " << name << " " << detail << std::endl;
        // 5つ目: 1歩の長さの最小(ダッシュの歩幅が足りているか。2026-12-04)
        float minStride = -1.0f;
        if (!(args >> minStride)) {
            minStride = -1.0f;
        }
        if (minStride >= 0.0f && stride < minStride) {
            m_debugScriptStatus = "FOOT_TRACK " + name + ": " + detail + " want stride >= " + std::to_string(minStride);
            m_debugScriptActive = false;
        }
        else if ((maxSlidePercent >= 0.0f && bigger > maxSlidePercent) || (minSlidePercent >= 0.0f && bigger < minSlidePercent)) {
            m_debugScriptStatus = "FOOT_TRACK " + name + ": " + detail + " want " + std::to_string(static_cast<int>(minSlidePercent))
                + ".." + std::to_string(static_cast<int>(maxSlidePercent)) + "%";
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "FOOT_TRACK " + name + ": OK " + detail;
        }
        return true;
    }
    if (command == "ASSERT_FOOT_MATCH") {
        // ASSERT_FOOT_MATCH <最小> <最大> … 直前の FOOT_TRACK の「足の合い方」(1 で足が地面に止まっている)が範囲の中か(2026-12-11)。
        float lo = 0.0f;
        float hi = 10.0f;
        args >> lo >> hi;
        char detail[96];
        sprintf_s(detail, "foot match %.2f (want %.2f..%.2f)", g_lastFootMatch, lo, hi);
        m_debugScriptStatus = std::string("ASSERT_FOOT_MATCH ") + detail;
        if (g_lastFootMatch < lo || g_lastFootMatch > hi) {
            m_debugScriptActive = false;
        }
        return true;
    }
    if (command == "ASSERT_TORSO_LEAN") {
        // ASSERT_TORSO_LEAN <最小> <最大>(度) … 直前の ASSERT_ARM_SWING の間の体の前のめりの平均が範囲の中か(2026-12-11)。
        //  腰→首の向き。モデルの中の角度で、マイナスが前(立っている時 約 +6.5)。
        float lo = -90.0f;
        float hi = 90.0f;
        args >> lo >> hi;
        char detail[96];
        sprintf_s(detail, "lean %.1f (want %.1f..%.1f)", g_lastTorsoLean, lo, hi);
        m_debugScriptStatus = std::string("ASSERT_TORSO_LEAN ") + detail;
        if (g_lastTorsoLean < lo || g_lastTorsoLean > hi) {
            m_debugScriptActive = false;
        }
        return true;
    }
    if (command == "ASSERT_FINGER_CURL") {
        // ASSERT_FINGER_CURL <L|R> <最小> <最大>(度。2026-12-04) … 人差し指の曲がり = 付け根の節(Index1→Index2)と
        //  先の節(Index3→Index4)の向きの間の角度。0 で真っすぐ。歩きとダッシュで指の曲がりがそろっているかを見る。
        std::string side = "L";
        float lo = 0.0f;
        float hi = 180.0f;
        args >> side >> lo >> hi;
        const std::string prefix = (side == "R") ? "mixamorig:RightHandIndex" : "mixamorig:LeftHandIndex";
        Matrix4x4 m1, m2, m3, m4;
        if (!m_playerAnimationComponent || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "1", m1)
            || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "2", m2)
            || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "3", m3)
            || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "4", m4)) {
            m_debugScriptStatus = "ASSERT_FINGER_CURL: no bone";
            m_debugScriptActive = false;
            return true;
        }
        // 2026-12-11: 先の節は Index2→Index3 で見る(Index4 は指先の印の骨で、Mixamo のクリップでは Index3 と同じ位置になるコマがあり、
        //  角度が出なかった)。この測り方で Mixamo 小走り 約 84 度・UE 小走り 約 20 度。
        Vector3 a = m2.Translation() - m1.Translation();
        Vector3 b = m3.Translation() - m2.Translation();
        (void)m4;
        float curl = -1.0f;
        if (a.LengthSquared() > 1.0e-10f && b.LengthSquared() > 1.0e-10f) {
            a.Normalize();
            b.Normalize();
            curl = std::acos(std::clamp(a.Dot(b), -1.0f, 1.0f)) * 180.0f / 3.14159265f;
        }
        char detail[96];
        sprintf_s(detail, "curl %.1f (%s) want %.0f..%.0f", curl, m_playerAnimationComponent->GetCurrentStateName(), lo, hi);
        std::ofstream(DebugOutput::Path("anim_check.txt"), std::ios::app) << "ASSERT_FINGER_CURL " << side << " " << detail << std::endl;
        if (curl < lo || curl > hi) {
            m_debugScriptStatus = std::string("ASSERT_FINGER_CURL: ") + detail;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = std::string("ASSERT_FINGER_CURL: OK ") + detail;
        }
        return true;
    }
    if (command == "ASSERT_ARM_SWING") {
        // ASSERT_ARM_SWING <L|R> <フレーム数> <肩の最小> <肩の最大> <肘の最小> <肘の最大>(度。2026-11-23)
        // 肩 = 上腕の前後の角度(モデルの中の、下向きから前後へ)の振れ幅。肘 = 上腕と前腕の間の角度の振れ幅。
        struct ArmTrack { bool active = false; int left = 0; int count = 0; float sMin = 1e9f, sMax = -1e9f, eMin = 1e9f, eMax = -1e9f, sSum = 0.0f, leanSum = 0.0f; };
        static ArmTrack s_arm;
        std::string side = "L";
        int frames = 60;
        float shoulderLo = 0.0f, shoulderHi = 360.0f, elbowLo = 0.0f, elbowHi = 360.0f;
        args >> side >> frames >> shoulderLo >> shoulderHi >> elbowLo >> elbowHi;
        const std::string prefix = (side == "R") ? "mixamorig:Right" : "mixamorig:Left";
        Matrix4x4 arm, fore, hand;
        if (!m_playerAnimationComponent || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "Arm", arm)
            || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "ForeArm", fore)
            || !m_playerAnimationComponent->GetBoneModelMatrix(prefix + "Hand", hand)) {
            m_debugScriptStatus = "ASSERT_ARM_SWING: no bone";
            m_debugScriptActive = false;
            s_arm = ArmTrack{};
            return true;
        }
        if (!s_arm.active) {
            s_arm = ArmTrack{};
            s_arm.active = true;
            s_arm.left = std::max(2, frames);
        }
        constexpr float kRadToDeg = 180.0f / 3.14159265358979f;
        Vector3 upper = fore.Translation() - arm.Translation();
        Vector3 lower = hand.Translation() - fore.Translation();
        const float shoulder = std::atan2(upper.z, -upper.y) * kRadToDeg;
        upper.Normalize();
        lower.Normalize();
        const float elbow = std::acos(std::clamp(upper.Dot(lower), -1.0f, 1.0f)) * kRadToDeg;
        s_arm.sMin = std::min(s_arm.sMin, shoulder);
        s_arm.sMax = std::max(s_arm.sMax, shoulder);
        s_arm.eMin = std::min(s_arm.eMin, elbow);
        s_arm.eMax = std::max(s_arm.eMax, elbow);
        // 記録用(2026-12-11): 肩の角度の平均(+ が前)と、体の前のめり(腰→首の向き。+ が前)の平均。
        s_arm.sSum += shoulder;
        {
            Matrix4x4 hips, neck;
            if (m_playerAnimationComponent->GetBoneModelMatrix("mixamorig:Hips", hips)
                && m_playerAnimationComponent->GetBoneModelMatrix("mixamorig:Neck", neck)) {
                const Vector3 t = neck.Translation() - hips.Translation();
                s_arm.leanSum += std::atan2(t.z, t.y) * kRadToDeg;
            }
        }
        ++s_arm.count;
        if (--s_arm.left > 0) {
            --m_debugScriptIndex;
            m_debugScriptYield = true;
            return true;
        }
        const float shoulderRange = s_arm.sMax - s_arm.sMin;
        const float elbowRange = s_arm.eMax - s_arm.eMin;
        char poseDetail[160];
        sprintf_s(poseDetail, "front %.1f back %.1f mean %.1f elbow %.1f..%.1f lean %.1f",
            s_arm.sMax, s_arm.sMin, s_arm.sSum / std::max(1, s_arm.count), s_arm.eMin, s_arm.eMax,
            s_arm.leanSum / std::max(1, s_arm.count));
        g_lastTorsoLean = s_arm.leanSum / std::max(1, s_arm.count);
        s_arm = ArmTrack{};
        char detail[96];
        sprintf_s(detail, "shoulder %.1f elbow %.1f", shoulderRange, elbowRange);
        std::ofstream(DebugOutput::Path("anim_check.txt"), std::ios::app) << "ASSERT_ARM_SWING " << side << " " << detail
            << " (" << m_playerAnimationComponent->GetCurrentStateName() << " " << poseDetail << ")" << std::endl;
        if (shoulderRange < shoulderLo || shoulderRange > shoulderHi || elbowRange < elbowLo || elbowRange > elbowHi) {
            m_debugScriptStatus = std::string("ASSERT_ARM_SWING: ") + detail;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = std::string("ASSERT_ARM_SWING: OK ") + detail;
        }
        return true;
    }
    if (command == "UI_SCALE") {
        // UI_SCALE <倍率> … ゲームのUIの大きさを変える(Inspector の Player > Display と同じ。2026-11-24)。
        // 文字は次のフレームの頭で焼き直すので、焼き直すまでこの行で待つ。
        float value = 1.0f;
        args >> value;
        m_uiScale = std::round(std::clamp(value, ImGuiSystem::kUiScaleMin, ImGuiSystem::kUiScaleMax) * 20.0f) / 20.0f;
        ImGuiSystem::SetUiScale(m_uiScale);
        if (std::abs(ImGuiSystem::GetUiScale() - m_uiScale) > 0.001f) {
            --m_debugScriptIndex;
            m_debugScriptYield = true;
            return true;
        }
        m_debugScriptStatus = "UI_SCALE " + std::to_string(m_uiScale);
        return true;
    }
    if (command == "PAUSE_MENU" || command == "RESUME_GAMEPLAY") {
        // PAUSE_MENU … ポーズの画面(設定を開いていたら閉じる)/ RESUME_GAMEPLAY … ゲームに戻る(見た目の検証用)。
        if (command == "PAUSE_MENU") {
            OpenPauseMenu();
            m_pauseUiState = PauseUiState::PauseMenu;
        }
        else {
            ResumeGameplay();
        }
        m_debugScriptStatus = command;
        return true;
    }
    if (command == "CONFIRM_DIALOG") {
        // CONFIRM_DIALOG restart|title|stageselect|none … ポーズの確かめる窓を出す・閉じる(見た目の検証用)。
        std::string which;
        args >> which;
        m_confirmDialog = (which == "restart") ? PauseConfirmDialog::Restart
            : (which == "title") ? PauseConfirmDialog::ReturnToTitle
            : (which == "stageselect") ? PauseConfirmDialog::ReturnToStageSelect : PauseConfirmDialog::None;
        m_debugScriptStatus = "CONFIRM_DIALOG " + which;
        return true;
    }
    if (command == "ANIM_STYLE") {
        // ANIM_STYLE <名前> <値> … 歩き・走り・後ろのアニメの見た目を実行中だけ変える(Inspector の Fortnite 寄せの欄と同じ値)。
        // 名前: walkLean dashLean backLean walkSwing dashSwing backSwing walkElbow dashElbow backElbow
        std::string key;
        float value = 0.0f;
        args >> key >> value;
        // clipLean / clipSwing … 今の組の「クリップの直し」を実行中だけ変える(直しの値を測って決める用。2026-12-11)。
        if ((key == "clipLean" || key == "clipSwing") && m_playerAnimationComponent) {
            PlayerAnimationSetupDesc& anim = m_playerAnimationComponent->GetLocomotionSetup();
            (key == "clipLean" ? anim.walkClipLeanOffset : anim.walkClipSwingScale) = value;
            m_debugScriptStatus = "ANIM_STYLE " + key;
            return true;
        }
        float* target = nullptr;
        if (key == "walkLean") target = &m_animWalkLean;
        else if (key == "dashLean") target = &m_animDashLean;
        else if (key == "backLean") target = &m_animBackLean;
        else if (key == "walkSwing") target = &m_animWalkSwing;
        else if (key == "dashSwing") target = &m_animDashSwing;
        else if (key == "backSwing") target = &m_animBackSwing;
        else if (key == "walkElbow") target = &m_animWalkElbowSwing;
        else if (key == "dashElbow") target = &m_animDashElbowSwing;
        else if (key == "backElbow") target = &m_animBackElbowSwing;
        if (!target) {
            m_debugScriptStatus = "ANIM_STYLE: unknown " + key;
            m_debugScriptActive = false;
            return true;
        }
        *target = value;
        ApplyPlayerDebugParameters();
        m_debugScriptStatus = "ANIM_STYLE " + key;
        return true;
    }
    if (command == "ANIM_MOVE_SET") {
        // ANIM_MOVE_SET <組> … 移動のアニメの組を変える(0 Mixamo 小走り / 1 Mixamo 歩き / 2 UE。2026-12-11)。
        int set = 0;
        args >> set;
        m_animMoveClipSet = PlayerAnimationComponent::IsMoveClipSetAvailable(set) ? set : 0;
        ApplyPlayerDebugParameters();
        m_debugScriptStatus = "ANIM_MOVE_SET " + std::to_string(m_animMoveClipSet);
        return true;
    }
    if (command == "ANIM_CLIP_SPEED") {
        // ANIM_CLIP_SPEED <前> <後ろ> [ダッシュ] … クリップが1倍で進む速さ(キャラの倍率あたり)を実行中だけ変える。足の滑りを測って決める用。
        float fwd = 0.0f;
        float back = 0.0f;
        args >> fwd >> back;
        if (m_playerAnimationComponent) {
            auto& setup = m_playerAnimationComponent->GetLocomotionSetup();
            setup.forwardClipSpeedPerScale = std::max(0.1f, fwd);
            setup.backClipSpeedPerScale = std::max(0.1f, back);
            float dash = 0.0f;
            if (args >> dash) {
                setup.dashClipSpeedPerScale = std::max(0.1f, dash);
            }
        }
        m_debugScriptStatus = "ANIM_CLIP_SPEED";
        return true;
    }
    if (command == "ASSERT_POSE_STILL") {
        // ASSERT_POSE_STILL <ボーン名> <フレーム数> <最小> <最大> … 続くフレームのうち、ボーンのポーズが前のフレームと
        // 同じだったフレームが最小〜最大か(補間が効いていれば、動いている間は毎フレーム変わる。2026-11-21)。
        // 6つ目(省略可) = なめらかさ(動きの変わり方の合計 ÷ 動きの合計)の最大。
        std::string bone;
        int frames = 60;
        int minStill = 0;
        int maxStill = 0;
        float maxJerk = 1000.0f;
        args >> bone >> frames >> minStill >> maxStill;
        if (!(args >> maxJerk)) {
            maxJerk = 1000.0f;
        }
        Matrix4x4 now;
        if (!m_playerAnimationComponent || !m_playerAnimationComponent->GetBoneModelMatrix(bone, now)) {
            m_debugScriptStatus = "ASSERT_POSE_STILL: no bone " + bone;
            m_debugScriptActive = false;
            g_poseTrack = PoseTrack{};
            return true;
        }
        if (!g_poseTrack.active) {
            g_poseTrack = PoseTrack{};
            g_poseTrack.active = true;
            g_poseTrack.framesLeft = std::max(1, frames);
            g_poseTrack.last = now;
        }
        else {
            bool same = true;
            for (int r = 0; r < 4 && same; ++r) {
                for (int c = 0; c < 4; ++c) {
                    if (std::abs(now.m[r][c] - g_poseTrack.last.m[r][c]) > 1.0e-5f) {
                        same = false;
                        break;
                    }
                }
            }
            g_poseTrack.still += same ? 1 : 0;
            const Vector3 delta = now.Translation() - g_poseTrack.last.Translation();
            if (g_poseTrack.hasDelta) {
                g_poseTrack.sumJerk += (delta - g_poseTrack.lastDelta).Length();
                g_poseTrack.sumMove += delta.Length();
            }
            g_poseTrack.lastDelta = delta;
            g_poseTrack.hasDelta = true;
            ++g_poseTrack.counted;
            g_poseTrack.last = now;
            --g_poseTrack.framesLeft;
        }
        if (g_poseTrack.framesLeft > 0) {
            --m_debugScriptIndex;
            m_debugScriptYield = true;   // 次のフレームでもう一度
            return true;
        }
        const int still = g_poseTrack.still;
        const int counted = g_poseTrack.counted;
        const float jerk = (g_poseTrack.sumMove > 1.0e-4f) ? g_poseTrack.sumJerk / g_poseTrack.sumMove : 0.0f;
        g_poseTrack = PoseTrack{};
        const std::string detail = "still " + std::to_string(still) + " / " + std::to_string(counted) + " jerk " + std::to_string(jerk);
        if (still < minStill || still > maxStill || jerk > maxJerk) {
            m_debugScriptStatus = "ASSERT_POSE_STILL: " + detail
                + " want still [" + std::to_string(minStill) + "," + std::to_string(maxStill) + "] jerk <= " + std::to_string(maxJerk);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_POSE_STILL: OK " + detail;
        }
        return true;
    }
    if (command == "ANIM_MATCH_SPEED") {
        // ANIM_MATCH_SPEED 0|1 … 足の運びを動く速さに合わせるか(0 = 前の作り。再生の速さは固定)。
        int on = 1;
        args >> on;
        if (m_playerAnimationComponent) {
            m_animMatchSpeed = on != 0;
            m_playerAnimationComponent->GetLocomotionSetup().matchPlaybackToMoveSpeed = m_animMatchSpeed;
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
