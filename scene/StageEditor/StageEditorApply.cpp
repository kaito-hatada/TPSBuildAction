// -----------------------------
//  編集内容の差分検出と Apply、Undo/Redo、Play/Stop、ステージチェック。
//  StageEditorController の一部。分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"
#include "system/DebugOutputPath.h"
#include "Application.h"
#include "Component/Player/PlayerAnimationEditor.h"   // Animation Editor にフォーカスがある時は Ctrl+Z / Ctrl+Y を譲る

using namespace StageEditorInternal;

void StageEditorController::MarkChanged(BuildingPieceComponent* piece, const char* source, const std::string& reason)
{
    const int id = PieceId(piece);
    if (id == 0) {
        return;
    }
    auto& meta = m_changeMeta[id];
    meta.first = source ? source : "";
    if (!reason.empty()) {
        meta.second = reason;
    }
}

bool StageEditorController::PlacementDiffers(
    const BuildingPiecePlacement& a, const BuildingPiecePlacement& b,
    bool& pos, bool& yaw, bool& size)
{
    pos = (std::abs(a.position.x - b.position.x) > kPositionEpsilon)
       || (std::abs(a.position.y - b.position.y) > kPositionEpsilon)
       || (std::abs(a.position.z - b.position.z) > kPositionEpsilon);
    yaw = (a.yawQuarterTurns != b.yawQuarterTurns);
    size = (std::abs(a.size.x - b.size.x) > kPositionEpsilon)
        || (std::abs(a.size.y - b.size.y) > kPositionEpsilon)
        || (std::abs(a.size.z - b.size.z) > kPositionEpsilon);
    return pos || yaw || size;
}

void StageEditorController::BuildApplyRows()
{
    m_applyRows.clear();

    // 現存ピース: Modified / Added
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // Play 中にプレイヤーが置いたピース(階段・床など)はステージの形ではないので保存しない。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const int id = PieceId(r.component);
        if (id == 0) {
            continue;
        }
        const auto baseIt = m_baseline.find(id);
        ApplyRow row;
        row.id = id;
        row.source = m_changeMeta.count(id) ? m_changeMeta[id].first : "";
        row.reason = m_changeMeta.count(id) ? m_changeMeta[id].second : "";

        if (baseIt == m_baseline.end()) {
            row.type = ChangeType::Added;
            row.after = r.placement;
            row.label = std::string("[Added] ") + TypeName(r.placement.type) + "_" + std::to_string(id);
            m_applyRows.push_back(row);
        }
        else {
            bool pos = false, yaw = false, size = false;
            if (PlacementDiffers(r.placement, baseIt->second, pos, yaw, size)) {
                row.type = ChangeType::Modified;
                row.before = baseIt->second;
                row.after = r.placement;
                row.posChanged = pos;
                row.yawChanged = yaw;
                row.sizeChanged = size;
                row.label = std::string("[Modified] ") + TypeName(r.placement.type) + "_" + std::to_string(id);
                m_applyRows.push_back(row);
            }
        }
    }

    // 削除済み: Deleted
    for (const auto& del : m_deletedPieces) {
        ApplyRow row;
        row.id = del.first;
        row.type = ChangeType::Deleted;
        row.before = m_baseline.count(del.first) ? m_baseline.at(del.first) : del.second;
        row.source = m_changeMeta.count(del.first) ? m_changeMeta[del.first].first : "Delete";
        row.label = std::string("[Deleted] ") + TypeName(row.before.type) + "_" + std::to_string(del.first);
        m_applyRows.push_back(row);
    }
}

// =============================================================
//  未保存の確認(2026-11-04 依頼者指定)
// =============================================================

// ステージの倍率が変わった時(2026-11-22)。ピースとステージオブジェクトは GameScene が同じ比で掛けたので、
// 比べる元(保存した時の控え)・消したピースの控え・グループの中心も同じ比で掛ける(倍率を変えただけで「未保存」にしない)。
void StageEditorController::OnStageScaled(const StageScale::Factor& previous, const StageScale::Factor& next)
{
    // 前の倍率で割ってファイルの数へ戻し(小数4桁へ丸める)、新しい倍率を掛ける(GameScene::RebuildStageForScale と同じ)。
    const StageScale::Factor toFile = previous.Inverse();
    for (auto& entry : m_baseline) {
        StageScale::ScalePlacement(entry.second, toFile);
        StageScale::ScalePlacement(entry.second, next);
        m_owner.FinalizeStagePlacement(entry.second);
    }
    for (auto& deleted : m_deletedPieces) {
        StageScale::ScalePlacement(deleted.second, toFile);
        StageScale::ScalePlacement(deleted.second, next);
        m_owner.FinalizeStagePlacement(deleted.second);
    }
    StageScale::ScaleObjects(m_objectsBaseline, toFile);
    StageScale::ScaleObjects(m_objectsBaseline, next);
    for (SceneGroup& group : m_groups) {
        group.pivot = next.Point(toFile.Point(group.pivot));
    }
    m_savedHierarchySignature = BuildHierarchySignature();
}

// Apply To Stage で保存する物(BuildApplyRows と同じ対象)に、保存した時から変わった物があるか。
bool StageEditorController::HasUnsavedStageEdits() const
{
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const int id = PieceId(r.component);
        if (id == 0) {
            continue;
        }
        const auto baseIt = m_baseline.find(id);
        if (baseIt == m_baseline.end()) {
            return true;
        }
        bool pos = false, yaw = false, size = false;
        if (PlacementDiffers(r.placement, baseIt->second, pos, yaw, size)) {
            return true;
        }
    }
    // グループ / 名前は印(m_hierarchyDirty)ではなく中身で比べる(Undo で印が立つだけで未保存にしない)。
    return !m_deletedPieces.empty()
        || (m_hierarchyLoaded && BuildHierarchySignature() != m_savedHierarchySignature)
        || (m_owner.UsesStageObjects() && m_objectsBaselineCaptured && IsObjectsDirty());
}

// グループ / カスタム名を、比べられる1本の文字列にする。
std::string StageEditorController::BuildHierarchySignature() const
{
    std::ostringstream s;
    for (const SceneGroup& g : m_groups) {
        s << 'G' << g.id << ' ' << g.pivot.x << ' ' << g.pivot.y << ' ' << g.pivot.z << ' ' << g.yawQuarterTurns;
        for (int child : g.childIds) {
            s << ' ' << child;
        }
        s << '\n';
    }
    std::vector<std::pair<int, std::string>> names(m_pieceNames.begin(), m_pieceNames.end());
    std::sort(names.begin(), names.end());
    for (const auto& n : names) {
        if (!n.second.empty()) {
            s << 'N' << n.first << ' ' << n.second << '\n';
        }
    }
    return s.str();
}

bool StageEditorController::HasUnsavedChanges() const
{
    return HasUnsavedStageEdits() || m_owner.HasUnsavedDebugSettings();
}

std::string StageEditorController::GetUnsavedSummary() const
{
    std::string summary;
    if (HasUnsavedStageEdits()) {
        summary += U8(u8"ステージ配置");
    }
    if (m_owner.HasUnsavedDebugSettings()) {
        summary += summary.empty() ? U8(u8"設定値") : U8(u8" / 設定値");
    }
    return summary;
}

bool StageEditorController::CloseGuard(void* context)
{
    auto* editor = static_cast<StageEditorController*>(context);
    if (!editor || !editor->HasUnsavedChanges()) {
        return false;
    }
    editor->RequestLeave(LeaveAction::Quit);
    return true;
}

void StageEditorController::RequestLeave(LeaveAction action, StageId stage)
{
    m_pendingLeaveStage = stage;
    if (!HasUnsavedChanges()) {
        PerformLeave(action);
        return;
    }
    m_pendingLeave = action;
    m_leaveConfirmOpen = true;
}

void StageEditorController::PerformLeave(LeaveAction action)
{
    switch (action) {
    case LeaveAction::Title:
        // 次に GameScene を開いた時にエディタとして開かないよう、エディタのフラグを下ろす。
        StageSelection::ClearStageEditorEditor();
        SceneManager::RequestSceneChange("TitleScene");
        break;
    case LeaveAction::Stage:
        RequestReloadStage(m_pendingLeaveStage);
        break;
    case LeaveAction::StageSelect:
        // Play のポーズ・クリア画面から。ステージセレクトでは今のステージを選んでおく。
        StageSelection::ClearStageEditorEditor();
        StageSelection::SetSelectedStageId(m_pendingLeaveStage);
        SceneManager::RequestSceneChange("StageSelectScene");
        break;
    case LeaveAction::Quit:
        Application::CloseWithoutGuard();
        break;
    case LeaveAction::None:
        break;
    }
}

void StageEditorController::SaveAllChanges()
{
    BuildApplyRows();
    for (ApplyRow& row : m_applyRows) {
        row.checked = true;
    }
    m_applyIncludeObjects = true;
    m_applyIncludeEditable = true;
    m_applyIncludeSettings = true;
    ConfirmApply();
    m_applyRowsBuilt = false;
}

void StageEditorController::DrawLeaveConfirmModal()
{
    constexpr const char* kPopupId = "###UnsavedLeaveConfirm";
    if (m_leaveConfirmOpen) {
        ImGui::OpenPopup(kPopupId);
        m_leaveConfirmOpen = false;
    }
    const std::string title = std::string(U8(u8"未保存の変更があります")) + kPopupId;
    if (!ImGui::BeginPopupModal(title.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }
    // 行き先が無くなった(台本の EDITOR_LEAVE_CANCEL など)時は閉じる。
    if (m_pendingLeave == LeaveAction::None) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    const char* where = (m_pendingLeave == LeaveAction::Title) ? U8(u8"タイトル画面へ移ります。")
        : (m_pendingLeave == LeaveAction::Stage) ? U8(u8"別のステージへ切り替えます。")
        : (m_pendingLeave == LeaveAction::StageSelect) ? U8(u8"エディタを閉じて、ステージセレクトへ移ります。")
        : U8(u8"ゲームを閉じます。");
    ImGui::TextUnformatted(where);
    ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.35f, 1.0f), U8(u8"未保存: %s"), GetUnsavedSummary().c_str());
    ImGui::TextDisabled("%s", U8(u8"保存しないと、この変更は消えます。"));
    ImGui::Separator();
    const LeaveAction action = m_pendingLeave;
    if (ImGui::Button(U8(u8"保存して移る"), ImVec2(130.0f, 0.0f))) {
        // Play のポーズから来た時は、先に Stop して Play 中の物(建てた物・壊れたステージのピース)を戻してから保存する。
        if (m_playing) {
            RequestStop();
        }
        SaveAllChanges();
        m_pendingLeave = LeaveAction::None;
        ImGui::CloseCurrentPopup();
        PerformLeave(action);
    }
    ImGui::SetItemTooltip("%s", U8(u8"Apply To Stage で全部の変更(ステージ配置と設定値)を保存してから移ります"));
    ImGui::SameLine();
    if (ImGui::Button(U8(u8"保存せずに移る"), ImVec2(130.0f, 0.0f))) {
        AddLog(U8(u8"[StageEditer] 未保存の変更を保存せずに移りました。"));
        m_pendingLeave = LeaveAction::None;
        ImGui::CloseCurrentPopup();
        PerformLeave(action);
    }
    ImGui::SameLine();
    if (ImGui::Button(U8(u8"やめる"), ImVec2(100.0f, 0.0f))) {
        m_pendingLeave = LeaveAction::None;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void StageEditorController::ConfirmApply()
{
    // キャラ・カメラなどの設定値も、ステージと同じ Apply To Stage で保存する(2026-11-04 依頼者指定)。
    if (m_applyIncludeSettings && m_owner.HasUnsavedDebugSettings()) {
        if (m_owner.SaveDebugSettings()) {
            AddLog(U8(u8"[StageEditer] 設定値を GameSceneDebugSettings.txt へ保存しました。"));
        }
        else {
            AddLog(U8(u8"[StageEditer] 設定値を保存できませんでした(GameSceneDebugSettings.txt)。"));
        }
    }

    // baseline を基点に、チェック済みの変更だけ反映した出力リストを組む。
    std::unordered_map<int, BuildingPiecePlacement> output = m_baseline;

    for (const ApplyRow& row : m_applyRows) {
        if (!row.checked) {
            continue;
        }
        switch (row.type) {
        case ChangeType::Modified: output[row.id] = row.after; break;
        case ChangeType::Added:    output[row.id] = row.after; break;
        case ChangeType::Deleted:  output.erase(row.id); break;
        }
    }

    // id 昇順(= ロード時のファイル行順)で書き出し、無関係な行の並び替え差分を出さない。
    std::vector<int> ids;
    ids.reserve(output.size());
    const bool usesObjects = m_owner.UsesStageObjects();
    for (const auto& kv : output) {
        // objects ファイルを使うステージでは、PlayerSpawn / Goal マーカーは SPAWN / GOAL として
        // objects 側へ書く(StageLayout に書くと、読み直した時にただの小さな床になってしまう)。
        if (usesObjects) {
            const auto mit = m_pieceMarkers.find(kv.first);
            if (mit != m_pieceMarkers.end()
                && (mit->second == MarkerKind::PlayerSpawn || mit->second == MarkerKind::Goal)) {
                continue;
            }
        }
        ids.push_back(kv.first);
    }
    std::sort(ids.begin(), ids.end());

    std::vector<BuildingPiecePlacement> list;
    list.reserve(ids.size());
    for (int id : ids) {
        list.push_back(output[id]);
    }
    // 編集できるピース(新チュートリアル)。Plain の行の後ろに付けるので、hierarchy の行番号はずれない。
    if (m_owner.PersistsEditablePieces() && m_applyIncludeEditable) {
        AppendEditablePiecesForApply(list);
    }

    const bool ok = m_owner.WriteStageLayoutPlacements(list);
    if (ok && usesObjects && m_applyIncludeObjects) {
        WriteObjectsForApply();
    }
    if (!ok) {
        AddLog("[StageEditer] Apply failed: StageLayout.txt was not written.");
        return;
    }

    // StageLayout と同じ行順(ids 昇順 = list の並び)で、サイドカーへグループ / カスタム名を書く。
    WriteStageHierarchyFile(ids);
    m_savedHierarchySignature = BuildHierarchySignature();
    if (m_hierarchyDirty) {
        AddLog(m_groups.empty()
            ? U8(u8"[StageEditer] グループ / 名前を StageLayout.hierarchy.txt へ反映(グループ無し = ファイル削除)。")
            : U8(u8"[StageEditer] グループ / 名前を StageLayout.hierarchy.txt へ反映しました。"));
        m_hierarchyDirty = false;
    }

    // baseline を更新し、チェック済み変更を「適用済み」にする。
    int applied = 0;
    for (const ApplyRow& row : m_applyRows) {
        if (!row.checked) {
            continue;
        }
        ++applied;
        switch (row.type) {
        case ChangeType::Modified:
        case ChangeType::Added:
            m_baseline[row.id] = row.after;
            m_changeMeta.erase(row.id);
            break;
        case ChangeType::Deleted:
            m_baseline.erase(row.id);
            m_changeMeta.erase(row.id);
            m_deletedPieces.erase(
                std::remove_if(m_deletedPieces.begin(), m_deletedPieces.end(),
                    [&](const std::pair<int, BuildingPiecePlacement>& d) { return d.first == row.id; }),
                m_deletedPieces.end());
            break;
        }
    }

    AddLog("[StageEditer] Apply To Stage completed. Applied " + std::to_string(applied)
        + " / " + std::to_string(static_cast<int>(m_applyRows.size())) + " change(s).");
}

// シーン開始時点(ロード直後 = m_baseline)の配置へ全ピースを戻す。未 Apply の編集を破棄。
void StageEditorController::ResetToBaseline()
{
    m_selected = nullptr;
    m_gizmoDrag.active = false;
    m_bodyDragging = false;

    // 編集壁(F で穴を開けられる壁)を無編集状態へ戻す。Play 中に建てた壁も消える。
    m_owner.RestoreEditablePiecesTo(m_baselineEditablePieces);

    // ステージオブジェクトもファイルの内容(最後に読んだ / Apply した値)へ戻す。
    ClearObjectSelection();
    if (m_objectsBaselineCaptured && m_owner.m_stageObjects != m_objectsBaseline) {
        m_owner.m_stageObjects = m_objectsBaseline;
        m_owner.RebuildStageObjectRuntime();
    }

    // 現存ピース: baseline にあれば placement を戻す / なければ(追加ピース)削除。
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto it = m_baseline.find(id);
        if (it == m_baseline.end()) {
            toRemove.push_back(r.component);
        }
        else {
            m_owner.m_buildingManager.UpdatePiecePlacement(r.component, it->second);
        }
    }
    for (BuildingPieceComponent* c : toRemove) {
        m_pieceIds.erase(c);
        m_owner.RemoveStagePiece(c);
    }

    // 削除済みピースを baseline placement で復元(元の編集 ID を維持)。
    int restored = 0;
    for (const auto& del : m_deletedPieces) {
        const BuildingPiecePlacement p =
            m_baseline.count(del.first) ? m_baseline.at(del.first) : del.second;
        if (BuildingPieceComponent* c = m_owner.CreateStagePiece(p)) {
            m_pieceIds[c] = del.first;
            ++restored;
        }
    }
    const int removed = static_cast<int>(toRemove.size());
    m_deletedPieces.clear();
    m_changeMeta.clear();

    AddLog("[StageEditer] Reset: restored to scene-start layout (discarded unsaved edits; "
        + std::to_string(removed) + " added removed, " + std::to_string(restored) + " deleted restored).");
}

// =============================================================
//  SceneView ギズモ
// =============================================================

void StageEditorController::HandleShortcuts(bool sceneViewHovered)
{
    const ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) {
        return;
    }
    // ツール切替はパネル hover 中のみ(ゲームの WASD と競合させない)。Play 中は
    // Pause している時だけ(未 Pause は WASD がゲーム移動なので触らない)。
    // Alt 押下中は WASD がカメラ移動用なので W/E/R のモード切替は無効にする。
    if (sceneViewHovered && CanEditNow() && !io.KeyAlt) {
        if (ImGui::IsKeyPressed(ImGuiKey_Q, false)) m_handToolActive = true;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false)) { m_gizmoMode = GizmoMode::Translate; m_handToolActive = false; }
        if (ImGui::IsKeyPressed(ImGuiKey_E, false)) { m_gizmoMode = GizmoMode::Rotate;    m_handToolActive = false; }
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) { m_gizmoMode = GizmoMode::Scale;     m_handToolActive = false; }
    }

    // F: 選択中の Object / Player / ギミックへオービットカメラを寄せる(非破壊なので Play 中でも可)。
    // SceneView の上か、Hierarchy に触れている時(Hierarchy で選んだ直後)に拾う。Ctrl/Alt 併用時は別操作なので拾わない。
    if ((sceneViewHovered || m_hierarchyActive) && !io.KeyCtrl && !io.KeyAlt
        && ImGui::IsKeyPressed(ImGuiKey_F, false)
        && (m_selected || m_playerSelected || IsObjectSelected())) {
        FocusOrbitCameraOnSelection();
    }

    // Esc: 印選択をクリア(ギズモ ドラッグ中は DrawAndHandleGizmo 側が先に消費する)。
    if (!m_gizmoDrag.active && !m_markedIds.empty()
        && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        ClearMarks();
    }

    // Ctrl+G: 印を付けたピースをグループ化。
    if (io.KeyCtrl && sceneViewHovered && !m_markedIds.empty()
        && ImGui::IsKeyPressed(ImGuiKey_G, false)) {
        GroupMarkedPieces();
    }

    const bool ctrl = io.KeyCtrl;
    // 編集キー。Play 中(未 Pause)に押したら案内を出す(sceneViewHovered の時だけ拾う)。
    if (m_selected && sceneViewHovered) {
        const bool del = ImGui::IsKeyPressed(ImGuiKey_Delete, false);
        const bool dup = ctrl && ImGui::IsKeyPressed(ImGuiKey_D, false);
        // Animation Editor の窓にフォーカスがある時の Ctrl+C / Ctrl+V は、アニメーションのコマのコピー / 貼り付けに使う(9/28)
        const bool cpy = ctrl && !PlayerAnimationEditor::HasKeyboardFocus() && ImGui::IsKeyPressed(ImGuiKey_C, false);
        if (del || dup) {
            if (GuardEditDuringPlay()) { if (del) DeleteSelected(); else DuplicateSelected(); }
        }
        else if (cpy) {
            CopySelected();   // コピーは非破壊なので Play 中でも可
        }
    }
    if (ctrl && !PlayerAnimationEditor::HasKeyboardFocus() && ImGui::IsKeyPressed(ImGuiKey_V, false) && sceneViewHovered) {
        if (GuardEditDuringPlay()) PasteClipboard();
    }

    // F4: Undo / Redo(Play 中でも可)
    // Animation Editor / カーブエディタの窓にフォーカスがある時は、アニメーション側の取り消しに使う(9/25 依頼者指定)。
    if (!PlayerAnimationEditor::HasKeyboardFocus()) {
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z, false)) Undo();
        if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y, false)) Redo();
    }

}

void StageEditorController::RequestPlay()
{
    // Apply To Stage していない編集があるか(クリア後に「次のステージへ」進むと消えるので、知らせる)。
    BuildApplyRows();
    m_unappliedAtPlay = !m_applyRows.empty()
        || (m_objectsBaselineCaptured && m_owner.m_stageObjects != m_objectsBaseline);
    m_playStartSnapshot = CaptureSnapshot();   // F3: Revert Runtime Edit の復元先
    m_hasPlayStartSnapshot = true;
    PushMarkerOverridesToGame();               // PlayerSpawn / Goal マーカーをゲームへ反映
    m_owner.EnterEditorPlay();
    m_playing = true;
    m_focusGameViewRequested = true;   // コントローラーだけでもすぐ動かせるよう GameView を選ぶ
    m_editorPaused = false;
    m_stepFrames = 0;
    m_gizmoDrag.active = false;
    m_bodyDragging = false;
    // [一時診断] Play 中はカメラ遮蔽掃査を自動記録し、Stop で書き出す。
    //  依頼者が手動で症状を再現 → Stop → debug_output/camera_probe_log.txt を渡してもらう用途。
    m_camProbeLogging = true;
    m_camProbeLogLines.clear();
    AddLog("[StageEditer] Play: running the selected scene in GameView.");
    AddLog(U8(u8"[StageEditer] カメラ掃査ログ記録中。Stop で debug_output/camera_probe_log.txt に保存します。"));
}

void StageEditorController::RequestStop()
{
    // Keep changes on Stop が OFF なら、Play 中(Pause 中)に変えたオブジェクトの値を Play 開始時へ戻す。
    if (!m_keepObjectChangesOnStop && m_hasPlayStartSnapshot && m_owner.m_stageObjects != m_playStartSnapshot.objects) {
        m_owner.m_stageObjects = m_playStartSnapshot.objects;
        m_owner.RebuildStageObjectRuntime();
    }
    m_textDrag.active = false;
    m_owner.ExitEditorPlay();
    m_playing = false;
    m_playerSelected = false;
    m_editorPaused = false;
    m_pauseToEditModalOpen = false;
    m_stepFrames = 0;
    m_maxPanel = MaxPanel::None;
    m_gameViewFocused = false;
    // [一時診断] Play 中に貯めたカメラ掃査ログを書き出す。
    if (m_camProbeLogging) {
        m_camProbeLogging = false;
        const std::size_t count = m_camProbeLogLines.size();
        if (count > 0) {
            std::filesystem::create_directories(DebugOutput::Dir());
            std::ofstream file(DebugOutput::Path("camera_probe_log.txt"));
            if (file) {
                file << "frame  playerY  pivotY  pivotLag  camY  arm  target  hit  seg  stairs(...)  rectHit  dt  build  mode  edit  pieces  playerPieces  preview\n";
                int buriedFrames = 0;   // アームが下限に張り付いた = 何かに強く寄せられたフレーム
                for (const std::string& l : m_camProbeLogLines) {
                    file << l << '\n';
                    if (l.find("arm= 0.55") != std::string::npos) ++buriedFrames;
                }
                file << "----\nsamples=" << count
                     << "  framesAtMinArm=" << buriedFrames << '\n';
                AddLog(U8(u8"[StageEditer] カメラ掃査ログを debug_output/camera_probe_log.txt に保存しました (")
                       + std::to_string(count) + U8(u8" frames)。"));
            }
        }
        m_camProbeLogLines.clear();
    }
    AddLog("[StageEditer] Stop: back to edit. Piece edits kept, StageLayout.txt untouched.");
}

void StageEditorController::RequestReloadStage(StageId stageId)
{
    StageSelection::EnterStageEditorEditor(stageId);
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

void StageEditorController::RequestPlayNextStage(StageId stageId)
{
    // 前のステージの画面の大きさ(GameView の最大化など)も、次のステージへ引き継ぐ(2026-11-11 依頼者指摘)。
    StageSelection::BeginEditorChainPlay(stageId, static_cast<int>(m_maxPanel));
    LoadingScene::RequestSceneChangeWithLoading("GameScene");
}

void StageEditorController::AddLog(const std::string& line)
{
    AddLog(StageIssue::Level::Info, line);
}

void StageEditorController::AddLog(StageIssue::Level level, const std::string& line, int pieceId, const Vector3& focus)
{
    ConsoleLine cl;
    cl.level = level;
    cl.text = line;
    cl.pieceId = pieceId;
    cl.focus = focus;
    m_console.push_back(cl);
    if (m_console.size() > 200) {
        m_console.erase(m_console.begin(), m_console.begin() + (m_console.size() - 200));
    }
}

void StageEditorController::RunAutoHooks()
{
    auto firstStagePiece = [&]() -> BuildingPieceComponent* {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.placement.isEditable) {
                return r.component;
            }
        }
        return nullptr;
    };

    // 検証用: ギズモモード固定 + 選択(スクリーンショット用)。
    if (m_frameCounter == 20) {
        const std::string gm = EnvValue("TPS_EDITOR_GIZMO_MODE");
        if (gm == "0") m_gizmoMode = GizmoMode::Translate;
        else if (gm == "1") m_gizmoMode = GizmoMode::Rotate;
        else if (gm == "2") m_gizmoMode = GizmoMode::Scale;
        if (!gm.empty() && !m_selected) {
            m_selected = firstStagePiece();
        }
    }

    if (m_frameCounter >= 30 && !m_autoMoveDone && EnvFlagEnabled("TPS_EDITOR_AUTO_MOVE")) {
        m_autoMoveDone = true;
        const bool floorSnapTest = EnvFlagEnabled("TPS_EDITOR_AUTO_FLOORSNAP");
        if (floorSnapTest) {
            m_floorSnapEnabled = true;
        }
        m_selected = firstStagePiece();
        if (m_selected) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.position.x += 307.0f;
            p.position.z += 293.0f;
            if (floorSnapTest) {
                p.position.y += 260.0f;
            }
            ApplyPlacement(m_selected, p, "Move Gizmo", true, floorSnapTest);
            AddLog("[StageEditer] AUTO_MOVE: nudged first piece (snap applied).");
        }
    }
    if (m_frameCounter >= 34 && !m_autoRotateDone && EnvFlagEnabled("TPS_EDITOR_AUTO_ROTATE")) {
        m_autoRotateDone = true;
        m_selected = firstStagePiece();
        if (m_selected) { RotateSelected(1); AddLog("[StageEditer] AUTO_ROTATE: +90 deg."); }
    }
    if (m_frameCounter >= 38 && !m_autoScaleDone && EnvFlagEnabled("TPS_EDITOR_AUTO_SCALE")) {
        m_autoScaleDone = true;
        m_selected = firstStagePiece();
        if (m_selected) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.size.x += 120.0f;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            MarkChanged(m_selected, "Scale Gizmo", "");
            AddLog("[StageEditer] AUTO_SCALE: size.x +120.");
        }
    }
    if (m_frameCounter >= 42 && !m_autoAddDone && EnvFlagEnabled("TPS_EDITOR_AUTO_ADD")) {
        m_autoAddDone = true;
        PaletteAdd(BuildingType::Wall);
        AddLog("[StageEditer] AUTO_ADD done.");
    }
    if (m_frameCounter >= 46 && !m_autoDeleteDone && EnvFlagEnabled("TPS_EDITOR_AUTO_DELETE")) {
        m_autoDeleteDone = true;
        m_selected = firstStagePiece();
        if (m_selected) { DeleteSelected(); AddLog("[StageEditer] AUTO_DELETE done."); }
    }
    // 前のステージのクリアから「次のステージへ」で開いた時は、読み終えたらそのまま Play を始める。
    if (m_chainPlayPending && m_frameCounter >= 30) {
        m_chainPlayPending = false;
        if (!m_playing) {
            RequestPlay();
            m_maxPanel = static_cast<MaxPanel>(StageSelection::TakeEditorChainMaxPanel());
            AddLog(U8(u8"[StageEditer] 前のステージのクリアから続けて Play を始めました。"));
        }
    }
    if (m_frameCounter >= 60 && !m_autoPlayDone && EnvFlagEnabled("TPS_EDITOR_AUTO_PLAY")) {
        m_autoPlayDone = true;
        if (!m_playing) RequestPlay();
    }
    if (m_frameCounter >= 150 && !m_autoStopDone && EnvFlagEnabled("TPS_EDITOR_AUTO_STOP")) {
        m_autoStopDone = true;
        if (m_playing) RequestStop();
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_OPEN")) {
        m_autoApplyDone = true;
        m_applyModalOpen = true;
        m_applyRowsBuilt = false;
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_CONFIRM")) {
        m_autoApplyDone = true;
        BuildApplyRows();
        ConfirmApply();
    }
    if (m_frameCounter >= 80 && !m_autoApplyDone && EnvFlagEnabled("TPS_EDITOR_AUTO_APPLY_FIRST_ONLY")) {
        m_autoApplyDone = true;
        BuildApplyRows();
        for (std::size_t i = 0; i < m_applyRows.size(); ++i) {
            m_applyRows[i].checked = (i == 0);
        }
        ConfirmApply();
        AddLog("[StageEditer] AUTO_APPLY_FIRST_ONLY: applied only the first change.");
    }

#if GAME_ENABLE_DEBUG_UI
    if (!m_screenshotRequested) {
        const std::string shotName = EnvValue("TPS_EDITOR_SHOT");
        const std::string delayText = EnvValue("TPS_EDITOR_SHOT_DELAY");
        const int shotDelay = delayText.empty() ? 90 : std::max(1, std::atoi(delayText.c_str()));
        if (!shotName.empty() && m_frameCounter >= shotDelay) {
            m_owner.RequestEditorScreenshot(shotName);
            m_screenshotRequested = true;
            AddLog(std::string("[StageEditer] Screenshot requested: ") + shotName);
        }
    }
#endif
}

// =============================================================
//  F4: Undo / Redo
// =============================================================
StageEditorController::EditorSnapshot StageEditorController::CaptureSnapshot() const
{
    EditorSnapshot s;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // Play 中にプレイヤーが置いたピースは控えない(Undo でステージのピースとして復活させない)。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const auto it = m_pieceIds.find(r.component);
        if (it == m_pieceIds.end()) {
            continue;
        }
        s.pieces.emplace_back(it->second, r.placement);
    }
    s.deleted = m_deletedPieces;
    s.editablePieces = m_owner.CaptureEditablePieces();
    s.selectedId = m_selected ? PieceId(m_selected) : 0;
    s.groups = m_groups;
    for (const auto& kv : m_pieceNames) {
        s.pieceNames.emplace_back(kv.first, kv.second);
    }
    s.objects = m_owner.m_stageObjects;
    return s;
}

void StageEditorController::RestoreSnapshot(const EditorSnapshot& snap, bool includeEditablePieces)
{
    m_restoringSnapshot = true;

    if (includeEditablePieces) {
        m_owner.RestoreEditablePiecesTo(snap.editablePieces);
    }
    m_selected = nullptr;
    m_selectedGroupId = 0;
    m_markedIds.clear();
    m_gizmoDrag.active = false;
    m_bodyDragging = false;

    m_groups = snap.groups;
    m_hierarchyDirty = true;   // Undo/Redo でグループ/名前が変わり得る。Apply で書き直せるように
    m_pieceNames.clear();
    for (const auto& kv : snap.pieceNames) {
        m_pieceNames[kv.first] = kv.second;
    }

    std::unordered_map<int, BuildingPiecePlacement> want;
    for (const auto& kv : snap.pieces) {
        want[kv.first] = kv.second;
    }

    // 現存ピース: want にあれば placement を反映、無ければ削除。
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        // プレイヤーが置いたピースは控えの対象外なので、Undo/Redo では触らない。
        if (r.placement.isEditable || !r.component || r.component->IsPlayerPlaced()) {
            continue;
        }
        const int id = PieceId(r.component);
        const auto it = want.find(id);
        if (it == want.end()) {
            toRemove.push_back(r.component);
        }
        else {
            m_owner.m_buildingManager.UpdatePiecePlacement(r.component, it->second);
            want.erase(it);
        }
    }
    for (BuildingPieceComponent* c : toRemove) {
        m_pieceIds.erase(c);
        m_owner.RemoveStagePiece(c);
    }

    // want に残ったもの = 復活が必要(削除されていたピース)。
    for (const auto& kv : want) {
        if (BuildingPieceComponent* c = m_owner.CreateStagePiece(kv.second)) {
            m_pieceIds[c] = kv.first;
        }
    }

    m_deletedPieces = snap.deleted;

    // ステージオブジェクトも戻す(値が同じなら作り直さない)。
    if (m_owner.m_stageObjects != snap.objects) {
        m_owner.m_stageObjects = snap.objects;
        m_owner.RebuildStageObjectRuntime();
    }

    if (snap.selectedId != 0) {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == snap.selectedId) {
                m_selected = r.component;
                break;
            }
        }
    }
    m_restoringSnapshot = false;
}

void StageEditorController::PushUndo()
{
    if (m_restoringSnapshot) {
        return;
    }
    m_undoStack.push_back(CaptureSnapshot());
    if (static_cast<int>(m_undoStack.size()) > kUndoLimit) {
        m_undoStack.erase(m_undoStack.begin(),
            m_undoStack.begin() + (m_undoStack.size() - kUndoLimit));
    }
    m_redoStack.clear();
}

void StageEditorController::Undo()
{
    if (m_undoStack.empty()) {
        return;
    }
    m_redoStack.push_back(CaptureSnapshot());
    const EditorSnapshot s = m_undoStack.back();
    m_undoStack.pop_back();
    // 編集モード中は編集可能ピースも復元する(根元崩壊で消えたピースを Ctrl+Z で戻せるように)。
    // Play 中は従来どおり編集可能ピース(F の穴/建てた壁)には触れない。
    RestoreSnapshot(s, /*includeEditablePieces=*/!m_playing);
    AddLog("[StageEditer] Undo.");
}

void StageEditorController::Redo()
{
    if (m_redoStack.empty()) {
        return;
    }
    m_undoStack.push_back(CaptureSnapshot());
    const EditorSnapshot s = m_redoStack.back();
    m_redoStack.pop_back();
    RestoreSnapshot(s, /*includeEditablePieces=*/!m_playing);
    AddLog("[StageEditer] Redo.");
}

// =============================================================
//  F3: Play 操作(Pause / Step / Maximize / Revert)
// =============================================================
void StageEditorController::SetEditorPaused(bool paused)
{
    if (!m_playing) {
        return;
    }
    m_editorPaused = paused;
    m_stepFrames = 0;
    if (paused) {
        m_pauseToEditModalOpen = false;   // Pause したら案内モーダルは用済み
    }
    AddLog(paused ? "[StageEditer] Paused." : "[StageEditer] Resumed.");
}

void StageEditorController::ShowToast(const std::string& text, float seconds)
{
    m_toastText = text;
    m_toastTimer = std::max(0.5f, seconds);
    AddLog(text);
}

// 編集操作の入口ガード。編集可なら true。
bool StageEditorController::GuardEditDuringPlay()
{
    if (CanEditNow()) {
        return true;
    }
    // Play 中で未 Pause。
    if (m_owner.m_editorAutoPauseOnEdit) {
        SetEditorPaused(true);
        ShowToast(U8(u8"編集のため一時停止しました（上部バーの Resume で再開）"));
        return true;   // Pause したので今フレームから編集できる
    }
    m_pauseToEditModalOpen = true;
    return false;
}

void StageEditorController::DrawPauseToEditModal()
{
    // トースト(画面上部中央に数秒)。
    if (m_toastTimer > 0.0f) {
        m_toastTimer -= ImGui::GetIO().DeltaTime;
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(ImVec2(vp->GetCenter().x, vp->WorkPos.y + 64.0f), ImGuiCond_Always, ImVec2(0.5f, 0.0f));
        ImGui::SetNextWindowBgAlpha(0.85f);
        const ImGuiWindowFlags kToastFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoInputs
            | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoFocusOnAppearing;
        if (ImGui::Begin("##StageEditerToast", nullptr, kToastFlags)) {
            ImGui::TextUnformatted(m_toastText.c_str());
        }
        ImGui::End();
    }

    if (m_pauseToEditModalOpen) {
        ImGui::OpenPopup(U8(u8"編集するには Pause###PauseToEdit"));
    }
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal(U8(u8"編集するには Pause###PauseToEdit"), &m_pauseToEditModalOpen,
            ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(U8(u8"Play 中はステージを編集できません。"));
        ImGui::Spacing();
        ImGui::TextUnformatted(U8(u8"編集するには Pause してください。Pause 中はゲームが止まった状態で\n"
                                  u8"ギズモ / Palette / 削除が使えます。Resume で続きをプレイできます。\n"
                                  u8"完成したら Stop してから Apply To Stage で保存します。"));
        ImGui::Spacing();
        ImGui::Checkbox(U8(u8"今後、編集操作をしたら自動で Pause する"), &m_owner.m_editorAutoPauseOnEdit);
        ImGui::Separator();
        const bool doPause = ImGui::Button(U8(u8"Pause して編集する"), ImVec2(170.0f, 0.0f));
        ImGui::SameLine();
        const bool doCancel = ImGui::Button(U8(u8"キャンセル"), ImVec2(110.0f, 0.0f));
        if (doPause || doCancel) {
            if (doPause) {
                SetEditorPaused(true);
            }
            m_owner.SaveDebugSettings();   // 自動 Pause チェックの状態を保存
            m_pauseToEditModalOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

void StageEditorController::RequestStep(int frames)
{
    if (!m_playing || !m_editorPaused) {
        return;
    }
    m_stepFrames = std::max(1, frames);
    AddLog("[StageEditer] Step " + std::to_string(m_stepFrames) + " frame(s).");
}

void StageEditorController::ToggleMaximize(MaxPanel panel)
{
    m_maxPanel = (m_maxPanel == panel) ? MaxPanel::None : panel;
}

void StageEditorController::RevertRuntimeEdit()
{
    if (!m_playing || !m_hasPlayStartSnapshot) {
        return;
    }
    PushUndo();
    RestoreSnapshot(m_playStartSnapshot, /*includeEditablePieces=*/true);
    AddLog("[StageEditer] Reverted runtime edits to Play-start layout.");
}

// Clear/GameOver リトライ時に GameScene::RestartStage から呼ばれる。
// authored 形状ピースには触れず、Play 中の壁の穴・建てた壁だけ Play 開始時点へ戻す。
void StageEditorController::RestartEditableToPlayStart()
{
    if (!m_hasPlayStartSnapshot) {
        return;
    }
    m_owner.RestoreEditablePiecesTo(m_playStartSnapshot.editablePieces);
}

bool StageEditorController::IsEditorFrozenByPause() const
{
    if (!m_playing || !m_editorPaused) {
        return false;
    }
    if (m_stepFrames > 0) {
        return false;   // Step 中は 1 フレームだけ通す
    }
    return true;
}

void StageEditorController::ConsumeStepFrameIfAny()
{
    if (m_stepFrames > 0) {
        --m_stepFrames;
    }
}

// =============================================================
//  F9: Edge Snap

std::vector<StageEditorController::StageIssue> StageEditorController::RunStageCheck() const
{
    std::vector<StageIssue> issues;

    struct Box { int id; Vector3 c; float hx, hy, hz; BuildingType type; };
    std::vector<Box> boxes;
    int spawnCount = 0;
    int goalCount = 0;
    Vector3 mn(1e9f, 1e9f, 1e9f), mx(-1e9f, -1e9f, -1e9f);

    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        const int id = PieceId(r.component);
        float hx = 0.0f, hy = 0.0f, hz = 0.0f;
        PieceHalfExtent(r.placement, hx, hy, hz);
        boxes.push_back({ id, r.placement.position, hx, hy, hz, r.placement.type });
        const Vector3& pp = r.placement.position;
        mn = Vector3(std::min(mn.x, pp.x), std::min(mn.y, pp.y), std::min(mn.z, pp.z));
        mx = Vector3(std::max(mx.x, pp.x), std::max(mx.y, pp.y), std::max(mx.z, pp.z));

        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end()) {
            if (mit->second == MarkerKind::PlayerSpawn) ++spawnCount;
            if (mit->second == MarkerKind::Goal) ++goalCount;
        }
    }

    // 浮きチェック: 底面が地面高さでも、直下の他ピースに載ってもいない、かつ
    // どのピースの鉛直スパンにも貫かれていない場合を「浮いている」とみなす。
    for (const Box& b : boxes) {
        const auto mit = m_pieceMarkers.find(b.id);
        const bool isMarker = (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None);
        if (isMarker) {
            continue;
        }
        const float bottom = b.c.y - b.hy;
        if (bottom <= m_gridPlaneY + 10.0f) {
            continue;   // 地面に接している
        }

        bool supported = false;
        for (const Box& o : boxes) {
            if (o.id == b.id) {
                continue;
            }
            // XZ で重なっているか。
            if (std::abs(b.c.x - o.c.x) > (b.hx + o.hx + 1.0f)
                || std::abs(b.c.z - o.c.z) > (b.hz + o.hz + 1.0f)) {
                continue;
            }
            const float oTop = o.c.y + o.hy;
            const float oBottom = o.c.y - o.hy;
            // 直下のピース上面に載っている、または相手の鉛直スパンが底面を貫いている。
            if ((oTop >= bottom - 12.0f && oTop <= bottom + 6.0f)
                || (oBottom <= bottom + 2.0f && oTop >= bottom - 2.0f)) {
                supported = true;
                break;
            }
        }
        if (!supported) {
            StageIssue is;
            is.level = StageIssue::Level::Warning;
            is.code = "FLOATING_PIECE";
            is.message = ScriptPieceName(b.id) + " is floating above the floor";
            is.pieceId = b.id;
            is.focus = b.c;
            is.suggestedFix = "Snap To Floor";
            issues.push_back(is);
        }
    }

    // 根元判定: ステージ形状に接続していない編集可能ピース(= 空中に浮いた建築)。
    {
        const std::vector<bool> rooted = m_owner.m_buildingManager.ComputeRootedFlags();
        const auto& pieces = m_owner.m_buildingManager.GetPieces();
        for (std::size_t i = 0; i < pieces.size() && i < rooted.size(); ++i) {
            if (!pieces[i].component || !pieces[i].placement.isEditable || rooted[i]) {
                continue;
            }
            const int id = PieceId(pieces[i].component);
            StageIssue is;
            is.level = StageIssue::Level::Warning;
            is.code = "UNROOTED_PIECE";
            is.message = ScriptPieceName(id) + " is not connected to the stage (floating build)";
            is.pieceId = id;
            is.focus = pieces[i].placement.position;
            issues.push_back(is);
        }
    }

    auto isMarkerId = [&](int id) {
        const auto it = m_pieceMarkers.find(id);
        return it != m_pieceMarkers.end() && it->second != MarkerKind::None;
    };

    // 壁の重なり / 深い埋没(マーカー同士・マーカー絡みは対象外)。
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        for (std::size_t j = i + 1; j < boxes.size(); ++j) {
            const Box& a = boxes[i];
            const Box& b = boxes[j];
            if (isMarkerId(a.id) || isMarkerId(b.id)) {
                continue;
            }
            const float ox = (a.hx + b.hx) - std::abs(a.c.x - b.c.x);
            const float oy = (a.hy + b.hy) - std::abs(a.c.y - b.c.y);
            const float oz = (a.hz + b.hz) - std::abs(a.c.z - b.c.z);
            if (ox <= 1.0f || oy <= 1.0f || oz <= 1.0f) {
                continue;
            }
            if (a.type == BuildingType::Wall && b.type == BuildingType::Wall) {
                StageIssue is;
                is.level = StageIssue::Level::Warning;
                is.code = "WALL_OVERLAP";
                is.message = ScriptPieceName(a.id) + " and " + ScriptPieceName(b.id) + " overlap";
                is.pieceId = a.id;
                is.focus = (a.c + b.c) * 0.5f;
                issues.push_back(is);
            }
            else {
                const float minHalf = std::min({ a.hx, a.hz, b.hx, b.hz });
                if (std::min({ ox, oz }) > minHalf) {
                    StageIssue is;
                    is.level = StageIssue::Level::Warning;
                    is.code = "PIECE_BURIED";
                    is.message = ScriptPieceName(a.id) + " is deeply buried in " + ScriptPieceName(b.id);
                    is.pieceId = a.id;
                    is.focus = (a.c + b.c) * 0.5f;
                    issues.push_back(is);
                }
            }
        }
    }

    // 場外チェック。
    if (!boxes.empty()) {
        const float margin = std::max(1.0f, m_owner.m_buildGridSpacing) * 2.0f;
        for (const Box& b : boxes) {
            if (b.c.x < mn.x - margin || b.c.x > mx.x + margin
                || b.c.z < mn.z - margin || b.c.z > mx.z + margin) {
                StageIssue is;
                is.level = StageIssue::Level::Warning;
                is.code = "OUT_OF_STAGE";
                is.message = ScriptPieceName(b.id) + " is outside the stage bounds";
                is.pieceId = b.id;
                is.focus = b.c;
                issues.push_back(is);
            }
        }
    }

    if (spawnCount == 0) {
        StageIssue is;
        is.level = StageIssue::Level::Error;
        is.code = "NO_PLAYER_SPAWN";
        is.message = "PlayerSpawn marker is missing";
        issues.push_back(is);
    }
    if (goalCount == 0) {
        StageIssue is;
        is.level = StageIssue::Level::Error;
        is.code = "NO_GOAL";
        is.message = "Goal marker is missing";
        issues.push_back(is);
    }

    AppendObjectStageIssues(issues);
    return issues;
}

void StageEditorController::ExecuteStageCheck()
{
    m_lastIssues = RunStageCheck();
    m_stageCheckRun = true;
    if (m_lastIssues.empty()) {
        AddLog(StageIssue::Level::Info, "[StageCheck] No issues found.");
    }
    else {
        AddLog(StageIssue::Level::Warning,
            "[StageCheck] " + std::to_string(m_lastIssues.size()) + " issue(s) found.");
        for (const StageIssue& is : m_lastIssues) {
            AddLog(is.level, std::string("  [") + is.code + "] " + is.message, is.pieceId, is.focus);
        }
    }
}

void StageEditorController::ApplyStageCheckFix(int issueIndex)
{
    if (issueIndex < 0 || issueIndex >= static_cast<int>(m_lastIssues.size())) {
        return;
    }
    const StageIssue& is = m_lastIssues[issueIndex];
    if (is.suggestedFix == "Snap To Floor" && is.pieceId != 0) {
        BuildingPieceComponent* target = nullptr;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == is.pieceId) {
                target = r.component;
                break;
            }
        }
        if (target) {
            m_selected = target;
            const bool prev = m_floorSnapEnabled;
            m_floorSnapEnabled = true;
            BuildingPiecePlacement p = target->GetPlacement();
            ApplyPlacement(target, p, "Stage Check Fix", false, true);
            m_floorSnapEnabled = prev;
            AddLog("[StageCheck] Fixed: " + is.message);
        }
    }
    ExecuteStageCheck();
}

void StageEditorController::SelectAndFocusIssue(int issueIndex)
{
    if (issueIndex < 0 || issueIndex >= static_cast<int>(m_lastIssues.size())) {
        return;
    }
    const StageIssue& is = m_lastIssues[issueIndex];
    if (is.pieceId != 0) {
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.component && PieceId(r.component) == is.pieceId) {
                m_selected = r.component;
                break;
            }
        }
    }
    FocusCameraOn(is.focus);
}

// =============================================================
//  スクリプト補助
// =============================================================

