// -----------------------------
//  ピースを置く・動かす・回す・消す・複製と、グループ(まとまり)とマーカーの操作。
//  StageEditorController の一部。分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"

using namespace StageEditorInternal;

float StageEditorController::MoveSnapStep() const
{
    // 吸着幅はステージのファイルの数(グリッド 90)で決め、置いている大きさの倍率を掛ける(2026-12-11)。
    // 倍率を掛けないと、大きさと速さがオンの時に 10 px で丸めた位置を保存で 1.7 で割り、端数が出ていた。
    return std::max(0.001f, m_moveSnap) * std::max(0.001f, m_owner.m_stageScale.h);
}

Vector3 StageEditorController::ApplyMoveSnap(const Vector3& p) const
{
    if (!m_moveSnapEnabled) {
        return p;
    }
    const float s = MoveSnapStep();
    return Vector3(std::round(p.x / s) * s, p.y, std::round(p.z / s) * s);
}

int StageEditorController::TrySnapToFloor(
    BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const
{
    if (!m_floorSnapEnabled) {
        return 0;
    }
    const float radius = std::max(1.0f, std::min(placement.size.x, placement.size.z) * 0.25f);
    const float bottom = placement.position.y - placement.size.y * 0.5f;
    float topY = 0.0f;
    // F8: 底面より上の面は拾わない(上階を誤吸着しない)。自己ピースも除外。
    if (m_owner.m_buildingManager.TryGetFloorTopBelow(
            placement.position, radius, bottom + 4.0f, self, topY)) {
        if (std::abs(bottom - topY) > 0.5f) {
            placement.position.y = topY + placement.size.y * 0.5f;
            reason = "Snap To Floor: Y -> " + std::to_string(static_cast<int>(topY)) + " (nearest below)";
            return 1;
        }
        return 0;
    }
    return -1;
}

void StageEditorController::ApplyPlacement(
    BuildingPieceComponent* piece, BuildingPiecePlacement placement,
    const char* source, bool moveSnap, bool floorSnap)
{
    if (!piece) {
        return;
    }
    // F4: ドラッグ中(gizmo / body)は開始時に push 済み。単発呼び出し(nudge / script /
    //     Inspector Snap To Grid)の時だけここで push する。
    if (!m_gizmoDrag.active && !m_bodyDragging) {
        PushUndo();
    }
    std::string reason;

    if (moveSnap && m_moveSnapEnabled) {
        const Vector3 snapped = ApplyMoveSnap(placement.position);
        if ((snapped - placement.position).LengthSquared() > 0.01f) {
            reason = "Move snap: rounded to " + std::to_string(static_cast<int>(m_moveSnap)) + " units (file)";
        }
        placement.position = snapped;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ(壁の高さの試しで低くなる。縦はこちら)

    // 壁が乗るべき正しいグリッド位置(向きにより「線に乗る軸」と「セルをまたぐ軸」が入れ替わる)。
    // Y の階は「今の position の高さ」から求める(gridCoord.y が古いまま残っていても直す)。
    const bool isWall = (placement.type == BuildingType::Wall);
    const bool isStairs = (placement.type == BuildingType::Stairs);
    // リスポーンゾーンは足場ではなく「範囲」なので、グリッド線への吸着・足場より下の禁止・
    // 床との重なり回避(1マス持ち上げ)はかけない。ステージの形に合わせにくくなるため
    // (9/14 依頼者と合意: 端吸着と Move の丸めだけ残す。Grid/Floor のチェックは明示操作なので従う)。
    const bool isRespawnZone = placement.isRespawnZone;
    const int derivedLevel = std::max(0, static_cast<int>(std::lround(placement.position.y / rise - 0.5f)));
    BuildingGridCoord wallCoord = isWall
        ? m_owner.WorldPositionToGridCoord(placement.position, derivedLevel, placement.yawQuarterTurns)
        : BuildingGridCoord{};
    const Vector3 wallSlot = isWall
        ? m_owner.GridCoordToWallWorldPosition(wallCoord, placement.yawQuarterTurns)
        : Vector3{};

    // グリッド線への吸着(Line スナップ)。
    //  - 壁 / 階段: 1 グリッド = 1 ピースなので、正しいスロット以外に置ける状態が無い。
    //    Line スナップ中は必ず正しいスロット(壁は線 + セル中心 + 階の中央、階段はセル中心 +
    //    階の中央)へ寄せて、隣のピースと継ぎ目が必ず合うようにする。
    //  - 床: 従来どおり近く(±16%)で少し止まるだけ(自由配置を残す)。
    if (moveSnap && m_softGridSnap && !isRespawnZone) {
        if (isWall) {
            placement.position = wallSlot;
            placement.gridCoord = wallCoord;
            reason = reason.empty() ? "Grid slot snap" : (reason + " / grid slot snap");
        }
        else if (isStairs) {
            placement.position.x = (std::floor(placement.position.x / g) + 0.5f) * g;
            placement.position.z = (std::floor(placement.position.z / g) + 0.5f) * g;
            placement.position.y = static_cast<float>(derivedLevel) * rise + rise * 0.5f;
            reason = reason.empty() ? "Grid slot snap" : (reason + " / grid slot snap");
        }
        else {
            const float thr = g * 0.16f;
            bool snapped = false;
            const float nx = std::round(placement.position.x / g) * g;
            const float nz = std::round(placement.position.z / g) * g;
            if (std::abs(placement.position.x - nx) < thr) { placement.position.x = nx; snapped = true; }
            if (std::abs(placement.position.z - nz) < thr) { placement.position.z = nz; snapped = true; }
            if (snapped) {
                reason = reason.empty() ? "Grid line snap" : (reason + " / grid line snap");
            }
        }
    }
    // Grid Snap(ハード): 常に正しいグリッド位置へ。
    if (m_gridSnapEnabled) {
        if (isWall) {
            placement.position = wallSlot;
            placement.gridCoord = wallCoord;
        }
        else if (isStairs) {
            placement.position.x = (std::floor(placement.position.x / g) + 0.5f) * g;
            placement.position.z = (std::floor(placement.position.z / g) + 0.5f) * g;
            placement.position.y = static_cast<float>(derivedLevel) * rise + rise * 0.5f;
        }
        else {
            placement.position.x = std::round(placement.position.x / g) * g;
            placement.position.z = std::round(placement.position.z / g) * g;
        }
    }
    // F9: 端吸着(Line/Grid Snap の後、Floor Snap の前)。
    if (moveSnap && m_edgeSnapEnabled) {
        std::string edgeReason;
        if (TryEdgeSnap(placement, piece, edgeReason)) {
            reason = reason.empty() ? edgeReason : (reason + " / " + edgeReason);
        }
    }
    if (floorSnap) {
        std::string floorReason;
        const int fr = TrySnapToFloor(placement, piece, floorReason);
        if (fr == 1) {
            reason = reason.empty() ? floorReason : (reason + " / " + floorReason);
        }
        else if (fr == -1) {
            AddLog(StageIssue::Level::Warning,
                "[StageEditer] Floor Snap: no floor under " + ScriptPieceName(PieceId(piece)) + ".");
        }
    }

    // 足場より下へは配置させない(ドラッグ / ギズモ / Inspector / スナップ全経由でここを通る)。
    if (!isRespawnZone) {
        const float beforeY = placement.position.y;
        ClampPlacementToPlatform(placement);
        if (placement.position.y > beforeY + 0.01f) {
            reason = reason.empty() ? "Clamped to platform level" : (reason + " / clamped to platform");
        }
    }

    // 床/階段を、同じセルの別の床/階段と同じ高さに重ねない(地面のチカチカ防止)。
    if (!isRespawnZone && ResolveFloorStack(placement, piece)) {
        reason = reason.empty() ? "Raised above existing floor" : (reason + " / raised above existing floor");
    }

    m_owner.m_buildingManager.UpdatePiecePlacement(piece, placement);
    MarkChanged(piece, source, reason);

    // 編集可能ピースを動かしたら、ドラッグ確定後に未接地チェックを走らせる。
    if (placement.isEditable) {
        m_rootCheckDirty = true;
    }
}

void StageEditorController::ClampPlacementToPlatform(BuildingPiecePlacement& placement) const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ(壁の高さの試しで低くなる。縦はこちら)
    if (placement.type == BuildingType::Wall) {
        if (placement.gridCoord.y < 0) {
            placement.gridCoord.y = 0;
        }
        // 壁の最下段セル中心 = g*0.5。これより下は不可。
        placement.position.y = std::max(placement.position.y, rise * 0.5f);
    }
    else {
        // 床 / 階段 / マーカーは地面床タイル(pos.y=0)より下へ行かない。
        placement.position.y = std::max(placement.position.y, 0.0f);
    }
}

bool StageEditorController::SlotAlreadyOccupied(const BuildingPiecePlacement& p) const
{
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float tol = g * 0.25f;
    const bool wantAxisAlongZ = (std::abs(p.yawQuarterTurns) % 2) != 0;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component || r.placement.type != p.type) {
            continue;
        }
        if (p.type == BuildingType::Wall) {
            const bool haveAxisAlongZ = (std::abs(r.placement.yawQuarterTurns) % 2) != 0;
            if (haveAxisAlongZ != wantAxisAlongZ) {
                continue;   // 直交する壁は別スロット
            }
        }
        const Vector3 d = r.placement.position - p.position;
        if (std::abs(d.x) < tol && std::abs(d.y) < tol && std::abs(d.z) < tol) {
            return true;
        }
    }
    return false;
}

bool StageEditorController::ResolveFloorStack(BuildingPiecePlacement& placement,
    const BuildingPieceComponent* self) const
{
    if (placement.type != BuildingType::Floor && placement.type != BuildingType::Stairs) {
        return false;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ(壁の高さの試しで低くなる。縦はこちら)
    const int cx = static_cast<int>(std::floor(placement.position.x / g));
    const int cz = static_cast<int>(std::floor(placement.position.z / g));

    bool moved = false;
    // 衝突が無くなるまで 1 グリッドずつ持ち上げる(多重スタック対応・無限ループ保険付き)。
    for (int guard = 0; guard < 64; ++guard) {
        bool hit = false;
        float blockerTopY = -1.0e9f;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (!r.component || r.component == self) {
                continue;
            }
            if (r.placement.type != BuildingType::Floor && r.placement.type != BuildingType::Stairs) {
                continue;
            }
            // マーカー(小さな床パッド)は床扱いしない。
            const auto mit = m_pieceMarkers.find(PieceId(r.component));
            if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
                continue;
            }
            const int rx = static_cast<int>(std::floor(r.placement.position.x / g));
            const int rz = static_cast<int>(std::floor(r.placement.position.z / g));
            if (rx != cx || rz != cz) {
                continue;
            }
            // 高さ差が半セル未満なら「同じ高さ」とみなす(= 同一平面 → Z-fight)。
            if (std::abs(r.placement.position.y - placement.position.y) < rise * 0.5f) {
                hit = true;
                blockerTopY = std::max(blockerTopY, r.placement.position.y);
            }
        }
        if (!hit) {
            break;
        }
        placement.position.y = blockerTopY + rise;   // 1段上へ
        moved = true;
    }
    return moved;
}

void StageEditorController::MoveSelectedBodyTo(const Vector3& worldXZ)
{
    if (!m_selected) {
        return;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    p.position.x = worldXZ.x;
    p.position.z = worldXZ.z;
    ApplyPlacement(m_selected, p, "Body Drag", true, m_floorSnapEnabled);
}

void StageEditorController::RotateSelected(int quarterTurnDelta)
{
    if (!m_selected) {
        return;
    }
    if (!m_gizmoDrag.active) {
        PushUndo();   // F4: 回転ギズモのドラッグは開始時 push 済み
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    const int oldYaw = ((p.yawQuarterTurns % 4) + 4) % 4;
    p.yawQuarterTurns = (((p.yawQuarterTurns + quarterTurnDelta) % 4) + 4) % 4;

    // 壁: 90 度回転すると「線に乗る軸」と「セルをまたぐ軸」が入れ替わるため、
    //  position をそのままにすると隣の壁と継ぎ目が半セルずれる。今いるセルを
    //  「回転前の向き」から一意に求め、その南西角を軸に新しい向きの正しいスロットへ
    //  置き直す(回転前後で同じ角を軸に回るので、繰り返してもドリフトしない)。
    //  高さ(階)は維持し、階の変更は移動側で行う。
    if (p.type == BuildingType::Wall) {
        const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
        const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ(壁の高さの試しで低くなる。縦はこちら)
        const bool oldRunsAlongZ = (oldYaw % 2) != 0;
        BuildingGridCoord cell = p.gridCoord;
        if (oldRunsAlongZ) {
            cell.x = static_cast<int>(std::lround(p.position.x / g));
            cell.z = static_cast<int>(std::floor(p.position.z / g));
        }
        else {
            cell.x = static_cast<int>(std::floor(p.position.x / g));
            cell.z = static_cast<int>(std::lround(p.position.z / g));
        }
        cell.y = std::max(0, static_cast<int>(std::lround(p.position.y / rise - 0.5f)));
        p.gridCoord = cell;
        const float keepY = p.position.y;
        p.position = m_owner.GridCoordToWallWorldPosition(cell, p.yawQuarterTurns);
        p.position.y = keepY;
    }

    m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
    MarkChanged(m_selected, "Rotate Gizmo", "Rotated (snapped to grid slot)");
}

void StageEditorController::NudgeSelectedGrid(int dx, int dz)
{
    if (!m_selected) {
        return;
    }
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    BuildingPiecePlacement p = m_selected->GetPlacement();
    p.position.x += static_cast<float>(dx) * g;
    p.position.z += static_cast<float>(dz) * g;
    ApplyPlacement(m_selected, p, "Grid Nudge", false, false);
}

// =============================================================
//  追加 / 削除 / 複製
// =============================================================
void StageEditorController::PaletteAdd(BuildingType type, bool editable)
{
    BuildingPiecePlacement p;
    p.type = type;
    p.isEditable = editable;
    p.isFixedGeometry = true;
    p.yawQuarterTurns = 0;

    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    const float rise = std::max(1.0f, m_owner.m_buildLevelHeight);   // 1段の高さ(壁の高さの試しで低くなる。縦はこちら)
    p.gridSize = g;
    if (type == BuildingType::Wall) {
        p.size = Vector3(g, rise, m_owner.m_wallThickness);
        p.wallThickness = m_owner.m_wallThickness;
    }
    else {
        const float th = (type == BuildingType::Stairs) ? m_owner.m_stairsThickness : m_owner.m_floorThickness;
        p.size = Vector3(g, th, g);
        p.wallThickness = th;
    }

    // カメラ注視点近くのグリッドへ置く。
    //  - 壁: グリッド「線」上へ(セル中心ではない。yaw 0/2 は Z がグリッド線、yaw 1/3 は X)。
    //        既存 StageLayout 壁と同じスロット計算(WorldPositionToGridCoord →
    //        GridCoordToWallWorldPosition)を使い、床の縁とズレないようにする。
    //  - 床/階段: セル中心。上面を最寄りのグリッド Y へ合わせる(既存の地面床と同じ高さ基準)。
    // 注視点が「入っている階」= floor(camY / g)。round だと mid-story(y=45 等)で
    // 1 つ上の階へ跳ね、壁/床が足場から浮いて未接地→撤去される事故になる。足場より下は禁止。
    Vector3 pos = m_camera.target;
    const int aimLevel = std::max(0, static_cast<int>(std::floor(pos.y / rise)));
    if (type == BuildingType::Wall) {
        const BuildingGridCoord wc = m_owner.WorldPositionToGridCoord(pos, aimLevel, p.yawQuarterTurns);
        pos = m_owner.GridCoordToWallWorldPosition(wc, p.yawQuarterTurns);
        p.gridCoord = wc;
    }
    else {
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        if (type == BuildingType::Stairs) {
            // 段の中心高さへ(ゲーム本体 CreateFloorOrStairsPlacementAtGrid と同じ)。
            pos.y = static_cast<float>(aimLevel) * rise + rise * 0.5f;

            // 既存の階段の高い端(= 進行方向 1 セル手前・1 段下・同 yaw)に繋がる位置なら、
            // その延長として正確にスナップし、継ぎ目の段差を無くす。
            const Vector3 fwd = BuildingManager::GetWallForward(p.yawQuarterTurns);
            for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
                if (!r.component || r.placement.type != BuildingType::Stairs) continue;
                if ((((r.placement.yawQuarterTurns % 4) + 4) % 4)
                    != (((p.yawQuarterTurns % 4) + 4) % 4)) continue;
                const Vector3 cont = r.placement.position + fwd * g + Vector3(0.0f, rise, 0.0f);
                if (std::abs(cont.x - pos.x) < g * 0.75f
                    && std::abs(cont.z - pos.z) < g * 0.75f
                    && std::abs(cont.y - pos.y) < g * 0.75f) {
                    pos = cont;   // 継ぎ目ぴったりへ
                    break;
                }
            }
        }
        else {
            // 既存の地面床タイル(pos.y = レベル * グリッド)と同じ基準。
            pos.y = static_cast<float>(aimLevel) * rise;
        }
    }
    p.position = pos;
    const float preStackY = p.position.y;
    const bool stackedUp = ResolveFloorStack(p, nullptr) && (p.position.y > preStackY + 0.01f);

    // 狙ったセルが埋まっている / 未接地なら、注視点から外側へ渦巻き状に探して
    // 「空いていて」「(編集可能なら)接地できる」最初のスロットへずらす。
    //  → Palette を連打すると既存ピースを避けて周囲へ敷き詰められる(FPS 検証等で便利)。
    auto slotOk = [&](const BuildingPiecePlacement& cand) {
        if (SlotAlreadyOccupied(cand)) return false;
        if (editable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(cand)) return false;
        return true;
    };
    bool placedShifted = false;
    if (!slotOk(p)) {
        const Vector3 basePos = p.position;
        const BuildingGridCoord baseWc = p.gridCoord;
        bool found = false;
        for (int ring = 1; ring <= 12 && !found; ++ring) {
            for (int dz = -ring; dz <= ring && !found; ++dz) {
                for (int dx = -ring; dx <= ring && !found; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dz)) != ring) continue;   // 外周のみ
                    BuildingPiecePlacement c = p;
                    if (type == BuildingType::Wall) {
                        c.gridCoord = BuildingGridCoord{ baseWc.x + dx, baseWc.y, baseWc.z + dz };
                        c.position = m_owner.GridCoordToWallWorldPosition(c.gridCoord, c.yawQuarterTurns);
                    }
                    else {
                        c.position = Vector3(basePos.x + dx * g, basePos.y, basePos.z + dz * g);
                        c.gridCoord = BuildingGridCoord{};
                        ResolveFloorStack(c, nullptr);
                    }
                    if (slotOk(c)) { p = c; found = true; placedShifted = true; }
                }
            }
        }
        if (!found) {
            AddLog(StageIssue::Level::Warning,
                U8(u8"[StageEditer] 近くに空きスロットが見つかりませんでした。"));
            return;
        }
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, editable);
    if (!created) {
        AddLog("[StageEditer] Add failed.");
        return;
    }
    if (editable) {
        m_rootCheckDirty = true;
    }
    if (placedShifted) {
        AddLog(U8(u8"[StageEditer] 狙った場所が埋まっていたため、空いている近くのセルへ配置しました。"));
    }
    else if (stackedUp) {
        AddLog(U8(u8"[StageEditer] 同じセルに床/足場があるため 1 段上に配置しました。"));
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Object Palette", "" };
    m_selected = created;
    AddLog(std::string("[StageEditer] Added ") + (editable ? "editable " : "") + TypeName(type) + ".");
}

void StageEditorController::DeleteSelected()
{
    if (!m_selected) {
        return;
    }
    PushUndo();
    const int id = PieceId(m_selected);
    const BuildingPiecePlacement last = m_selected->GetPlacement();

    if (id != 0 && m_baseline.count(id) != 0) {
        // baseline ピースの削除 → Deleted として記録。
        m_deletedPieces.emplace_back(id, m_baseline.at(id));
        m_changeMeta[id] = { "Hierarchy Delete", "" };
    }
    m_pieceIds.erase(m_selected);

    m_owner.RemoveStagePiece(m_selected);
    m_selected = nullptr;
    m_rootCheckDirty = true;   // 支えを消したら未接地ピースを崩壊させる
    AddLog(std::string("[StageEditer] Deleted ") + TypeName(last.type) + ".");
}

void StageEditorController::DuplicateSelected()
{
    if (!m_selected) {
        return;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.position.x += g;
    p.position.z += g;
    ResolveFloorStack(p, nullptr);   // 同じ高さの床/足場に重ねない

    if (SlotAlreadyOccupied(p)) {
        AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 複製先に既にピースがあります。"));
        return;
    }
    if (p.isEditable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
        AddLog(StageIssue::Level::Warning,
            U8(u8"[StageEditer] 複製先が接地していないため複製できません。"));
        return;
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, p.isEditable);
    if (!created) {
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Duplicate", "" };
    m_selected = created;
    AddLog("[StageEditer] Duplicated selected piece.");
}

void StageEditorController::CopySelected()
{
    if (!m_selected) {
        return;
    }
    m_clipboard = m_selected->GetPlacement();
    m_hasClipboard = true;
    AddLog("[StageEditer] Copied selected piece.");
}

void StageEditorController::PasteClipboard()
{
    if (!m_hasClipboard) {
        return;
    }
    BuildingPiecePlacement p = m_clipboard;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.position.x += g;
    p.position.z += g;
    ResolveFloorStack(p, nullptr);   // 同じ高さの床/足場に重ねない

    if (SlotAlreadyOccupied(p)) {
        AddLog(StageIssue::Level::Warning, U8(u8"[StageEditer] 貼り付け先に既にピースがあります。"));
        return;
    }
    if (p.isEditable && !m_owner.m_buildingManager.IsGroundOrSupportReachable(p)) {
        AddLog(StageIssue::Level::Warning,
            U8(u8"[StageEditer] 貼り付け先が接地していないため貼り付けできません。"));
        return;
    }

    PushUndo();
    BuildingPieceComponent* created = m_owner.CreateStagePiece(p, p.isEditable);
    if (!created) {
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_changeMeta[id] = { "Paste", "" };
    m_selected = created;
    AddLog("[StageEditer] Pasted piece from clipboard.");
}

// =============================================================
//  Dirty モデル
// =============================================================
void StageEditorController::EnsurePieceIdsAndBaseline()
{
    if (!m_baselineCaptured) {
        // objects ファイルの SPAWN / GOAL からマーカーを作る(baseline に入れて「追加」扱いにしない)。
        EnsureObjectMarkersCreated();
        m_objectsBaseline = m_owner.m_stageObjects;
        m_objectsBaselineCaptured = true;
    }
    // 編集ピースはコンポーネントが Play/Stop/Reset/Undo で作り直され id が安定しないため、
    // ここでは扱わない(Hierarchy では gridCoord ベースの表示名にする)。Plain のみ id 管理。
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.placement.isEditable || !r.component) {
            continue;
        }
        if (m_pieceIds.find(r.component) == m_pieceIds.end()) {
            const int id = m_nextPieceId++;
            m_pieceIds[r.component] = id;
            if (!m_baselineCaptured) {
                // 初回 Draw = ロード直後。ここまでに載っている Plain ピースを baseline とする。
                m_baseline[id] = r.placement;
            }
            // StageLayout から復元したリスポーンゾーンは isRespawnZone だけが本体に残っているため、
            // ここで m_pieceMarkers(エディタ側のブックキーピング)を合わせておく
            // (PlayerSpawn/Goal は現状ファイルへ保存していないため、ここでは復元できない)。
            if (r.placement.isRespawnZone) {
                m_pieceMarkers[id] = MarkerKind::RespawnZone;
            }
        }
        const int id = m_pieceIds[r.component];
        const auto mit = m_pieceMarkers.find(id);
        const bool isMarkerPiece = (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None);
        EnsurePieceAutoName(id, r.placement.type, /*editable=*/false, isMarkerPiece);
    }
    if (!m_baselineCaptured) {
        // 編集壁(isEditable=true、F で穴を開けられる壁)の無編集状態も控えておく。Reset の復元先。
        m_baselineEditablePieces = m_owner.CaptureEditablePieces();
    }
    m_baselineCaptured = true;

    // 全 Plain ピースに id が付いた後で、サイドカー(グループ / カスタム名)を 1 回だけ読む。
    if (!m_hierarchyLoaded) {
        m_hierarchyLoaded = true;
        LoadStageHierarchyFile();
        m_savedHierarchySignature = BuildHierarchySignature();   // 未保存の判定の基準
    }
}

void StageEditorController::EnsurePieceAutoName(int id, BuildingType type, bool editable, bool isMarkerPiece)
{
    if (id == 0 || isMarkerPiece) {
        return;   // マーカーは MarkerName をそのまま使う
    }
    if (m_pieceAutoNames.find(id) != m_pieceAutoNames.end()) {
        return;   // 一度確定した番号は動かさない
    }
    const char* base = nullptr;
    switch (type) {
    case BuildingType::Wall:   base = editable ? U8(u8"編集壁")   : U8(u8"壁");   break;
    case BuildingType::Floor:  base = editable ? U8(u8"編集床")   : U8(u8"床");   break;
    case BuildingType::Stairs: base = editable ? U8(u8"編集階段") : U8(u8"階段"); break;
    default:                   base = U8(u8"ピース"); break;
    }
    const int key = static_cast<int>(type) * 2 + (editable ? 1 : 0);
    const int n = ++m_autoNameCounters[key];
    m_pieceAutoNames[id] = std::string(base) + " " + std::to_string(n);
}

std::string StageEditorController::PieceDisplayName(int id) const
{
    const auto cit = m_pieceNames.find(id);
    if (cit != m_pieceNames.end() && !cit->second.empty()) {
        return cit->second;
    }
    const auto mit = m_pieceMarkers.find(id);
    if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) {
        return MarkerName(mit->second);
    }
    const auto ait = m_pieceAutoNames.find(id);
    if (ait != m_pieceAutoNames.end()) {
        return ait->second;
    }
    return "Piece " + std::to_string(id);
}

int StageEditorController::PieceId(BuildingPieceComponent* piece) const
{
    const auto it = m_pieceIds.find(piece);
    return (it == m_pieceIds.end()) ? 0 : it->second;
}

int StageEditorController::ForgetPieceForBreak(BuildingPieceComponent* piece)
{
    const int id = PieceId(piece);
    m_pieceIds.erase(piece);
    if (m_selected == piece) {
        m_selected = nullptr;
    }
    return id;
}

void StageEditorController::AdoptRestoredPiece(BuildingPieceComponent* piece, int id)
{
    if (!piece || id == 0) {
        return;
    }
    if (PieceById(id)) {
        m_owner.RemoveStagePiece(piece);   // 控え(Undo など)から先に作り直されていた
        return;
    }
    m_pieceIds[piece] = id;
}

BuildingPieceComponent* StageEditorController::PieceById(int id) const
{
    if (id == 0) {
        return nullptr;
    }
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && PieceId(const_cast<BuildingPieceComponent*>(r.component)) == id) {
            return r.component;
        }
    }
    return nullptr;
}

// =============================================================
//  グループ(空の親オブジェクト)
// =============================================================
StageEditorController::SceneGroup* StageEditorController::FindGroup(int groupId)
{
    for (SceneGroup& g : m_groups) {
        if (g.id == groupId) return &g;
    }
    return nullptr;
}
const StageEditorController::SceneGroup* StageEditorController::FindGroup(int groupId) const
{
    for (const SceneGroup& g : m_groups) {
        if (g.id == groupId) return &g;
    }
    return nullptr;
}

int StageEditorController::GroupIdOfPiece(int pieceId) const
{
    if (pieceId == 0) return 0;
    for (const SceneGroup& g : m_groups) {
        for (int c : g.childIds) {
            if (c == pieceId) return g.id;
        }
    }
    return 0;
}

bool StageEditorController::IsMarked(int pieceId) const
{
    return std::find(m_markedIds.begin(), m_markedIds.end(), pieceId) != m_markedIds.end();
}
void StageEditorController::ToggleMark(int pieceId)
{
    if (pieceId == 0) return;
    const auto it = std::find(m_markedIds.begin(), m_markedIds.end(), pieceId);
    if (it == m_markedIds.end()) m_markedIds.push_back(pieceId);
    else m_markedIds.erase(it);
}
void StageEditorController::ClearMarks()
{
    m_markedIds.clear();
}

void StageEditorController::RecomputeGroupPivot(SceneGroup& g)
{
    Vector3 sum(0.0f, 0.0f, 0.0f);
    int n = 0;
    for (int cid : g.childIds) {
        if (BuildingPieceComponent* c = PieceById(cid)) {
            sum += c->GetPlacement().position;
            ++n;
        }
    }
    if (n == 0) return;
    const Vector3 avg = sum * (1.0f / static_cast<float>(n));
    const float gs = std::max(1.0f, m_owner.m_buildGridSpacing);
    // ピボットをグリッド線へ吸着(90 度回転で子がグリッドから外れないように)。
    g.pivot = Vector3(std::round(avg.x / gs) * gs, avg.y, std::round(avg.z / gs) * gs);
}

void StageEditorController::GroupMarkedPieces()
{
    // 印の付いた Plain ピースだけを対象にする(マーカー / 編集ピースは除外)。
    std::vector<int> targets;
    for (int id : m_markedIds) {
        BuildingPieceComponent* c = PieceById(id);
        if (!c || c->GetPlacement().isEditable) continue;
        const auto mit = m_pieceMarkers.find(id);
        if (mit != m_pieceMarkers.end() && mit->second != MarkerKind::None) continue;
        targets.push_back(id);
    }
    if (targets.empty()) { ClearMarks(); return; }

    PushUndo();
    m_hierarchyDirty = true;
    // 既存グループから外す。
    for (int id : targets) {
        for (SceneGroup& gg : m_groups) {
            gg.childIds.erase(std::remove(gg.childIds.begin(), gg.childIds.end(), id), gg.childIds.end());
        }
    }
    SceneGroup g;
    g.id = m_nextPieceId++;
    g.childIds = targets;
    RecomputeGroupPivot(g);
    m_pieceAutoNames[g.id] = std::string(U8(u8"グループ")) + " " + std::to_string(++m_groupNameCounter);
    const int newId = g.id;
    m_groups.push_back(std::move(g));
    // 子が居なくなったグループを掃除。
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());

    m_selected = nullptr;
    m_playerSelected = false;
    m_stageManagerSelected = false;
    m_selectedGroupId = newId;
    m_hierarchyScrollToSelection = true;
    ClearMarks();
    AddLog(std::string("[StageEditer] ") + PieceDisplayName(newId) + U8(u8" を作成(子 ")
        + std::to_string(static_cast<int>(targets.size())) + U8(u8" 個)。"));
}

void StageEditorController::UngroupGroup(int groupId)
{
    if (!FindGroup(groupId)) return;
    PushUndo();
    m_hierarchyDirty = true;
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [groupId](const SceneGroup& x) { return x.id == groupId; }), m_groups.end());
    if (m_selectedGroupId == groupId) m_selectedGroupId = 0;
    AddLog(U8(u8"[StageEditer] グループを解除しました(子ピースは残ります)。"));
}

void StageEditorController::RemovePieceFromGroup(int pieceId)
{
    if (GroupIdOfPiece(pieceId) == 0) return;
    PushUndo();
    m_hierarchyDirty = true;
    for (SceneGroup& g : m_groups) {
        g.childIds.erase(std::remove(g.childIds.begin(), g.childIds.end(), pieceId), g.childIds.end());
    }
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
    if (m_selectedGroupId != 0 && !FindGroup(m_selectedGroupId)) m_selectedGroupId = 0;
}

void StageEditorController::MoveGroupBy(SceneGroup& g, const Vector3& delta)
{
    m_hierarchyDirty = true;   // ピボットが動く = サイドカーの GROUP 行が変わる
    g.pivot += delta;
    for (int cid : g.childIds) {
        if (BuildingPieceComponent* c = PieceById(cid)) {
            BuildingPiecePlacement p = c->GetPlacement();
            p.position += delta;
            m_owner.m_buildingManager.UpdatePiecePlacement(c, p);
            MarkChanged(c, "Group Move", "");
        }
    }
}

void StageEditorController::RotateGroupQuarters(SceneGroup& g, int deltaQuarters)
{
    const int d = ((deltaQuarters % 4) + 4) % 4;
    if (d == 0) return;
    m_hierarchyDirty = true;
    g.yawQuarterTurns = (g.yawQuarterTurns + d) % 4;
    for (int cid : g.childIds) {
        BuildingPieceComponent* c = PieceById(cid);
        if (!c) continue;
        BuildingPiecePlacement p = c->GetPlacement();
        Vector3 rel = p.position - g.pivot;
        for (int i = 0; i < d; ++i) {
            // yaw+1 の世界回転(LocalAxisWorld と同じ向き): (x,z) -> (-z, x)
            rel = Vector3(-rel.z, rel.y, rel.x);
        }
        p.position = g.pivot + rel;
        p.yawQuarterTurns = (((p.yawQuarterTurns + d) % 4) + 4) % 4;
        // 壁/床/階段それぞれの正しいスロットへハード吸着する。
        ApplyPlacement(c, p, "Group Rotate", true, false);
    }
}

void StageEditorController::PruneDeadGroupRefs()
{
    std::unordered_set<int> liveIds;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component) liveIds.insert(PieceId(r.component));
    }
    for (SceneGroup& g : m_groups) {
        g.childIds.erase(std::remove_if(g.childIds.begin(), g.childIds.end(),
            [&](int id) { return liveIds.find(id) == liveIds.end(); }), g.childIds.end());
    }
    m_groups.erase(std::remove_if(m_groups.begin(), m_groups.end(),
        [](const SceneGroup& x) { return x.childIds.empty(); }), m_groups.end());
    m_markedIds.erase(std::remove_if(m_markedIds.begin(), m_markedIds.end(),
        [&](int id) { return liveIds.find(id) == liveIds.end(); }), m_markedIds.end());
    if (m_selectedGroupId != 0 && !FindGroup(m_selectedGroupId)) m_selectedGroupId = 0;
}

void StageEditorController::LoadStageHierarchyFile(const std::string& path)
{
    const std::string fileName = path.empty() ? m_owner.GetActiveStageHierarchyFileName() : path;
    std::ifstream file(fileName);
    if (!file) {
        return;   // サイドカーが無いステージ = グループ無しで開始
    }

    // row index -> pieceId(Plain ピースを GetPieces() 順に)。
    std::vector<int> rowToId;
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (r.component && !r.placement.isEditable) {
            rowToId.push_back(PieceId(r.component));
        }
    }
    auto idOfRow = [&](int row) -> int {
        return (row >= 0 && row < static_cast<int>(rowToId.size())) ? rowToId[row] : 0;
    };

    m_groups.clear();
    std::vector<int> groupIndexToId;   // ファイル内 GROUP 出現順 -> 生成した group.id

    std::string line;
    while (std::getline(file, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        std::istringstream ss(line);
        std::string tag;
        ss >> tag;
        if (tag == "NAME") {
            int row = -1;
            ss >> row;
            std::string name;
            std::getline(ss, name);
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            const int id = idOfRow(row);
            if (id != 0 && !name.empty()) m_pieceNames[id] = name;
        }
        else if (tag == "GROUP") {
            SceneGroup g;
            int n = 0;
            ss >> g.pivot.x >> g.pivot.y >> g.pivot.z >> g.yawQuarterTurns >> n;
            g.pivot = m_owner.m_stageScale.Point(g.pivot);   // ファイルはグリッド 90 の数(ステージの倍率。2026-11-22)
            for (int i = 0; i < n; ++i) {
                int row = -1;
                if (!(ss >> row)) break;
                const int id = idOfRow(row);
                if (id != 0) g.childIds.push_back(id);
            }
            if (g.childIds.empty()) continue;
            g.id = m_nextPieceId++;
            g.yawQuarterTurns = ((g.yawQuarterTurns % 4) + 4) % 4;
            m_pieceAutoNames[g.id] = std::string(U8(u8"グループ")) + " " + std::to_string(++m_groupNameCounter);
            groupIndexToId.push_back(g.id);
            m_groups.push_back(std::move(g));
        }
        else if (tag == "GNAME") {
            int gi = -1;
            ss >> gi;
            std::string name;
            std::getline(ss, name);
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            if (gi >= 0 && gi < static_cast<int>(groupIndexToId.size()) && !name.empty()) {
                m_pieceNames[groupIndexToId[gi]] = name;
            }
        }
    }
    if (!m_groups.empty()) {
        AddLog(std::string("[StageEditer] StageHierarchy.txt: ")
            + std::to_string(m_groups.size()) + U8(u8" グループを復元。"));
    }
}

void StageEditorController::WriteStageHierarchyFile(const std::vector<int>& rowToId, const std::string& path) const
{
    const std::string fileName = path.empty() ? m_owner.GetActiveStageHierarchyFileName() : path;

    // id -> row index。
    std::unordered_map<int, int> idToRow;
    for (int i = 0; i < static_cast<int>(rowToId.size()); ++i) {
        idToRow[rowToId[i]] = i;
    }

    // 書くものが無ければファイルを消す(綺麗に保つ)。
    bool anyCustomName = false;
    for (const auto& kv : m_pieceNames) {
        if (idToRow.count(kv.first) && !kv.second.empty()) { anyCustomName = true; break; }
    }
    // グループのカスタム名も見る。
    for (const SceneGroup& g : m_groups) {
        if (m_pieceNames.count(g.id)) { anyCustomName = true; break; }
    }
    if (m_groups.empty() && !anyCustomName) {
        std::error_code ec;
        std::filesystem::remove(fileName, ec);
        return;
    }

    std::ofstream file(fileName);
    if (!file) return;
    file << "VERSION 1\n";

    // ピースのカスタム名。
    for (const auto& kv : m_pieceNames) {
        const auto it = idToRow.find(kv.first);
        if (it == idToRow.end() || kv.second.empty()) continue;
        file << "NAME " << it->second << ' ' << kv.second << '\n';
    }

    // グループ(pivot / yaw / 子 row index)。子は idToRow に残っているものだけ。
    int gi = 0;
    for (const SceneGroup& g : m_groups) {
        std::vector<int> rows;
        for (int cid : g.childIds) {
            const auto it = idToRow.find(cid);
            if (it != idToRow.end()) rows.push_back(it->second);
        }
        if (rows.empty()) continue;
        const Vector3 pivotInFile = m_owner.m_stageScale.Inverse().Point(g.pivot);   // ファイルはグリッド 90 の数
        file << "GROUP " << pivotInFile.x << ' ' << pivotInFile.y << ' ' << pivotInFile.z << ' '
            << g.yawQuarterTurns << ' ' << rows.size();
        for (int r : rows) file << ' ' << r;
        file << '\n';
        const auto nit = m_pieceNames.find(g.id);
        if (nit != m_pieceNames.end() && !nit->second.empty()) {
            file << "GNAME " << gi << ' ' << nit->second << '\n';
        }
        ++gi;
    }
}


// =============================================================
bool StageEditorController::TryEdgeSnap(
    BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const
{
    // Wall / Floor / Stairs のいずれも、隣の面へ寄せられるようにする。
    if (placement.type != BuildingType::Wall
        && placement.type != BuildingType::Floor
        && placement.type != BuildingType::Stairs) {
        return false;
    }
    float shx = 0.0f, shy = 0.0f, shz = 0.0f;
    PieceHalfExtent(placement, shx, shy, shz);

    bool snapped = false;
    std::string target;

    // X / Z 各軸で最も近い相手面へ寄せる。
    for (int axis = 0; axis < 2; ++axis) {
        float bestGap = m_edgeSnapDist;
        float bestNewCenter = (axis == 0) ? placement.position.x : placement.position.z;
        const BuildingPieceComponent* bestOther = nullptr;
        const float selfHalf = (axis == 0) ? shx : shz;
        const float selfCenter = (axis == 0) ? placement.position.x : placement.position.z;
        // もう片方の軸で重なっている相手だけを対象にする。
        const float selfPerpHalf = (axis == 0) ? shz : shx;
        const float selfPerpCenter = (axis == 0) ? placement.position.z : placement.position.x;

        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.placement.isEditable || !r.component || r.component == self) {
                continue;
            }
            // 見えないリスポーンゾーンの面へ、壁や床(や他のゾーン)が吸い付かないようにする。
            if (r.placement.isRespawnZone) {
                continue;
            }
            if (r.placement.type != BuildingType::Wall
                && r.placement.type != BuildingType::Floor
                && r.placement.type != BuildingType::Stairs) {
                continue;
            }
            float ohx = 0.0f, ohy = 0.0f, ohz = 0.0f;
            PieceHalfExtent(r.placement, ohx, ohy, ohz);
            const float otherHalf = (axis == 0) ? ohx : ohz;
            const float otherCenter = (axis == 0) ? r.placement.position.x : r.placement.position.z;
            const float otherPerpHalf = (axis == 0) ? ohz : ohx;
            const float otherPerpCenter = (axis == 0) ? r.placement.position.z : r.placement.position.x;

            // 垂直方向(Y)が離れていれば対象外。
            if (std::abs(placement.position.y - r.placement.position.y) > (shy + ohy + 4.0f)) {
                continue;
            }
            // 直交軸で重なっていなければ対象外。
            if (std::abs(selfPerpCenter - otherPerpCenter) > (selfPerpHalf + otherPerpHalf + 1.0f)) {
                continue;
            }

            // 4 通りの面合わせ(自 +面 to 相手 -面 / 自 -面 to 相手 +面 / 同面同士)を試す。
            const float selfPlus = selfCenter + selfHalf;
            const float selfMinus = selfCenter - selfHalf;
            const float otherPlus = otherCenter + otherHalf;
            const float otherMinus = otherCenter - otherHalf;
            const float candidates[4][2] = {
                { selfPlus, otherMinus },   // 自の右面を相手の左面へ
                { selfMinus, otherPlus },   // 自の左面を相手の右面へ
                { selfPlus, otherPlus },    // 面を揃える
                { selfMinus, otherMinus },
            };
            for (const auto& cand : candidates) {
                const float gap = std::abs(cand[0] - cand[1]);
                if (gap < bestGap) {
                    bestGap = gap;
                    bestNewCenter = selfCenter + (cand[1] - cand[0]);
                    bestOther = r.component;
                }
            }
        }

        if (bestOther) {
            if (axis == 0) {
                placement.position.x = bestNewCenter;
            }
            else {
                placement.position.z = bestNewCenter;
            }
            snapped = true;
            const auto it = m_pieceIds.find(bestOther);
            const int oid = (it != m_pieceIds.end()) ? it->second : 0;
            target = ScriptPieceName(oid) + ((axis == 0) ? " on X" : " on Z");
        }
    }

    if (snapped) {
        reason = "Edge Snap: aligned to " + target;
    }
    return snapped;
}

// =============================================================
//  F10: カメラ位置・向きの SceneView 可視化
// =============================================================
bool StageEditorController::GetGameCameraPose(Vector3& eye, Vector3& forward, float& fovY, float& aspect) const
{
    if (!m_owner.m_tpsCamera) {
        return false;
    }
    eye = m_owner.m_tpsCamera->GetPosition();
    const Vector3 look = m_owner.m_tpsCamera->GetLookat();
    forward = look - eye;
    const float len = forward.Length();
    if (len < 0.001f) {
        return false;
    }
    forward /= len;
    fovY = DirectX::XMConvertToRadians(CameraFov::GetDegrees());   // system/camera.cpp と同じ(演出のズーム込み)
    const float w = static_cast<float>(Application::GetWidth());
    const float h = static_cast<float>(Application::GetHeight());
    aspect = (h > 0.0f) ? (w / h) : (16.0f / 9.0f);
    return true;
}

void StageEditorController::DrawCameraGizmo() const
{
    if (!m_showCameraGizmo) {
        return;
    }
    Vector3 eye, forward;
    float fovY = 0.0f, aspect = 1.0f;
    if (!GetGameCameraPose(eye, forward, fovY, aspect)) {
        return;
    }

    Vector3 up(0.0f, 1.0f, 0.0f);
    Vector3 right = forward.Cross(up);
    if (right.LengthSquared() < 1e-5f) {
        right = Vector3(1.0f, 0.0f, 0.0f);
    }
    right.Normalize();
    up = right.Cross(forward);
    up.Normalize();

    const float nearD = 40.0f;
    const float farD = 1400.0f;
    const float tanY = std::tan(fovY * 0.5f);
    auto cornerAt = [&](float dist, int sx, int sy) -> Vector3 {
        const float hh = tanY * dist;
        const float hw = hh * aspect;
        return eye + forward * dist + right * (hw * static_cast<float>(sx)) + up * (hh * static_cast<float>(sy));
    };

    auto line = [](const Vector3& a, const Vector3& b, float w, const Color& col) {
        Segment s(a, b);
        s.SetWidth(w);
        s.Draw(Matrix4x4::Identity, col);
    };

    const Color frustumCol(0.35f, 0.85f, 1.0f, 0.85f);
    const Color dirCol(1.0f, 0.8f, 0.15f, 1.0f);

    const Vector3 n0 = cornerAt(nearD, -1, -1), n1 = cornerAt(nearD, 1, -1);
    const Vector3 n2 = cornerAt(nearD, 1, 1), n3 = cornerAt(nearD, -1, 1);
    const Vector3 f0 = cornerAt(farD, -1, -1), f1 = cornerAt(farD, 1, -1);
    const Vector3 f2 = cornerAt(farD, 1, 1), f3 = cornerAt(farD, -1, 1);

    line(n0, n1, 1.6f, frustumCol); line(n1, n2, 1.6f, frustumCol);
    line(n2, n3, 1.6f, frustumCol); line(n3, n0, 1.6f, frustumCol);
    line(f0, f1, 1.6f, frustumCol); line(f1, f2, 1.6f, frustumCol);
    line(f2, f3, 1.6f, frustumCol); line(f3, f0, 1.6f, frustumCol);
    line(n0, f0, 1.6f, frustumCol); line(n1, f1, 1.6f, frustumCol);
    line(n2, f2, 1.6f, frustumCol); line(n3, f3, 1.6f, frustumCol);

    // カメラ位置の小さな箱 + 向きベクトル。
    const float s = 14.0f;
    const Vector3 bx[8] = {
        eye + right * -s + up * -s + forward * -s, eye + right * s + up * -s + forward * -s,
        eye + right * s + up * s + forward * -s,   eye + right * -s + up * s + forward * -s,
        eye + right * -s + up * -s + forward * s,  eye + right * s + up * -s + forward * s,
        eye + right * s + up * s + forward * s,    eye + right * -s + up * s + forward * s,
    };
    const int be[12][2] = { {0,1},{1,2},{2,3},{3,0},{4,5},{5,6},{6,7},{7,4},{0,4},{1,5},{2,6},{3,7} };
    for (const auto& e : be) {
        line(bx[e[0]], bx[e[1]], 1.8f, dirCol);
    }
    line(eye, eye + forward * 400.0f, 2.4f, dirCol);
}

// =============================================================
//  F11: ステージチェック
// =============================================================
const char* StageEditorController::MarkerName(MarkerKind kind)
{
    switch (kind) {
    case MarkerKind::PlayerSpawn:  return "PlayerSpawn";
    case MarkerKind::Goal:         return "Goal";
    case MarkerKind::RespawnZone:  return "RespawnZone";
    default:                       return "None";
    }
}

void StageEditorController::PaletteAddMarker(MarkerKind kind)
{
    PushUndo();
    // マーカーは小さな床ピースとして生成し、m_pieceMarkers で種別を持つ。
    BuildingPiecePlacement p;
    p.type = BuildingType::Floor;
    p.isEditable = false;
    p.isFixedGeometry = true;
    p.isMarker = true;   // 参照点。歩ける面としては扱わない。
    p.yawQuarterTurns = 0;
    const float g = std::max(1.0f, m_owner.m_buildGridSpacing);
    p.gridSize = g;

    if (kind == MarkerKind::RespawnZone) {
        // リスポーンゾーンは PlayerSpawn/Goal より大きい範囲(3x2x3マス)で始める。
        // 復活地点(respawnPoint)は範囲の底面中央を既定値にし、Inspector で個別に動かせる。
        p.isRespawnZone = true;
        p.size = Vector3(g * 3.0f, g * 2.0f, g * 3.0f);
        p.wallThickness = p.size.y;
        Vector3 pos = m_camera.target;
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        pos.y = p.size.y * 0.5f;
        p.position = pos;
        p.respawnPoint = Vector3(pos.x, 8.0f, pos.z);
    }
    else {
        p.size = Vector3(g * 0.5f, 12.0f, g * 0.5f);
        p.wallThickness = 12.0f;
        Vector3 pos = m_camera.target;
        pos.x = (std::floor(pos.x / g) + 0.5f) * g;
        pos.z = (std::floor(pos.z / g) + 0.5f) * g;
        // PlayerSpawn / Goal が重ならないよう種別ごとに 1 セルずらす。
        if (kind == MarkerKind::Goal) {
            pos.x += g;
        }
        pos.y = p.size.y * 0.5f;
        p.position = pos;
    }

    BuildingPieceComponent* created = m_owner.CreateStagePiece(p);
    if (!created) {
        AddLog(StageIssue::Level::Warning, "[StageEditer] Marker add failed.");
        return;
    }
    const int id = m_nextPieceId++;
    m_pieceIds[created] = id;
    m_pieceMarkers[id] = kind;
    m_changeMeta[id] = { "Object Palette", "" };
    m_selected = created;
    AddLog(std::string("[StageEditer] Added marker ") + MarkerName(kind) + ".");
}

void StageEditorController::PushMarkerOverridesToGame() const
{
    bool hasSpawn = false;
    bool hasGoal = false;
    Vector3 spawnPos(0.0f, 0.0f, 0.0f);
    Vector3 goalPos(0.0f, 0.0f, 0.0f);

    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component) {
            continue;
        }
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit == m_pieceMarkers.end() || mit->second == MarkerKind::None) {
            continue;
        }
        const Vector3 c = r.placement.position;
        // 床上面(マーカーは薄い床ピース)を基準の Y にする。
        const Vector3 world(c.x, c.y + r.placement.size.y * 0.5f, c.z);
        if (mit->second == MarkerKind::PlayerSpawn) {
            hasSpawn = true;
            spawnPos = world;
        }
        else if (mit->second == MarkerKind::Goal) {
            hasGoal = true;
            goalPos = world;
        }
    }

    m_owner.SetEditorPlayOverrides(hasSpawn, spawnPos, hasGoal, goalPos);
}

BuildingPieceComponent* StageEditorController::FindGoalMarkerPiece() const
{
    for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
        if (!r.component || !r.gameObject || r.gameObject->IsDestroyRequested()) {
            continue;
        }
        const auto mit = m_pieceMarkers.find(PieceId(r.component));
        if (mit != m_pieceMarkers.end() && mit->second == MarkerKind::Goal) {
            return r.component;
        }
    }
    return nullptr;
}

void StageEditorController::SyncGoalFlagToMarker() const
{
    const BuildingPieceComponent* goal = FindGoalMarkerPiece();
    if (!goal) {
        return;
    }
    // 足場の上面 = ゴールの足元(PushMarkerOverridesToGame と同じ基準)。
    const BuildingPiecePlacement& p = goal->GetPlacement();
    m_owner.MoveGoalFlagTo(Vector3(p.position.x, p.position.y + p.size.y * 0.5f, p.position.z));
}


