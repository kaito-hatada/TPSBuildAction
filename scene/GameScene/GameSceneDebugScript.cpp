// -----------------------------
//  AI 自走検証用の台本(DebugScript.txt)の読み込み・実行・ASSERT・スクリーンショット。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

#if GAME_ENABLE_DEBUG_UI
#include <cmath>
#include <chrono>
#include <thread>
#include "system/BoxDrawRecorder.h"
#include "system/CAnimationClip.h"
#include "system/CAnimationClipIO.h"

namespace
{
// -----------------------------
//  授業のキーフレームの数値例（カーブエディタ解説の 4.3 / 5.2 / 6.2 章）と、保存・読み込みの往復を確かめる。
//  失敗した時は理由を、成功した時は空文字を返す。
// -----------------------------
std::string RunAnimationCurveSelfTest()
{
    auto nearlyEqual = [](float a, float b, float eps) { return std::fabs(a - b) <= eps; };
    char buffer[128];

    // 4.3: 接線 0 (Flat) のエルミートは、u=0.25 で 0.156（イーズイン）
    {
        CAnimationCurve curve;
        curve.SetKey(0.0f, 0.0f);
        curve.SetKey(1.0f, 1.0f);
        for (int k = 0; k < 2; ++k) {
            curve.GetKey(k).interp = InterpMode::Hermite;
            curve.GetKey(k).tangent = TangentMode::Flat;
            curve.RefreshTangents(k);
        }
        const float v = curve.Evaluate(0.25f, -1.0f);
        if (!nearlyEqual(v, 0.15625f, 1.0e-4f)) {
            std::snprintf(buffer, sizeof(buffer), "flat hermite u=0.25 want 0.156 got %.4f", v);
            return buffer;
        }
    }

    // 5.2: 区間 10 秒・接線 1 なら直線になる（dt を掛け忘れると 1.656 になる）
    {
        CAnimationCurve curve;
        curve.SetKey(0.0f, 0.0f);
        curve.SetKey(10.0f, 10.0f);
        for (int k = 0; k < 2; ++k) {
            CKeyframe& key = curve.GetKey(k);
            key.interp = InterpMode::Hermite;
            key.tangent = TangentMode::Free;
            key.inTangent = 1.0f;
            key.outTangent = 1.0f;
        }
        const float v = curve.Evaluate(2.5f, -1.0f);
        if (!nearlyEqual(v, 2.5f, 1.0e-3f)) {
            std::snprintf(buffer, sizeof(buffer), "hermite dt want 2.5 got %.4f", v);
            return buffer;
        }
    }

    // 6.2: Auto は行き過ぎる（1.070）、止めたいキーを Flat にすると 1.0 で止まる
    {
        CAnimationCurve curve;
        curve.SetKey(0.0f, 0.0f);
        curve.SetKey(1.0f, 1.0f);
        curve.SetKey(2.0f, 1.0f);
        for (int k = 0; k < 3; ++k) {
            curve.GetKey(k).interp = InterpMode::Hermite;
            curve.GetKey(k).tangent = TangentMode::Auto;
        }
        for (int k = 0; k < 3; ++k) {
            curve.RefreshTangents(k);
        }
        const float overshoot = curve.Evaluate(1.25f, -1.0f);
        if (!nearlyEqual(overshoot, 1.0703f, 2.0e-3f)) {
            std::snprintf(buffer, sizeof(buffer), "auto overshoot want 1.070 got %.4f", overshoot);
            return buffer;
        }
        curve.GetKey(1).tangent = TangentMode::Flat;
        curve.GetKey(2).tangent = TangentMode::Flat;
        for (int k = 0; k < 3; ++k) {
            curve.RefreshTangents(k);
        }
        const float flat = curve.Evaluate(1.25f, -1.0f);
        if (!nearlyEqual(flat, 1.0f, 1.0e-4f)) {
            std::snprintf(buffer, sizeof(buffer), "flat stop want 1.000 got %.4f", flat);
            return buffer;
        }
    }

    // 保存 → 読み込みで、同じ時刻の値が変わらないこと（手動の接線 Broken も残ること）
    {
        CAnimationClip clip;
        clip.m_name = "SelfTest";
        clip.m_duration = 0.6f;
        clip.m_blendMode = CAnimationClip::BlendMode::Override;
        const int joint = clip.FindOrAddJoint("mixamorig:RightArm");
        CAnimationCurve& rotX = clip.Curve(joint, CAnimationClip::Channel::RotX);
        rotX.SetKey(0.0f, 0.0f);
        rotX.SetKey(0.3f, -45.0f);
        rotX.SetKey(0.6f, 10.0f);
        for (int k = 0; k < rotX.GetKeyCount(); ++k) {
            rotX.GetKey(k).interp = InterpMode::Hermite;
        }
        rotX.GetKey(1).tangent = TangentMode::Broken;
        rotX.GetKey(1).inTangent = -80.0f;
        rotX.GetKey(1).outTangent = 30.0f;
        for (int k = 0; k < rotX.GetKeyCount(); ++k) {
            rotX.RefreshTangents(k);
        }

        const std::string fileName = DebugOutput::Path("selftest_anim.clip.txt");
        CAnimationClip loaded;
        if (!CAnimationClipIO::Save(clip, fileName) || !CAnimationClipIO::Load(fileName, loaded)) {
            return "clip save/load failed";
        }
        const int loadedJoint = loaded.FindJoint("mixamorig:RightArm");
        if (loaded.m_name != clip.m_name || loaded.m_blendMode != clip.m_blendMode || loadedJoint < 0) {
            return "clip header mismatch after load";
        }
        for (int i = 0; i <= 12; ++i) {
            const float t = 0.05f * static_cast<float>(i);
            const float a = clip.EvaluateJoint(t, joint).rot.x;
            const float b = loaded.EvaluateJoint(t, loadedJoint).rot.x;
            if (!nearlyEqual(a, b, 1.0e-3f)) {
                std::snprintf(buffer, sizeof(buffer), "clip round trip t=%.2f want %.3f got %.3f", t, a, b);
                return buffer;
            }
        }
    }

    return std::string();
}
}

// -----------------------------
//  AIが手動操作なしで建築・編集を検証するためのデバッグスクリプト。
//  1行1コマンドのテキストファイル(DebugScript.txt)を起動時に読み込み、
//  キー/マウス入力を介さず既存のprivate関数を直接呼び出して実行する。
//
//  対応コマンド:
//    TELEPORT x y z            Playerを指定座標へ瞬間移動する
//    FACE_YAW n                 Playerの向きを4方向(0-3)のいずれかにする
//    COLLISION_VISIBLE a b c [d e]
//                               当たり判定の可視化を0|1で切り替える
//                               (体 / 足場判定の円 / 頭の円 / 見た目の身長の線 / 接地面と段差の線)
//    FOOT_SUPPORT_MARGIN value  足場判定の余裕を実行中だけ上書きする(設定ファイルへは保存しない)
//    BODY_SHAPE legR legTop torsoR torsoTop headR headTop
//                               体の当たり判定(脚・胴・頭の3段)を実行中だけ上書きする(同上)
//    BODY_SHAPE restore         最初に上書きする前の体の形へ戻す
//    GLASS_ALPHA a              半透明(ガラス)の壁の濃さを実行中だけ変える
//    ASSERT_GLASS_PIECES n      半透明(ガラス)の壁の数を検証する
//    STAIRS_STEP_UP_HEIGHT value 階段を歩いて登れる段差の上限を実行中だけ上書きする(同上)
//    CAMERA_DISTANCE value      TPSCameraの最大距離を実行中だけ上書きする(設定ファイルへは保存しない)
//    CAMERA_TARGET_HEIGHT value TPSCameraの注視点の高さを実行中だけ上書きする(同上)
//    CAMERA_YAW degrees         TPSCameraのYawを度数で直接設定する(マウス不要)
//    CAMERA_PITCH degrees       TPSCameraのPitchを度数で直接設定する(カーソルの
//                               縦向き=頭上グリッド候補への切り替えを検証する用)
//    START_PLAYING               Playing状態を開始する(移動・重力もこれで有効化)
//    SET_BUILD_MODE mode        EditableWall/EditableFloor/PlainWall/PlainFloor/PlainStairs
//    PLACE                      現在のプレビュー位置へ配置する
//    UNDO                       最後に置いたピースを削除する
//    DESTROY_AT type x y z      指定した種類(Wall/Floor/Stairs)・グリッド座標の
//                               ピースを1つ破壊する(根本(Root/Support)の崩壊を
//                               Undoの順序に関係なく検証するための経路)
//    PLACE_GRID type x y z yaw editable fixed
//                               指定グリッドへ検証用ピースを置く
//    CREATE_STAGE_MODE on|off   CreateStage Mode(Cキー相当)を切り替える
//    QUICK_PLACE mode           CreateStage Mode中に、指定ピースを即座に配置する
//                               (PlainWall/PlainFloor/PlainStairs)
//    JUMP                       Spaceキー相当。接地中なら実際のジャンプ速度を入れる
//    WALK dx dz seconds [dash]  指定した向きへ指定秒数だけ歩く(通常の移動処理を通す。dash=1で走る)
//    TRACK_BEGIN                毎フレームの位置の記録を開始する
//    TRACK_ASSERT maxStep maxFlips minY maxY notInside
//                               TRACK_BEGIN からの全フレームを検査する(すり抜け・押し出し・ガタつき)
//    ASSERT_INSIDE_PIECE x y z 0|1  その座標で体がピースの中に入っているかを検証する
//    CLIMB                      Eキー相当。空中でよじ登り条件を満たす時だけ実際に登る
//    BEGIN_EDIT                 画面中央のEditable Wall/Floorの編集を開始する
//    BEGIN_EDIT_AT type x y z   指定グリッドのEditable Wall/Floorを編集対象にする
//    SELECT_PATTERN name        壁/床の検証用パターンを選択する
//    APPLY_EDIT                 選択パターンを適用する
//    RESET_EDIT                 編集対象を初期形状へ戻す
//    CANCEL_EDIT                編集を終了する
//    ASSERT_PIECE_COUNT n       現在の建築ピース数を検証する
//    ASSERT_FLOOR_CELLS x y z a b c d  床2x2セル状態を検証する
//    ASSERT_PIECE_EXISTS type x y z / ASSERT_NO_PIECE type x y z
//    ASSERT_FLOOR_SUPPORT x y z expected  足場判定の有無を検証する
//    ASSERT_CEILING x y z expected        天井判定の有無を検証する
//    ASSERT_BODY_BLOCKED x y z expected   体が床の板にぶつかって押し戻されるかを検証する
//    ASSERT_WALL_PUSH gx gy gz dy dist expected
//                               そのグリッドの壁の前(壁面から dist・壁の下端から dy の高さ)に
//                               立った時、壁に押し戻されるかを検証する(脚・胴の段ごとの太さの確認用)
//    ASSERT_RAY_HIT ox oy oz dx dy dz expected  レイ判定の有無を検証する
//    ASSERT_STAGE Tutorial|FreeBuild      現在のステージ種別を検証する
//    ASSERT_TIME_LIMIT on|off             制限時間の有効/無効を検証する
//    ASSERT_PROGRESS min max              ステージ進捗バーの値(0〜1)が範囲内か検証する
//    SET_DIFFICULTY Beginner|Intermediate|Expert  ゲームモード(難易度)を変える(保存しない)
//    ASSERT_HINT arrow|guide|text|camera on|off   そのヒントを出す設定かを検証する
//    DEBUG_UI on|off                      資料用にDebugUIを丸ごと消す(Debug/Develop限定)
//    SHADOW 0|1                 シャドウマップの有効/無効を切り替える(保存はしない)
//    ASSERT_SHADOWED x y z 0|1  指定ワールド座標が影の中かを検証する
//    ASSERT_PREVIEW type x y z yaw expected  現在の建築プレビュー候補を検証する
//    ASSERT_PLACEMENT_ALLOWED type x y z yaw expected  指定グリッドの配置可否を検証する
//    DUMP_PREVIEW name          現在の建築プレビュー候補をdebug_output/name.txtへ保存する
//    WAIT ms                    指定ミリ秒待つ(次のPresentまで結果を反映させる用)
//    SCREENSHOT name             debug_output/name.png へ保存する
//    # から始まる行、空行は無視する
// -----------------------------
#pragma region AIデバッグスクリプト

namespace
{
constexpr const char* kDebugScriptFileName = "tests/scripts/Flow/DebugScript.txt";   // 自動テストの台本は tests/scripts/<分類>/ (2026-11-16)
constexpr const char* kDebugStageOverrideFileName = "DebugStage.txt";
const std::string kDebugScreenshotDirectory = DebugOutput::Dir();
// DebugScript.txtが存在するだけで実行されないよう、環境変数による明示的な
// 有効化を必須にする(通常のダブルクリック/Visual StudioのF5起動では絶対に
// 有効にならない)。AIが自動検証でexeを起動する時だけこの環境変数を立てて
// 使う。DebugScript.txtの中身を消し忘れても、依頼者の通常起動には一切影響しない。
constexpr const char* kDebugScriptEnableEnvVar = "TPS_ENABLE_DEBUG_SCRIPT";
// F13: エディタ自動検証。DebugScript とは別ゲート・別ファイル・別結果ファイル。
constexpr const char* kEditorScriptFileName = "tests/scripts/Editor/EditorScript.txt";
constexpr const char* kEditorScriptEnableEnvVar = "TPS_ENABLE_EDITOR_SCRIPT";

bool IsDebugScriptEnabledByEnvironment()
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    // MSVCではgetenvがC4996(非推奨)のため、_dupenv_sを使う。
    const errno_t err = _dupenv_s(&value, &valueLength, kDebugScriptEnableEnvVar);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}

bool IsEditorScriptEnabledByEnvironment()
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, kEditorScriptEnableEnvVar);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}
}

void GameScene::ApplyDebugStageOverrideIfPresent()
{
    // エディタの自走検証(TPS_ENABLE_EDITOR_SCRIPT)でも、開くステージを選べるようにする。
    if (!IsDebugScriptEnabledByEnvironment() && !IsEditorScriptEnabledByEnvironment()) {
        return;
    }

    // 開くステージは環境変数 TPS_DEBUG_STAGE を先に見る(テストを同時に流す時はファイルを書かない)。
    // "-" は「ステージを上書きしない」(前の検証の残りの DebugStage.txt も読まない)。
    std::string stageName = DebugOutput::GetEnv("TPS_DEBUG_STAGE");
    if (stageName == "-") {
        return;
    }
    if (stageName.empty()) {
        std::ifstream file(kDebugStageOverrideFileName);
        if (!file || !(file >> stageName)) {
            return;
        }
    }

    if (!TryParseStageDebugName(stageName, m_currentStageId)) {
        m_debugScriptStatus = "DebugStage: unknown stage " + stageName;
    }
}

// -----------------------------
//  自走検証のファイル名の %STAGE% を今のステージ名(Tutorial1 など)に置き換える。
//  クリア画面の「次のステージへ」で続けて始まったステージでも、そのステージ用の
//  台本・レイアウトの写しを読めるようにするため(例: tests/%STAGE%Layout.txt)。
// -----------------------------
std::string GameScene::ExpandStageNameInPath(const std::string& path) const
{
    static const std::string kToken = "%STAGE%";
    std::string result = path;
    const std::size_t found = result.find(kToken);
    if (found != std::string::npos) {
        result.replace(found, kToken.size(), GetCurrentStageDebugName());
    }
    return result;
}

void GameScene::LoadDebugScriptIfPresent()
{
    if (!IsDebugScriptEnabledByEnvironment()) {
        return;
    }

    // 本番ステージの自走確認など、回帰用以外のスクリプトを流す時だけファイルを差し替える。
    const std::string overrideFile = ExpandStageNameInPath(GetEnvironmentString("TPS_DEBUG_SCRIPT_FILE"));
    std::ifstream file(overrideFile.empty() ? std::string(kDebugScriptFileName) : overrideFile);
    if (!file) {
        return;
    }

    m_debugScriptLines.clear();
    std::string line;
    while (std::getline(file, line)) {
        m_debugScriptLines.push_back(line);
    }

    m_debugScriptIndex = 0;
    m_debugScriptWaitRemainingMicroseconds = 0;
    m_pendingScreenshotName.clear();
    m_debugScriptActive = !m_debugScriptLines.empty();
    m_debugScriptStatus = m_debugScriptActive ? "Running" : "Empty Script";
}

// -----------------------------
//  F13: エディタ自走検証。TPS_ENABLE_EDITOR_SCRIPT=1 かつエディタモードの時だけ、
//  EditorScript.txt を DebugScript と同じ実行系へ読み込む。ゲートが無ければ中身が
//  何でも通常起動に一切影響しない(DebugScript と同じ安全設計)。
// -----------------------------
void GameScene::LoadEditorScriptIfPresent()
{
    if (!IsEditorScriptEnabledByEnvironment() || !m_isStageEditorEditor) {
        return;
    }
    if (IsDebugScriptEnabledByEnvironment()) {
        // 両方立っている場合は DebugScript を優先する。
        m_debugScriptStatus = "EditorScript skipped (TPS_ENABLE_DEBUG_SCRIPT also set)";
        return;
    }

    // %STAGE% は今のステージ名に置き換える(エディタの Play から「次のステージへ」で開き直した時の台本用)。
    const std::string overrideFile = ExpandStageNameInPath(GetEnvironmentString("TPS_EDITOR_SCRIPT_FILE"));
    std::ifstream file(overrideFile.empty() ? std::string(kEditorScriptFileName) : overrideFile);
    if (!file) {
        return;
    }

    m_debugScriptLines.clear();
    std::string line;
    while (std::getline(file, line)) {
        m_debugScriptLines.push_back(line);
    }

    m_debugScriptIndex = 0;
    m_debugScriptWaitRemainingMicroseconds = 0;
    m_pendingScreenshotName.clear();
    m_debugScriptActive = !m_debugScriptLines.empty();
    m_debugScriptStatus = m_debugScriptActive ? "Running" : "Empty Script";
    m_editorScriptMode = true;
    m_selftestResults.clear();
    m_selftestWritten = false;
    if (m_editor) {
        m_editor->ScriptCaptureBaseline();
    }
}

void GameScene::WriteEditorSelfTest()
{
    if (m_selftestWritten) {
        return;
    }
    m_selftestWritten = true;

    std::error_code ec;
    std::filesystem::create_directories(kDebugScreenshotDirectory, ec);
    std::ofstream f(std::string(kDebugScreenshotDirectory) + "/stage_editor_selftest.txt");
    if (!f) {
        return;
    }
    int pass = 0;
    int fail = 0;
    f << "StageEditer SelfTest\n";
    f << "------------------------------------\n";
    for (const auto& r : m_selftestResults) {
        std::string st = r.second;
        if (st == "?") {
            st = "NOT RUN";
        }
        if (st.rfind("PASS", 0) == 0) {
            ++pass;
        }
        else if (st.rfind("FAIL", 0) == 0) {
            ++fail;
        }
        f << r.first << "  " << st << "\n";
    }
    f << "------------------------------------\n";
    f << "TOTAL: " << pass << " PASS / " << fail << " FAIL\n";
    f << "Script: Line " << m_debugScriptIndex << " / " << m_debugScriptLines.size()
      << "  Status " << m_debugScriptStatus << "\n";
}

void GameScene::UpdateDebugScript(uint64_t deltatime)
{
    if (!m_debugScriptActive) {
        return;
    }

    // FRAME_SLEEP: FPS が低い時の動きを確かめるため、毎フレーム決まった時間だけ待つ。
    if (m_debugFrameSleepMs > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(m_debugFrameSleepMs));
    }

    // TRACK_BEGIN 〜 TRACK_ASSERT の間は、毎フレームの位置を記録する(歩いている途中の
    // すり抜け・押し出し・ガタつきは、終わった後の位置だけを見ても分からないため)。
    if (m_debugTrackActive && m_playerObject && m_debugTrackPositions.size() < kDebugTrackMaxFrames) {
        m_debugTrackPositions.push_back(m_playerObject->GetTransform().GetPosition());
    }

    if (m_debugScriptWaitRemainingMicroseconds > 0) {
        m_debugScriptWaitRemainingMicroseconds =
            (deltatime < m_debugScriptWaitRemainingMicroseconds)
            ? (m_debugScriptWaitRemainingMicroseconds - deltatime)
            : 0;
        return;
    }

    const char* statusFileName = m_editorScriptMode
        ? "/editor_script_status.txt" : "/debug_script_status.txt";

    // WAIT/SCREENSHOTに当たるまで、1フレームで複数コマンドをまとめて処理する。
    while (m_debugScriptIndex < m_debugScriptLines.size()) {
        const std::string line = m_debugScriptLines[m_debugScriptIndex];
        ++m_debugScriptIndex;
        ExecuteDebugScriptLine(line);

        // F13: ASSERT 失敗等でスクリプトが止まったら、進行中の SELFTEST 区間を FAIL 扱いに。
        if (m_editorScriptMode && !m_debugScriptActive && m_debugScriptStatus != "Finished"
            && !m_selftestResults.empty() && m_selftestResults.back().second == "?") {
            m_selftestResults.back().second = "FAIL (" + line + " -> " + m_debugScriptStatus + ")";
        }

        {
            std::error_code ec;
            std::filesystem::create_directories(kDebugScreenshotDirectory, ec);
            std::ofstream file(std::string(kDebugScreenshotDirectory) + statusFileName);
            if (file) {
                file << "Line " << m_debugScriptIndex << " / " << m_debugScriptLines.size() << '\n'
                    << "Status " << m_debugScriptStatus << '\n'
                    << "Active " << (m_debugScriptActive ? 1 : 0) << '\n'
                    << "Command " << line << '\n';
            }
        }
        if (!m_debugScriptActive) {
            break;
        }
        if (m_debugScriptWaitRemainingMicroseconds > 0 || !m_pendingScreenshotName.empty()) {
            break;
        }
        if (m_debugScriptYield) {
            m_debugScriptYield = false;
            break;
        }
    }

    // 最後の行で ASSERT が失敗した時に「Finished」で上書きして失敗を隠さない(9/18 発見)。
    if (m_debugScriptIndex >= m_debugScriptLines.size() && m_debugScriptActive) {
        m_debugScriptActive = false;
        m_debugScriptStatus = "Finished";
        std::error_code ec;
        std::filesystem::create_directories(kDebugScreenshotDirectory, ec);
        std::ofstream file(std::string(kDebugScreenshotDirectory) + statusFileName);
        if (file) {
            file << "Line " << m_debugScriptIndex << " / " << m_debugScriptLines.size() << '\n'
                << "Status " << m_debugScriptStatus << '\n'
                << "Active 0\n"
                << "Command <finished>\n";
        }
    }

    if (m_editorScriptMode && !m_debugScriptActive) {
        WriteEditorSelfTest();
    }
}

void GameScene::ExecuteDebugScriptLine(const std::string& line)
{
    std::istringstream stream(line);
    std::string command;
    stream >> command;

    if (command.empty() || command[0] == '#') {
        return;
    }

    if (command == "TELEPORT") {
        ExecuteDebugScriptTeleport(stream);
    }
    else if (command == "FACE_YAW") {
        ExecuteDebugScriptFaceYaw(stream);
    }
    else if (command == "CAMERA_YAW") {
        ExecuteDebugScriptCameraYaw(stream);
    }
    else if (command == "CAMERA_PITCH") {
        ExecuteDebugScriptCameraPitch(stream);
    }
    else if (command == "CAMERA_SNAP") {
        // 自走検証用: カメラを今の Player 位置へ即座に合わせる(TELEPORT 直後の縦追従の遅れを消す)。
        if (m_tpsCamera) {
            m_tpsCamera->SnapToTarget();
        }
    }
    else if (command == "ASSERT_PREVIEW_NONE") {
        // 床でカーソルの先に置ける場所が無い(1マスより遠い・何にも当たらない)ため、プレビューを出していないか。
        RefreshWallPreview();
        if (m_wallPreviewHasTarget) {
            const BuildingGridCoord& coord = m_wallPreviewPlacement.gridCoord;
            m_debugScriptStatus = "ASSERT_PREVIEW_NONE: preview at (" + std::to_string(coord.x) + ","
                + std::to_string(coord.y) + "," + std::to_string(coord.z) + ")";
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_PREVIEW_NONE: OK";
        }
    }
    else if (command == "ASSERT_PREVIEW_SHOWN") {
        // プレビューが画面に出ているか(支えが無い・照準の先の同じ種類を赤くする、で消していないか)。2026-12-01。
        RefreshWallPreview();
        UpdateAimedPieceHighlight();
        if (m_wallPreviewObject && m_wallPreviewObject->IsActive()) {
            m_debugScriptStatus = "ASSERT_PREVIEW_SHOWN: OK";
        }
        else {
            m_debugScriptStatus = "ASSERT_PREVIEW_SHOWN: preview hidden";
            m_debugScriptActive = false;
        }
    }
    else if (command == "CAMERA_DISTANCE" || command == "CAMERA_TARGET_HEIGHT") {
        // 自走検証用: カメラの最大距離 / 注視点の高さを実行中だけ上書きする(設定ファイルへは保存しない)。
        //  建築の照準はカメラ位置から撃つので、プレビュー候補の期待値を持つスクリプトは
        //  依頼者のカメラ調整に左右されないよう、作成時の値へ固定するのに使う。
        float value = 0.0f;
        if (!(stream >> value)) {
            m_debugScriptStatus = command + ": bad args";
            m_debugScriptActive = false;
        }
        else if (command == "CAMERA_DISTANCE") {
            m_tpsCameraDistance = std::max(10.0f, value);
        }
        else {
            m_tpsCameraTargetHeight = std::max(0.0f, value);
        }
    }
    else if (command == "PLAYER_MOVE_TUNING") {
        // 自走検証用: PLAYER_MOVE_TUNING 歩き ダッシュ 横の倍率 後ろの倍率 歩きの停止秒 ダッシュの停止秒 [ダッシュの立ち上がり秒](設定ファイルへは保存しない)。
        if (!(stream >> m_playerMoveSpeed >> m_playerSprintSpeed >> m_playerSideSpeedScale >> m_playerBackSpeedScale
            >> m_playerWalkStopSeconds >> m_playerDashStopSeconds)) {
            m_debugScriptStatus = command + ": bad args";
            m_debugScriptActive = false;
        }
        else {
            float ramp = 0.0f;   // 7つ目(省略可): ダッシュの走り出しの立ち上がり(2026-12-04)
            if (stream >> ramp) {
                m_playerDashRampSeconds = std::max(0.0f, ramp);
            }
            ApplyPlayerDebugParameters();
            m_debugScriptStatus = command + ": OK";
        }
    }
    else if (command == "FOOT_SUPPORT_MARGIN" || command == "STAIRS_STEP_UP_HEIGHT" || command == "YAW_FOLLOW_DEADZONE") {
        // 自走検証用: Inspectorで調整できる判定値を実行中だけ上書きする(設定ファイルへは保存しない)。
        //  YAW_FOLLOW_DEADZONE 180: カメラを回してもキャラが向きを変えない(横・前から撮る時に使う)。
        float value = 0.0f;
        if (!(stream >> value)) {
            m_debugScriptStatus = command + ": bad args";
            m_debugScriptActive = false;
        }
        else {
            if (command == "FOOT_SUPPORT_MARGIN") {
                m_playerFootSupportMargin = value;
            }
            else if (command == "YAW_FOLLOW_DEADZONE") {
                m_playerYawFollowDeadzoneDegrees = std::clamp(value, 0.0f, 180.0f);
            }
            else {
                m_playerStairsStepUpHeight = value;
            }
            ApplyPlayerDebugParameters();
        }
    }
    else if (command == "COLLISION_VIEW") {
        // COLLISION_VIEW 0|1 … 審査会で見せる当たり判定(体の形＋周りの壁・床のマス)を出す/消す。
        int on = 0;
        stream >> on;
        m_showCollisionView = on != 0;
    }
    else if (command == "COLLISION_WIRE") {
        // COLLISION_WIRE 0|1 [何マス以内(0=全部)] [透かす 0|1] … 建築ごとの当たり判定のワイヤフレーム。
        int on = 0;
        stream >> on;
        m_showBuildingCollisionWire = on != 0;
        int range = 0;
        if (stream >> range) {   // 読めなかった時は今の値のまま(読み失敗で 0 にならないように)
            m_buildingCollisionWireRange = std::clamp(range, 0, 50);
            int xray = 0;
            if (stream >> xray) {
                m_buildingCollisionWireXray = xray != 0;
            }
        }
    }
    else if (command == "COLLISION_VISIBLE") {
        // 自走検証用: 当たり判定の可視化(体 / 足場判定の円 / 頭の円)を切り替える。
        int body = 0, support = 0, head = 0;
        if (!(stream >> body >> support >> head)) {
            m_debugScriptStatus = "COLLISION_VISIBLE: bad args";
            m_debugScriptActive = false;
        }
        else {
            // 見た目の身長の線・接地面/段差の線は省略可(省略時はオフ)。
            int visualHeight = 0, stepLine = 0;
            stream >> visualHeight >> stepLine;
            m_showPlayerCollision = body != 0;
            m_showPlayerSupportCircle = support != 0;
            m_showPlayerHeadCircle = head != 0;
            m_showPlayerVisualHeightLine = visualHeight != 0;
            m_showPlayerStepLine = stepLine != 0;
        }
    }
    else if (command == "START_PLAYING") {
        RestartStage();
    }
    else if (command == "TIMER_ENABLED") {
        // 制限時間(タイマー)を 1=使う 0=使わない にする(ゲームシーン窓の Use Timer と同じ。保存はしない)。
        int enabled = 0;
        if (!(stream >> enabled)) {
            m_debugScriptStatus = "TIMER_ENABLED: bad args";
            m_debugScriptActive = false;
        }
        else {
            m_stageTimerEnabled = (enabled != 0);
        }
    }
    else if (command == "SHADOW") {
        // シャドウマップの有効/無効を切り替える(DebugUIのEnabledチェックと同じ。保存はしない)。
        int enabled = 0;
        if (!(stream >> enabled)) {
            m_debugScriptStatus = "SHADOW: bad args";
            m_debugScriptActive = false;
        }
        else {
            ShadowMap::GetSettings().enabled = (enabled != 0);
        }
    }
    else if (command == "ASSERT_SHADOWED") {
        ExecuteDebugScriptAssertShadowed(stream);
    }
    else if (command == "GUIDE_ARROW" || command == "CAMERA_CUE" || command == "DEATH_FEEDBACK") {
        // 資料の Before/After 撮影用: 行動誘導の矢印 / とげゾーンのカメラ演出 /
        // やられた時の死因表示と待ち時間 を 1=有効 0=無効 にする。
        int enabled = 1;
        if (!(stream >> enabled)) {
            m_debugScriptStatus = command + ": bad args";
            m_debugScriptActive = false;
        }
        else if (command == "GUIDE_ARROW") {
            m_debugHideGuideArrow = (enabled == 0);
        }
        else if (command == "CAMERA_CUE") {
            m_cameraCueEnabled = (enabled != 0);
        }
        else {
            m_deathFeedbackEnabled = (enabled != 0);
        }
    }
    else if (command == "LIFE_STOCK") {
        // ライフの数を変える(次の START_PLAYING / やり直しで反映。保存はしない)。
        int lifeStock = 0;
        if (!(stream >> lifeStock)) {
            m_debugScriptStatus = "LIFE_STOCK: bad args";
            m_debugScriptActive = false;
        }
        else {
            m_lifeStock = std::clamp(lifeStock, 1, kMaxLifeStock);
        }
    }
    else if (command == "KILL_PLAYER") {
        // 指定の死因(spike / fall)でやられた扱いにする。復活地点はスタート位置(チェックポイント通過済みならそこ)。
        // KILL_PLAYER <死因> x y z: 戻る所を決めてやられた扱いにする(チェックポイントは消す。復活した所が危ない時の確認用。2026-11-12)。
        std::string causeName;
        stream >> causeName;
        Vector3 respawnTo = GetStageSpawnPosition();
        float rx = 0.0f, ry = 0.0f, rz = 0.0f;
        if (stream >> rx >> ry >> rz) {
            respawnTo = Vector3(rx, ry, rz);
            m_hasCheckpoint = false;
        }
        bool found = false;
        for (std::size_t i = 0; i < std::size(kDeathCauseInfos); ++i) {
            if (causeName == kDeathCauseInfos[i].scriptName) {
                KillPlayer(static_cast<DeathCause>(i), respawnTo);
                found = true;
                break;
            }
        }
        if (!found) {
            m_debugScriptStatus = "KILL_PLAYER: bad args";
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_LIVES") {
        int expected = -1;
        if (!(stream >> expected) || expected != m_livesRemaining) {
            m_debugScriptStatus = "ASSERT_LIVES: want " + std::to_string(expected)
                + " got " + std::to_string(m_livesRemaining);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_LIVES: OK";
        }
    }
    else if (command == "ASSERT_LIVES_FULL") {
        // ライフが最初の数(設定のライフの数)に戻っているか。次のステージへ続けた時にライフを持ち越さないことの確認用。
        if (m_livesRemaining != m_lifeStock) {
            m_debugScriptStatus = "ASSERT_LIVES_FULL: want " + std::to_string(m_lifeStock)
                + " got " + std::to_string(m_livesRemaining);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_LIVES_FULL: OK";
        }
    }
    else if (command == "OVERLAY_PLAY") {
        // 自作アニメーション(キーフレーム)を重ねて再生する。例: OVERLAY_PLAY BuildSwing
        std::string clipName;
        stream >> clipName;
        if (!m_playerAnimationComponent || !m_playerAnimationComponent->PlayOverlayClip(clipName)) {
            m_debugScriptStatus = "OVERLAY_PLAY: not found " + clipName;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "OVERLAY_PLAY: OK " + clipName;
        }
    }
    else if (command == "ASSERT_OVERLAY") {
        // 今重ねて再生している自作アニメーションの名前(none=何も再生していない)。
        std::string expected;
        stream >> expected;
        const std::string actual = (m_playerAnimationComponent && m_playerAnimationComponent->IsOverlayPlaying())
            ? m_playerAnimationComponent->GetOverlayClipName() : std::string("none");
        if (expected != actual) {
            m_debugScriptStatus = "ASSERT_OVERLAY: want " + expected + " got " + actual;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_OVERLAY: OK " + actual;
        }
    }
    else if (command == "ANIM_PHASE_SYNC") {
        // 歩き⇔ダッシュで足の運びを揃えるか(1/0)。揃えない時と比べる検証用。記録の最小値も消す。
        int enabled = 1;
        stream >> enabled;
        if (m_playerAnimationComponent) {
            m_playerAnimationComponent->SetLocomotionPhaseSync(enabled != 0);
            m_playerAnimationComponent->ResetMinWalkDashLegMatch();
        }
        m_debugScriptStatus = std::string("ANIM_PHASE_SYNC: ") + (enabled != 0 ? "on" : "off");
    }
    else if (command == "ASSERT_LEG_MATCH_MIN") {
        // 歩き⇔ダッシュを混ぜている間の太ももの向きの近さの最小値が、指定以上か(1=同じ)。
        // 一度も混ぜていない時(記録なし)は失敗にする。
        float expected = 0.0f;
        stream >> expected;
        const float actual = m_playerAnimationComponent
            ? m_playerAnimationComponent->GetMinWalkDashLegMatch() : 2.0f;
        char buffer[96] = {};
        std::snprintf(buffer, sizeof(buffer), "min=%.3f want>=%.3f", actual, expected);
        if (actual > 1.5f || actual < expected) {
            m_debugScriptStatus = std::string("ASSERT_LEG_MATCH_MIN: ") + (actual > 1.5f ? "no blend " : "") + buffer;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = std::string("ASSERT_LEG_MATCH_MIN: OK ") + buffer;
        }
    }
    else if (command == "OPEN_SETTINGS") {
        // ポーズ画面の設定を開く(見た目の検証用)。例: OPEN_SETTINGS KEYBOARD / MOUSE / AUDIO / GAME
        std::string tab;
        stream >> tab;
        OpenPauseMenu();
        OpenSettings();
        if (tab == "KEYBOARD") {
            m_settingsTab = SettingsTab::KeyboardControls;
        }
        else if (tab == "AUDIO") {
            m_settingsTab = SettingsTab::Audio;
        }
        else if (tab == "GAME") {
            m_settingsTab = SettingsTab::Game;
        }
        else if (tab == "CONTROLLER") {
            m_settingsTab = SettingsTab::Controller;
        }
        else if (tab == "MOUSE") {
            m_settingsTab = SettingsTab::Mouse;
        }
        m_debugScriptStatus = "OPEN_SETTINGS: " + tab;
    }
    else if (command == "ANIM_STRAFE_FORCE") {
        // 腰のひねりを指定の角度(度)に固定する。off で解除。止まったまま向きを確かめる検証用。
        std::string value;
        stream >> value;
        if (m_playerAnimationComponent) {
            const bool off = (value == "off" || value.empty());
            m_playerAnimationComponent->SetStrafeYawOverride(!off, off ? 0.0f : static_cast<float>(std::atof(value.c_str())));        }
        m_debugScriptStatus = "ANIM_STRAFE_FORCE: " + value;
    }
    else if (command == "ASSERT_STRAFE_YAW") {
        // 横・斜めへ動く時の腰のひねり(度。+ で右へ)が min〜max の中か。
        float minDegrees = 0.0f;
        float maxDegrees = 0.0f;
        stream >> minDegrees >> maxDegrees;
        const float actual = m_playerAnimationComponent ? m_playerAnimationComponent->GetStrafeYawDegrees() : 0.0f;
        char buffer[96] = {};
        std::snprintf(buffer, sizeof(buffer), "%.1f want %.1f..%.1f", actual, minDegrees, maxDegrees);
        if (actual < minDegrees || actual > maxDegrees) {
            m_debugScriptStatus = std::string("ASSERT_STRAFE_YAW: ") + buffer;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = std::string("ASSERT_STRAFE_YAW: OK ") + buffer;
        }
    }
    else if (command == "ASSERT_ANIM_STATE") {
        // 今のアニメーションの状態名(Idle / Walk / DashStart / Dash / DashFin など)。
        std::string expected;
        stream >> expected;
        const std::string actual = m_playerAnimationComponent
            ? m_playerAnimationComponent->GetCurrentStateName() : std::string("none");
        if (expected != actual) {
            m_debugScriptStatus = "ASSERT_ANIM_STATE: want " + expected + " got " + actual;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_ANIM_STATE: OK " + actual;
        }
    }
    else if (command == "ANIM_EDITOR_OPEN") {
        // 自作アニメーションの編集ウィンドウを開く(見た目の確認用)。例: ANIM_EDITOR_OPEN BuildSwing 0.2 [partcombo]
        // partcombo を付けると、部位のプルダウンも開いた状態にする(一覧が窓の後ろに隠れないかの確認)。
        std::string clipName;
        float time = 0.0f;
        std::string option;
        stream >> clipName >> time >> option;
        if (m_playerAnimationComponent) {
            m_playerAnimationComponent->OpenAnimationEditor(clipName, time, option == "partcombo");
        }
        m_debugScriptStatus = "ANIM_EDITOR_OPEN: " + clipName;
    }
    else if (command == "SELFTEST_ANIM_UNDO") {
        // 自作アニメーションの編集ウィンドウの取り消し / やり直し(Ctrl+Z / Ctrl+Y)を確かめる(クリップは元に戻す)。
        const std::string failure = m_playerAnimationComponent
            ? m_playerAnimationComponent->RunAnimationEditorUndoSelfTest() : std::string("no player");
        if (!failure.empty()) {
            m_debugScriptStatus = "SELFTEST_ANIM_UNDO: " + failure;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "SELFTEST_ANIM_UNDO: OK";
        }
    }
    else if (command == "ANIM_EDITOR_FRAMEOP" || command == "ANIM_EDITOR_BONE") {
        // Animation Editor の見た目の検証用。ANIM_EDITOR_FRAMEOP copy|cut|paste|delete <秒> / ANIM_EDITOR_BONE <骨の名前>
        std::string arg;
        float time = 0.0f;
        stream >> arg >> time;
        if (m_playerAnimationComponent) {
            if (command == "ANIM_EDITOR_BONE") {
                m_playerAnimationComponent->SelectAnimationEditorBone(arg);
            }
            else {
                m_playerAnimationComponent->RequestAnimationEditorFrameAction(arg, time);
            }
        }
        m_debugScriptStatus = command + ": " + arg;
    }
    else if (command == "SELFTEST_ANIM_FRAMEOPS") {
        // Animation Editor のコマのコピー / 切り取り / 貼り付け / 削除と「腰」(背骨3本へ等分)を確かめる(使い捨てのクリップで)。
        const std::string failure = m_playerAnimationComponent
            ? m_playerAnimationComponent->RunAnimationEditorFrameOpsSelfTest() : std::string("no player");
        if (!failure.empty()) {
            m_debugScriptStatus = "SELFTEST_ANIM_FRAMEOPS: " + failure;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "SELFTEST_ANIM_FRAMEOPS: OK";
        }
    }
    else if (command == "SELFTEST_ANIMCURVE") {
        // 授業のキーフレーム(CAnimationCurve / CAnimationClip / 保存形式)を数値で確かめる。
        const std::string failure = RunAnimationCurveSelfTest();
        if (!failure.empty()) {
            m_debugScriptStatus = "SELFTEST_ANIMCURVE: " + failure;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "SELFTEST_ANIMCURVE: OK";
        }
    }
    else if (command == "ASSERT_RESPAWN_INVINCIBLE") {
        // 復活直後の無敵中か(1)/ でないか(0)。
        int expected = -1;
        const int actual = IsRespawnInvincible() ? 1 : 0;
        if (!(stream >> expected) || expected != actual) {
            m_debugScriptStatus = "ASSERT_RESPAWN_INVINCIBLE: want " + std::to_string(expected)
                + " got " + std::to_string(actual);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_RESPAWN_INVINCIBLE: OK";
        }
    }
    else if (command == "ASSERT_CAMERA_ARM") {
        // TPSCamera の今のアームの長さの割合が [min, max] に入っているか(リスポーン時のフォーカスの検証用)。
        float minFraction = 0.0f, maxFraction = 1.0f;
        const float actual = m_tpsCamera ? m_tpsCamera->GetArmFraction() : -1.0f;
        if (!(stream >> minFraction >> maxFraction) || actual < minFraction || actual > maxFraction) {
            m_debugScriptStatus = "ASSERT_CAMERA_ARM: got " + std::to_string(actual)
                + " want [" + std::to_string(minFraction) + "," + std::to_string(maxFraction) + "]";
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_CAMERA_ARM: OK";
        }
    }
    else if (command == "ASSERT_GAME_STATE") {
        std::string expected;
        stream >> expected;
        const char* actual = (m_gameState == GameState::Playing) ? "playing"
            : (m_gameState == GameState::Clear) ? "clear" : "gameover";
        if (expected != actual) {
            m_debugScriptStatus = "ASSERT_GAME_STATE: want " + expected + " got " + actual;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_GAME_STATE: OK";
        }
    }
    else if (command == "SET_BUILD_MODE") {
        ExecuteDebugScriptSetBuildMode(stream);
    }
    else if (command == "PLACE") {
        TryPlacePreviewWall();
    }
    else if (command == "UNDO") {
        DeleteLastWall();
    }
    else if (command == "ASSERT_PLAYER_PLACED_COUNT") {
        // プレイヤーが置いたピース(やり直しで消す・Apply しない物)の数。
        std::size_t expected = 0;
        stream >> expected;
        std::size_t actual = 0;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.component && record.component->IsPlayerPlaced()
                && record.gameObject && !record.gameObject->IsDestroyRequested()) {
                ++actual;
            }
        }
        if (actual != expected) {
            m_debugScriptStatus = "ASSERT_PLAYER_PLACED_COUNT: expected " + std::to_string(expected)
                + " actual " + std::to_string(actual);
            m_debugScriptActive = false;
        }
    }
    else if (command == "RESTART_FROM_RESULT") {
        // Clear/GameOver 画面で Enter/Space を押した時と同じやり直し。
        RestartFromResultScreen();
    }
    else if (command == "DESTROY_AT") {
        ExecuteDebugScriptDestroyAt(stream);
    }
    else if (command == "CREATE_STAGE_MODE") {
        ExecuteDebugScriptCreateStageMode(stream);
    }
    else if (command == "QUICK_PLACE") {
        ExecuteDebugScriptQuickPlace(stream);
    }
    else if (command == "PLACE_GRID") {
        ExecuteDebugScriptPlaceGrid(stream);
    }
    else if (command == "PLACE_RESPAWN_ZONE") {
        ExecuteDebugScriptPlaceRespawnZone(stream);
    }
    else if (command == "SAVE_STAGE_LAYOUT") {
        if (!SaveStageLayout()) {
            m_debugScriptStatus = "SAVE_STAGE_LAYOUT: failed";
            m_debugScriptActive = false;
        }
    }
    else if (command == "RELOAD_STAGE_LAYOUT") {
        // 保存→再読込の往復検証用。isEditable=false の Plain/マーカー系ピースだけを一旦破棄してから
        // 読み直す(SaveStageLayout が書き出す対象と同じ集合)。
        std::vector<BuildingPieceComponent*> toRemove;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.component && !record.placement.isEditable) {
                toRemove.push_back(record.component);
            }
        }
        for (BuildingPieceComponent* component : toRemove) {
            RemoveStagePiece(component);
        }
        if (!LoadStageLayout()) {
            m_debugScriptStatus = "RELOAD_STAGE_LAYOUT: failed";
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_RESPAWN_AT") {
        ExecuteDebugScriptAssertRespawnAt(stream);
    }
    else if (command == "JUMP") {
        ExecuteDebugScriptJump();
    }
    else if (command == "WALK") {
        ExecuteDebugScriptWalk(stream);
    }
    else if (command == "WALK_CAM") {
        // WALK_CAM 右 前 秒 [ダッシュ]: カメラ基準で動かす。キー入力と同じく、向きの倍率と止まる時の減速が掛かる。
        ExecuteDebugScriptWalk(stream, true);
    }
    else if (command == "TRACK_BEGIN") {
        ExecuteDebugScriptTrackBegin();
    }
    else if (command == "TRACK_ASSERT") {
        ExecuteDebugScriptTrackAssert(stream);
    }
    else if (command == "ASSERT_INSIDE_PIECE") {
        ExecuteDebugScriptAssertInsidePiece(stream);
    }
    else if (command == "CLIMB") {
        ExecuteDebugScriptClimb();
    }
    else if (command == "TOGGLE_BUILD_MODE") {
        // Bキーと同じ経路(m_isBuildingMode反転 + CreateStage Mode終了時のPiece種別リセット)を検証する。
        m_isBuildingMode = !m_isBuildingMode;
        ResetToEditableWallIfLeavingCreateStageMode();
    }
    else if (command == "BEGIN_EDIT") {
        TryBeginWallEdit();
    }
    else if (command == "BEGIN_EDIT_AT") {
        ExecuteDebugScriptBeginEditAt(stream);
    }
    else if (command == "SELECT_PATTERN") {
        ExecuteDebugScriptSelectPattern(stream);
    }
    else if (command == "APPLY_EDIT") {
        ApplySelectedEditPattern();
    }
    else if (ExecuteDebugScriptDropShadowCommand(command, stream)) {
        // 落下地点の丸い影(課題用・一時的。GameSceneDropShadow.cpp)。
    }
    else if (ExecuteDebugScriptFortniteTrialCommand(command, stream)) {
        // Fortnite 寄せ(試し)の切り替え(GameSceneFortniteTrial.cpp)。
    }
    else if (ExecuteDebugScriptSettingTestCommand(command, stream)) {
        // 設定のテストとプレビュー(GameSceneSettingsTest.cpp)。
    }
    else if (ExecuteDebugScriptPlacementCommand(command, stream)) {
        // 建築の設置の置き方の切り替え(GameScenePlacement.cpp)。
    }
    else if (ExecuteDebugScriptRootCommand(command, stream)) {
        // 根元判定の台本コマンド(GameSceneRootView.cpp。docs/第3回審査会/根元判定_設計.md)。
    }
    else if (ExecuteDebugScriptEditPatternCommand(command, stream)) {
        // 編集の見直しの台本コマンド(docs/編集の見直し_仕様書.md §7)。
    }
    else if (command == "RESET_EDIT") {
        ResetCurrentEditTarget();
    }
    else if (command == "CANCEL_EDIT") {
        CancelWallEdit();
    }
    else if (command == "ASSERT_PIECE_COUNT") {
        ExecuteDebugScriptAssertPieceCount(stream);
    }
    else if (command == "ASSERT_FLOOR_CELLS") {
        ExecuteDebugScriptAssertFloorCells(stream);
    }
    else if (command == "ASSERT_PIECE_EXISTS") {
        ExecuteDebugScriptAssertPiecePresence(stream, true);
    }
    else if (command == "ASSERT_NO_PIECE") {
        ExecuteDebugScriptAssertPiecePresence(stream, false);
    }
    else if (command == "ASSERT_FLOOR_SUPPORT") {
        ExecuteDebugScriptAssertFloorSupport(stream);
    }
    else if (command == "ASSERT_CEILING") {
        ExecuteDebugScriptAssertCeiling(stream);
    }
    else if (command == "ASSERT_BODY_BLOCKED") {
        ExecuteDebugScriptAssertBodyBlocked(stream);
    }
    else if (command == "GLASS_ALPHA") {
        // GLASS_ALPHA a: 半透明(ガラス)の壁の濃さ(0〜1)を実行中だけ変える(見た目の比較の写真用)。
        float alpha = 0.0f;
        if (stream >> alpha) {
            BuildingPieceComponent::SetGlassAlpha(alpha);
            m_debugScriptStatus = "GLASS_ALPHA: OK";
        }
        else {
            m_debugScriptStatus = "GLASS_ALPHA: bad args";
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_GLASS_PIECES") {
        // ASSERT_GLASS_PIECES n: 半透明(ガラス)の壁の数(レイアウトの GLASS が読めているか)。
        int want = -1;
        stream >> want;
        int count = 0;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.placement.isGlass && record.gameObject && !record.gameObject->IsDestroyRequested()) {
                ++count;
            }
        }
        if (count != want) {
            m_debugScriptStatus = "ASSERT_GLASS_PIECES: want " + std::to_string(want) + " got " + std::to_string(count);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_GLASS_PIECES: OK";
        }
    }
    else if (command == "BODY_SHAPE") {
        // 自走検証用: 体の当たり判定(脚・胴・頭)を実行中だけ上書きする(設定ファイルへは保存しない)。
        std::string first;
        stream >> first;
        float legRadius = 0.0f, legTop = 0.0f, torsoRadius = 0.0f, torsoTop = 0.0f, headRadius = 0.0f, headTop = 0.0f;
        std::istringstream values(first + ' ' + std::string(std::istreambuf_iterator<char>(stream), {}));
        if (first == "restore") {
            if (m_debugBodyShapeSaved) {
                m_playerLegRadius = m_debugSavedBodyShape[0];
                m_playerLegHeight = m_debugSavedBodyShape[1];
                m_playerCollisionRadius = m_debugSavedBodyShape[2];
                m_playerCollisionHeight = m_debugSavedBodyShape[3];
                m_playerHeadRadius = m_debugSavedBodyShape[4];
                m_playerHeadTopHeight = m_debugSavedBodyShape[5];
                ApplyPlayerDebugParameters();
            }
            m_debugScriptStatus = "BODY_SHAPE: restored";
        }
        else if (!(values >> legRadius >> legTop >> torsoRadius >> torsoTop >> headRadius >> headTop)) {
            m_debugScriptStatus = "BODY_SHAPE: bad args";
            m_debugScriptActive = false;
        }
        else {
            if (!m_debugBodyShapeSaved) {
                m_debugSavedBodyShape = { m_playerLegRadius, m_playerLegHeight, m_playerCollisionRadius,
                    m_playerCollisionHeight, m_playerHeadRadius, m_playerHeadTopHeight };
                m_debugBodyShapeSaved = true;
            }
            m_playerLegRadius = legRadius;
            m_playerLegHeight = legTop;
            m_playerCollisionRadius = torsoRadius;
            m_playerCollisionHeight = torsoTop;
            m_playerHeadRadius = headRadius;
            m_playerHeadTopHeight = headTop;
            ApplyPlayerDebugParameters();
            m_debugScriptStatus = "BODY_SHAPE: OK";
        }
    }
    else if (command == "ASSERT_WALL_PUSH") {
        // 壁の前に体を置いた時に押し戻されるか(実際の移動と同じ ResolvePlayerCollision を通す)。
        BuildingGridCoord gridCoord;
        float heightFromWallBottom = 0.0f;
        float distanceFromFace = 0.0f;
        int expectedValue = 0;
        const BuildingPieceRecord* wall = nullptr;
        if (!(stream >> gridCoord.x >> gridCoord.y >> gridCoord.z >> heightFromWallBottom >> distanceFromFace >> expectedValue)
            || (wall = m_buildingManager.FindPieceAtGrid(BuildingType::Wall, gridCoord)) == nullptr) {
            m_debugScriptStatus = "ASSERT_WALL_PUSH: bad args or no wall";
            m_debugScriptActive = false;
        }
        else {
            const BuildingPiecePlacement& placement = wall->placement;
            Vector3 position = placement.position
                + BuildingManager::GetWallForward(placement.yawQuarterTurns) * (placement.size.z * 0.5f + distanceFromFace);
            position.y = placement.position.y - placement.size.y * 0.5f + heightFromWallBottom;
            const bool actual = m_buildingManager.ResolvePlayerCollision(position, MakePlayerBodyShape());
            const bool expected = expectedValue != 0;
            if (actual != expected) {
                m_debugScriptStatus = std::string("ASSERT_WALL_PUSH: expected ")
                    + (expected ? "pushed" : "free") + " actual " + (actual ? "pushed" : "free");
                m_debugScriptActive = false;
            }
            else {
                m_debugScriptStatus = "ASSERT_WALL_PUSH: OK";
            }
        }
    }
    else if (command == "ASSERT_RAY_HIT") {
        ExecuteDebugScriptAssertRayHit(stream);
    }
    else if (command == "DEBUG_UI") {
        // DEBUG_UI on|off: 資料用のスクリーンショットのため DebugUI を丸ごと消す。
        std::string mode;
        stream >> mode;
        const bool visible = (mode == "on" || mode == "1");
        DebugUI::SetAllVisible(visible);
        m_debugScriptStatus = std::string("DEBUG_UI: ") + (visible ? "on" : "off");
    }
    else if (command == "SET_DIFFICULTY") {
        // SET_DIFFICULTY Beginner|Intermediate|Expert: ゲームモード(難易度)を変える。保存はしない。
        std::string name;
        GameDifficulty parsed = GameDifficulty::Beginner;
        if ((stream >> name) && TryParseDifficultyName(name, parsed)) {
            GameSettings::GetInstance().SetDifficulty(parsed);
            m_debugScriptStatus = "SET_DIFFICULTY: " + name;
        }
        else {
            m_debugScriptStatus = "SET_DIFFICULTY: bad args";
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_HINT") {
        // ASSERT_HINT arrow|guide|text|camera on|off: そのヒントを出す設定かを検証する。
        std::string kindName;
        std::string expected;
        stream >> kindName >> expected;
        HintKind kind = HintKind::GuideArrow;
        bool known = true;
        if (kindName == "arrow")       { kind = HintKind::GuideArrow; }
        else if (kindName == "guide")  { kind = HintKind::ControlGuide; }
        else if (kindName == "text")   { kind = HintKind::StageText; }
        else if (kindName == "camera") { kind = HintKind::CameraCue; }
        else { known = false; }
        const bool want = (expected == "on" || expected == "1");
        if (!known) {
            m_debugScriptStatus = "ASSERT_HINT: unknown kind " + kindName;
            m_debugScriptActive = false;
        }
        else if (IsHintEnabled(kind) != want) {
            m_debugScriptStatus = "ASSERT_HINT: " + kindName + " is "
                + (IsHintEnabled(kind) ? "on" : "off") + " want " + expected;
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_HINT: OK " + kindName;
        }
    }
    else if (command == "ASSERT_STAGE") {
        ExecuteDebugScriptAssertStage(stream);
    }
    else if (command == "ASSERT_PROGRESS") {
        // ASSERT_PROGRESS min max: ステージ進捗(0〜1)が範囲内か。表示用の寄せる前の値で見る。
        float low = 0.0f;
        float high = 1.0f;
        stream >> low >> high;
        const float progress = ComputeStageProgressTarget();
        if (progress < low || progress > high) {
            m_debugScriptStatus = "ASSERT_PROGRESS: got " + std::to_string(progress)
                + " want " + std::to_string(low) + "-" + std::to_string(high);
            m_debugScriptActive = false;
        }
        else {
            m_debugScriptStatus = "ASSERT_PROGRESS: OK " + std::to_string(progress);
        }
    }
    else if (command == "ASSERT_TIME_LIMIT") {
        ExecuteDebugScriptAssertTimeLimit(stream);
    }
    else if (command == "ASSERT_PREVIEW") {
        ExecuteDebugScriptAssertPreview(stream);
    }
    else if (command == "ASSERT_PREVIEW_NOT_AT") {
        // ASSERT_PREVIEW_NOT_AT <Stairs|Floor|Wall> x y z [置けてもよい向き]: 今のプレビューが、そのマスに「置ける」で出ていないこと(向きは問わない)。2026-11-12
        std::string typeName;
        int x = 0, y = 0, z = 0;
        stream >> typeName >> x >> y >> z;
        // 5番目(省略可): この向きなら置けてもよい(2026-11-16。真下に階段があるだけでは止めなくなったため)。
        int allowYaw = -1;
        if (!(stream >> allowYaw)) {
            allowYaw = -1;
        }
        const BuildingType type = (typeName == "Stairs") ? BuildingType::Stairs
            : (typeName == "Floor") ? BuildingType::Floor : BuildingType::Wall;
        RefreshWallPreview();
        const BuildingPiecePlacement& pv = m_wallPreviewPlacement;
        const bool allowed = allowYaw >= 0 && ((pv.yawQuarterTurns % 4 + 4) % 4) == (allowYaw % 4);
        if (m_wallPreviewHasTarget && m_isWallPreviewPlaceable && pv.type == type && !allowed
            && pv.gridCoord.x == x && pv.gridCoord.y == y && pv.gridCoord.z == z) {
            m_debugScriptStatus = "ASSERT_PREVIEW_NOT_AT: placeable at (" + std::to_string(x) + "," + std::to_string(y) + ","
                + std::to_string(z) + ") yaw " + std::to_string(pv.yawQuarterTurns);
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_PREVIEW_LEVEL_MAX") {
        // ASSERT_PREVIEW_LEVEL_MAX <Stairs|Floor|Wall> <段> [x y z yaw]: 今のプレビューが「置ける」その種類なら、
        // 段がこれ以下であること。後ろの x y z yaw だけは段が上でもよい(続けて登る正しい階段など)。2026-11-12
        std::string typeName;
        int maxLevel = 0;
        stream >> typeName >> maxLevel;
        int ax = 0, ay = 0, az = 0, ayaw = 0;
        const bool hasAllow = static_cast<bool>(stream >> ax >> ay >> az >> ayaw);
        const BuildingType type = (typeName == "Stairs") ? BuildingType::Stairs
            : (typeName == "Floor") ? BuildingType::Floor : BuildingType::Wall;
        RefreshWallPreview();
        const BuildingPiecePlacement& pv = m_wallPreviewPlacement;
        const bool allowed = hasAllow && pv.gridCoord.x == ax && pv.gridCoord.y == ay && pv.gridCoord.z == az
            && ((pv.yawQuarterTurns % 4 + 4) % 4) == ((ayaw % 4 + 4) % 4);
        if (m_wallPreviewHasTarget && m_isWallPreviewPlaceable && pv.type == type && pv.gridCoord.y > maxLevel && !allowed) {
            m_debugScriptStatus = "ASSERT_PREVIEW_LEVEL_MAX: placeable at (" + std::to_string(pv.gridCoord.x) + ","
                + std::to_string(pv.gridCoord.y) + "," + std::to_string(pv.gridCoord.z) + ") yaw " + std::to_string(pv.yawQuarterTurns);
            m_debugScriptActive = false;
        }
    }
    else if (command == "ASSERT_PLACEMENT_ALLOWED") {
        ExecuteDebugScriptAssertPlacementAllowed(stream);
    }
    else if (command == "WAIT") {
        ExecuteDebugScriptWait(stream);
    }
    else if (command == "DUMP_PREVIEW") {
        ExecuteDebugScriptDumpPreview(stream);
    }
    else if (command == "SCREENSHOT") {
        ExecuteDebugScriptScreenshot(stream);
    }
    else if (command == "ZFIGHT_CHECK") {
        // ZFIGHT_CHECK 名前 [隙間の上限 広さの下限] … 1フレームに描いた箱を記録し、同じ向きの面が
        // 同じ平面(隙間が上限以下)で重なる所を debug_output/zfight_report.txt へ書く(Zファイティングの検出)。
        std::string label;
        float maxGap = 1.0f;
        float minArea = 1.0f;
        stream >> label >> maxGap >> minArea;
        if (!m_zfightCapturing) {
            BoxDrawRecorder::Begin();
            m_zfightCapturing = true;
            --m_debugScriptIndex;
            m_debugScriptYield = true;   // 1フレーム描かせてから、この行でもう一度まとめる
            return;
        }
        m_zfightCapturing = false;
        std::vector<BoxDrawRecorder::RecordedBox> boxes = BoxDrawRecorder::End();
        const std::size_t recorded = boxes.size();
        const std::vector<BoxDrawRecorder::OverlapPair> pairs = BoxDrawRecorder::FindCoplanarOverlaps(boxes, maxGap, minArea);
        std::error_code ec;
        std::filesystem::create_directories(DebugOutput::Dir(), ec);
        std::ofstream report(DebugOutput::Path("zfight_report.txt"), std::ios::app);
        report << "== " << label << " stage=" << static_cast<int>(m_currentStageId) << " recorded=" << recorded
               << " unique=" << boxes.size() << " pairs=" << pairs.size() << '\n';
        const auto describe = [&](int index) {
            const BoxDrawRecorder::RecordedBox& b = boxes[index];
            const Matrix4x4& m = b.matrix;
            const Vector3 size(Vector3(m._11, m._12, m._13).Length(), Vector3(m._21, m._22, m._23).Length(), Vector3(m._31, m._32, m._33).Length());
            std::ostringstream s;
            s << (b.objectName.empty() ? "?" : b.objectName) << " pos(" << m._41 << "," << m._42 << "," << m._43
              << ") size(" << size.x << "," << size.y << "," << size.z << ") a=" << b.color.w;
            return s.str();
        };
        for (const BoxDrawRecorder::OverlapPair& p : pairs) {
            report << "  at(" << p.center.x << "," << p.center.y << "," << p.center.z << ") n(" << p.normal.x << "," << p.normal.y << ","
                   << p.normal.z << ") gap=" << p.gap << " area=" << p.area << "\n    A: " << describe(p.boxA) << "\n    B: " << describe(p.boxB) << '\n';
        }
        m_debugScriptStatus = "ZFIGHT_CHECK " + label + ": " + std::to_string(pairs.size()) + " pairs";
    }
    else if (command == "SELFTEST_BEGIN") {
        std::string name;
        stream >> name;
        m_selftestResults.emplace_back(name, "?");
    }
    else if (command == "SELFTEST_END") {
        if (!m_selftestResults.empty() && m_selftestResults.back().second == "?") {
            m_selftestResults.back().second = "PASS";
        }
    }
    else if (ExecuteStageObjectScriptCommand(command, stream)) {
        // 迫る壁・テキストUI など、ステージオブジェクトの検証コマンド(GameSceneStageObjects.cpp)。
    }
    else if (ExecutePresentationScriptCommand(command, stream)) {
        // 審査会モード(GameScenePresentation.cpp)。
    }
    else if (command.rfind("EDITOR_", 0) == 0
        || command == "ASSERT_EDITOR_PHASE" || command == "ASSERT_EDITOR_SELECTED"
        || command == "ASSERT_EDITOR_PAUSED" || command == "ASSERT_PIECE_TRANSFORM"
        || command == "ASSERT_UNDO_DEPTH" || command == "ASSERT_REDO_DEPTH"
        || command == "ASSERT_DIRTY_COUNT" || command == "ASSERT_APPLY_ROW"
        || command == "ASSERT_LAYOUT_UNCHANGED" || command == "ASSERT_LAYOUT_CHANGED"
        || command == "ASSERT_PANEL_MAXIMIZED" || command == "ASSERT_OBJECT_STILL"
        || command == "ASSERT_OBJECT_MOVED" || command == "ASSERT_CAMERA_GIZMO_VISIBLE"
        || command == "ASSERT_CAMERA_GIZMO_MOVED" || command == "ASSERT_STAGE_CHECK"
        || command == "ASSERT_CONSOLE_CONTAINS" || command == "ASSERT_PIECE_EDGE_GAP"
        || command == "ASSERT_MARKER_EXISTS" || command == "ASSERT_PIECE_GRID_ALIGNED"
        || command == "ASSERT_EDITABLE_WALLS_SOLID" || command == "ASSERT_EDITABLE_WALL_HOLE"
        || command == "ASSERT_ORBIT_TARGET_NEAR" || command == "ASSERT_ORBIT_DIST_MAX"
        || command == "ASSERT_PIECE_NAME"
        || command == "ASSERT_GROUP_COUNT" || command == "ASSERT_GROUP_CHILDREN"
        || command == "ASSERT_CAMERA_ARM_FRACTION" || command == "ASSERT_CAMERA_SHOULDER_RIGHT"
        || command == "ASSERT_CAMERA_NOT_UNDER_STAIRS" || command == "ASSERT_CAMERA_HEAD_ON_SCREEN"
        // 以下は StageEditorController に実装がありながら、この allowlist から漏れていて
        // 「書いてあるのに一度も実行されない」状態だった(2026-09-10 に発見して追加)。
        || command == "ASSERT_CAMERA_ABOVE_FEET" || command == "ASSERT_CAMERA_DIST_MIN"
        || command == "ASSERT_CAM_DIST_REVERSALS_MAX"
        || command == "ASSERT_WALK_SURFACE_Y" || command == "ASSERT_WALK_SURFACE_CONTINUOUS"
        || command == "ASSERT_CAN_EDIT" || command == "ASSERT_GUARD_EDIT"
        || command == "ASSERT_PAUSE_MODAL" || command == "ASSERT_MIN_FPS"
        || command == "ASSERT_EDITABLE_COUNT" || command == "ASSERT_NO_SLOT_OVERLAP"
        || command == "ASSERT_PIECE_ROOTED" || command == "ASSERT_PLAYER_NEAR" || command == "ASSERT_PLAYER_Y"
        || command == "ASSERT_GOAL_NEAR" || command == "ASSERT_EDITOR_UNSAVED"
        || command == "ASSERT_PIECE_DELTA") {
        // 注: EDITOR_ で始まる EDITOR_CAM_PROBE_LOG_* は先頭の rfind 判定で通る。
        if (!m_editor) {
            m_debugScriptStatus = command + ": no editor";
            m_debugScriptActive = false;
        }
        else {
            const std::string err = m_editor->ExecuteScriptCommand(command, stream);
            if (!err.empty()) {
                m_debugScriptStatus = err;
                m_debugScriptActive = false;
            }
            else {
                m_debugScriptStatus = command + ": OK";
            }
        }
    }
    else {
        m_debugScriptStatus = "Unknown Command: " + command;
    }
}

void GameScene::ExecuteDebugScriptTeleport(std::istringstream& args)
{
    Vector3 position;
    if (!(args >> position.x >> position.y >> position.z)) {
        m_debugScriptStatus = "TELEPORT: bad args";
        return;
    }

    // 台本の座標はグリッド 90 の時の数。ステージの倍率を掛ける(どのグリッドでも同じ台本で確かめられるように。2026-11-22)。
    position = m_stageScale.Point(position);
    m_playerTeleportPosition = position;
    TeleportPlayerToDebugPosition();
}

void GameScene::ExecuteDebugScriptFaceYaw(std::istringstream& args)
{
    int quarterTurns = 0;
    if (!(args >> quarterTurns)) {
        m_debugScriptStatus = "FACE_YAW: bad args";
        return;
    }

    if (!m_playerObject) {
        return;
    }

    // playerYaw = rotation.y - PIの逆算に合わせて設定する(見た目正面の180度補正込み)。
    Vector3 rotation = m_playerObject->GetTransform().GetRotation();
    rotation.y = static_cast<float>(quarterTurns) * PI * 0.5f + PI;
    m_playerObject->GetTransform().SetRotation(rotation);
}

// -----------------------------
//  マウスを動かさずCamera Yawを直接設定する(度単位)。Yaw Follow(カメラ追従)の
//  検証用。WASD相当の移動と組み合わせたい場合はDebugUIのPlayer情報ウィンドウの
//  「Camera Yaw (Debug)」スライダーを使う(こちらはキー入力を伴わないため、
//  移動なしでのカメラ回転のみを単体で確認する用途)。
// -----------------------------
void GameScene::ExecuteDebugScriptCameraYaw(std::istringstream& args)
{
    float degrees = 0.0f;
    if (!(args >> degrees)) {
        m_debugScriptStatus = "CAMERA_YAW: bad args";
        return;
    }

    if (!m_tpsCamera) {
        return;
    }

    m_tpsCamera->SetYaw(DegreesToRadians(degrees));
}

// -----------------------------
//  マウスを動かさずCamera Pitchを直接設定する(度単位)。カーソルを見上げた時に
//  建築候補グリッドが頭上へ切り替わる挙動(CalculateCursorVerticalLayerOffset)を
//  検証する用。
// -----------------------------
void GameScene::ExecuteDebugScriptCameraPitch(std::istringstream& args)
{
    float degrees = 0.0f;
    if (!(args >> degrees)) {
        m_debugScriptStatus = "CAMERA_PITCH: bad args";
        return;
    }

    if (!m_tpsCamera) {
        return;
    }

    m_tpsCamera->SetPitch(DegreesToRadians(degrees));
}

void GameScene::ExecuteDebugScriptSetBuildMode(std::istringstream& args)
{
    std::string modeName;
    if (!(args >> modeName)) {
        m_debugScriptStatus = "SET_BUILD_MODE: bad args";
        return;
    }

    if (modeName == "Off") {
        // 建築モードを解除する(建築を構えずに歩く検証用)。
        m_isBuildingMode = false;
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        ClearAimedPieceHighlight();
        m_debugScriptStatus = "SET_BUILD_MODE: Off";
        return;
    }
    if (modeName == "EditableWall") {
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }
    else if (modeName == "EditableFloor") {
        m_buildPieceMode = BuildPieceMode::EditableFloor;
    }
    else if (modeName == "PlainWall") {
        m_buildPieceMode = BuildPieceMode::PlainWall;
    }
    else if (modeName == "PlainFloor") {
        m_buildPieceMode = BuildPieceMode::PlainFloor;
    }
    else if (modeName == "PlainStairs") {
        m_buildPieceMode = BuildPieceMode::PlainStairs;
    }
    else {
        m_debugScriptStatus = "SET_BUILD_MODE: unknown mode " + modeName;
        return;
    }

    m_isBuildingMode = true;
    // 建築のボタンを押した時と同じく、ダッシュ中ならダッシュをやめて持つ(2026-11-17。ダッシュ中は素手)。
    if (m_playerControllerComponent && m_playerControllerComponent->IsDashActive()) {
        m_playerControllerComponent->CancelDash();
        m_dashRestoreBuild = false;
    }
    RefreshWallPreview();
}

void GameScene::ExecuteDebugScriptCreateStageMode(std::istringstream& args)
{
    std::string stateName;
    if (!(args >> stateName)) {
        m_debugScriptStatus = "CREATE_STAGE_MODE: bad args";
        return;
    }

    if (stateName == "on") {
        SetCreateStageMode(true);
    }
    else if (stateName == "off") {
        SetCreateStageMode(false);
    }
    else {
        m_debugScriptStatus = "CREATE_STAGE_MODE: unknown state " + stateName;
    }
}

void GameScene::ExecuteDebugScriptQuickPlace(std::istringstream& args)
{
    std::string modeName;
    if (!(args >> modeName)) {
        m_debugScriptStatus = "QUICK_PLACE: bad args";
        return;
    }

    BuildPieceMode mode;
    if (modeName == "PlainWall") {
        mode = BuildPieceMode::PlainWall;
    }
    else if (modeName == "PlainFloor") {
        mode = BuildPieceMode::PlainFloor;
    }
    else if (modeName == "PlainStairs") {
        mode = BuildPieceMode::PlainStairs;
    }
    else {
        m_debugScriptStatus = "QUICK_PLACE: unknown mode " + modeName;
        return;
    }

    if (!QuickPlaceStagePiece(mode)) {
        m_debugScriptStatus = "QUICK_PLACE: failed (" + modeName + ")";
    }
}

void GameScene::ExecuteDebugScriptPlaceGrid(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    int yawQuarterTurns = 0;
    int editableValue = 1;
    int fixedValue = 0;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z >> yawQuarterTurns >> editableValue >> fixedValue)) {
        m_debugScriptStatus = "PLACE_GRID: bad args";
        return;
    }
    // 8番目(省略可): 1 ならプレイヤーが建てた物として置く(迫る壁で壊れる・やり直しで消える)。
    int playerPlacedValue = 0;
    if (!(args >> playerPlacedValue)) {
        playerPlacedValue = 0;
    }

    BuildingType type;
    Color pieceColor = kWallPlacedColor;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
        pieceColor = kWallPlacedColor;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
        pieceColor = kFloorPlacedColor;
    }
    else if (typeName == "Stairs") {
        type = BuildingType::Stairs;
        pieceColor = kPlainStairsColor;
    }
    else {
        m_debugScriptStatus = "PLACE_GRID: unknown type " + typeName;
        return;
    }

    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float thickness = (type == BuildingType::Stairs) ? m_stairsThickness : m_floorThickness;
    BuildingPiecePlacement placement;
    placement.type = type;
    placement.gridCoord = gridCoord;
    placement.gridSize = gridSize;
    placement.levelHeight = GetPlacementLevelHeight();
    const float rise = placement.Rise();
    placement.yawQuarterTurns = yawQuarterTurns;
    placement.isEditable = editableValue != 0;
    placement.isFixedGeometry = fixedValue != 0;

    if (type == BuildingType::Wall) {
        placement.size = m_wallSize;
        placement.wallThickness = m_wallThickness;
        placement.position = GridCoordToWallWorldPosition(gridCoord, yawQuarterTurns);
    }
    else {
        placement.size = Vector3(gridSize, thickness, gridSize);
        placement.wallThickness = thickness;
        const float worldX = (static_cast<float>(gridCoord.x) + 0.5f) * gridSize;
        const float worldZ = (static_cast<float>(gridCoord.z) + 0.5f) * gridSize;
        if (type == BuildingType::Stairs) {
            placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * rise + rise * 0.5f, worldZ);
        }
        else {
            placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * rise - thickness * 0.5f, worldZ);
        }
    }

    if (!m_buildingManager.CanPlace(placement)) {
        m_debugScriptStatus = "PLACE_GRID: occupied";
        return;
    }

    GameObject* pieceObject = CreateGameObject(m_buildingManager.CreateObjectName(type));
    if (!pieceObject) {
        m_debugScriptStatus = "PLACE_GRID: object failed";
        return;
    }

    auto* pieceComponent = pieceObject->AddComponent<BuildingPieceComponent>();
    if (!pieceComponent) {
        pieceObject->Destroy();
        m_debugScriptStatus = "PLACE_GRID: component failed";
        return;
    }

    pieceComponent->SetPreview(false);
    pieceComponent->SetPlacement(placement);
    pieceComponent->ResetWallCells();
    pieceComponent->ResetFloorCells();
    pieceComponent->SetColor(pieceColor);
    pieceComponent->SetPlayerPlaced(playerPlacedValue != 0);
    placement.wallCells = pieceComponent->GetWallCells();
    placement.floorCells = pieceComponent->GetFloorCells();
    m_buildingManager.RegisterPlacedPiece(pieceObject, pieceComponent, placement);
    m_debugScriptStatus = "PLACE_GRID: OK";
}

// -----------------------------
//  リスポーンゾーンを直接1つ配置する(StageEditerを介さない検証用)。
//  PLACE_RESPAWN_ZONE cx cy cz sx sy sz rx ry rz
// -----------------------------
void GameScene::ExecuteDebugScriptPlaceRespawnZone(std::istringstream& args)
{
    Vector3 center;
    Vector3 size;
    Vector3 respawnPoint;
    if (!(args >> center.x >> center.y >> center.z
        >> size.x >> size.y >> size.z
        >> respawnPoint.x >> respawnPoint.y >> respawnPoint.z)) {
        m_debugScriptStatus = "PLACE_RESPAWN_ZONE: bad args";
        return;
    }

    BuildingPiecePlacement placement;
    placement.type = BuildingType::Floor;
    placement.position = center;
    placement.size = Vector3(std::max(4.0f, size.x), std::max(4.0f, size.y), std::max(4.0f, size.z));
    placement.isMarker = true;
    placement.isRespawnZone = true;
    placement.respawnPoint = respawnPoint;

    if (!CreateStagePiece(placement)) {
        m_debugScriptStatus = "PLACE_RESPAWN_ZONE: failed";
        return;
    }
    m_debugScriptStatus = "PLACE_RESPAWN_ZONE: OK";
}

// -----------------------------
//  (cx,cy,cz)付近のリスポーンゾーンが respawnPoint=(rx,ry,rz) を持つか検証する。
//  ASSERT_RESPAWN_AT cx cy cz rx ry rz [tol]
// -----------------------------
void GameScene::ExecuteDebugScriptAssertRespawnAt(std::istringstream& args)
{
    Vector3 center;
    Vector3 expectedPoint;
    float tolerance = 5.0f;
    if (!(args >> center.x >> center.y >> center.z
        >> expectedPoint.x >> expectedPoint.y >> expectedPoint.z)) {
        m_debugScriptStatus = "ASSERT_RESPAWN_AT: bad args";
        m_debugScriptActive = false;
        return;
    }
    args >> tolerance;   // 任意。無ければ既定値のまま。

    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.placement.isRespawnZone) {
            continue;
        }
        const Vector3 d = record.placement.position - center;
        if (d.LengthSquared() > tolerance * tolerance) {
            continue;
        }
        const Vector3 pd = record.placement.respawnPoint - expectedPoint;
        if (pd.LengthSquared() > tolerance * tolerance) {
            m_debugScriptStatus = "ASSERT_RESPAWN_AT: respawnPoint mismatch ("
                + std::to_string(record.placement.respawnPoint.x) + ","
                + std::to_string(record.placement.respawnPoint.y) + ","
                + std::to_string(record.placement.respawnPoint.z) + ")";
            m_debugScriptActive = false;
            return;
        }
        m_debugScriptStatus = "ASSERT_RESPAWN_AT: OK";
        return;
    }
    m_debugScriptStatus = "ASSERT_RESPAWN_AT: no zone near ("
        + std::to_string(center.x) + "," + std::to_string(center.y) + "," + std::to_string(center.z) + ")";
    m_debugScriptActive = false;
}

void GameScene::ExecuteDebugScriptBeginEditAt(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z)) {
        m_debugScriptStatus = "BEGIN_EDIT_AT: bad args";
        m_debugScriptActive = false;   // 失敗を見逃さないよう止める
        return;
    }

    BuildingType type;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
    }
    else {
        m_debugScriptStatus = "BEGIN_EDIT_AT: unsupported type " + typeName;
        m_debugScriptActive = false;
        return;
    }

    const BuildingPieceRecord* constRecord = m_buildingManager.FindPieceAtGrid(type, gridCoord);
    // 壁は向きを付けられる(BEGIN_EDIT_AT Wall x y z yaw)。同じマスに向きの違う壁がある時に使う。
    int wantYaw = -1;
    if (args >> wantYaw) {
        wantYaw = (wantYaw % 4 + 4) % 4;
        constRecord = nullptr;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.placement.type == type && record.placement.gridCoord == gridCoord
                && (record.placement.yawQuarterTurns % 4 + 4) % 4 == wantYaw) {
                constRecord = &record;
                break;
            }
        }
    }
    if (!constRecord || !constRecord->placement.isEditable || !constRecord->component) {
        m_debugScriptStatus = "BEGIN_EDIT_AT: target not editable";
        m_debugScriptActive = false;   // 失敗を見逃さないよう止める
        return;
    }

    BuildingPieceRecord* targetRecord = m_buildingManager.FindRecordByComponent(constRecord->component);
    if (!targetRecord || !targetRecord->component) {
        m_debugScriptStatus = "BEGIN_EDIT_AT: target missing";
        m_debugScriptActive = false;   // 失敗を見逃さないよう止める
        return;
    }

    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }
    m_isWallEditMode = true;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = targetRecord->component;
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(false);
    }
    SetupEditSelectionFromTarget();
    RefreshEditOverlay();
    m_debugScriptStatus = "BEGIN_EDIT_AT: OK";
}

void GameScene::ExecuteDebugScriptJump()
{
    if (!m_playerGroundCollisionComponent || !m_playerGroundCollisionComponent->RequestJump(GetScaledJumpPower())) {
        m_debugScriptStatus = "JUMP: failed (not grounded)";
    }
}

// -----------------------------
//  自走検証用: 指定した向き(dx,dz)へ、指定秒数だけ歩かせる(通常の移動処理をそのまま通す)。
//  静止した位置での判定だけでは見つからない「歩いている最中の当たり判定」を検証するために追加した。
//  4つ目の引数を 1 にするとダッシュ相当の速度になる(速度によるすり抜けの検証用)。
// -----------------------------
void GameScene::ExecuteDebugScriptWalk(std::istringstream& args, bool cameraRelative)
{
    float dirX = 0.0f, dirZ = 0.0f, seconds = 0.0f;
    if (!(args >> dirX >> dirZ >> seconds)) {
        m_debugScriptStatus = "WALK: bad args";
        m_debugScriptActive = false;
        return;
    }
    int dash = 0;
    args >> dash;
    if (!m_playerControllerComponent) {
        m_debugScriptStatus = "WALK: no controller";
        m_debugScriptActive = false;
        return;
    }

    m_playerControllerComponent->SetDebugMoveOverride(Vector3(dirX, 0.0f, dirZ), seconds, dash != 0, cameraRelative);
    m_debugScriptStatus = "WALK: OK";
}

// -----------------------------
//  自走検証用: 毎フレームの位置の記録を開始する(TRACK_ASSERT でまとめて検査する)。
// -----------------------------
void GameScene::ExecuteDebugScriptTrackBegin()
{
    m_debugTrackPositions.clear();
    m_debugTrackActive = true;
    m_debugScriptStatus = "TRACK_BEGIN: OK";
}

// -----------------------------
//  自走検証用: TRACK_BEGIN からの全フレームをまとめて検査する。
//    TRACK_ASSERT maxStep maxFlips minY maxY notInside
//      maxStep  : 1フレームの移動量の上限(ワープ・押し出しの検出)
//      maxFlips : 進行方向が反転した回数の上限(ガタつきの検出)
//      minY/maxY: 足元の高さの範囲(すり抜け・落下の検出)
//      notInside: 1 なら「どのフレームでも体がピースの中に入っていない」ことを要求する
// -----------------------------
void GameScene::ExecuteDebugScriptTrackAssert(std::istringstream& args)
{
    float maxStep = 0.0f, minY = 0.0f, maxY = 0.0f;
    int maxFlips = 0, notInside = 0;
    if (!(args >> maxStep >> maxFlips >> minY >> maxY >> notInside)) {
        m_debugScriptStatus = "TRACK_ASSERT: bad args";
        m_debugScriptActive = false;
        return;
    }

    m_debugTrackActive = false;
    if (m_debugTrackPositions.size() < 2) {
        m_debugScriptStatus = "TRACK_ASSERT: no frames recorded";
        m_debugScriptActive = false;
        return;
    }

    const auto fail = [&](const std::string& reason) {
        m_debugScriptStatus = "TRACK_ASSERT: " + reason;
        m_debugScriptActive = false;
        // 原因を追えるよう、失敗した時は全フレームの位置を書き出す。
        std::error_code dumpError;
        std::filesystem::create_directories(kDebugScreenshotDirectory, dumpError);
        std::ofstream dump(std::string(kDebugScreenshotDirectory) + "/track_last_fail.txt");
        for (std::size_t i = 0; i < m_debugTrackPositions.size(); ++i) {
            const Vector3& q = m_debugTrackPositions[i];
            dump << i << ' ' << q.x << ' ' << q.y << ' ' << q.z << '\n';
        }
    };

    constexpr float kFlipStep = 0.5f;   // これ未満の動きは止まっているとみなす
    int flips = 0;
    Vector3 previousStep(0.0f, 0.0f, 0.0f);
    for (std::size_t i = 0; i < m_debugTrackPositions.size(); ++i) {
        const Vector3& p = m_debugTrackPositions[i];
        if (p.y < minY || p.y > maxY) {
            fail("frame " + std::to_string(i) + " y=" + std::to_string(p.y)
                + " out of [" + std::to_string(minY) + "," + std::to_string(maxY) + "]");
            return;
        }
        if (notInside != 0
            && m_buildingManager.IsBodyInsidePiece(p, GetPlayerBodyRadius(), m_playerCollisionHeight)) {
            fail("frame " + std::to_string(i) + " inside piece at ("
                + std::to_string(p.x) + "," + std::to_string(p.y) + "," + std::to_string(p.z) + ")");
            return;
        }
        if (i == 0) {
            continue;
        }

        const Vector3 step = p - m_debugTrackPositions[i - 1];
        const float stepLength = step.Length();
        if (stepLength > maxStep) {
            fail("frame " + std::to_string(i) + " step=" + std::to_string(stepLength)
                + " > " + std::to_string(maxStep));
            return;
        }

        const Vector3 flatStep(step.x, 0.0f, step.z);
        if (flatStep.Length() >= kFlipStep) {
            if (previousStep.LengthSquared() > 0.0f
                && (flatStep.x * previousStep.x + flatStep.z * previousStep.z) < 0.0f) {
                ++flips;
            }
            previousStep = flatStep;
        }
    }

    if (flips > maxFlips) {
        fail("direction flips " + std::to_string(flips) + " > " + std::to_string(maxFlips));
        return;
    }

    m_debugScriptStatus = "TRACK_ASSERT: OK (" + std::to_string(m_debugTrackPositions.size()) + " frames)";
}

// -----------------------------
//  自走検証用: 指定座標で体(半径18・高さ40)がピースの中に入っているかを検証する。
// -----------------------------
void GameScene::ExecuteDebugScriptAssertInsidePiece(std::istringstream& args)
{
    Vector3 position;
    int expectedValue = 0;
    if (!(args >> position.x >> position.y >> position.z >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_INSIDE_PIECE: bad args";
        m_debugScriptActive = false;
        return;
    }

    const bool actual = m_buildingManager.IsBodyInsidePiece(position, GetPlayerBodyRadius(), m_playerCollisionHeight);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_INSIDE_PIECE: expected ")
            + (expected ? "inside" : "outside")
            + " actual "
            + (actual ? "inside" : "outside");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_INSIDE_PIECE: OK";
}

void GameScene::ExecuteDebugScriptClimb()
{
    if (!m_playerGroundCollisionComponent || !m_playerGroundCollisionComponent->RequestClimb()) {
        m_debugScriptStatus = "CLIMB: failed (condition not met)";
    }
}

// -----------------------------
//  指定した種類・グリッド座標のピースを1つ破壊する。UNDOと違い配置順序に
//  関係なく任意のピースを狙えるため、根本(Root/Support)を失ったピースが
//  実際に崩壊・削除されるかをAIが自動検証するために追加した。
// -----------------------------
void GameScene::ExecuteDebugScriptDestroyAt(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z)) {
        m_debugScriptStatus = "DESTROY_AT: bad args";
        return;
    }

    BuildingType type;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
    }
    else if (typeName == "Stairs") {
        type = BuildingType::Stairs;
    }
    else {
        m_debugScriptStatus = "DESTROY_AT: unknown type " + typeName;
        return;
    }

    if (!DestroyPieceWithFeedback(type, gridCoord)) {
        m_debugScriptStatus = "DESTROY_AT: not found";
        return;
    }
}

void GameScene::ExecuteDebugScriptSelectPattern(std::istringstream& args)
{
    std::string patternName;
    if (!(args >> patternName)) {
        m_debugScriptStatus = "SELECT_PATTERN: bad args";
        return;
    }

    // ApplySelectedEditPatternが認識する3パターンと同じ配列を直接設定する
    // (マウスレイを介さないことでDirectInputの自動操作の限界を回避する)。
    if (patternName == "center") {
        m_selectedEditCells = {
            false, false, false,
            false, true, false,
            false, false, false
        };
    }
    else if (patternName == "left_lower") {
        m_selectedEditCells = {
            false, false, false,
            true, true, false,
            true, true, false
        };
    }
    else if (patternName == "right_lower") {
        m_selectedEditCells = {
            false, false, false,
            false, true, true,
            false, true, true
        };
    }
    else if (patternName == "floor_one_1") {
        m_selectedEditCells = {
            true, false, false,
            false, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_one_4") {
        m_selectedEditCells = {
            false, false, false,
            true, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_two_front") {
        m_selectedEditCells = {
            false, false, true,
            true, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_two_back") {
        m_selectedEditCells = {
            true, true, false,
            false, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_two_left") {
        m_selectedEditCells = {
            true, false, true,
            false, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_two_right") {
        m_selectedEditCells = {
            false, true, false,
            true, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_diag_14") {
        m_selectedEditCells = {
            true, false, false,
            true, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_three_except_4") {
        m_selectedEditCells = {
            true, true, true,
            false, false, false,
            false, false, false
        };
    }
    else if (patternName.size() == 12 && patternName.rfind("floor_keep_", 0) == 0
        && patternName[11] >= '0' && patternName[11] <= '3') {
        // floor_keep_N: 床の4マスのうち N 番目(0〜3)だけ残し、残り3マスを抜く(進む向きに合わせて残す側を選ぶ)。
        const int keep = patternName[11] - '0';
        m_selectedEditCells = {
            keep != 0, keep != 1, keep != 2,
            keep != 3, false, false,
            false, false, false
        };
    }
    else if (patternName == "floor_all") {
        m_selectedEditCells = {
            true, true, true,
            true, false, false,
            false, false, false
        };
    }
    else {
        m_debugScriptStatus = "SELECT_PATTERN: unknown pattern " + patternName;
        return;
    }

    RefreshEditOverlay();
}

void GameScene::ExecuteDebugScriptAssertPieceCount(std::istringstream& args)
{
    std::size_t expectedCount = 0;
    if (!(args >> expectedCount)) {
        m_debugScriptStatus = "ASSERT_PIECE_COUNT: bad args";
        m_debugScriptActive = false;
        return;
    }

    const std::size_t actualCount = m_buildingManager.GetPlacedCount();
    if (actualCount != expectedCount) {
        m_debugScriptStatus = "ASSERT_PIECE_COUNT: expected "
            + std::to_string(expectedCount) + " actual " + std::to_string(actualCount);
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_PIECE_COUNT: OK";
}

void GameScene::ExecuteDebugScriptAssertFloorCells(std::istringstream& args)
{
    BuildingGridCoord gridCoord;
    int expectedValues[4] = {};
    if (!(args >> gridCoord.x >> gridCoord.y >> gridCoord.z
        >> expectedValues[0] >> expectedValues[1] >> expectedValues[2] >> expectedValues[3])) {
        m_debugScriptStatus = "ASSERT_FLOOR_CELLS: bad args";
        m_debugScriptActive = false;
        return;
    }

    const BuildingPieceRecord* record = m_buildingManager.FindPieceAtGrid(BuildingType::Floor, gridCoord);
    if (!record) {
        m_debugScriptStatus = "ASSERT_FLOOR_CELLS: floor not found";
        m_debugScriptActive = false;
        return;
    }

    for (int index = 0; index < 4; ++index) {
        const bool expected = expectedValues[index] != 0;
        if (record->placement.floorCells[index] != expected) {
            m_debugScriptStatus = "ASSERT_FLOOR_CELLS: mismatch at "
                + std::to_string(index + 1);
            m_debugScriptActive = false;
            return;
        }
    }

    m_debugScriptStatus = "ASSERT_FLOOR_CELLS: OK";
}

void GameScene::ExecuteDebugScriptAssertPiecePresence(std::istringstream& args, bool expectedPresent)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z)) {
        m_debugScriptStatus = "ASSERT_PIECE: bad args";
        m_debugScriptActive = false;
        return;
    }

    BuildingType type;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
    }
    else if (typeName == "Stairs") {
        type = BuildingType::Stairs;
    }
    else {
        m_debugScriptStatus = "ASSERT_PIECE: unknown type " + typeName;
        m_debugScriptActive = false;
        return;
    }

    const bool actualPresent = m_buildingManager.FindPieceAtGrid(type, gridCoord) != nullptr;
    if (actualPresent != expectedPresent) {
        m_debugScriptStatus = std::string(expectedPresent ? "ASSERT_PIECE_EXISTS" : "ASSERT_NO_PIECE")
            + ": failed";
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = std::string(expectedPresent ? "ASSERT_PIECE_EXISTS" : "ASSERT_NO_PIECE")
        + ": OK";
}

void GameScene::ExecuteDebugScriptAssertFloorSupport(std::istringstream& args)
{
    Vector3 position;
    int expectedValue = 0;
    if (!(args >> position.x >> position.y >> position.z >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_FLOOR_SUPPORT: bad args";
        m_debugScriptActive = false;
        return;
    }

    float supportTopY = 0.0f;
    const bool actual = m_buildingManager.TryGetFloorSupportTopY(
        position,
        m_playerFootSupportMargin,
        position.y,
        true,
        supportTopY);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_FLOOR_SUPPORT: expected ")
            + (expected ? "hit" : "miss")
            + " actual "
            + (actual ? "hit" : "miss");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_FLOOR_SUPPORT: OK";
}

void GameScene::ExecuteDebugScriptAssertCeiling(std::istringstream& args)
{
    Vector3 position;
    int expectedValue = 0;
    if (!(args >> position.x >> position.y >> position.z >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_CEILING: bad args";
        m_debugScriptActive = false;
        return;
    }

    float ceilingBottomY = 0.0f;
    const bool actual = m_buildingManager.TryGetNearestCeilingBottomY(
        position,
        GetPlayerBodyRadius(),
        position.y,
        ceilingBottomY);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_CEILING: expected ")
            + (expected ? "hit" : "miss")
            + " actual "
            + (actual ? "hit" : "miss");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_CEILING: OK";
}

// -----------------------------
//  指定座標で、体(腰〜頭)が床の板にぶつかって押し戻されるかを検証する。
//  階段の上に床がある時、その下をくぐって階段の下へ抜けられないことの回帰用。
// -----------------------------
void GameScene::ExecuteDebugScriptAssertBodyBlocked(std::istringstream& args)
{
    Vector3 position;
    int expectedValue = 0;
    if (!(args >> position.x >> position.y >> position.z >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_BODY_BLOCKED: bad args";
        m_debugScriptActive = false;
        return;
    }

    const float lastGroundedY = m_playerGroundCollisionComponent ? m_playerGroundCollisionComponent->GetLastGroundedY() : position.y;
    const bool actual = m_buildingManager.IsHeadInsideFloorSlab(position, lastGroundedY);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_BODY_BLOCKED: expected ")
            + (expected ? "blocked" : "free")
            + " actual "
            + (actual ? "blocked" : "free");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_BODY_BLOCKED: OK";
}

void GameScene::ExecuteDebugScriptAssertRayHit(std::istringstream& args)
{
    Vector3 origin;
    Vector3 direction;
    int expectedValue = 0;
    if (!(args >> origin.x >> origin.y >> origin.z >> direction.x >> direction.y >> direction.z >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_RAY_HIT: bad args";
        m_debugScriptActive = false;
        return;
    }

    if (direction.LengthSquared() <= 0.000001f) {
        m_debugScriptStatus = "ASSERT_RAY_HIT: zero direction";
        m_debugScriptActive = false;
        return;
    }
    direction.Normalize();

    float hitDistance = 0.0f;
    const bool actual = m_buildingManager.FindNearestPieceHitDistance(origin, direction, GetScaledBuildMaxDistance(), hitDistance);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_RAY_HIT: expected ")
            + (expected ? "hit" : "miss")
            + " actual "
            + (actual ? "hit" : "miss");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_RAY_HIT: OK";
}

void GameScene::ExecuteDebugScriptAssertStage(std::istringstream& args)
{
    std::string expectedName;
    if (!(args >> expectedName)) {
        m_debugScriptStatus = "ASSERT_STAGE: bad args";
        m_debugScriptActive = false;
        return;
    }

    const std::string actualName = GetCurrentStageDebugName();
    if (actualName != expectedName) {
        m_debugScriptStatus = "ASSERT_STAGE: expected " + expectedName + " actual " + actualName;
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_STAGE: OK";
}

void GameScene::ExecuteDebugScriptAssertTimeLimit(std::istringstream& args)
{
    std::string expectedName;
    if (!(args >> expectedName)) {
        m_debugScriptStatus = "ASSERT_TIME_LIMIT: bad args";
        m_debugScriptActive = false;
        return;
    }

    const bool expected = (expectedName == "on");
    if (!expected && expectedName != "off") {
        m_debugScriptStatus = "ASSERT_TIME_LIMIT: expected on/off";
        m_debugScriptActive = false;
        return;
    }

    const bool actual = DoesCurrentStageUseTimeLimit();
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_TIME_LIMIT: expected ")
            + (expected ? "on" : "off")
            + " actual "
            + (actual ? "on" : "off");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_TIME_LIMIT: OK";
}

void GameScene::ExecuteDebugScriptAssertShadowed(std::istringstream& args)
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
    int expected = 0;
    if (!(args >> x >> y >> z >> expected)) {
        m_debugScriptStatus = "ASSERT_SHADOWED: bad args";
        m_debugScriptActive = false;
        return;
    }

    const bool actual = ShadowMap::DebugIsPointShadowed(Vector3(x, y, z));
    if (actual != (expected != 0)) {
        m_debugScriptStatus = std::string("ASSERT_SHADOWED: expected ")
            + (expected ? "1" : "0")
            + " actual "
            + (actual ? "1" : "0");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_SHADOWED: OK";
}

void GameScene::ExecuteDebugScriptAssertPreview(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord expectedCoord;
    int expectedYaw = 0;
    int expectedPlaceableValue = 0;
    if (!(args >> typeName >> expectedCoord.x >> expectedCoord.y >> expectedCoord.z >> expectedYaw >> expectedPlaceableValue)) {
        m_debugScriptStatus = "ASSERT_PREVIEW: bad args";
        m_debugScriptActive = false;
        return;
    }

    BuildingType expectedType;
    if (typeName == "Wall") {
        expectedType = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        expectedType = BuildingType::Floor;
    }
    else if (typeName == "Stairs") {
        expectedType = BuildingType::Stairs;
    }
    else {
        m_debugScriptStatus = "ASSERT_PREVIEW: unknown type " + typeName;
        m_debugScriptActive = false;
        return;
    }

    RefreshWallPreview();
    if (!m_wallPreviewHasTarget) {
        m_debugScriptStatus = "ASSERT_PREVIEW: no preview (cursor target out of range)";
        m_debugScriptActive = false;
        return;
    }

    const BuildingPiecePlacement& actual = m_wallPreviewPlacement;
    const int normalizedExpectedYaw = (expectedYaw % 4 + 4) % 4;
    const int normalizedActualYaw = (actual.yawQuarterTurns % 4 + 4) % 4;
    const bool expectedPlaceable = expectedPlaceableValue != 0;
    if (actual.type != expectedType
        || !(actual.gridCoord == expectedCoord)
        || normalizedActualYaw != normalizedExpectedYaw
        || m_isWallPreviewPlaceable != expectedPlaceable) {
        m_debugScriptStatus = "ASSERT_PREVIEW: expected "
            + typeName
            + " ("
            + std::to_string(expectedCoord.x) + ","
            + std::to_string(expectedCoord.y) + ","
            + std::to_string(expectedCoord.z) + ") yaw "
            + std::to_string(normalizedExpectedYaw)
            + (expectedPlaceable ? " OK" : " NG")
            + " actual ("
            + std::to_string(actual.gridCoord.x) + ","
            + std::to_string(actual.gridCoord.y) + ","
            + std::to_string(actual.gridCoord.z) + ") yaw "
            + std::to_string(normalizedActualYaw)
            + (m_isWallPreviewPlaceable ? " OK" : " NG");
        m_debugScriptActive = false;
        return;
    }

    m_debugScriptStatus = "ASSERT_PREVIEW: OK";
}

void GameScene::ExecuteDebugScriptAssertPlacementAllowed(std::istringstream& args)
{
    std::string typeName;
    BuildingGridCoord gridCoord;
    int yawQuarterTurns = 0;
    int expectedValue = 0;
    if (!(args >> typeName >> gridCoord.x >> gridCoord.y >> gridCoord.z >> yawQuarterTurns >> expectedValue)) {
        m_debugScriptStatus = "ASSERT_PLACEMENT_ALLOWED: bad args";
        m_debugScriptActive = false;
        return;
    }

    BuildingType type;
    if (typeName == "Wall") {
        type = BuildingType::Wall;
    }
    else if (typeName == "Floor") {
        type = BuildingType::Floor;
    }
    else if (typeName == "Stairs") {
        type = BuildingType::Stairs;
    }
    else {
        m_debugScriptStatus = "ASSERT_PLACEMENT_ALLOWED: unknown type " + typeName;
        m_debugScriptActive = false;
        return;
    }

    BuildingPiecePlacement placement;
    if (type == BuildingType::Wall) {
        placement = CreateWallPlacementAtGrid(gridCoord, yawQuarterTurns);
    }
    else {
        placement = CreateFloorOrStairsPlacementAtGrid(type, gridCoord, yawQuarterTurns);
    }

    const bool actual = IsWallPlacementAllowed(placement);
    const bool expected = expectedValue != 0;
    if (actual != expected) {
        m_debugScriptStatus = std::string("ASSERT_PLACEMENT_ALLOWED: expected ")
            + (expected ? "OK" : "NG")
            + " actual "
            + (actual ? "OK" : "NG")
            + " at ("
            + std::to_string(gridCoord.x) + ","
            + std::to_string(gridCoord.y) + ","
            + std::to_string(gridCoord.z) + ")";
        m_debugScriptActive = false;
        return;
    }
    // 7番目(省略可)に置けない理由の名前(TooFar / Occupied / NoSupport など。docs/できない理由とゴール矢印_仕様書.md §1.2)。
    std::string wantReason;
    if (args >> wantReason) {
        const std::string actualReason = GetPlaceDenyName(GetPlacementDenyReason(placement));
        if (actualReason != wantReason) {
            m_debugScriptStatus = "ASSERT_PLACEMENT_ALLOWED: reason want " + wantReason + " got " + actualReason;
            m_debugScriptActive = false;
            return;
        }
    }

    m_debugScriptStatus = "ASSERT_PLACEMENT_ALLOWED: OK";
}

void GameScene::ExecuteDebugScriptWait(std::istringstream& args)
{
    float milliseconds = 0.0f;
    if (!(args >> milliseconds)) {
        m_debugScriptStatus = "WAIT: bad args";
        return;
    }

    m_debugScriptWaitRemainingMicroseconds = static_cast<uint64_t>(std::max(0.0f, milliseconds) * 1000.0f);
}

void GameScene::ExecuteDebugScriptDumpPreview(std::istringstream& args)
{
    std::string name;
    if (!(args >> name)) {
        name = "preview_dump";
    }

    RefreshWallPreview();

    std::error_code ec;
    std::filesystem::create_directories(kDebugScreenshotDirectory, ec);

    const std::string path = std::string(kDebugScreenshotDirectory) + "/" + name + ".txt";
    std::ofstream file(path);
    if (!file) {
        m_debugScriptStatus = "DUMP_PREVIEW: failed";
        return;
    }

    const BuildingPiecePlacement& actual = m_wallPreviewPlacement;
    const char* typeName = "Unknown";
    switch (actual.type) {
    case BuildingType::Wall:
        typeName = "Wall";
        break;
    case BuildingType::Floor:
        typeName = "Floor";
        break;
    case BuildingType::Stairs:
        typeName = "Stairs";
        break;
    default:
        break;
    }

    file << "Type " << typeName << '\n'
        << "Grid " << actual.gridCoord.x << ' ' << actual.gridCoord.y << ' ' << actual.gridCoord.z << '\n'
        << "Yaw " << ((actual.yawQuarterTurns % 4 + 4) % 4) << '\n'
        << "Placeable " << (m_isWallPreviewPlaceable ? 1 : 0) << '\n'
        << "Position " << actual.position.x << ' ' << actual.position.y << ' ' << actual.position.z << '\n';
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        const Vector3 playerRotation = m_playerObject->GetTransform().GetRotation();
        const Vector3 playerForward = CalculatePlayerFacingForward();
        file << "PlayerPosition " << playerPosition.x << ' ' << playerPosition.y << ' ' << playerPosition.z << '\n'
            << "PlayerRotationRad " << playerRotation.x << ' ' << playerRotation.y << ' ' << playerRotation.z << '\n'
            << "PlayerForward " << playerForward.x << ' ' << playerForward.y << ' ' << playerForward.z << '\n';
    }
    {
        const Vector3 cameraForward = CalculateCameraForward();
        const Vector3 aimDirection = CalculateCursorAimDirection();
        file << "CameraForward " << cameraForward.x << ' ' << cameraForward.y << ' ' << cameraForward.z << '\n'
            << "AimDirection " << aimDirection.x << ' ' << aimDirection.y << ' ' << aimDirection.z << '\n';
    }
    m_debugScriptStatus = "DUMP_PREVIEW: " + path;
}

void GameScene::ExecuteDebugScriptScreenshot(std::istringstream& args)
{
    std::string name;
    if (!(args >> name)) {
        name = "screenshot";
    }

    m_pendingScreenshotName = name;
}

void GameScene::CaptureDebugScreenshotIfPending()
{
    if (m_pendingScreenshotName.empty()) {
        return;
    }

    const std::string name = m_pendingScreenshotName;
    m_pendingScreenshotName.clear();

    std::error_code ec;
    std::filesystem::create_directories(kDebugScreenshotDirectory, ec);

    IDXGISwapChain* swapChain = Renderer::GetSwapChain();
    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    if (!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(backBuffer.GetAddressOf())))) {
        m_debugScriptStatus = "Screenshot Failed (GetBuffer)";
        return;
    }

    const std::string path = std::string(kDebugScreenshotDirectory) + "/" + name + ".png";
    const std::wstring widePath = std::filesystem::path(path).wstring();

    const HRESULT hr = DirectX::SaveWICTextureToFile(
        Renderer::GetDeviceContext(),
        backBuffer.Get(),
        GUID_ContainerFormatPng,
        widePath.c_str());

    m_debugScriptStatus = SUCCEEDED(hr) ? ("Screenshot: " + path) : "Screenshot Failed (Save)";
}

// -----------------------------
//  編集の見直しの台本コマンド(docs/編集の見直し_仕様書.md §7)。
//   SELECT_CELLS <形>                       … 文字の形で選ぶ(例: SELECT_CELLS ###/..#/..#)
//   EDIT_MODE cells|list                    … 編集のやり方(設定には保存しない)
//   LIST_SELECT <番号(1〜)|名前>             … 編集リストの形を選ぶ(プレイヤーから見た向きで当てはめる)
//   CONFIRM_EDIT                            … 左クリックで決定したのと同じ(使えない形なら知らせる)
//   ASSERT_EDIT_ALLOWED wall|floor <形> 0|1 … その形が使えるか
//   ASSERT_EDIT_LIST_COUNT wall|floor N     … 編集リストに出る数
//   ASSERT_EDIT_MESSAGE <文字>               … 最後の編集の結果(Edit Applied / Edit Denied など)
//   ASSERT_PIECE_CELLS Wall|Floor x y z <形> [yaw] … ピースの今の形(. = 開いている)
//   SELFTEST_EDIT_ALL                       … 壁 511・床 15 の形を全部、当たり判定と決まりで確かめる
// -----------------------------
bool GameScene::ExecuteDebugScriptEditPatternCommand(const std::string& command, std::istringstream& args)
{
    const auto fail = [this](const std::string& text) {
        m_debugScriptStatus = text;
        m_debugScriptActive = false;
    };
    const auto kindFromName = [](const std::string& name, EditPatterns::Kind& kind) {
        if (name == "wall" || name == "Wall") { kind = EditPatterns::Kind::Wall; return true; }
        if (name == "floor" || name == "Floor") { kind = EditPatterns::Kind::Floor; return true; }
        return false;
    };
    auto& catalog = EditPatterns::Get();

    if (command == "SET_PIECE_CELLS") {
        // SET_PIECE_CELLS Wall|Floor gx gy gz <形>: 編集の手順を通さずに、ピースのマスをその形にする(# 残す・. 開ける)。
        // 砲台のテストで「床に穴が開いている / リセットしてふさいだ」を作る用(docs/砲台_仕様書.md)。
        std::string typeName, shape;
        BuildingGridCoord grid;
        if (!(args >> typeName >> grid.x >> grid.y >> grid.z >> shape) || (typeName != "Wall" && typeName != "Floor")) {
            fail("SET_PIECE_CELLS: bad args");
            return true;
        }
        const bool isFloor = (typeName == "Floor");
        const BuildingPieceRecord* record = m_buildingManager.FindPieceAtGrid(isFloor ? BuildingType::Floor : BuildingType::Wall, grid);
        std::uint16_t mask = 0;
        if (!record || !record->component) {
            fail("SET_PIECE_CELLS: no piece");
            return true;
        }
        if (!EditPatterns::Catalog::ParseShape(isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall, shape, mask)) {
            fail("SET_PIECE_CELLS: bad shape " + shape);
            return true;
        }
        BuildingPiecePlacement placement = record->placement;
        if (isFloor) {
            for (std::size_t i = 0; i < placement.floorCells.size(); ++i) placement.floorCells[i] = ((mask >> i) & 1u) == 0;
        }
        else {
            for (std::size_t i = 0; i < placement.wallCells.size(); ++i) placement.wallCells[i] = ((mask >> i) & 1u) == 0;
        }
        m_buildingManager.UpdatePiecePlacement(record->component, placement);
        m_debugScriptStatus = "SET_PIECE_CELLS: OK";
        return true;
    }

    // ---- 宙に浮く編集・ホイールで建築の切り替え(docs/宙に浮く編集とホイール切り替え_仕様書.md)----
    if (command == "ASSERT_EDIT_FLOATING") {
        // ASSERT_EDIT_FLOATING <形> 0|1 … 編集中のピースをその形にした時、宙に浮く塊ができるか(形は変えない)
        std::string shape;
        int want = 0;
        args >> shape >> want;
        if (!m_editTargetWallComponent) {
            fail("ASSERT_EDIT_FLOATING: not editing");
            return true;
        }
        const EditPatterns::Kind kind = static_cast<EditPatterns::Kind>(GetEditTargetKindIndex());
        std::uint16_t mask = 0;
        if (!EditPatterns::Catalog::ParseShape(kind, shape, mask)) {
            fail("ASSERT_EDIT_FLOATING: bad shape " + shape);
            return true;
        }
        BuildingPiecePlacement placement = m_editTargetWallComponent->GetPlacement();
        for (std::size_t i = 0; i < placement.wallCells.size(); ++i) {
            placement.wallCells[i] = ((mask >> i) & 1u) == 0;
        }
        for (std::size_t i = 0; i < placement.floorCells.size(); ++i) {
            placement.floorCells[i] = ((mask >> i) & 1u) == 0;
        }
        std::array<bool, 9> floating{};
        const bool actual = m_buildingManager.FindFloatingEditCells(m_editTargetWallComponent, placement, floating);
        if (actual != (want != 0)) fail("ASSERT_EDIT_FLOATING: " + shape + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_EDIT_FLOATING: OK";
        return true;
    }
    if (command == "WHEEL") {
        // WHEEL <目盛り> … 正 = 手前(下)へ回す(壁 → 床 → 階段)、負 = 奥(上)へ。本物のホイールの代わり。
        int notches = 0;
        args >> notches;
        m_debugInjectedWheel += -notches * 120;
        m_debugScriptStatus = "WHEEL: OK";
        return true;
    }
    if (command == "HOLD_PLACE") {
        // HOLD_PLACE on|off … 本物の左クリックを押す/離す代わり(on の間は長押し)。
        std::string state;
        args >> state;
        m_debugHoldPlace = (state == "on");
        m_debugScriptStatus = "HOLD_PLACE: OK";
        return true;
    }
    if (command == "ASSERT_PLAYER_PLACED_MIN") {
        // ASSERT_PLAYER_PLACED_MIN <数> … プレイヤーが置いたピースが数以上ある
        std::size_t want = 0;
        args >> want;
        std::size_t actual = 0;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.component && record.component->IsPlayerPlaced()
                && record.gameObject && !record.gameObject->IsDestroyRequested()) {
                ++actual;
            }
        }
        if (actual < want) fail("ASSERT_PLAYER_PLACED_MIN: want " + std::to_string(want) + " actual " + std::to_string(actual));
        else m_debugScriptStatus = "ASSERT_PLAYER_PLACED_MIN: OK actual " + std::to_string(actual);
        return true;
    }
    // ---- コントローラー(docs/コントローラー対応_仕様書.md §6.1)。読み取った値を差し替える(次のフレームから効く)----
    if (command == "PAD_CONNECT" || command == "PAD_BUTTON" || command == "PAD_STICK" || command == "PAD_TRIGGER"
        || command == "PAD_RELEASE") {
        auto& pad = GamepadInput::GetInstance();
        if (command == "PAD_CONNECT") {
            // PAD_CONNECT 0|1 … つながっている/外れた
            int on = 1;
            args >> on;
            pad.SetInjectedConnected(on != 0);
        }
        else if (command == "PAD_BUTTON") {
            // PAD_BUTTON <A|B|X|Y|LB|RB|LT|RT|View|Menu|LS|RS|DPadUp|DPadDown|DPadLeft|DPadRight> down|up
            std::string name, state;
            args >> name >> state;
            const PadButton button = GamepadInput::ButtonFromName(name);
            if (button == PadButton::None || (state != "down" && state != "up")) {
                fail("PAD_BUTTON: bad args " + name + " " + state);
                return true;
            }
            pad.SetInjectedButton(button, state == "down");
        }
        else if (command == "PAD_STICK") {
            // PAD_STICK L|R <x> <y> … -1〜1(上が +y)
            std::string side;
            float x = 0.0f, y = 0.0f;
            if (!(args >> side >> x >> y) || (side != "L" && side != "R")) { fail("PAD_STICK: bad args"); return true; }
            pad.SetInjectedStick(side == "L", x, y);
        }
        else if (command == "PAD_TRIGGER") {
            // PAD_TRIGGER L|R <0〜1>
            std::string side;
            float v = 0.0f;
            if (!(args >> side >> v) || (side != "L" && side != "R")) { fail("PAD_TRIGGER: bad args"); return true; }
            pad.SetInjectedTrigger(side == "L", v);
        }
        else {
            pad.ClearInjected();
        }
        m_debugScriptStatus = command + ": OK";
        return true;
    }
    if (command == "ASSERT_PAD_STICK") {
        // ASSERT_PAD_STICK L|R <x> <y> [誤差] … デッドゾーンを掛けた後の値
        std::string side;
        float x = 0.0f, y = 0.0f, tolerance = 0.02f;
        args >> side >> x >> y >> tolerance;
        const auto& pad = GamepadInput::GetInstance();
        const float ax = (side == "L") ? pad.GetLeftX() : pad.GetRightX();
        const float ay = (side == "L") ? pad.GetLeftY() : pad.GetRightY();
        if (std::abs(ax - x) > tolerance || std::abs(ay - y) > tolerance) {
            fail("ASSERT_PAD_STICK: " + side + " got " + std::to_string(ax) + "," + std::to_string(ay));
        }
        else m_debugScriptStatus = "ASSERT_PAD_STICK: OK";
        return true;
    }
    if (command == "ASSERT_INPUT_DEVICE") {
        // ASSERT_INPUT_DEVICE pad|keyboard … 最後に触った方(画面の札の切り替え)
        std::string want;
        args >> want;
        const std::string actual = GamepadInput::GetInstance().IsLastUsedPad() ? "pad" : "keyboard";
        if (actual != want) fail("ASSERT_INPUT_DEVICE: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_INPUT_DEVICE: OK";
        return true;
    }
    if (command == "ASSERT_PAUSED") {
        // ASSERT_PAUSED 0|1 … ポーズの画面を開いているか
        int want = 0;
        args >> want;
        const bool paused = m_pauseUiState != PauseUiState::Gameplay;
        if (paused != (want != 0)) fail("ASSERT_PAUSED: want " + std::to_string(want) + " got " + (paused ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_PAUSED: OK";
        return true;
    }
    if (command == "ASSERT_PAD_SENSITIVITY") {
        // ASSERT_PAD_SENSITIVITY <横> [縦] … 右スティックの感度(設定に適用された値。縦を省くと横と同じ)
        int wantX = 0;
        args >> wantX;
        int wantY = wantX;
        args >> wantY;
        const auto& settings = GameSettings::GetInstance();
        const int x = settings.GetStickSensitivityXPercent();
        const int y = settings.GetStickSensitivityYPercent();
        if (x != wantX || y != wantY) {
            fail("ASSERT_PAD_SENSITIVITY: want " + std::to_string(wantX) + "," + std::to_string(wantY)
                + " got " + std::to_string(x) + "," + std::to_string(y));
        }
        else m_debugScriptStatus = "ASSERT_PAD_SENSITIVITY: OK";
        return true;
    }
    if (command == "SET_PAD_SENSITIVITY") {
        // SET_PAD_SENSITIVITY <横> <縦> … 今の設定の感度を変える(ファイルには書かない)。テストの前提をそろえる。
        int x = 100, y = 100;
        args >> x >> y;
        GameSettings::GetInstance().SetStickSensitivityPercent(x, y);
        m_debugScriptStatus = "SET_PAD_SENSITIVITY: OK";
        return true;
    }
    if (command == "PAD_SETTINGS_DEFAULT") {
        // コントローラーの設定(ボタンの割り当て・感度・デッドゾーン・上下の反転)だけを初めの値にする(ファイルには書かない)。
        // 依頼者が割り当てを変えていても、コントローラーの台本が初めの割り当てで確かめられるように(2026-11-22)。
        auto& settings = GameSettings::GetInstance();
        GameSettingsSnapshot live = settings.CreateSnapshot();
        const GameSettingsSnapshot defaults = GameSettings::CreateDefaultSnapshot();
        live.padBindings = defaults.padBindings;
        live.stickSensitivityXPercent = defaults.stickSensitivityXPercent;
        live.stickSensitivityYPercent = defaults.stickSensitivityYPercent;
        live.editSensitivityXPercent = defaults.editSensitivityXPercent;
        live.editSensitivityYPercent = defaults.editSensitivityYPercent;
        live.stickInvertY = defaults.stickInvertY;
        live.leftDeadZonePercent = defaults.leftDeadZonePercent;
        live.rightDeadZonePercent = defaults.rightDeadZonePercent;
        settings.ApplySnapshot(live);
        m_debugScriptStatus = "PAD_SETTINGS_DEFAULT: OK";
        return true;
    }
    if (command == "ACTION_KEY") {
        // ACTION_KEY <操作名> down|up … その操作に割り当てたキー / マウスボタンを押す・離す(自走検証の差し替えの入力)。
        // 依頼者がキーを変えていても同じ台本で確かめられるように、キーではなく操作名で書く(2026-12-10。キーマウの長押しで置くなど)。
        std::string name, state;
        args >> name >> state;
        std::optional<InputAction> action;
        for (int i = 0; i < static_cast<int>(InputAction::Count); ++i) {
            if (name == GameSettings::GetActionName(static_cast<InputAction>(i))) action = static_cast<InputAction>(i);
        }
        if (!action) {
            m_debugScriptStatus = "ACTION_KEY: unknown action " + name;
            return false;
        }
        const bool down = (state != "up");
        const InputBinding& binding = GameSettings::GetInstance().GetBinding(*action);
        if (binding.device == InputBindingDevice::Keyboard) {
            CDirectInput::GetInstance().SetRemoteKey(binding.code, down);
        }
        else if (binding.device == InputBindingDevice::MouseButton) {
            CDirectInput::GetInstance().SetRemoteMouseButton(binding.code, down);
        }
        else {
            m_debugScriptStatus = "ACTION_KEY: no key for " + name;
            return false;
        }
        m_debugScriptStatus = "ACTION_KEY: OK";
        return true;
    }
    if (command == "SET_PAD_DEADZONE") {
        // SET_PAD_DEADZONE <左> <右> … スティックのデッドゾーン(%)を変える(ファイルには書かない)。依頼者の設定に左右されないように。
        int left = 10, right = 10;
        args >> left >> right;
        GameSettings::GetInstance().SetDeadZonePercents(left, right);
        m_debugScriptStatus = "SET_PAD_DEADZONE: OK";
        return true;
    }
    if (command == "SET_PAD_EDIT_SENSITIVITY") {
        // SET_PAD_EDIT_SENSITIVITY <横> <縦> … 編集の感度を変える(ファイルには書かない)。
        int x = 60, y = 60;
        args >> x >> y;
        GameSettings::GetInstance().SetEditSensitivityPercent(x, y);
        m_debugScriptStatus = "SET_PAD_EDIT_SENSITIVITY: OK";
        return true;
    }
    if (command == "SET_BUILD_LIMIT") {
        // SET_BUILD_LIMIT <数> … このステージの建築の上限を変える(0 = なし。ファイルには書かない)。
        int count = 0;
        args >> count;
        m_stageObjects.buildLimit = std::max(0, count);
        m_debugScriptStatus = "SET_BUILD_LIMIT: OK";
        return true;
    }
    if (command == "ASSERT_BUILD_REMAINING") {
        // ASSERT_BUILD_REMAINING <数>|-1 … 建てられる残りの数(上限なしは -1)
        int want = 0;
        args >> want;
        const int actual = GetStageBuildRemaining();
        if (actual != want) fail("ASSERT_BUILD_REMAINING: want " + std::to_string(want) + " got " + std::to_string(actual));
        else m_debugScriptStatus = "ASSERT_BUILD_REMAINING: OK";
        return true;
    }
    if (command == "ASSERT_BUILD_LIMIT_COLOR") {
        // ASSERT_BUILD_LIMIT_COLOR plenty|half|quarter … 札「建てられる数」の色(半分以下でオレンジ・四分の一以下で赤。2026-11-12)
        //   ASSERT_BUILD_LIMIT_COLOR <色> <残り> <上限> … 数を決めて境目だけ確かめる
        std::string want;
        args >> want;
        int remaining = GetStageBuildRemaining();
        int limit = m_stageObjectsActive ? m_stageObjects.buildLimit : 0;
        int givenRemaining = 0, givenLimit = 0;
        if (args >> givenRemaining >> givenLimit) {
            remaining = givenRemaining;
            limit = givenLimit;
        }
        const BuildLimitColor level = GetBuildLimitColor(remaining, limit);
        const char* actual = (level == BuildLimitColor::Quarter) ? "quarter" : (level == BuildLimitColor::Half) ? "half" : "plenty";
        if (want != actual) fail("ASSERT_BUILD_LIMIT_COLOR: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_BUILD_LIMIT_COLOR: OK";
        return true;
    }
    if (command == "ASSERT_PAD_DEADZONE") {
        // ASSERT_PAD_DEADZONE <左%> <右%> … デッドゾーン(設定に適用された値)
        int wantL = 0, wantR = 0;
        args >> wantL >> wantR;
        const auto& settings = GameSettings::GetInstance();
        if (settings.GetLeftDeadZonePercent() != wantL || settings.GetRightDeadZonePercent() != wantR) {
            fail("ASSERT_PAD_DEADZONE: want " + std::to_string(wantL) + "," + std::to_string(wantR)
                + " got " + std::to_string(settings.GetLeftDeadZonePercent()) + "," + std::to_string(settings.GetRightDeadZonePercent()));
        }
        else m_debugScriptStatus = "ASSERT_PAD_DEADZONE: OK";
        return true;
    }
    if (command == "SET_PAD_BIND") {
        // SET_PAD_BIND <操作> <ボタン|None> … コントローラーのボタンの割り当てを変える(ファイルには書かない)。
        // 初めは割り当てていない 壁・床・階段のボタンを台本で試す時に使う(2026-12-10 案X)。
        std::string actionName, buttonName;
        args >> actionName >> buttonName;
        std::optional<InputAction> action;
        for (int i = 0; i < static_cast<int>(InputAction::Count); ++i) {
            if (actionName == GameSettings::GetActionName(static_cast<InputAction>(i))) action = static_cast<InputAction>(i);
        }
        if (!action) {
            fail("SET_PAD_BIND: unknown action " + actionName);
            return true;
        }
        GameSettings::GetInstance().SetPadBinding(*action, GamepadInput::ButtonFromName(buttonName));
        m_debugScriptStatus = "SET_PAD_BIND: OK";
        return true;
    }
    if (command == "ASSERT_PAD_BIND") {
        // ASSERT_PAD_BIND <操作> <ボタン|None> [edit] … ボタンの割り当て(edit = 設定画面で変えている途中の値)
        std::string actionName, buttonName, where;
        args >> actionName >> buttonName >> where;
        InputAction action = InputAction::Count;
        for (int i = 0; i < static_cast<int>(InputAction::Count); ++i) {
            if (actionName == GameSettings::GetActionName(static_cast<InputAction>(i))) action = static_cast<InputAction>(i);
        }
        if (action == InputAction::Count) {
            fail("ASSERT_PAD_BIND: unknown action " + actionName);
            return true;
        }
        const PadButton actual = (where == "edit")
            ? m_editingSettings.padBindings[static_cast<std::size_t>(action)]
            : GameSettings::GetInstance().GetPadBinding(action);
        const std::string actualName = GamepadInput::GetButtonName(actual);
        if (actualName != buttonName) fail("ASSERT_PAD_BIND: " + actionName + " want " + buttonName + " got " + actualName);
        else m_debugScriptStatus = "ASSERT_PAD_BIND: OK";
        return true;
    }
    if (command == "ASSERT_SETTINGS_DIRTY") {
        // ASSERT_SETTINGS_DIRTY 0|1 … 設定画面に保存していない変更があるか
        int want = 0;
        args >> want;
        const bool dirty = HasUnsavedSettings();
        if (dirty != (want != 0)) fail(std::string("ASSERT_SETTINGS_DIRTY: got ") + (dirty ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_SETTINGS_DIRTY: OK";
        return true;
    }
    if (command == "ASSERT_CONFIRM_DIALOG") {
        // ASSERT_CONFIRM_DIALOG none|save|discard|leave|resetpad|padconflict … 出している確認の窓
        std::string want;
        args >> want;
        std::string actual = "other";
        switch (m_confirmDialog) {
        case PauseConfirmDialog::None: actual = "none"; break;
        case PauseConfirmDialog::SaveSettings: actual = "save"; break;
        case PauseConfirmDialog::DiscardEdits: actual = "discard"; break;
        case PauseConfirmDialog::LeaveUnsaved: actual = "leave"; break;
        case PauseConfirmDialog::ResetPadSettings: actual = "resetpad"; break;
        case PauseConfirmDialog::PadBindConflict: actual = "padconflict"; break;
        case PauseConfirmDialog::Restart: actual = "restart"; break;
        case PauseConfirmDialog::ReturnToTitle: actual = "title"; break;
        case PauseConfirmDialog::ReturnToStageSelect: actual = "stageselect"; break;
        default: break;
        }
        if (actual != want) fail("ASSERT_CONFIRM_DIALOG: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_CONFIRM_DIALOG: OK";
        return true;
    }
    if (command == "ASSERT_LEAVE_PENDING") {
        // ASSERT_LEAVE_PENDING none|stageselect|title|retry|next … 決めて黒くフェードしている途中の行き先(クリア画面・ポーズ)
        std::string want;
        args >> want;
        std::string actual = "none";
        if (m_clearActionPending) {
            switch (m_clearPendingItem) {
            case ClearMenuItem::StageSelect: actual = "stageselect"; break;
            case ClearMenuItem::Title: actual = "title"; break;
            case ClearMenuItem::Retry: actual = "retry"; break;
            case ClearMenuItem::NextStage: actual = "next"; break;
            }
        }
        if (actual != want) fail("ASSERT_LEAVE_PENDING: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_LEAVE_PENDING: OK";
        return true;
    }
    if (command == "CANCEL_LEAVE_PENDING") {
        // CANCEL_LEAVE_PENDING … 決めた行き先へ移るのをやめ、フェードを戻す(台本の最後まで同じ画面で続けるための検証用)。
        m_clearActionPending = false;
        m_screenFadingOut = false;
        m_debugScriptStatus = "CANCEL_LEAVE_PENDING";
        return true;
    }
    if (command == "ASSERT_PAD_BIND_WAIT") {
        // ASSERT_PAD_BIND_WAIT 0|1 … ボタンの割り当てを待っているか(「どれかボタンを押してください」)
        int want = 0;
        args >> want;
        const bool waiting = m_waitingPadBindAction != InputAction::Count;
        if (waiting != (want != 0)) fail(std::string("ASSERT_PAD_BIND_WAIT: got ") + (waiting ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_PAD_BIND_WAIT: OK";
        return true;
    }
    if (command == "ASSERT_SETTINGS_ROW") {
        // ASSERT_SETTINGS_ROW n … 設定画面のコントローラーのタブで選んでいる行(枠で囲っている行)
        int want = 0;
        args >> want;
        if (m_controllerSettingsRow != want) fail("ASSERT_SETTINGS_ROW: got " + std::to_string(m_controllerSettingsRow));
        else m_debugScriptStatus = "ASSERT_SETTINGS_ROW: OK";
        return true;
    }
    if (command == "ASSERT_DASHING") {
        // ASSERT_DASHING 0|1 … 今ダッシュで動いているか
        int want = 0;
        args >> want;
        const bool dashing = m_playerControllerComponent && m_playerControllerComponent->IsDashing();
        if (dashing != (want != 0)) fail("ASSERT_DASHING: want " + std::to_string(want) + " got " + (dashing ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_DASHING: OK";
        return true;
    }
    if (command == "ASSERT_CURSOR_HIDDEN") {
        // ASSERT_CURSOR_HIDDEN 0|1 … 実際のマウスカーソルを隠すよう頼んでいるか(編集中でもコントローラーなら隠す)
        int want = 0;
        args >> want;
        if (m_cursorHideRequested != (want != 0)) fail("ASSERT_CURSOR_HIDDEN: got " + std::string(m_cursorHideRequested ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_CURSOR_HIDDEN: OK";
        return true;
    }
    if (command == "ASSERT_PAD_EDIT_CURSOR") {
        // ASSERT_PAD_EDIT_CURSOR 0|1 … 編集中にコントローラーの仮のカーソルを使っているか
        int want = 0;
        args >> want;
        if (m_padEditCursorActive != (want != 0)) fail("ASSERT_PAD_EDIT_CURSOR: got " + std::string(m_padEditCursorActive ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_PAD_EDIT_CURSOR: OK";
        return true;
    }
    if (command == "ASSERT_BUILD_MODE") {
        // ASSERT_BUILD_MODE Wall|Floor|Stairs|none … 今建築しようとしている物(none = 建築モードでない)
        std::string want;
        args >> want;
        std::string actual = "none";
        if (m_isBuildingMode) {
            actual = (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor) ? "Floor"
                : (m_buildPieceMode == BuildPieceMode::PlainStairs) ? "Stairs" : "Wall";
        }
        if (actual != want) fail("ASSERT_BUILD_MODE: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_BUILD_MODE: OK";
        return true;
    }
    // ---- できない理由・ゴールの方向の矢印(docs/できない理由とゴール矢印_仕様書.md)----
    if (command == "ASSERT_PLACE_DENY") {
        // ASSERT_PLACE_DENY <理由> … 今の建築プレビューが置けない理由(None = 置ける)
        std::string want;
        args >> want;
        RefreshWallPreview();
        const std::string actual = m_wallPreviewHasTarget ? GetPlaceDenyName(GetPlacementDenyReason(m_wallPreviewPlacement)) : "NoTarget";
        if (actual != want) fail("ASSERT_PLACE_DENY: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_PLACE_DENY: OK";
        return true;
    }
    if (command == "ASSERT_WARNING") {
        // ASSERT_WARNING <文>|none … 今出ている警告文(画面上の赤い帯)
        std::string want;
        std::getline(args >> std::ws, want);
        const std::string actual = (m_stageWarningRemaining > 0.0f && m_stageWarningText) ? std::string(m_stageWarningText) : "none";
        if (actual != want) fail("ASSERT_WARNING: want '" + want + "' got '" + actual + "'");
        else m_debugScriptStatus = "ASSERT_WARNING: OK";
        return true;
    }
    if (command == "ASSERT_WARNING_SECONDS") {
        // ASSERT_WARNING_SECONDS <最小> <最大> … 今出ている警告文を出す秒数(文の長さで決まる)が範囲の中か
        float lo = 0.0f, hi = 0.0f;
        args >> lo >> hi;
        const float seconds = (m_stageWarningRemaining > 0.0f && m_stageWarningText) ? GetStageWarningSeconds(m_stageWarningText) : 0.0f;
        if (seconds < lo || seconds > hi) fail("ASSERT_WARNING_SECONDS: got " + std::to_string(seconds));
        else m_debugScriptStatus = "ASSERT_WARNING_SECONDS: OK " + std::to_string(seconds);
        return true;
    }
    if (command == "CLEAR_WARNING") {
        m_stageWarningRemaining = 0.0f;
        m_debugScriptStatus = "CLEAR_WARNING: OK";
        return true;
    }
    if (command == "DESTROY_AIM" || command == "EDIT_AIM") {
        // X・F を押したのと同じ(照準の先をこわす・編集を始める。できない時は理由を出す)。
        if (command == "DESTROY_AIM") {
            if (!TryDestroyPieceUnderCursor()) NotifyDestroyDenied();
        }
        else if (!TryBeginWallEdit()) {
            NotifyEditBeginDenied();
        }
        // 照準の先の物を status に残す(テストが落ちた時の手がかり)。
        const Vector3 origin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
        const BuildingPieceRecord* hit = m_buildingManager.FindPieceAlongRay(origin, CalculateCursorAimDirection(), 1000.0f, true);
        m_debugScriptStatus = command + ": aim " + (hit
            ? (std::to_string(static_cast<int>(hit->placement.type)) + " fixed=" + std::to_string(hit->placement.isFixedGeometry ? 1 : 0)
               + " editable=" + std::to_string(hit->placement.isEditable ? 1 : 0)
               + " at " + std::to_string(hit->placement.gridCoord.x) + "," + std::to_string(hit->placement.gridCoord.y) + "," + std::to_string(hit->placement.gridCoord.z))
            : std::string("none"));
        return true;
    }
    if (command == "ASSERT_AIM") {
        // ASSERT_AIM <状態> … 照準の先の物("none" か "<種類番号> fixed=… editable=… at x,y,z")。DESTROY_AIM の status と同じ書き方
        std::string want;
        std::getline(args >> std::ws, want);
        const Vector3 origin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
        const BuildingPieceRecord* hit = m_buildingManager.FindPieceAlongRay(origin, CalculateCursorAimDirection(), 1000.0f, true);
        const std::string actual = hit
            ? (std::to_string(static_cast<int>(hit->placement.type)) + " fixed=" + std::to_string(hit->placement.isFixedGeometry ? 1 : 0)
               + " editable=" + std::to_string(hit->placement.isEditable ? 1 : 0)
               + " at " + std::to_string(hit->placement.gridCoord.x) + "," + std::to_string(hit->placement.gridCoord.y) + "," + std::to_string(hit->placement.gridCoord.z))
            : std::string("none");
        if (actual != want) fail("ASSERT_AIM: want '" + want + "' got '" + actual + "'");
        else m_debugScriptStatus = "ASSERT_AIM: OK";
        return true;
    }
    if (command == "ASSERT_GUIDE") {
        // ASSERT_GUIDE none|edge|onscreen … ゴールの方向の知らせ方
        std::string want;
        args >> want;
        const std::string actual = (m_guideIndicator == GuideIndicator::Edge) ? "edge"
            : (m_guideIndicator == GuideIndicator::OnScreen) ? "onscreen" : "none";
        if (actual != want) fail("ASSERT_GUIDE: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_GUIDE: OK";
        return true;
    }
    if (command == "ASSERT_GROUND_ARROW") {
        // ASSERT_GROUND_ARROW 0|1 … 足元の矢印を出しているか
        int want = 0;
        args >> want;
        const bool actual = m_guideGroundArrow && m_guideGroundArrow->IsShown();
        if (actual != (want != 0)) fail("ASSERT_GROUND_ARROW: want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_GROUND_ARROW: OK";
        return true;
    }
    if (command == "ASSERT_GUIDE_SOUND_COUNT") {
        // ASSERT_GUIDE_SOUND_COUNT <回数> … 端の矢印が出た時の音を鳴らした回数
        int want = 0;
        args >> want;
        if (m_guideSoundCount != want) fail("ASSERT_GUIDE_SOUND_COUNT: want " + std::to_string(want) + " got " + std::to_string(m_guideSoundCount));
        else m_debugScriptStatus = "ASSERT_GUIDE_SOUND_COUNT: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_DENY_REASON") {
        // ASSERT_EDIT_DENY_REASON none|pattern|floating … 直前の編集が通らなかった理由
        std::string want;
        args >> want;
        const std::string actual = (m_lastEditDenyReason == EditDenyReason::Floating) ? "floating"
            : (m_lastEditDenyReason == EditDenyReason::AllCells) ? "allcells"
            : (m_lastEditDenyReason == EditDenyReason::NotPassable) ? "notpassable"
            : (m_lastEditDenyReason == EditDenyReason::Pattern) ? "pattern" : "none";
        if (actual != want) fail("ASSERT_EDIT_DENY_REASON: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_EDIT_DENY_REASON: OK";
        return true;
    }

    if (command == "SELECT_CELLS") {
        std::string shape;
        args >> shape;
        const EditPatterns::Kind kind = static_cast<EditPatterns::Kind>(GetEditTargetKindIndex());
        std::uint16_t mask = 0;
        if (!EditPatterns::Catalog::ParseShape(kind, shape, mask)) {
            fail("SELECT_CELLS: bad shape " + shape);
            return true;
        }
        // その形ちょうどを選ぶ(前の穴の選び方は使わない)。
        ClearEditSelection();
        const int cells = (kind == EditPatterns::Kind::Floor) ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
        for (int i = 0; i < cells; ++i) {
            m_selectedEditCells[static_cast<std::size_t>(i)] = ((mask >> i) & 1u) != 0;
        }
        RefreshEditOverlay();
        m_debugScriptStatus = "SELECT_CELLS: OK";
        return true;
    }
    if (command == "EDIT_MODE") {
        // 編集のやり方は1つになった(docs/練習場と編集の直し_仕様書.md §2.6)。古い台本のために受け付けて何もしない。
        m_debugScriptStatus = "EDIT_MODE: ignored";
        return true;
    }
    if (command == "LIST_SELECT") {
        // LIST_SELECT <名前|番号|none> … 形のお手本を選ぶ(ホイール・1〜9 と同じ)
        std::string value;
        args >> value;
        const int kind = GetEditTargetKindIndex();
        const std::vector<EditPatterns::ListEntry> list = catalog.GetList(static_cast<EditPatterns::Kind>(kind));
        int index = -2;
        if (value == "none") index = -1;
        for (int i = 0; i < static_cast<int>(list.size()); ++i) {
            if (list[static_cast<std::size_t>(i)].name == value) index = i;
        }
        if (index == -2 && !value.empty() && std::isdigit(static_cast<unsigned char>(value[0]))) {
            index = std::atoi(value.c_str()) - 1;
        }
        if (index < -1 || index >= static_cast<int>(list.size())) {
            fail("LIST_SELECT: no entry " + value);
            return true;
        }
        m_editPatternIndex[kind] = index;
        if (index >= 0) {
            m_editPatternChosen = true;
        }
        ApplyEditListSelection();
        RefreshEditOverlay();
        m_debugScriptStatus = "LIST_SELECT: OK";
        return true;
    }
    if (command == "CONFIRM_EDIT") {
        // F / Enter と同じ(形が変わっていれば決定、変わっていなければやめる)。
        ConfirmOrExitWallEdit();
        m_debugScriptStatus = "CONFIRM_EDIT: " + m_lastEditMessage;
        return true;
    }
    if (command == "DRAG_CELLS") {
        // DRAG_CELLS <マス番号(1〜9、床は1〜4)> … 左ボタンでその順になぞって離したのと同じ
        // (最初のマスが選んであれば外すなぞり。docs/練習場と編集の直し_仕様書.md §2.2)
        std::vector<int> cells;
        int n = 0;
        while (args >> n) cells.push_back(n - 1);
        if (cells.empty() || !m_isWallEditMode) {
            fail("DRAG_CELLS: need cells while editing");
            return true;
        }
        BeginEditDrag(cells.front());
        for (int c : cells) ApplyEditDragCell(c);
        RefreshEditOverlay();
        FinishEditDrag();
        m_debugScriptStatus = "DRAG_CELLS: " + m_lastEditMessage;
        return true;
    }
    if (command == "ASSERT_EDITING") {
        // ASSERT_EDITING 0|1 … 編集中か
        int want = 0;
        args >> want;
        if (m_isWallEditMode != (want != 0)) fail("ASSERT_EDITING: want " + std::to_string(want) + " got " + (m_isWallEditMode ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_EDITING: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_SELECTION") {
        // ASSERT_EDIT_SELECTION <形> … 今選んでいるマス(# = 選んでいない、. = 選んでいる。形の書き方と同じ)
        std::string want;
        args >> want;
        const EditPatterns::Kind kind = static_cast<EditPatterns::Kind>(GetEditTargetKindIndex());
        const std::string actual = EditPatterns::Catalog::FormatShape(kind, GetSelectedEditMask());
        if (actual != want) fail("ASSERT_EDIT_SELECTION: want " + want + " got " + actual);
        else m_debugScriptStatus = "ASSERT_EDIT_SELECTION: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_ALLOWED") {
        std::string kindName, shape;
        int want = 0;
        args >> kindName >> shape >> want;
        EditPatterns::Kind kind = EditPatterns::Kind::Wall;
        std::uint16_t mask = 0;
        if (!kindFromName(kindName, kind) || !EditPatterns::Catalog::ParseShape(kind, shape, mask)) {
            fail("ASSERT_EDIT_ALLOWED: bad args");
            return true;
        }
        UpdateEditPatternBodyParams();
        const bool actual = catalog.IsAllowed(kind, mask);
        if (actual != (want != 0)) fail("ASSERT_EDIT_ALLOWED: " + shape + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_EDIT_ALLOWED: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_PASSABLE") {
        // ASSERT_EDIT_PASSABLE wall|floor <形> 0|1 … 通れる(床は落ちられる)の印が付くか
        std::string kindName, shape;
        int want = 0;
        args >> kindName >> shape >> want;
        EditPatterns::Kind kind = EditPatterns::Kind::Wall;
        std::uint16_t mask = 0;
        if (!kindFromName(kindName, kind) || !EditPatterns::Catalog::ParseShape(kind, shape, mask)) {
            fail("ASSERT_EDIT_PASSABLE: bad args");
            return true;
        }
        UpdateEditPatternBodyParams();
        const EditPatterns::Info info = catalog.GetInfo(kind, mask);
        const bool actual = (kind == EditPatterns::Kind::Wall) ? info.passable : info.fallthrough;
        if (actual != (want != 0)) fail("ASSERT_EDIT_PASSABLE: " + shape + " want " + std::to_string(want) + " got " + (actual ? "1" : "0"));
        else m_debugScriptStatus = "ASSERT_EDIT_PASSABLE: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_LIST_COUNT") {
        std::string kindName;
        std::size_t want = 0;
        args >> kindName >> want;
        EditPatterns::Kind kind = EditPatterns::Kind::Wall;
        if (!kindFromName(kindName, kind)) {
            fail("ASSERT_EDIT_LIST_COUNT: wall or floor");
            return true;
        }
        const std::size_t actual = catalog.GetList(kind).size();
        if (actual != want) fail("ASSERT_EDIT_LIST_COUNT: want " + std::to_string(want) + " got " + std::to_string(actual));
        else m_debugScriptStatus = "ASSERT_EDIT_LIST_COUNT: OK";
        return true;
    }
    if (command == "ASSERT_EDIT_MESSAGE") {
        std::string want;
        std::getline(args, want);
        const std::size_t first = want.find_first_not_of(" \t");
        want = (first == std::string::npos) ? std::string() : want.substr(first);
        if (m_lastEditMessage != want) fail("ASSERT_EDIT_MESSAGE: want '" + want + "' got '" + m_lastEditMessage + "'");
        else m_debugScriptStatus = "ASSERT_EDIT_MESSAGE: OK";
        return true;
    }
    if (command == "ASSERT_PIECE_CELLS") {
        std::string typeName, shape;
        BuildingGridCoord grid;
        args >> typeName >> grid.x >> grid.y >> grid.z >> shape;
        int wantYaw = -1;
        if (args >> wantYaw) {
            wantYaw = (wantYaw % 4 + 4) % 4;
        }
        EditPatterns::Kind kind = EditPatterns::Kind::Wall;
        std::uint16_t wantMask = 0;
        if (!kindFromName(typeName, kind) || !EditPatterns::Catalog::ParseShape(kind, shape, wantMask)) {
            fail("ASSERT_PIECE_CELLS: bad args");
            return true;
        }
        const BuildingType type = (kind == EditPatterns::Kind::Floor) ? BuildingType::Floor : BuildingType::Wall;
        const BuildingPieceRecord* found = nullptr;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.placement.type == type && record.placement.gridCoord == grid
                && (wantYaw < 0 || (record.placement.yawQuarterTurns % 4 + 4) % 4 == wantYaw)) {
                found = &record;
                break;
            }
        }
        if (!found) {
            fail("ASSERT_PIECE_CELLS: no piece");
            return true;
        }
        std::uint16_t actualMask = 0;
        const int cells = (kind == EditPatterns::Kind::Floor) ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
        for (int i = 0; i < cells; ++i) {
            const bool on = (kind == EditPatterns::Kind::Floor) ? found->placement.floorCells[static_cast<std::size_t>(i)]
                                                                : found->placement.wallCells[static_cast<std::size_t>(i)];
            if (!on) actualMask |= static_cast<std::uint16_t>(1u << i);
        }
        if (actualMask != wantMask) {
            fail("ASSERT_PIECE_CELLS: want " + shape + " got " + EditPatterns::Catalog::FormatShape(kind, actualMask));
        }
        else m_debugScriptStatus = "ASSERT_PIECE_CELLS: OK";
        return true;
    }
    if (command == "SELFTEST_EDIT_ALL") {
        // 全部の形について: 決まり(全部開ける形と、壁の通れない形は使えない = 初期の EditPatterns.txt。2026-11-13)どおりか、
        // 当てはめた時に当たる箱の数 = 残るマスの数か、文字の形 ⇔ ビットが元に戻るか、左右反転を2回で元に戻るか。
        UpdateEditPatternBodyParams();
        int checked = 0;
        for (int k = 0; k < 2; ++k) {
            const EditPatterns::Kind kind = static_cast<EditPatterns::Kind>(k);
            const int cells = (kind == EditPatterns::Kind::Floor) ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
            const std::uint16_t all = static_cast<std::uint16_t>((1u << cells) - 1u);
            BuildingPiecePlacement placement;
            placement.type = (kind == EditPatterns::Kind::Floor) ? BuildingType::Floor : BuildingType::Wall;
            placement.size = (kind == EditPatterns::Kind::Floor) ? Vector3(90.0f, 2.0f, 90.0f) : Vector3(90.0f, 90.0f, 1.0f);
            placement.gridSize = 90.0f;
            placement.wallThickness = (kind == EditPatterns::Kind::Floor) ? 2.0f : 1.0f;
            for (int mask = 1; mask <= static_cast<int>(all); ++mask) {
                const std::uint16_t m = static_cast<std::uint16_t>(mask);
                const bool allowed = catalog.IsAllowed(kind, m);
                const bool expected = (m != all) && (kind == EditPatterns::Kind::Floor || catalog.GetInfo(kind, m).passable);
                if (allowed != expected) {
                    fail("SELFTEST_EDIT_ALL: allowed mismatch " + EditPatterns::Catalog::FormatShape(kind, m));
                    return true;
                }
                std::uint16_t parsed = 0;
                if (!EditPatterns::Catalog::ParseShape(kind, EditPatterns::Catalog::FormatShape(kind, m), parsed) || parsed != m) {
                    fail("SELFTEST_EDIT_ALL: shape round trip " + EditPatterns::Catalog::FormatShape(kind, m));
                    return true;
                }
                if (EditPatterns::Catalog::Mirror(kind, EditPatterns::Catalog::Mirror(kind, m)) != m) {
                    fail("SELFTEST_EDIT_ALL: mirror " + EditPatterns::Catalog::FormatShape(kind, m));
                    return true;
                }
                int remaining = 0;
                for (int i = 0; i < cells; ++i) {
                    const bool on = ((m >> i) & 1u) == 0;
                    if (kind == EditPatterns::Kind::Floor) placement.floorCells[static_cast<std::size_t>(i)] = on;
                    else placement.wallCells[static_cast<std::size_t>(i)] = on;
                    remaining += on ? 1 : 0;
                }
                if (BuildingManager::CountActiveCollisionRects(placement) != static_cast<std::size_t>(remaining)) {
                    fail("SELFTEST_EDIT_ALL: collision count " + EditPatterns::Catalog::FormatShape(kind, m));
                    return true;
                }
                ++checked;
            }
        }
        m_debugScriptStatus = "SELFTEST_EDIT_ALL: OK " + std::to_string(checked);
        return true;
    }
    return false;
}

#pragma endregion

#endif // GAME_ENABLE_DEBUG_UI
