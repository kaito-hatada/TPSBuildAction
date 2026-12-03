// -----------------------------
//  エディタの自動検証スクリプト(EditorScript.txt)の実行。
//  StageEditorController の一部。分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"
#include "system/DebugOutputPath.h"

using namespace StageEditorInternal;

void StageEditorController::ScriptBuildPieceList(std::vector<BuildingPieceComponent*>& out) const
{
    out.clear();
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        out.push_back(r.component);
    }
}

std::string StageEditorController::ScriptPieceName(int id) const
{
    const auto it = m_pieceNames.find(id);
    if (it != m_pieceNames.end() && !it->second.empty()) {
        return it->second;
    }
    const auto mit = m_pieceMarkers.find(id);
    if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
        return std::string(MarkerName(mit->second)) + "_" + std::to_string(id);
    }
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && PieceId(const_cast<BuildingPieceComponent*>(r.component)) == id) {
            return std::string(TypeName(r.placement.type)) + "_" + std::to_string(id);
        }
    }
    return "Piece_" + std::to_string(id);
}

BuildingPieceComponent* StageEditorController::ScriptResolvePiece(const std::string& token) const
{
    if (token == "none") {
        return nullptr;
    }
    std::vector<BuildingPieceComponent*> list;
    ScriptBuildPieceList(list);
    if (token == "last") {
        return list.empty() ? nullptr : list.back();
    }
    if (token == "selected") {
        return m_selected;
    }
    if (token == "goal") {
        return FindGoalMarkerPiece();
    }
    if (token.rfind("id:", 0) == 0) {
        const int want = std::atoi(token.c_str() + 3);
        for (BuildingPieceComponent* c : list) {
            const auto it = m_pieceIds.find(c);
            if (it != m_pieceIds.end() && it->second == want) {
                return c;
            }
        }
        return nullptr;
    }
    if (token.rfind("name:", 0) == 0) {
        const std::string want = token.substr(5);
        for (BuildingPieceComponent* c : list) {
            const auto it = m_pieceIds.find(c);
            if (it != m_pieceIds.end() && ScriptPieceName(it->second) == want) {
                return c;
            }
        }
        return nullptr;
    }
    if (token.rfind("edit:", 0) == 0) {
        // Nth 編集可能ピース(0 始まり、-1 = 末尾)。ScriptBuildPieceList は editable を
        // 除外するため専用に走査する。
        std::vector<BuildingPieceComponent*> editables;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && r.placement.isEditable) {
                editables.push_back(r.component);
            }
        }
        int ei = std::atoi(token.c_str() + 5);
        if (ei < 0) ei += static_cast<int>(editables.size());
        if (ei >= 0 && ei < static_cast<int>(editables.size())) return editables[ei];
        return nullptr;
    }
    int idx = std::atoi(token.c_str());
    if (idx < 0) {
        idx += static_cast<int>(list.size());   // -1 = 末尾
    }
    if (idx >= 0 && idx < static_cast<int>(list.size())) {
        return list[idx];
    }
    return nullptr;
}

void StageEditorController::ScriptCaptureBaseline()
{
    std::ifstream file(m_owner.GetActiveStageLayoutFileName());
    std::stringstream ss;
    ss << file.rdbuf();
    m_scriptLayoutBaseline = ss.str();
}

namespace
{
// "pos X Y Z" / "pos_x V" ... の期待値。'*' はワイルドカード。
struct ExpectComp { bool has = false; bool wild = false; float value = 0.0f; };
bool ReadExpect(std::istringstream& args, ExpectComp& out)
{
    std::string tok;
    if (!(args >> tok)) {
        return false;
    }
    out.has = true;
    if (tok == "*") {
        out.wild = true;
        return true;
    }
    out.value = static_cast<float>(std::atof(tok.c_str()));
    return true;
}
}

std::string StageEditorController::ExecuteScriptCommand(const std::string& command, std::istringstream& args)
{
    const float kTol = 1.0f;

    // Draw の前にスクリプトが走っても id / baseline が確定しているようにする
    // (スクリプト実行フレームと描画フレームの前後関係に依存しないため)。
    EnsurePieceIdsAndBaseline();

    // ステージオブジェクト(迫る壁・テキストUI など)の操作・検証(StageEditorObjects.cpp)。
    {
        std::string objectError;
        if (ExecuteObjectScriptCommand(command, args, objectError)) {
            return objectError;
        }
    }

    // -------- 操作系 --------
    if (command == "EDITOR_EDIT") {
        return "";   // 既にエディタ内(Editing)。将来 Scene 切替をここで。
    }
    if (command == "EDITOR_PLAY") {
        if (!m_playing) RequestPlay();
        return "";
    }
    if (command == "EDITOR_STOP") {
        if (m_playing) RequestStop();
        return "";
    }
    if (command == "COLLISION_VISIBLE") {
        // 当たり判定の可視化(体 / 足場判定の円 / 頭の円 / 見た目の身長の線 / 接地面と段差の線)。
        // DebugScript と同じ書式。エディタでも効いていることを検証できるようにする。
        int body = 0, support = 0, head = 0, visualHeight = 0, stepLine = 0;
        if (!(args >> body >> support >> head)) return "COLLISION_VISIBLE: bad args";
        args >> visualHeight >> stepLine;
        m_owner.m_showPlayerCollision = body != 0;
        m_owner.m_showPlayerSupportCircle = support != 0;
        m_owner.m_showPlayerHeadCircle = head != 0;
        m_owner.m_showPlayerVisualHeightLine = visualHeight != 0;
        m_owner.m_showPlayerStepLine = stepLine != 0;
        return "";
    }
    if (command == "COLLISION_WIRE") {
        // 建築ごとの当たり判定のワイヤフレーム(DebugScript と同じ書式: 0|1 [何マス以内] [透かす])。
        int on = 0;
        args >> on;
        m_owner.m_showBuildingCollisionWire = on != 0;
        int range = 0;
        if (args >> range) {
            m_owner.m_buildingCollisionWireRange = std::clamp(range, 0, 50);
            int xray = 0;
            if (args >> xray) m_owner.m_buildingCollisionWireXray = xray != 0;
        }
        return "";
    }
    if (command == "EDITOR_PLAYER_TELEPORT") {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_PLAYER_TELEPORT: bad args";
        if (!m_owner.m_playerObject) return "EDITOR_PLAYER_TELEPORT: no player";
        m_owner.m_playerObject->GetTransform().SetPosition(Vector3(x, y, z));
        // 歩ける面の上へ飛ばした時だけ、そこを「直近の接地面」として扱う(階段へ登れる高さの
        // 基準がワープ前の高さのままだと、飛ばした先で動けなくなるため)。空中へ飛ばした時は
        // 変えない(高い床へ下から乗れない制限を検証するテストの前提を保つ)。
        if (m_owner.m_playerGroundCollisionComponent) {
            float surfaceY = 0.0f;
            const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
            if (m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, y, z), radius, surfaceY)
                && std::abs(surfaceY - y) <= 2.0f) {
                m_owner.m_playerGroundCollisionComponent->ResetVerticalVelocity();
                m_owner.m_playerGroundCollisionComponent->SetLastGroundedY(y);
            }
        }
        return "";
    }
    if (command == "EDITOR_CAMERA_YAW") {
        float deg = 0.0f; if (!(args >> deg)) return "EDITOR_CAMERA_YAW: bad args";
        if (m_owner.m_tpsCamera) m_owner.m_tpsCamera->SetYaw(deg * 3.14159265f / 180.0f);
        return "";
    }
    if (command == "EDITOR_CAMERA_PITCH") {
        float deg = 0.0f; if (!(args >> deg)) return "EDITOR_CAMERA_PITCH: bad args";
        if (m_owner.m_tpsCamera) m_owner.m_tpsCamera->SetPitch(deg * 3.14159265f / 180.0f);
        return "";
    }
    if (command == "EDITOR_SHOW_VIEW_HELP") {
        // ツールバー「?」と同じ切り替え(SceneView の操作早見表オーバーレイ)。
        std::string v; args >> v;
        m_showViewHelp = (v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_PAUSE") {
        std::string v; args >> v;
        SetEditorPaused(v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_SET_AUTO_PAUSE") {
        std::string v; args >> v;
        m_owner.m_editorAutoPauseOnEdit = (v != "off" && v != "0" && v != "false");
        return "";
    }
    if (command == "EDITOR_TRY_EDIT") {
        // UI の編集入口ガードを 1 回通す(自走検証用)。
        m_lastGuardEditAllowed = GuardEditDuringPlay();
        return "";
    }
    if (command == "ASSERT_CAMERA_ABOVE_FEET") {
        float maxBelow = 40.0f; args >> maxBelow;
        if (!m_owner.m_tpsCamera || !m_owner.m_playerObject) return "ASSERT_CAMERA_ABOVE_FEET: no camera/player";
        const float camY = m_owner.m_tpsCamera->GetPosition().y;
        const float feetY = m_owner.m_playerObject->GetTransform().GetPosition().y;
        return (camY >= feetY - maxBelow) ? ""
            : ("ASSERT_CAMERA_ABOVE_FEET: camY " + std::to_string(camY) + " feetY " + std::to_string(feetY));
    }
    if (command == "ASSERT_CAMERA_DIST_MIN") {
        // 注視点(Player 真上)から実カメラ位置までの距離。GetLookat() は横オフセット導入で
        // 常に最大距離になるため使えない(GetPivotPosition を使う)。
        float minDist = 40.0f; args >> minDist;
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_DIST_MIN: no camera";
        const Vector3 d = m_owner.m_tpsCamera->GetPosition() - m_owner.m_tpsCamera->GetPivotPosition();
        const float dist = d.Length();
        return (dist >= minDist - 0.5f) ? ""
            : ("ASSERT_CAMERA_DIST_MIN: dist " + std::to_string(dist));
    }
    if (command == "ASSERT_CAMERA_SHOULDER_RIGHT") {
        // 肩越しオフセットの向き検証: カメラが注視点より「カメラ右方向」へずれていること
        //  (= Player が画面左に寄る)。左手系の符号ミスを機械的に検出する。
        float minLateral = 5.0f; args >> minLateral;
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_SHOULDER_RIGHT: no camera";
        const Vector3 rel = m_owner.m_tpsCamera->GetPosition() - m_owner.m_tpsCamera->GetPivotPosition();
        const float lateral = rel.Dot(m_owner.m_tpsCamera->GetRight());
        return (lateral >= minLateral) ? ""
            : ("ASSERT_CAMERA_SHOULDER_RIGHT: lateral " + std::to_string(lateral)
                + " want >= " + std::to_string(minLateral));
    }
    if (command == "EDITOR_WALK_SURFACE_DUMP") {
        // [一時診断] x 固定・z を刻んで歩行面の高さを書き出す(階段の継ぎ目の段差調査用)。
        //  引数: x sampleY z0 z1 samples name
        float x = 0.0f, sampleY = 0.0f, z0 = 0.0f, z1 = 0.0f;
        int samples = 100;
        std::string name;
        if (!(args >> x >> sampleY >> z0 >> z1 >> samples >> name)) {
            return "EDITOR_WALK_SURFACE_DUMP: bad args";
        }
        samples = std::max(2, std::min(samples, 2000));
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        std::filesystem::create_directories(DebugOutput::Dir());
        std::ofstream file(DebugOutput::Dir() + "/" + name + ".txt");
        if (!file) {
            return "EDITOR_WALK_SURFACE_DUMP: cannot open file";
        }
        file << "z  surfaceY  delta  ideal  lift\n";
        bool havePrev = false;
        float prevY = 0.0f;
        for (int i = 0; i < samples; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(samples - 1);
            const float z = z0 + (z1 - z0) * t;
            float surfaceY = 0.0f;
            if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, sampleY, z), radius, surfaceY)) {
                file << z << "  (none)\n";
                havePrev = false;
                continue;
            }
            const float delta = havePrev ? (surfaceY - prevY) : 0.0f;
            // 理想の 45 度斜面(z=720 で y=0 の直線)からのズレ = 底上げ量。
            const float ideal = z - 720.0f;
            char buf[160];
            std::snprintf(buf, sizeof(buf), "%8.2f  %9.3f  %+7.3f  %8.2f  %+7.3f\n",
                z, surfaceY, delta, ideal, surfaceY - ideal);
            file << buf;
            prevY = surfaceY;
            havePrev = true;
        }
        return "";
    }
    if (command == "EDITOR_CAM_PROBE_LOG_BEGIN") {
        // [一時診断] 以降 Update ごとにカメラ遮蔽掃査の内訳を貯める。
        m_camProbeLogging = true;
        m_camProbeLogLines.clear();
        return "";
    }
    if (command == "EDITOR_CAM_PROBE_LOG_END") {
        // [一時診断] 貯めた記録を debug_output/<name>.txt へ書き出す。
        std::string name; args >> name;
        if (name.empty()) name = "camera_probe_log";
        m_camProbeLogging = false;
        std::filesystem::create_directories(DebugOutput::Dir());
        std::ofstream file(DebugOutput::Dir() + "/" + name + ".txt");
        if (!file) {
            return "EDITOR_CAM_PROBE_LOG_END: cannot open file";
        }
        file << "frame  playerY  pivotY  pivotLag  camY  arm  target  hit  seg  stairs(...)  rectHit  dt  build  mode  edit  pieces  playerPieces  preview\n";
        int skippedFrames = 0;
        int throughFrames = 0;
        for (const std::string& l : m_camProbeLogLines) {
            file << l << '\n';
            if (l.find("SKIPPED_INSIDE=0") == std::string::npos) {
                ++skippedFrames;
            }
            // 階段が掃査対象なのに1つも当たらず、かつ壁/床にも当たっていないフレーム
            if (l.find("hit=0") != std::string::npos && l.find("considered=0") == std::string::npos) {
                ++throughFrames;
            }
        }
        file << "----\nsamples=" << m_camProbeLogLines.size()
             << "  framesWithStairsSkippedInside=" << skippedFrames
             << "  framesWithNoHitDespiteStairs=" << throughFrames << '\n';
        m_camProbeLogLines.clear();
        return "";
    }
    if (command == "EDITOR_CAM_DIST_WATCH_BEGIN") {
        // 以降 Update ごとにカメラ距離の「方向反転回数」を数える(グワングワン検出用)。
        m_camDistWatching = true;
        m_camDistWatchReversals = 0;
        m_camDistWatchSamples = 0;
        m_camDistWatchLast = m_owner.m_tpsCamera ? m_owner.m_tpsCamera->GetDistance() : 0.0f;
        m_camDistWatchLastDir = 0;
        return "";
    }
    if (command == "ASSERT_CAM_DIST_REVERSALS_MAX") {
        int maxRev = 4; args >> maxRev;
        m_camDistWatching = false;
        return (m_camDistWatchReversals <= maxRev) ? ""
            : ("ASSERT_CAM_DIST_REVERSALS_MAX: reversals " + std::to_string(m_camDistWatchReversals)
                + " over " + std::to_string(m_camDistWatchSamples) + " frames");
    }
    if (command == "ASSERT_CAN_EDIT") {
        int want = 1; args >> want;
        const bool now = CanEditNow();
        return (now == (want != 0)) ? ""
            : ("ASSERT_CAN_EDIT: CanEditNow=" + std::to_string(now ? 1 : 0));
    }
    if (command == "ASSERT_GUARD_EDIT") {
        int want = 1; args >> want;
        return (m_lastGuardEditAllowed == (want != 0)) ? ""
            : ("ASSERT_GUARD_EDIT: last=" + std::to_string(m_lastGuardEditAllowed ? 1 : 0));
    }
    if (command == "ASSERT_PAUSE_MODAL") {
        int want = 1; args >> want;
        return (m_pauseToEditModalOpen == (want != 0)) ? ""
            : ("ASSERT_PAUSE_MODAL: open=" + std::to_string(m_pauseToEditModalOpen ? 1 : 0));
    }
    if (command == "EDITOR_STEP") {
        int n = 1; args >> n;
        RequestStep(n);
        return "";
    }
    if (command == "EDITOR_MAXIMIZE") {
        std::string v; args >> v;
        MaxPanel p = MaxPanel::None;
        if (v == "SceneView") p = MaxPanel::SceneView;
        else if (v == "GameView") p = MaxPanel::GameView;
        m_maxPanel = p;
        return "";
    }
    if (command == "EDITOR_REVERT_RUNTIME") {
        RevertRuntimeEdit();
        return "";
    }
    if (command == "ASSERT_MIN_FPS") {
        float want = 30.0f; args >> want;
        // Debug は最適化無しで実測 3 割ほど落ちる(30 ピースで 29 FPS)。
        // 性能の回帰を見たいのは Develop / Release なので、Debug だけ基準を緩める。
        // (このアサートは長らく dispatch から漏れて一度も実行されていなかったため、
        //  しきい値 40 は Debug で検証されたことが無かった。)
#if !defined(NDEBUG)
        want *= 0.6f;
#endif
        const float fps = ImGui::GetIO().Framerate;
        if (fps + 0.5f < want) {
            return "ASSERT_MIN_FPS: got " + std::to_string(fps) + " want " + std::to_string(want);
        }
        return "";
    }
    if (command == "EDITOR_CAM_TARGET") {
        // オービットカメラの注視点を移動する(EDITOR_PALETTE_ADD の配置位置に使う)。
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_CAM_TARGET: bad args";
        m_camera.target = Vector3(x, y, z);
        float dist = 0.0f;
        if (args >> dist && dist > 1.0f) {
            m_camera.distance = dist;   // 任意: 4 番目の引数でオービット距離も指定(スクショ検証用)
        }
        return "";
    }
    if (command == "EDITOR_FOCUS_SELECTED") {
        // F キー相当: 選択中の Object / Player へオービットカメラを滑らかに寄せる。
        if (!m_selected && !m_playerSelected && !IsObjectSelected()) return "EDITOR_FOCUS_SELECTED: nothing selected";
        FocusOrbitCameraOnSelection();
        return "";
    }
    if (command == "ASSERT_ORBIT_TARGET_NEAR") {
        float x = 0.0f, y = 0.0f, z = 0.0f, tol = 20.0f;
        if (!(args >> x >> y >> z)) return "ASSERT_ORBIT_TARGET_NEAR: bad args";
        args >> tol;
        const float d = (m_camera.target - Vector3(x, y, z)).Length();
        return (d <= tol) ? "" : ("ASSERT_ORBIT_TARGET_NEAR: dist " + std::to_string(d)
            + " target (" + std::to_string(m_camera.target.x) + ","
            + std::to_string(m_camera.target.y) + "," + std::to_string(m_camera.target.z) + ")");
    }
    if (command == "ASSERT_ORBIT_DIST_MAX") {
        float maxDist = 0.0f;
        if (!(args >> maxDist)) return "ASSERT_ORBIT_DIST_MAX: bad args";
        return (m_camera.distance <= maxDist + 0.5f) ? ""
            : ("ASSERT_ORBIT_DIST_MAX: distance " + std::to_string(m_camera.distance));
    }
    if (command == "EDITOR_RENAME") {
        // <piece> <name...> : Hierarchy のダブルクリック リネームと同じ(カスタム名を付ける)。
        std::string tok; args >> tok;
        std::string name; std::getline(args, name);
        while (!name.empty() && (name.front() == ' ' || name.front() == '"')) name.erase(name.begin());
        while (!name.empty() && (name.back() == ' ' || name.back() == '"' || name.back() == '\r')) name.pop_back();
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_RENAME: no piece for '" + tok + "'";
        const int id = PieceId(c);
        if (id == 0) return "EDITOR_RENAME: piece has no id (editable?)";
        if (name.empty()) { m_pieceNames.erase(id); }
        else { m_pieceNames[id] = name; }
        m_hierarchyDirty = true;
        return "";
    }
    if (command == "ASSERT_PIECE_NAME") {
        std::string tok; args >> tok;
        std::string want; std::getline(args, want);
        while (!want.empty() && (want.front() == ' ' || want.front() == '"')) want.erase(want.begin());
        while (!want.empty() && (want.back() == ' ' || want.back() == '"' || want.back() == '\r')) want.pop_back();
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_NAME: no piece for '" + tok + "'";
        const std::string got = PieceDisplayName(PieceId(c));
        return (got == want) ? "" : ("ASSERT_PIECE_NAME: got '" + got + "' want '" + want + "'");
    }
    if (command == "EDITOR_MARK") {
        // <piece> : 印選択(Ctrl+クリック相当)をトグルする。
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_MARK: no piece for '" + tok + "'";
        ToggleMark(PieceId(c));
        return "";
    }
    if (command == "EDITOR_GROUP_MARKED") {
        GroupMarkedPieces();
        return m_groups.empty() ? "EDITOR_GROUP_MARKED: no group created" : "";
    }
    if (command == "EDITOR_SELECT_GROUP") {
        // <index> : m_groups の N 番目(0 始まり、-1 = 末尾)を選択する。
        int gi = 0; if (!(args >> gi)) return "EDITOR_SELECT_GROUP: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "EDITOR_SELECT_GROUP: out of range";
        m_selected = nullptr;
        m_playerSelected = false;
        m_stageManagerSelected = false;
        m_selectedGroupId = m_groups[gi].id;
        return "";
    }
    if (command == "EDITOR_GROUP_MOVE") {
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_GROUP_MOVE: bad args";
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) return "EDITOR_GROUP_MOVE: no group selected";
        PushUndo();
        MoveGroupBy(*g, Vector3(x, y, z));
        return "";
    }
    if (command == "EDITOR_GROUP_ROTATE") {
        int q = 1; if (!(args >> q)) return "EDITOR_GROUP_ROTATE: bad args";
        SceneGroup* g = FindGroup(m_selectedGroupId);
        if (!g) return "EDITOR_GROUP_ROTATE: no group selected";
        PushUndo();
        RotateGroupQuarters(*g, q);
        return "";
    }
    if (command == "EDITOR_UNGROUP") {
        int gi = 0; if (!(args >> gi)) return "EDITOR_UNGROUP: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "EDITOR_UNGROUP: out of range";
        UngroupGroup(m_groups[gi].id);
        return "";
    }
    if (command == "ASSERT_GROUP_COUNT") {
        int want = 0; if (!(args >> want)) return "ASSERT_GROUP_COUNT: bad args";
        return (static_cast<int>(m_groups.size()) == want) ? ""
            : ("ASSERT_GROUP_COUNT: got " + std::to_string(m_groups.size()) + " want " + std::to_string(want));
    }
    if (command == "ASSERT_GROUP_CHILDREN") {
        int gi = 0, want = 0;
        if (!(args >> gi >> want)) return "ASSERT_GROUP_CHILDREN: bad args";
        if (gi < 0) gi += static_cast<int>(m_groups.size());
        if (gi < 0 || gi >= static_cast<int>(m_groups.size())) return "ASSERT_GROUP_CHILDREN: out of range";
        const int got = static_cast<int>(m_groups[gi].childIds.size());
        return (got == want) ? "" : ("ASSERT_GROUP_CHILDREN: got " + std::to_string(got) + " want " + std::to_string(want));
    }
    if (command == "EDITOR_HIERARCHY_CLEAR") {
        // メモリ上のグループ / カスタム名 / 印をすべて消す(サイドカーやピースは触らない)。
        // 自走テストを、ディスクに残ったサイドカーの影響なく回すために使う。
        m_groups.clear();
        m_pieceNames.clear();
        m_markedIds.clear();
        m_selectedGroupId = 0;
        m_groupNameCounter = 0;
        return "";
    }
    if (command == "EDITOR_HIERARCHY_ROUNDTRIP") {
        // 一時ファイルへ書く → メモリのグループ/名前を消す → 読み直す(シリアライズ往復検証)。
        // 本物の StageHierarchy.txt は汚さない。
        const std::string tmp = DebugOutput::Path("hierarchy_roundtrip.txt");
        std::vector<int> rowToId;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && !r.placement.isEditable) rowToId.push_back(PieceId(r.component));
        }
        WriteStageHierarchyFile(rowToId, tmp);
        m_groups.clear();
        m_pieceNames.clear();
        m_selectedGroupId = 0;
        LoadStageHierarchyFile(tmp);
        return "";
    }
    if (command == "EDITOR_SAMPLE_PIECE") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "EDITOR_SAMPLE_PIECE: no piece for '" + tok + "'";
        m_scriptCamSample = c->GetPlacement().position;   // 位置サンプル置き場を流用
        m_hasCamSample = true;
        return "";
    }
    if (command == "ASSERT_PIECE_DELTA") {
        std::string tok; args >> tok;
        float dx = 0.0f, dy = 0.0f, dz = 0.0f, tol = 1.0f;
        if (!(args >> dx >> dy >> dz)) return "ASSERT_PIECE_DELTA: bad args";
        args >> tol;
        if (!m_hasCamSample) return "ASSERT_PIECE_DELTA: no sample (EDITOR_SAMPLE_PIECE first)";
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_DELTA: no piece for '" + tok + "'";
        const Vector3 got = c->GetPlacement().position - m_scriptCamSample;
        const Vector3 want(dx, dy, dz);
        if ((got - want).Length() > std::max(0.01f, tol)) {
            return "ASSERT_PIECE_DELTA: got (" + std::to_string(got.x) + ","
                + std::to_string(got.y) + "," + std::to_string(got.z) + ")";
        }
        return "";
    }
    if (command == "EDITOR_PALETTE_SPAM") {
        // Palette ボタンを N 回連打したのと同じ(渦巻き敷き詰めを含めて実経路を通る)。
        std::string t; int n = 1; args >> t >> n;
        n = std::max(1, std::min(n, 300));
        for (int i = 0; i < n; ++i) {
            if (t == "PlainWall") PaletteAdd(BuildingType::Wall, false);
            else if (t == "PlainFloor") PaletteAdd(BuildingType::Floor, false);
            else if (t == "PlainStairs") PaletteAdd(BuildingType::Stairs, false);
            else if (t == "EditableWall") PaletteAdd(BuildingType::Wall, true);
            else if (t == "EditableFloor") PaletteAdd(BuildingType::Floor, true);
            else return "EDITOR_PALETTE_SPAM: unknown type " + t;
        }
        return "";
    }
    if (command == "EDITOR_STACK_EDITABLE_WALLS") {
        // 足場セル(3,3)に、根元判定を満たす編集壁の縦積みを N 段作る(性能検証用)。
        int n = 1; args >> n;
        n = std::max(1, std::min(n, 200));
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        for (int level = 0; level < n; ++level) {
            BuildingPiecePlacement p;
            p.type = BuildingType::Wall;
            p.isEditable = true;
            p.isFixedGeometry = true;
            p.yawQuarterTurns = 0;
            p.gridSize = g;
            p.size = Vector3(g, std::max(1.0f, m_owner.m_buildLevelHeight), m_owner.m_wallThickness);
            p.wallThickness = m_owner.m_wallThickness;
            p.gridCoord = BuildingGridCoord{ 3, level, 3 };
            p.position = m_owner.GridCoordToWallWorldPosition(p.gridCoord, 0);
            if (!m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
                return "EDITOR_STACK_EDITABLE_WALLS: level " + std::to_string(level) + " not rooted";
            }
            BuildingPieceComponent* c = m_owner.CreateStagePiece(p, true);
            if (!c) return "EDITOR_STACK_EDITABLE_WALLS: create failed";
            m_pieceIds[c] = m_nextPieceId++;
        }
        return "";
    }
    if (command == "ASSERT_PIECE_ROOTED") {
        std::string tok; args >> tok;
        int want = 1; args >> want;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_ROOTED: no piece " + tok;
        const std::vector<bool> flags = m_owner.m_buildingManager.ComputeRootedFlags();
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (pieces[i].component == c) {
                const bool rooted = (i < flags.size()) && flags[i];
                if (rooted == (want != 0)) return "";
                return "ASSERT_PIECE_ROOTED: got " + std::to_string(rooted ? 1 : 0);
            }
        }
        return "ASSERT_PIECE_ROOTED: piece not in manager";
    }
    if (command == "ASSERT_NO_SLOT_OVERLAP") {
        // 全ピースの中で、同じ type かつ位置がほぼ一致するペアが無いことを確認する。
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        const float tol = g * 0.25f;
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size(); ++i) {
            if (!pieces[i].component) continue;
            for (std::size_t j = i + 1; j < pieces.size(); ++j) {
                if (!pieces[j].component) continue;
                if (pieces[i].placement.type != pieces[j].placement.type) continue;
                // 壁は「直交する向き同士は別スロット」というのが配置側(SlotAlreadyOccupied)の
                // 規則。アサートにこの規則が無かったため、同じ位置の直交壁を重複と誤検出していた。
                // (このアサートは dispatch から漏れていて一度も実行されていなかったので
                //  この食い違いが表面化していなかった。)
                if (pieces[i].placement.type == BuildingType::Wall) {
                    const bool axisI = (std::abs(pieces[i].placement.yawQuarterTurns) % 2) != 0;
                    const bool axisJ = (std::abs(pieces[j].placement.yawQuarterTurns) % 2) != 0;
                    if (axisI != axisJ) continue;
                }
                const Vector3 d = pieces[i].placement.position - pieces[j].placement.position;
                if (std::abs(d.x) < tol && std::abs(d.y) < tol && std::abs(d.z) < tol) {
                    return "ASSERT_NO_SLOT_OVERLAP: overlap at ("
                        + std::to_string(pieces[i].placement.position.x) + ","
                        + std::to_string(pieces[i].placement.position.y) + ","
                        + std::to_string(pieces[i].placement.position.z) + ")";
                }
            }
        }
        return "";
    }
    if (command == "EDITOR_SELECT") {
        std::string tok; args >> tok;
        m_hierarchyScrollToSelection = true;   // Hierarchy を選択行までスクロール
        if (tok == "player") {
            if (!m_owner.m_playerObject) return "EDITOR_SELECT: no player";
            m_selected = nullptr;
            m_playerSelected = true;
            m_stageManagerSelected = false;
            return "";
        }
        if (tok == "stagemanager") {
            m_selected = nullptr;
            m_playerSelected = false;
            m_stageManagerSelected = true;
            return "";
        }
        if (tok == "building") {
            SelectBuildingInspector();
            return "";
        }
        m_playerSelected = false;
        m_stageManagerSelected = false;
        m_selected = ScriptResolvePiece(tok);
        if (tok != "none" && !m_selected) {
            return "EDITOR_SELECT: no piece for '" + tok + "'";
        }
        return "";
    }
    if (command == "EDITOR_MOVE" || command == "EDITOR_MOVE_TO") {
        if (!m_selected) return command + ": no selection";
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return command + ": bad args";
        BuildingPiecePlacement p = m_selected->GetPlacement();
        if (command == "EDITOR_MOVE") {
            p.position += Vector3(x, y, z);
        }
        else {
            p.position = Vector3(x, y, z);
        }
        ApplyPlacement(m_selected, p, "Script Move", true, m_floorSnapEnabled);
        return "";
    }
    if (command == "EDITOR_ROTATE") {
        if (!m_selected) return "EDITOR_ROTATE: no selection";
        int q = 1; args >> q;
        RotateSelected(q);
        return "";
    }
    if (command == "EDITOR_SCALE") {
        if (!m_selected) return "EDITOR_SCALE: no selection";
        float sx = 0.0f, sy = 0.0f, sz = 0.0f;
        if (!(args >> sx >> sy >> sz)) return "EDITOR_SCALE: bad args";
        PushUndo();
        BuildingPiecePlacement p = m_selected->GetPlacement();
        p.size = Vector3(std::max(4.0f, sx), std::max(4.0f, sy), std::max(4.0f, sz));
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Script Scale", "");
        return "";
    }
    if (command == "EDITOR_ADD") {
        std::string t; args >> t;
        if (t == "Wall") PaletteAdd(BuildingType::Wall);
        else if (t == "Floor") PaletteAdd(BuildingType::Floor);
        else if (t == "Stairs") PaletteAdd(BuildingType::Stairs);
        else return "EDITOR_ADD: unknown type " + t;
        return "";
    }
    if (command == "EDITOR_PALETTE_ADD") {
        std::string t; args >> t;
        if (t == "PlayerSpawn") PaletteAddMarker(MarkerKind::PlayerSpawn);
        else if (t == "Goal") PaletteAddMarker(MarkerKind::Goal);
        else if (t == "RespawnZone") PaletteAddMarker(MarkerKind::RespawnZone);
        else if (t == "EditableWall") PaletteAdd(BuildingType::Wall, true);
        else if (t == "EditableFloor") PaletteAdd(BuildingType::Floor, true);
        else return "EDITOR_PALETTE_ADD: unknown marker " + t;
        return "";
    }
    if (command == "EDITOR_SET_RESPAWN") {
        if (!m_selected) return "EDITOR_SET_RESPAWN: no selection";
        BuildingPiecePlacement p = m_selected->GetPlacement();
        if (!p.isRespawnZone) return "EDITOR_SET_RESPAWN: selection is not a RespawnZone";
        float x = 0.0f, y = 0.0f, z = 0.0f;
        if (!(args >> x >> y >> z)) return "EDITOR_SET_RESPAWN: bad args";
        PushUndo();
        p.respawnPoint = Vector3(x, y, z);
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Script Set Respawn", "");
        return "";
    }
    if (command == "EDITOR_DROP_RESPAWN") {
        return DropSelectedRespawnPointToFloor()
            ? "" : "EDITOR_DROP_RESPAWN: no floor below (or selection is not a RespawnZone)";
    }
    if (command == "EDITOR_PICK_RAY") {
        // SceneView のクリックと同じ選択。EDITOR_PICK_RAY 始点x y z 向きx y z
        Vector3 o, d;
        if (!(args >> o.x >> o.y >> o.z >> d.x >> d.y >> d.z) || d.Length() < 0.0001f) {
            return "EDITOR_PICK_RAY: bad args";
        }
        d.Normalize();
        PickPieceAlongRay(o, d, 100000.0f);
        return "";
    }
    if (command == "EDITOR_ASSERT_GOAL_FLAG_AT") {
        // ゴールの旗の足元(と到達判定の位置)が x y z(±tol)にあるか。
        // "marker" を渡すと Goal の足場の上面と比べる。
        float x = 0.0f, y = 0.0f, z = 0.0f, tol = 1.0f;
        std::string first;
        args >> first;
        if (first == "marker") {
            const BuildingPieceComponent* goal = FindGoalMarkerPiece();
            if (!goal) return "EDITOR_ASSERT_GOAL_FLAG_AT: no goal marker";
            const BuildingPiecePlacement& gp = goal->GetPlacement();
            x = gp.position.x;
            y = gp.position.y + gp.size.y * 0.5f;
            z = gp.position.z;
        }
        else {
            std::istringstream xs(first);
            if (!(xs >> x) || !(args >> y >> z)) return "EDITOR_ASSERT_GOAL_FLAG_AT: bad args";
        }
        args >> tol;
        if (!m_owner.m_goalMarkerObject) return "EDITOR_ASSERT_GOAL_FLAG_AT: no flag";
        const Vector3 f = m_owner.m_goalMarkerObject->GetTransform().GetPosition();
        constexpr float kFlagBaseHeight = 6.0f;   // GameScene.cpp の kStageMarkerHeight と同じ(旗の台座の厚み)
        const Vector3 foot(f.x, f.y - kFlagBaseHeight * 0.5f, f.z);
        const Vector3 g = m_owner.m_goalPosition;
        const auto near3 = [&](const Vector3& v) {
            return std::abs(v.x - x) <= tol && std::abs(v.y - y) <= tol && std::abs(v.z - z) <= tol;
        };
        if (!near3(foot) || !near3(g)) {
            char buf[160];
            std::snprintf(buf, sizeof(buf), "EDITOR_ASSERT_GOAL_FLAG_AT: flag %.1f %.1f %.1f goal %.1f %.1f %.1f",
                foot.x, foot.y, foot.z, g.x, g.y, g.z);
            return buf;
        }
        return "";
    }
    if (command == "EDITOR_ASSERT_SELECTED_TYPE") {
        // 選択中のピースの種類(wall/floor/stairs/zone/none)を確かめる。
        std::string want; args >> want;
        std::string got = "none";
        if (m_selected) {
            const BuildingPiecePlacement& p = m_selected->GetPlacement();
            got = p.isRespawnZone ? "zone"
                : (p.type == BuildingType::Wall) ? "wall" : (p.type == BuildingType::Floor) ? "floor" : "stairs";
        }
        if (got != want) return "EDITOR_ASSERT_SELECTED_TYPE: expected " + want + " actual " + got;
        return "";
    }
    if (command == "EDITOR_DELETE") {
        std::string tok;
        if (args >> tok) {
            m_selected = ScriptResolvePiece(tok);
        }
        if (!m_selected) return "EDITOR_DELETE: no selection";
        DeleteSelected();
        return "";
    }
    if (command == "EDITOR_DUPLICATE") {
        if (!m_selected) return "EDITOR_DUPLICATE: no selection";
        DuplicateSelected();
        return "";
    }
    if (command == "EDITOR_UNDO") { Undo(); return ""; }
    if (command == "EDITOR_REDO") { Redo(); return ""; }
    if (command == "EDITOR_RESET") { ResetToBaseline(); return ""; }
    if (command == "EDITOR_DEBUG_CUT_WALL") {
        // 検証用: 編集壁が無ければ 1 枚生成し、中央セルに穴を開ける。
        auto firstEditable = [&]() -> BuildingPieceComponent* {
            for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
                if (r.placement.isEditable && r.component) return r.component;
            }
            return nullptr;
        };
        if (!firstEditable()) {
            BuildingPiecePlacement p;
            p.type = BuildingType::Wall;
            p.isEditable = true;
            p.isFixedGeometry = true;
            p.size = Vector3(90.0f, 90.0f, 1.0f);
            p.gridSize = 90.0f;
            p.wallThickness = 1.0f;
            p.yawQuarterTurns = 0;
            p.gridCoord = BuildingGridCoord{ 3, 0, 3 };
            p.position = Vector3(315.0f, 45.0f, 270.0f);
            m_owner.SpawnEditablePiece(p);
        }
        BuildingPieceComponent* target = firstEditable();
        if (!target) return "EDITOR_DEBUG_CUT_WALL: spawn failed";
        BuildingPiecePlacement p = target->GetPlacement();
        p.wallCells[4] = false;
        p.floorCells[0] = false;
        m_owner.m_buildingManager.UpdatePiecePlacement(target, p);
        return "";
    }
    if (command == "EDITOR_FLOOR_SNAP") {
        if (!m_selected) return "EDITOR_FLOOR_SNAP: no selection";
        const bool prev = m_floorSnapEnabled;
        m_floorSnapEnabled = true;
        BuildingPiecePlacement p = m_selected->GetPlacement();
        ApplyPlacement(m_selected, p, "Script Floor Snap", false, true);
        m_floorSnapEnabled = prev;
        return "";
    }
    if (command == "EDITOR_SNAP_SET") {
        std::string key; args >> key;
        std::string val; args >> val;
        auto onoff = [&](const std::string& s) { return s == "on" || s == "1" || s == "true"; };
        if (key == "move") { m_moveSnap = static_cast<float>(std::atof(val.c_str())); m_moveSnapEnabled = true; }
        else if (key == "floor") m_floorSnapEnabled = onoff(val);
        else if (key == "edge") {
            if (val == "on" || val == "off" || val == "1" || val == "0" || val == "true" || val == "false") m_edgeSnapEnabled = onoff(val);
            else m_edgeSnapDist = static_cast<float>(std::atof(val.c_str()));
        }
        else if (key == "grid") m_gridSnapEnabled = onoff(val);
        else if (key == "line") m_softGridSnap = onoff(val);
        else return "EDITOR_SNAP_SET: unknown key " + key;
        return "";
    }
    if (command == "EDITOR_TOGGLE") {
        std::string name; args >> name;
        std::string val; args >> val;
        const bool on = (val == "on" || val == "1" || val == "true");
        if (name == "Cam" || name == "CamGizmo" || name == "Camera") m_showCameraGizmo = on;
        else if (name == "Grid") m_showSceneGrid = on;
        else if (name == "Full") m_showFullGrid = on;
        else return "EDITOR_TOGGLE: unknown " + name;
        return "";
    }
    if (command == "EDITOR_APPLY_SETTINGS") {
        // EDITOR_APPLY_SETTINGS 1|0 … Apply To Stage で設定値も保存するか(自走検証では既定 0)。
        int on = 0; args >> on;
        m_applyIncludeSettings = (on != 0);
        return "";
    }
    if (command == "EDITOR_REQUEST_LEAVE") {
        // EDITOR_REQUEST_LEAVE title|quit … Title ボタン / ウィンドウの × と同じ。未保存があれば確認の窓を出す。
        std::string what; args >> what;
        RequestLeave(what == "quit" ? LeaveAction::Quit : LeaveAction::Title);
        return "";
    }
    if (command == "ASSERT_EDITOR_UNSAVED") {
        // ASSERT_EDITOR_UNSAVED ステージ配置(0|1) 設定値(0|1) … 未保存の表示と確認の判定。
        int wantStage = 0, wantSettings = 0;
        if (!(args >> wantStage >> wantSettings)) return "ASSERT_EDITOR_UNSAVED: bad args";
        const bool stage = HasUnsavedStageEdits();
        const bool settings = m_owner.HasUnsavedDebugSettings();
        if (stage != (wantStage != 0) || settings != (wantSettings != 0)) {
            return "ASSERT_EDITOR_UNSAVED: want " + std::to_string(wantStage) + " " + std::to_string(wantSettings)
                + " got " + std::to_string(stage ? 1 : 0) + " " + std::to_string(settings ? 1 : 0);
        }
        return "";
    }
    if (command == "EDITOR_APPLY_OPEN") {
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
        BuildApplyRows();
        m_applyRowsBuilt = true;
        return "";
    }
    if (command == "EDITOR_APPLY_CHECK") {
        std::string a; args >> a;
        if (a == "all") { for (auto& r : m_applyRows) r.checked = true; }
        else if (a == "none") { for (auto& r : m_applyRows) r.checked = false; }
        else {
            const int idx = std::atoi(a.c_str());
            std::string b; args >> b;
            const bool v = (b == "true" || b == "1");
            if (idx >= 0 && idx < static_cast<int>(m_applyRows.size())) m_applyRows[idx].checked = v;
        }
        return "";
    }
    if (command == "EDITOR_APPLY_CONFIRM") {
        if (!m_applyRowsBuilt) { BuildApplyRows(); }
        ConfirmApply();
        m_applyModalOpen = false;
        m_applyRowsBuilt = false;
        return "";
    }
    if (command == "EDITOR_APPLY_CANCEL") {
        m_applyModalOpen = false;
        m_applyRowsBuilt = false;
        AddLog("[StageEditer] Apply canceled (script).");
        return "";
    }
    if (command == "EDITOR_STAGE_CHECK") { ExecuteStageCheck(); return ""; }
    if (command == "EDITOR_STAGE_CHECK_FIX") {
        std::string a; args >> a;
        int idx = -1;
        if (!a.empty() && (std::isdigit(static_cast<unsigned char>(a[0])) || a[0] == '-')) {
            idx = std::atoi(a.c_str());
        }
        else {
            for (std::size_t i = 0; i < m_lastIssues.size(); ++i) {
                if (m_lastIssues[i].code == a) { idx = static_cast<int>(i); break; }
            }
        }
        if (idx < 0) return "EDITOR_STAGE_CHECK_FIX: no issue " + a;
        ApplyStageCheckFix(idx);
        return "";
    }
    if (command == "EDITOR_STAGE_CHECK_CLICK") {
        int idx = 0; args >> idx;
        SelectAndFocusIssue(idx);
        return "";
    }
    if (command == "EDITOR_DUMP") {
        std::string name; args >> name;
        if (name.empty()) name = "editor_dump";
        std::ofstream f(DebugOutput::Dir() + "/" + name + ".txt");
        std::vector<BuildingPieceComponent*> list;
        ScriptBuildPieceList(list);
        f << "pieceCount " << list.size() << "\n";
        f << "selected " << (m_selected ? PieceId(m_selected) : -1) << "\n";
        f << "selectedPtr " << static_cast<const void*>(m_selected) << "\n";
        f << "lastPtr " << (list.empty() ? nullptr : static_cast<const void*>(list.back())) << "\n";
        f << "undoDepth " << UndoDepth() << " redoDepth " << RedoDepth() << "\n";
        for (std::size_t i = 0; i < list.size(); ++i) {
            const auto it = m_pieceIds.find(list[i]);
            const int id = (it != m_pieceIds.end()) ? it->second : -1;
            const BuildingPiecePlacement p = list[i]->GetPlacement();
            f << "  [" << i << "] id=" << id << " type=" << TypeName(p.type)
              << " pos=" << p.position.x << "," << p.position.y << "," << p.position.z
              << " ptr=" << static_cast<const void*>(list[i]) << "\n";
        }
        return "";
    }
    if (command == "EDITOR_SCREENSHOT") {
#if GAME_ENABLE_DEBUG_UI
        std::string name; args >> name;
        if (name.empty()) name = "editor_shot";
        m_owner.RequestEditorScreenshot(name);
#endif
        return "";
    }

    // -------- 検証系 --------
    if (command == "ASSERT_EDITOR_PHASE") {
        std::string want; args >> want;
        return (want == "Editing") ? "" : ("ASSERT_EDITOR_PHASE: expected Editing got " + want);
    }
    if (command == "ASSERT_EDITOR_SELECTED") {
        std::string tok; args >> tok;
        if (tok == "player") {
            return m_playerSelected ? "" : "ASSERT_EDITOR_SELECTED: player not selected";
        }
        if (tok == "building") {
            // 建築を選んでいて、Inspector に建築の調整を出したか(2026-12-03)。
            if (!m_buildingSelected) return "ASSERT_EDITOR_SELECTED: building not selected";
            return m_buildingInspectorShown ? "" : "ASSERT_EDITOR_SELECTED: building inspector not shown";
        }
        if (tok == "notbuilding") {
            return m_buildingSelected ? "ASSERT_EDITOR_SELECTED: building still selected" : "";
        }
        if (tok == "none") {
            return (m_selected || m_playerSelected) ? "ASSERT_EDITOR_SELECTED: expected none" : "";
        }
        BuildingPieceComponent* want = ScriptResolvePiece(tok);
        return (want && want == m_selected) ? "" : "ASSERT_EDITOR_SELECTED: mismatch";
    }
    if (command == "ASSERT_PIECE_TRANSFORM") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_TRANSFORM: no piece " + tok;
        const BuildingPiecePlacement p = c->GetPlacement();
        std::string field;
        while (args >> field) {
            if (field == "pos") {
                ExpectComp ex, ey, ez;
                ReadExpect(args, ex); ReadExpect(args, ey); ReadExpect(args, ez);
                if (ex.has && !ex.wild && std::abs(p.position.x - ex.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.x " + std::to_string(p.position.x);
                if (ey.has && !ey.wild && std::abs(p.position.y - ey.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.y " + std::to_string(p.position.y);
                if (ez.has && !ez.wild && std::abs(p.position.z - ez.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos.z " + std::to_string(p.position.z);
            }
            else if (field == "pos_x") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.x - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_x " + std::to_string(p.position.x); }
            else if (field == "pos_y") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.y - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y); }
            else if (field == "pos_z") { ExpectComp e; ReadExpect(args, e); if (e.has && !e.wild && std::abs(p.position.z - e.value) > kTol) return "ASSERT_PIECE_TRANSFORM: pos_z " + std::to_string(p.position.z); }
            else if (field == "pos_y<") { float v = 0.0f; args >> v; if (!(p.position.y < v)) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y) + " not < " + std::to_string(v); }
            else if (field == "pos_y>") { float v = 0.0f; args >> v; if (!(p.position.y > v)) return "ASSERT_PIECE_TRANSFORM: pos_y " + std::to_string(p.position.y) + " not > " + std::to_string(v); }
            else if (field == "yaw") { int y = 0; args >> y; if (((p.yawQuarterTurns % 4) + 4) % 4 != ((y % 4) + 4) % 4) return "ASSERT_PIECE_TRANSFORM: yaw " + std::to_string(p.yawQuarterTurns); }
            else if (field == "size") {
                ExpectComp ex, ey, ez;
                ReadExpect(args, ex); ReadExpect(args, ey); ReadExpect(args, ez);
                if (ex.has && !ex.wild && std::abs(p.size.x - ex.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.x " + std::to_string(p.size.x);
                if (ey.has && !ey.wild && std::abs(p.size.y - ey.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.y " + std::to_string(p.size.y);
                if (ez.has && !ez.wild && std::abs(p.size.z - ez.value) > kTol) return "ASSERT_PIECE_TRANSFORM: size.z " + std::to_string(p.size.z);
            }
        }
        return "";
    }
    if (command == "ASSERT_UNDO_DEPTH") {
        int n = -1; args >> n;
        return (n == UndoDepth()) ? "" : ("ASSERT_UNDO_DEPTH: expected " + std::to_string(n) + " got " + std::to_string(UndoDepth()));
    }
    if (command == "ASSERT_REDO_DEPTH") {
        int n = -1; args >> n;
        return (n == RedoDepth()) ? "" : ("ASSERT_REDO_DEPTH: expected " + std::to_string(n) + " got " + std::to_string(RedoDepth()));
    }
    if (command == "ASSERT_DIRTY_COUNT") {
        std::string a; args >> a;
        BuildApplyRows();
        const int n = static_cast<int>(m_applyRows.size());
        if (a == "*") return (n > 0) ? "" : "ASSERT_DIRTY_COUNT: expected >0 got 0";
        return (std::atoi(a.c_str()) == n) ? "" : ("ASSERT_DIRTY_COUNT: got " + std::to_string(n));
    }
    if (command == "ASSERT_EDITOR_LEAVE") {
        // ASSERT_EDITOR_LEAVE none|title|stageselect … 未保存の確かめの窓が、どこへ移ろうとして出ているか(2026-12-01)
        std::string want;
        args >> want;
        const char* actual = (m_pendingLeave == LeaveAction::Title) ? "title"
            : (m_pendingLeave == LeaveAction::StageSelect) ? "stageselect"
            : (m_pendingLeave == LeaveAction::Stage) ? "stage"
            : (m_pendingLeave == LeaveAction::Quit) ? "quit" : "none";
        return (want == actual) ? "" : ("ASSERT_EDITOR_LEAVE: got " + std::string(actual));
    }
    if (command == "EDITOR_LEAVE_CANCEL") {
        // 未保存の確かめの窓の「やめる」と同じ(移らない)。
        // 窓は次のフレームに DrawLeaveConfirmModal が閉じる(行き先が無くなったら閉じる)。
        m_pendingLeave = LeaveAction::None;
        m_leaveConfirmOpen = false;
        return "";
    }
    if (command == "ASSERT_APPLY_SETTING_LINE" || command == "ASSERT_NO_APPLY_SETTING_LINE"
        || command == "ASSERT_APPLY_OBJECT_LINE" || command == "ASSERT_NO_APPLY_OBJECT_LINE") {
        // ASSERT_APPLY_SETTING_LINE <文> … Apply の窓の「変えた設定値」の行に、その文を含む行があること(2026-11-16)。
        // ASSERT_APPLY_OBJECT_LINE <文>  … 同じく「ステージオブジェクト」(建築の上限・動く壁など)の行。
        const bool objectLines = (command.find("OBJECT") != std::string::npos);
        std::string want;
        std::getline(args, want);
        const std::size_t first = want.find_first_not_of(" \t");
        want = (first == std::string::npos) ? std::string() : want.substr(first);
        while (!want.empty() && (want.back() == '\r' || want.back() == ' ')) want.pop_back();
        const std::vector<std::string> lines = objectLines ? GetUnsavedObjectLines() : m_owner.GetUnsavedDebugSettingLines();
        const bool found = std::any_of(lines.begin(), lines.end(),
            [&](const std::string& l) { return l.find(want) != std::string::npos; });
        const bool wantFound = (command.rfind("ASSERT_NO_", 0) != 0);
        if (found == wantFound) return "";
        std::string joined;
        for (const std::string& l : lines) joined += "[" + l + "]";
        return command + ": '" + want + "' lines " + joined;
    }
    if (command == "ASSERT_APPLY_ROW") {
        int idx = 0; args >> idx;
        std::string kw; args >> kw;   // "type"
        std::string want; args >> want;
        BuildApplyRows();
        if (idx < 0 || idx >= static_cast<int>(m_applyRows.size())) return "ASSERT_APPLY_ROW: no row " + std::to_string(idx);
        const char* got = (m_applyRows[idx].type == ChangeType::Modified) ? "Modified"
            : (m_applyRows[idx].type == ChangeType::Added) ? "Added" : "Deleted";
        return (want == got) ? "" : ("ASSERT_APPLY_ROW: got " + std::string(got));
    }
    if (command == "ASSERT_LAYOUT_UNCHANGED" || command == "ASSERT_LAYOUT_CHANGED") {
        std::ifstream file(m_owner.GetActiveStageLayoutFileName());
        std::stringstream ss; ss << file.rdbuf();
        const bool same = (ss.str() == m_scriptLayoutBaseline);
        if (command == "ASSERT_LAYOUT_UNCHANGED") return same ? "" : "ASSERT_LAYOUT_UNCHANGED: file differs";
        return same ? "ASSERT_LAYOUT_CHANGED: file identical" : "";
    }
    if (command == "ASSERT_EDITOR_PAUSED") {
        int n = 0; args >> n;
        return ((n != 0) == m_editorPaused) ? "" : "ASSERT_EDITOR_PAUSED: mismatch";
    }
    // GameView が選ばれているか(選ばれていない間はゲームへ入力を渡さない)。2026-11-12
    if (command == "ASSERT_GAMEVIEW_FOCUSED") {
        int n = 0; args >> n;
        return ((n != 0) == m_gameViewFocused) ? "" : "ASSERT_GAMEVIEW_FOCUSED: mismatch";
    }
    // どの窓も選んでいない状態にする(マウスでほかの所を押した時の代わり)。
    if (command == "EDITOR_CLEAR_FOCUS") {
        ImGui::SetWindowFocus(nullptr);
        return "";
    }
    if (command == "ASSERT_PANEL_MAXIMIZED") {
        std::string want; args >> want;
        const char* got = (m_maxPanel == MaxPanel::SceneView) ? "SceneView"
            : (m_maxPanel == MaxPanel::GameView) ? "GameView" : "none";
        return (want == got) ? "" : ("ASSERT_PANEL_MAXIMIZED: got " + std::string(got));
    }
    if (command == "ASSERT_OBJECT_STILL" || command == "ASSERT_OBJECT_MOVED") {
        std::string name; args >> name;
        Vector3 cur(0.0f, 0.0f, 0.0f);
        if (name == "player" && m_owner.m_playerObject) {
            cur = m_owner.m_playerObject->GetTransform().GetPosition();
        }
        const bool moved = m_hasCamSample && ((cur - m_scriptCamSample).LengthSquared() > 1.0f);
        m_scriptCamSample = cur;
        m_hasCamSample = true;
        if (command == "ASSERT_OBJECT_STILL") return moved ? "ASSERT_OBJECT_STILL: moved" : "";
        return moved ? "" : "ASSERT_OBJECT_MOVED: did not move";
    }
    if (command == "ASSERT_CAMERA_GIZMO_VISIBLE") {
        int n = 0; args >> n;
        return ((n != 0) == m_showCameraGizmo) ? "" : "ASSERT_CAMERA_GIZMO_VISIBLE: mismatch";
    }
    if (command == "ASSERT_CAMERA_GIZMO_MOVED") {
        Vector3 eye, fwd; float fv = 0.0f, asp = 1.0f;
        GetGameCameraPose(eye, fwd, fv, asp);
        const bool moved = m_hasCamSample && ((eye - m_scriptCamSample).LengthSquared() > 1.0f);
        m_scriptCamSample = eye;
        m_hasCamSample = true;
        return moved ? "" : "ASSERT_CAMERA_GIZMO_MOVED: camera did not move";
    }
    if (command == "ASSERT_STAGE_CHECK") {
        std::string op; args >> op;
        std::string rest; std::getline(args, rest);
        // 前後の空白と引用符を除去。
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '"')) rest.erase(rest.begin());
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '"' || rest.back() == '\r')) rest.pop_back();
        auto hasCode = [&](const std::string& code) {
            for (const StageIssue& is : m_lastIssues) if (is.code == code) return true;
            return false;
        };
        if (op == "has") return hasCode(rest) ? "" : ("ASSERT_STAGE_CHECK: missing " + rest);
        if (op == "not") return hasCode(rest) ? ("ASSERT_STAGE_CHECK: unexpected " + rest) : "";
        if (op == "count") return (std::atoi(rest.c_str()) == static_cast<int>(m_lastIssues.size())) ? "" : "ASSERT_STAGE_CHECK: count mismatch";
        return "ASSERT_STAGE_CHECK: bad op " + op;
    }
    if (command == "ASSERT_CONSOLE_CONTAINS") {
        std::string rest; std::getline(args, rest);
        while (!rest.empty() && (rest.front() == ' ' || rest.front() == '"')) rest.erase(rest.begin());
        while (!rest.empty() && (rest.back() == ' ' || rest.back() == '"' || rest.back() == '\r')) rest.pop_back();
        for (const ConsoleLine& cl : m_console) {
            if (cl.text.find(rest) != std::string::npos) return "";
        }
        return "ASSERT_CONSOLE_CONTAINS: '" + rest + "' not in console";
    }
    if (command == "ASSERT_PIECE_EDGE_GAP") {
        std::string ta, tb; args >> ta >> tb;
        float want = 0.0f; args >> want;
        BuildingPieceComponent* a = ScriptResolvePiece(ta);
        BuildingPieceComponent* b = ScriptResolvePiece(tb);
        if (!a || !b) return "ASSERT_PIECE_EDGE_GAP: piece not found";
        const BuildingPiecePlacement pa = a->GetPlacement();
        const BuildingPiecePlacement pb = b->GetPlacement();
        float ahx = 0.0f, ahy = 0.0f, ahz = 0.0f, bhx = 0.0f, bhy = 0.0f, bhz = 0.0f;
        PieceHalfExtent(pa, ahx, ahy, ahz);
        PieceHalfExtent(pb, bhx, bhy, bhz);
        const float gapX = std::abs(pa.position.x - pb.position.x) - (ahx + bhx);
        const float gapZ = std::abs(pa.position.z - pb.position.z) - (ahz + bhz);
        // 分離軸方向の隙間(直交軸が重なっている想定)。両軸重なりなら 0。
        const float gap = std::max(0.0f, std::max(gapX, gapZ));
        return (std::abs(gap - want) <= 1.5f) ? "" : ("ASSERT_PIECE_EDGE_GAP: got " + std::to_string(gap));
    }
    if (command == "ASSERT_MARKER_EXISTS") {
        std::string want; args >> want;
        for (const auto& kv : m_pieceMarkers) {
            if (std::string(MarkerName(kv.second)) == want) return "";
        }
        return "ASSERT_MARKER_EXISTS: no " + want;
    }
    if (command == "ASSERT_PLAYER_NEAR" || command == "ASSERT_GOAL_NEAR") {
        float x = 0.0f, z = 0.0f, tol = 20.0f;
        args >> x >> z >> tol;
        x *= m_owner.m_stageScale.h;   // 台本の数はグリッド 90 の時の数(ステージの倍率。2026-11-22)
        z *= m_owner.m_stageScale.h;
        Vector3 p;
        if (command == "ASSERT_PLAYER_NEAR") {
            if (!m_owner.m_playerObject) return "ASSERT_PLAYER_NEAR: no player";
            p = m_owner.m_playerObject->GetTransform().GetPosition();
        }
        else {
            p = m_owner.m_goalPosition;
        }
        const float dx = p.x - x;
        const float dz = p.z - z;
        if (dx * dx + dz * dz > tol * tol) {
            return command + ": at (" + std::to_string(p.x) + "," + std::to_string(p.z)
                + ") want (" + std::to_string(x) + "," + std::to_string(z) + ")";
        }
        return "";
    }
    if (command == "ASSERT_PLAYER_Y") {
        // プレイヤーの足元の高さが [minY, maxY] に入っているか(着地・床のすり抜けの検証用)。
        float minY = 0.0f, maxY = 0.0f;
        if (!(args >> minY >> maxY)) return "ASSERT_PLAYER_Y: bad args";
        minY *= m_owner.m_stageScale.v;   // 台本の数はグリッド 90 の時の数
        maxY *= m_owner.m_stageScale.v;
        if (!m_owner.m_playerObject) return "ASSERT_PLAYER_Y: no player";
        const float y = m_owner.m_playerObject->GetTransform().GetPosition().y;
        if (y < minY || y > maxY) {
            return "ASSERT_PLAYER_Y: y=" + std::to_string(y)
                + " want [" + std::to_string(minY) + "," + std::to_string(maxY) + "]";
        }
        return "";
    }
    if (command == "ASSERT_EDITABLE_COUNT") {
        int want = -1; args >> want;
        int n = 0;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && r.placement.isEditable) ++n;
        }
        return (n == want) ? "" : ("ASSERT_EDITABLE_COUNT: want " + std::to_string(want) + " got " + std::to_string(n));
    }
    if (command == "ASSERT_PIECE_GRID_ALIGNED") {
        std::string tok; args >> tok;
        BuildingPieceComponent* c = ScriptResolvePiece(tok);
        if (!c) return "ASSERT_PIECE_GRID_ALIGNED: no piece " + tok;
        const BuildingPiecePlacement p = c->GetPlacement();
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        auto onLine = [&](float v) {
            const float r = v / g;
            return std::abs(r - std::round(r)) < 0.06f;
        };
        auto onCenter = [&](float v) {
            const float r = v / g - 0.5f;
            return std::abs(r - std::round(r)) < 0.06f;
        };
        if (p.type == BuildingType::Wall) {
            const bool okZ = (((p.yawQuarterTurns % 2) + 2) % 2) == 0;   // yaw0/2: Z on line, X center
            const bool a = okZ ? (onLine(p.position.z) && onCenter(p.position.x))
                               : (onLine(p.position.x) && onCenter(p.position.z));
            return a ? "" : ("ASSERT_PIECE_GRID_ALIGNED: wall not on grid line ("
                + std::to_string(p.position.x) + "," + std::to_string(p.position.z) + ")");
        }
        // 床/階段: セル中心。
        return (onCenter(p.position.x) && onCenter(p.position.z)) ? ""
            : ("ASSERT_PIECE_GRID_ALIGNED: not cell-centered ("
                + std::to_string(p.position.x) + "," + std::to_string(p.position.z) + ")");
    }
    if (command == "ASSERT_EDITABLE_WALLS_SOLID" || command == "ASSERT_EDITABLE_WALL_HOLE") {
        bool anyHole = false;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.placement.isEditable || !r.component) {
                continue;
            }
            for (bool cell : r.placement.wallCells) if (!cell) anyHole = true;
            for (bool cell : r.placement.floorCells) if (!cell) anyHole = true;
        }
        if (command == "ASSERT_EDITABLE_WALLS_SOLID") {
            // 編集壁が 0 枚でも「穴のある壁が無い」= PASS(vacuously true)。
            return anyHole ? "ASSERT_EDITABLE_WALLS_SOLID: a wall still has a hole" : "";
        }
        return anyHole ? "" : "ASSERT_EDITABLE_WALL_HOLE: no wall has a hole";
    }
    if (command == "ASSERT_CAMERA_HEAD_ON_SCREEN") {
        // Player の頭(足元 + 当たり判定の高さ)が画面の縦方向の内側に写っていること。
        //  「下り階段の終端で腰より下しか写らない」を機械的に検出する。垂直 FOV 50 度 = 上端 +25 度。
        //  引数: 上端からの余裕(度) [頭頂の足元からの高さ]。
        //  頭頂の高さは省略時は当たり判定の高さだが、描画モデルは当たり判定より背が高い
        //  (PlayerPRS Scale 30 で実測 足元+55。当たり判定は 40)。見た目で判定したい時は明示する。
        float marginDeg = 0.0f; args >> marginDeg;
        float headHeight = m_owner.m_playerCollisionHeight;
        float headArg = 0.0f;
        if (args >> headArg) {   // 読めなかった時に 0 で上書きされないよう一時変数で受ける
            headHeight = headArg;
        }
        if (!m_owner.m_tpsCamera || !m_owner.m_playerObject) return "ASSERT_CAMERA_HEAD_ON_SCREEN: no camera/player";
        const Vector3 cam = m_owner.m_tpsCamera->GetPosition();
        const Vector3 feet = m_owner.m_playerObject->GetTransform().GetPosition();
        const Vector3 head(feet.x, feet.y + headHeight, feet.z);
        const float yaw = m_owner.m_tpsCamera->GetYaw();
        const float pitch = m_owner.m_tpsCamera->GetPitch();
        const Vector3 fwd = m_owner.m_tpsCamera->GetForward();
        const Vector3 up(-std::sin(pitch) * std::sin(yaw), std::cos(pitch), -std::sin(pitch) * std::cos(yaw));
        const Vector3 v = head - cam;
        const float deg = std::atan2(v.Dot(up), v.Dot(fwd)) * 57.2957795f;
        constexpr float kHalfFovDeg = 25.0f;
        return (deg <= kHalfFovDeg - marginDeg) ? ""
            : ("ASSERT_CAMERA_HEAD_ON_SCREEN: head at " + std::to_string(deg) + " deg (top edge "
                + std::to_string(kHalfFovDeg - marginDeg) + "), pivotY-feet="
                + std::to_string(m_owner.m_tpsCamera->GetPivotPosition().y - feet.y)
                + " arm=" + std::to_string(m_owner.m_tpsCamera->GetArmFraction()));
    }
    if (command == "ASSERT_CAMERA_NOT_UNDER_STAIRS") {
        // カメラが階段の踏み面より下(= 階段の裏側。画面がランプ裏面で塞がる)に入っていないこと。
        //  踏み面は TryGetStairsTopY と同じ理想対角線(ローカルで Y == 奥方向 A)。
        //  セルの底面より下(高い階段の下の地面など)は正当に居られるので対象外。
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_NOT_UNDER_STAIRS: no camera";
        const Vector3 cam = m_owner.m_tpsCamera->GetPosition();
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.component || r.placement.type != BuildingType::Stairs) continue;
            const float h = std::max(1.0f, r.placement.gridSize) * 0.5f;
            const Vector3 to = cam - r.placement.position;
            const float lateral = to.Dot(BuildingManager::GetWallRight(r.placement.yawQuarterTurns));
            const float along = to.Dot(BuildingManager::GetWallForward(r.placement.yawQuarterTurns));
            if (std::abs(lateral) > h || std::abs(along) > h) continue;
            if (to.y < -h) continue;
            const float treadY = r.placement.position.y + along;
            if (cam.y < treadY - 1.0f) {
                return "ASSERT_CAMERA_NOT_UNDER_STAIRS: cam (" + std::to_string(cam.x) + ","
                    + std::to_string(cam.y) + "," + std::to_string(cam.z) + ") is "
                    + std::to_string(treadY - cam.y) + " below stairs at ("
                    + std::to_string(r.placement.position.x) + "," + std::to_string(r.placement.position.y)
                    + "," + std::to_string(r.placement.position.z) + ")";
            }
        }
        return "";
    }
    if (command == "ASSERT_CAMERA_ARM_FRACTION") {
        // アームの伸び率(0..1)が範囲内にあることを確認する。
        //  1 人称は廃止したので「モデルが消えていないか」= 寄りすぎていないか を見る。
        float minFraction = 0.0f, maxFraction = 1.0f;
        if (!(args >> minFraction >> maxFraction)) {
            return "ASSERT_CAMERA_ARM_FRACTION: bad args";
        }
        if (!m_owner.m_tpsCamera) return "ASSERT_CAMERA_ARM_FRACTION: no camera";
        const float fraction = m_owner.m_tpsCamera->GetArmFraction();
        return (fraction >= minFraction && fraction <= maxFraction) ? ""
            : ("ASSERT_CAMERA_ARM_FRACTION: got " + std::to_string(fraction)
                + " want [" + std::to_string(minFraction) + ", " + std::to_string(maxFraction) + "]");
    }
    if (command == "ASSERT_WALK_SURFACE_Y") {
        // 指定 XZ 直下の「歩ける面」の高さが expected ± tol にあることを確認する。
        // 階段頂上 / 継ぎ目で足が浮く(+数u)・ワープする段差を回帰で防ぐ。
        float x, y, z, expected, tol;
        if (!(args >> x >> y >> z >> expected >> tol)) {
            return "ASSERT_WALK_SURFACE_Y: bad args";
        }
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        float surfaceY = 0.0f;
        if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(Vector3(x, y, z), radius, surfaceY)) {
            return "ASSERT_WALK_SURFACE_Y: no surface at ("
                + std::to_string(x) + "," + std::to_string(z) + ")";
        }
        return (std::abs(surfaceY - expected) <= tol) ? ""
            : ("ASSERT_WALK_SURFACE_Y: got " + std::to_string(surfaceY)
                + " expected " + std::to_string(expected) + " +/- " + std::to_string(tol));
    }
    if (command == "ASSERT_WALK_SURFACE_CONTINUOUS") {
        // p0→p1 を N 分割して「歩ける面」の高さを標本化し、隣り合う標本の段差が
        // maxStep を超えないことを確認する(階段頂上・継ぎ目で足が浮く / ワープするのを回帰で防ぐ)。
        float x0, y0, z0, x1, y1, z1, maxStep;
        int samples = 12;
        if (!(args >> x0 >> y0 >> z0 >> x1 >> y1 >> z1 >> samples >> maxStep)) {
            return "ASSERT_WALK_SURFACE_CONTINUOUS: bad args";
        }
        samples = std::max(2, std::min(samples, 200));
        const float radius = std::max(1.0f, m_owner.m_playerCollisionRadius);
        bool havePrev = false;
        float prevY = 0.0f;
        float worstStep = 0.0f;
        for (int i = 0; i < samples; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(samples - 1);
            const Vector3 p(x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, z0 + (z1 - z0) * t);
            float surfaceY = 0.0f;
            if (!m_owner.m_buildingManager.TryGetWalkSurfaceYAt(p, radius, surfaceY)) {
                havePrev = false;   // 面が無い区間はまたいで比較しない
                continue;
            }
            if (havePrev) {
                worstStep = std::max(worstStep, std::abs(surfaceY - prevY));
            }
            prevY = surfaceY;
            havePrev = true;
        }
        return (worstStep <= maxStep) ? ""
            : ("ASSERT_WALK_SURFACE_CONTINUOUS: worst step " + std::to_string(worstStep)
                + " > " + std::to_string(maxStep));
    }

    // ステージの倍率(2026-11-22): 置いてあるピースとステージオブジェクトが、ファイルの数に今の倍率を掛けた物と全部同じか(ゲームの台本と同じ判定)。
    if (command == "ASSERT_STAGE_MATCHES_FILE") {
        std::string firstPiece;
        std::string firstObject;
        const int pieces = m_owner.CountStagePiecesMismatchingFile(&firstPiece);
        const int objects = m_owner.CountStageObjectsMismatchingFile(&firstObject);
        if (pieces != 0 || objects != 0) {
            return command + ": pieces " + std::to_string(pieces) + " (" + firstPiece + ") objects " + std::to_string(objects)
                + " (" + firstObject + ")";
        }
        return "";
    }

    return command + ": unknown editor command";
}

