// -----------------------------
//  壁の編集(3x3のマス選択・適用・やり直し)と、カーソルが指しているピースの探索。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

// -----------------------------
//  画面中央カーソル(カメラの向き)が指している編集可能な壁を探す。
//  「Fキーで実際に編集を開始できる対象」と「Fキー案内を表示する対象」を
//  必ず一致させるため、TryBeginWallEditと編集プロンプト表示の両方から使う。
// -----------------------------
BuildingPieceRecord* GameScene::FindEditableWallUnderCursor()
{
    if (!m_playerObject) {
        return nullptr;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.6f);
    const float editReach = GetScaledEditDistance() + m_buildGridSpacing * 0.5f;
    return m_buildingManager.FindEditableWallInFront(
        playerPosition,
        forward,
        editReach,
        lateralRange);
}

// -----------------------------
//  今持っている建築の種類(建築中だけ。素手・ステージ作成モードは false)。
//  編集・こわすの相手を探す時、この種類のピースは開けた穴も含めた3×3の全体で当てる(2026-11-25 依頼者)。
// -----------------------------
bool GameScene::TryGetHeldBuildType(BuildingType& outType) const
{
    if (!m_isBuildingMode || m_isCreateStageMode) {
        return false;
    }
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor:
        outType = BuildingType::Floor;
        return true;
    case BuildPieceMode::PlainStairs:
        outType = BuildingType::Stairs;
        return true;
    case BuildPieceMode::EditableWall:
    case BuildPieceMode::PlainWall:
        outType = BuildingType::Wall;
        return true;
    default:
        return false;
    }
}

BuildingPieceRecord* GameScene::FindEditablePieceUnderCursor()
{
    const Vector3 cameraPosition = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float editReach = m_tpsCameraDistance + GetScaledEditDistance() + m_buildGridSpacing * 0.5f;
    BuildingType heldType = BuildingType::Wall;
    const bool holding = TryGetHeldBuildType(heldType);

    return m_buildingManager.FindEditablePieceAlongRay(
        cameraPosition,
        aimDirection,
        editReach,
        holding,
        heldType);
}

// -----------------------------
//  画面中央カーソル(ピッチ込みの3D方向)が指している破壊可能なピースを探す。
//  カメラ位置からの3D Rayを使うため、上下(頭上/足元)のFloor・Stairsも
//  Wallと同様に対象になる。
// -----------------------------
const BuildingPieceRecord* GameScene::FindDestructiblePieceUnderCursor() const
{
    const Vector3 cameraPosition = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.5f);
    BuildingType heldType = BuildingType::Wall;
    const bool holding = TryGetHeldBuildType(heldType);

    return m_buildingManager.FindDestructiblePieceAlongRay(
        cameraPosition,
        aimDirection,
        GetScaledBuildMaxDistance(),
        lateralRange,
        holding,
        heldType);
}

// -----------------------------
//  カーソルが指す破壊可能ピースを1つ破壊する(Xキーから呼ぶ)。
// -----------------------------
bool GameScene::TryDestroyPieceUnderCursor()
{
    const BuildingPieceRecord* target = FindDestructiblePieceUnderCursor();
    if (!target) {
        return false;
    }

    const BuildingType type = target->placement.type;
    const BuildingGridCoord gridCoord = target->placement.gridCoord;

    // 「壊せる」印のステージのピース(編集できない物)は、やり直し・エディタの Stop で作り直せるよう控えておく
    // (編集できる物は RestoreEditablePiecesTo が作り直す。docs/動く壁に乗る_仕様書.md §3)。
    BrokenStagePiece broken;
    BuildingPieceComponent* targetComponent = target->component;
    const bool keepForRestore = target->placement.isFixedGeometry && target->placement.isBreakable
        && !target->placement.isEditable && targetComponent && !targetComponent->IsPlayerPlaced();
    if (keepForRestore) {
        broken.placement = target->placement;
        if (m_editor) {
            broken.editorId = m_editor->ForgetPieceForBreak(targetComponent);
        }
    }

    if (!DestroyPieceWithFeedback(type, gridCoord)) {
        if (keepForRestore && m_editor && broken.editorId != 0) {
            m_editor->AdoptRestoredPiece(targetComponent, broken.editorId);   // 壊せなかったので番号を戻す
        }
        return false;
    }
    if (keepForRestore) {
        m_brokenStagePieces.push_back(broken);
    }

    SoundManager::PlaySE(SeId::Destroy);
    return true;
}

bool GameScene::DestroyPieceWithFeedback(BuildingType type, const BuildingGridCoord& gridCoord)
{
    const std::size_t before = m_buildingManager.GetPieces().size();
    if (!m_buildingManager.DestroyPieceAtGrid(type, gridCoord)) {
        return false;
    }
    // 壊した1つより多く減った = 上に載っていた物も支えが無くなって崩れた(編集なら崩れないことの気づき)。
    if (m_buildingManager.GetPieces().size() + 1 < before && m_gameState == GameState::Playing && !m_isCreateStageMode) {
        ShowStageWarning(kDestroyCollapseWarning);
    }
    m_lessonDestroyed = true;   // 練習の destroy:any(X で壊した。2026-11-26)
    RefreshWallPreview();
    return true;
}

// -----------------------------
//  X でこわせなかった時: 照準の先にステージのピースがあれば、こわせない理由を出す
//  (docs/できない理由とゴール矢印_仕様書.md §2)。何も無い所なら何もしない。
// -----------------------------
void GameScene::NotifyDestroyDenied()
{
    if (m_gameState != GameState::Playing || m_isCreateStageMode) {
        return;
    }
    const Vector3 cameraPosition = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const BuildingPieceRecord* hit = m_buildingManager.FindPieceAlongRay(cameraPosition, CalculateCursorAimDirection(), GetScaledBuildMaxDistance(), true);
    // プレイヤーが建てた物(階段など)は対象外。ステージのピース(固定の形)の時だけ知らせる。
    if (!hit || hit->placement.isRespawnZone || !hit->placement.isFixedGeometry
        || (hit->component && hit->component->IsPlayerPlaced())) {
        return;
    }
    // 木目の(編集できる)ステージの壁・床は、編集すればよいことも伝える。
    ShowStageWarning(hit->placement.isEditable ? kDestroyDenyStageEditable : kDestroyDenyStage);
    SoundManager::PlaySE(SeId::BuildDenied);
}

// -----------------------------
//  F で編集を始められなかった時: 照準の先(編集距離の中)に編集できないピースがあれば、理由を出す(§1.3)。
// -----------------------------
void GameScene::NotifyEditBeginDenied()
{
    if (m_gameState != GameState::Playing || m_isCreateStageMode) {
        return;
    }
    const Vector3 cameraPosition = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const float editReach = m_tpsCameraDistance + GetScaledEditDistance() + m_buildGridSpacing * 0.5f;
    const BuildingPieceRecord* hit = m_buildingManager.FindPieceAlongRay(cameraPosition, CalculateCursorAimDirection(), editReach, true);
    if (!hit || hit->placement.isRespawnZone || hit->placement.isEditable) {
        return;
    }
    const char* text = (hit->placement.type == BuildingType::Stairs) ? kEditBeginDenyStairs
        : (hit->placement.type == BuildingType::Floor) ? kEditBeginDenyFloor : kEditBeginDenyWall;
    ShowStageWarning(text);
    SoundManager::PlaySE(SeId::BuildDenied);
}

bool GameScene::TryBeginWallEdit()
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPieceRecord* targetRecord = FindEditablePieceUnderCursor();
    if (!targetRecord || !targetRecord->component) {
        m_lastEditMessage = "No Editable Piece";
        return false;
    }

    // 建築中に始めた編集は、プレイヤーの操作で終わった時に建築中へ戻す(2026-11-11 依頼者確定。キーボードも同じ)。
    m_resumeBuildAfterEdit = m_isBuildingMode && !m_isCreateStageMode;
    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }
    m_isWallEditMode = true;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = targetRecord->component;
    m_lastEditMessage.clear();
    SetupEditSelectionFromTarget();

    if (GameSettings::GetInstance().IsFortniteEditView()) {
        // 編集の視点「Fortnite」(初め。2026-11-19 依頼者確定): カメラは止めず、マウス・右スティックで今までどおり回る。
        // マスは画面の真ん中の照準で選ぶので、カーソルは動かさない(照準の当たっているマスから選び始める)。
        m_padEditCursorActive = false;
        TryGetEditCellFromAim(m_hoveredEditCell);
    }
    else {
        // 編集の視点「カーソル」(11/18 までの作り): カメラを止めてカーソルでマスを選ぶ。
        if (m_tpsCamera) {
            m_tpsCamera->SetMouseLookEnabled(false);
        }
        // 編集開始時のカーソルは、どの壁を編集する場合も必ず3x3マスの真ん中
        // (index 4)になるようにする。実際のマウスカーソルを対象壁の中心の
        // 画面座標へ動かし、次フレーム以降のTryGetEditCellFromAimも自然に
        // 真ん中を指すようにする。
        m_hoveredEditCell = (targetRecord->placement.type == BuildingType::Floor) ? 0 : 4;
        CenterMouseCursorOnWall(targetRecord->component->GetPlacement());
    }

    UpdateEditPatternBodyParams();
    RefreshEditOverlay();
    return true;
}

// -----------------------------
//  対象壁の中心(ワールド座標)を現在のCameraで画面座標へ投影し、
//  実際のマウスカーソルをそこへ移動させる。壁が画面外にある場合は何もしない。
// -----------------------------
void GameScene::CenterMouseCursorOnWall(const BuildingPiecePlacement& placement) const
{
    // エディタ Play 中は GameView パネル基準、通常は実画面基準。
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);

    const DirectX::XMVECTOR worldCenter = DirectX::XMVectorSet(
        placement.position.x, placement.position.y, placement.position.z, 1.0f);
    const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
        worldCenter,
        0.0f, 0.0f,
        vpW, vpH,
        0.0f, 1.0f,
        projection, view, DirectX::XMMatrixIdentity());

    Vector3 screenPos{};
    DirectX::XMStoreFloat3(&screenPos, projected);

    // コントローラーの仮のカーソルも、始めは画面の真ん中(壁が見えていれば壁の中心)に置く。
    m_padEditCursorX = vpX + vpW * 0.5f;
    m_padEditCursorY = vpY + vpH * 0.5f;
    m_padEditCursorActive = GamepadInput::GetInstance().IsLastUsedPad();

    if (screenPos.x < 0.0f || screenPos.x > vpW
        || screenPos.y < 0.0f || screenPos.y > vpH) {
        // 壁の中心が画面外(カメラの裏側等)の場合は、無理にカーソルを動かさない。
        return;
    }
    m_padEditCursorX = screenPos.x + vpX;
    m_padEditCursorY = screenPos.y + vpY;

    // パネル原点を足してウィンドウクライアント座標へ戻す。
    POINT clientPoint{
        static_cast<LONG>(screenPos.x + vpX),
        static_cast<LONG>(screenPos.y + vpY) };
    ClientToScreen(Application::GetWindow(), &clientPoint);
    if (!CDirectInput::IsAutomationLaunch()) {   // 自走検証中は依頼者のマウスを動かさない
        SetCursorPos(clientPoint.x, clientPoint.y);
    }
}

// -----------------------------
//  編集中に右スティックで仮のカーソルを動かす(docs/コントローラー対応_仕様書.md §2.1)。
//  マウスが動いたら本物のカーソルへ戻す。
// -----------------------------
void GameScene::UpdatePadEditCursor()
{
    if (GameSettings::GetInstance().IsFortniteEditView()) {
        // 編集の視点「Fortnite」: 右スティックはカメラを回す(仮のカーソルは使わない)。
        m_padEditCursorActive = false;
        return;
    }
    const auto& pad = GamepadInput::GetInstance();
    const auto& input = CDirectInput::GetInstance();
    if (input.GetMouseMoveX() != 0 || input.GetMouseMoveY() != 0) {
        m_padEditCursorActive = false;
    }
    const float x = pad.GetRightX();
    const float y = pad.GetRightY();
    if (x == 0.0f && y == 0.0f) {
        return;
    }
    if (!m_padEditCursorActive) {
        // マウスからコントローラーへ持ち替えた時は、今のマウスの位置から動かし始める。
        m_padEditCursorX = static_cast<float>(input.GetMousePosX());
        m_padEditCursorY = static_cast<float>(input.GetMousePosY());
        m_padEditCursorActive = true;
    }
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);
    // 一番奥まで倒すと、1秒で画面の高さの 1.1 倍ほど動く(感度 100% の時)。少し倒すと細かく動くよう倒した量を2乗するが、
    // 横と縦を別々に2乗すると円を描いても動きがひし形になる(斜めが遅く、向きが縦横に寄る)ので、向きはそのまま量だけ2乗する
    // (2026-11-11 依頼者指摘「綺麗な円を描くように操作できない」)。感度は視点とは別の「編集感度」(横と縦)。
    const auto& settings = GameSettings::GetInstance();
    const float baseSpeed = vpH * kPadEditCursorScreensPerSecond * m_cameraFrameSeconds;
    const float speedX = baseSpeed * static_cast<float>(settings.GetEditSensitivityXPercent()) / 100.0f;
    const float speedY = baseSpeed * static_cast<float>(settings.GetEditSensitivityYPercent()) / 100.0f;
    const float amount = std::min(1.0f, std::sqrt(x * x + y * y));
    m_padEditCursorX = std::clamp(m_padEditCursorX + x * amount * speedX, vpX, vpX + vpW);
    m_padEditCursorY = std::clamp(m_padEditCursorY - y * amount * speedY, vpY, vpY + vpH);
}

void GameScene::FinishWallEditByPlayer()
{
    const bool resume = m_resumeBuildAfterEdit;
    CancelWallEdit();
    if (resume && m_gameState == GameState::Playing && !m_isDying) {
        ActivateBuildPieceMode(m_buildPieceMode);
    }
}

void GameScene::CancelWallEdit()
{
    m_resumeBuildAfterEdit = false;
    if (m_editTargetWallComponent) {
        m_editTargetWallComponent->SetEditOverlayVisible(false);
    }

    m_isWallEditMode = false;
    m_isSelectingEditCells = false;
    m_editDragRemoves = false;
    m_editTargetWallComponent = nullptr;
    m_hoveredEditCell = -1;
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(true);
    }
    m_editStartCells.fill(false);
    ResetEditSelection();
}

void GameScene::SetupEditSelectionFromTarget()
{
    // 今開いている穴を「選んである」状態で始める。なぞったマスはここに足される
    // (もう一度編集しても前の穴が戻らないように。docs/練習場と編集の直し_仕様書.md §2.1)。
    m_editStartCells.fill(false);
    if (m_editTargetWallComponent) {
        const BuildingPiecePlacement& placement = m_editTargetWallComponent->GetPlacement();
        if (placement.type == BuildingType::Floor) {
            for (std::size_t i = 0; i < placement.floorCells.size(); ++i) {
                m_editStartCells[i] = !placement.floorCells[i];
            }
        }
        else {
            for (std::size_t i = 0; i < placement.wallCells.size(); ++i) {
                m_editStartCells[i] = !placement.wallCells[i];
            }
        }
    }
    m_editPatternIndex[0] = m_editPatternIndex[1] = -1;
    m_editDragRemoves = false;
    ResetEditSelection();
    // 練習のやることリストの edit:start。
    m_lessonEditStarted = true;
}

void GameScene::ResetEditSelection()
{
    m_selectedEditCells = m_editStartCells;
}

void GameScene::ClearEditSelection()
{
    m_selectedEditCells.fill(false);
}

bool GameScene::IsEditSelectionChanged() const
{
    const int cells = (GetEditTargetKindIndex() == 1) ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
    for (int i = 0; i < cells; ++i) {
        if (m_selectedEditCells[static_cast<std::size_t>(i)] != m_editStartCells[static_cast<std::size_t>(i)]) {
            return true;
        }
    }
    return false;
}

void GameScene::ConfirmOrExitWallEdit()
{
    if (!m_isWallEditMode) {
        return;
    }
    if (!IsEditSelectionChanged()) {
        FinishWallEditByPlayer();
        return;
    }
    if (ApplySelectedEditPattern()) {
        FinishWallEditByPlayer();
        return;
    }
    // 決められない形: 理由を知らせて、編集は続ける(選び方はそのまま。直してもう一度決められる)。
    NotifyEditPatternDenied();
}

void GameScene::RefreshEditOverlay()
{
    if (!m_editTargetWallComponent) {
        return;
    }

    m_editTargetWallComponent->SetEditOverlayVisible(m_isWallEditMode);
    m_editTargetWallComponent->SetSelectedEditCells(m_selectedEditCells);
}

void GameScene::SelectCurrentEditCell()
{
    int cellIndex = -1;
    if (!TryGetEditCellFromAim(cellIndex)) {
        m_hoveredEditCell = -1;
        return;
    }

    m_hoveredEditCell = cellIndex;
    ApplyEditDragCell(cellIndex);
}

void GameScene::BeginEditDrag(int startCell)
{
    // 押し始めたマスで、足すなぞりか外すなぞりかを決める(選んであるマスから始めたら外す。
    // docs/練習場と編集の直し_仕様書.md §2.2)。
    m_isSelectingEditCells = true;
    m_editDragRemoves = startCell >= 0 && startCell < static_cast<int>(m_selectedEditCells.size())
        && m_selectedEditCells[static_cast<std::size_t>(startCell)];
}

void GameScene::ApplyEditDragCell(int cellIndex)
{
    if (cellIndex < 0 || cellIndex >= static_cast<int>(m_selectedEditCells.size())) {
        return;
    }
    // 「外す」なぞりなら外し、そうでなければ足す。
    const bool wantSelected = !m_editDragRemoves;
    // 選び方が変わったマスごとに、鉛筆で突く動きを重ねる（参考: Fortnite）
    if (m_selectedEditCells[cellIndex] != wantSelected && m_playerAnimationComponent) {
        m_playerAnimationComponent->PlayOverlayClip(kEditTapClipName);
    }
    m_selectedEditCells[cellIndex] = wantSelected;
}

void GameScene::FinishEditDrag()
{
    // 離した: 形が変わっていれば決定(今と同じ)。変わっていなければ何もしない。
    m_isSelectingEditCells = false;
    m_editDragRemoves = false;
    if (!IsEditSelectionChanged()) {
        return;
    }
    if (ApplySelectedEditPattern()) {
        FinishWallEditByPlayer();
        return;
    }
    // 決められない形: 理由を知らせ、選び方を始めた時(今の形)へ戻す。
    NotifyEditPatternDenied();
    m_editPatternIndex[GetEditTargetKindIndex()] = -1;
    ResetEditSelection();
    RefreshEditOverlay();
}

bool GameScene::TryGetEditCellFromAim(int& cellIndex) const
{
    cellIndex = -1;
    if (!m_editTargetWallComponent) {
        return false;
    }

    const BuildingPiecePlacement& placement = m_editTargetWallComponent->GetPlacement();

    // エディタ Play 中は GameView パネル(サブ矩形・別アスペクト)基準、通常は実画面基準。
    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);

    // 編集の視点「Fortnite」は画面の真ん中の照準で狙う(2026-11-19)。
    // 「カーソル」は、コントローラーなら右スティックで動かす仮のカーソル、マウスならマウスのカーソルで狙う。
    const bool aimAtCenter = GameSettings::GetInstance().IsFortniteEditView();
    const float mouseX = aimAtCenter ? vpW * 0.5f
        : (m_padEditCursorActive ? m_padEditCursorX
            : static_cast<float>(CDirectInput::GetInstance().GetMousePosX())) - vpX;
    const float mouseY = aimAtCenter ? vpH * 0.5f
        : (m_padEditCursorActive ? m_padEditCursorY
            : static_cast<float>(CDirectInput::GetInstance().GetMousePosY())) - vpY;
    m_debugEditMouseX = mouseX;
    m_debugEditMouseY = mouseY;
    m_debugEditPlaneHit = false;
    m_debugEditInsideWall = false;

    if (mouseX < 0.0f || mouseX > vpW || mouseY < 0.0f || mouseY > vpH) {
        return false;
    }

    const Matrix4x4 world = Matrix4x4::Identity;
    const Vector3 nearPoint = utility::UnprojectSimpleMath(
        Vector3(mouseX, mouseY, 0.0f), 0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, world);
    const Vector3 farPoint = utility::UnprojectSimpleMath(
        Vector3(mouseX, mouseY, 1.0f), 0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, world);

    Vector3 rayDirection = farPoint - nearPoint;
    if (rayDirection.LengthSquared() <= 0.000001f) {
        return false;
    }
    rayDirection.Normalize();

    if (placement.type == BuildingType::Floor) {
        if (std::abs(rayDirection.y) <= 0.000001f) {
            return false;
        }

        const float floorTopY = placement.position.y + placement.size.y * 0.5f;
        const float t = (floorTopY - nearPoint.y) / rayDirection.y;
        if (t < 0.0f) {
            return false;
        }
        m_debugEditPlaneHit = true;

        const Vector3 hitPosition = nearPoint + rayDirection * t;
        const Vector3 floorRight = RightFromForward(DirectionFromYawQuarterTurns(placement.yawQuarterTurns));
        const Vector3 floorForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
        const Vector3 toHit = hitPosition - placement.position;
        const float localX = toHit.Dot(floorRight);
        const float localZ = toHit.Dot(floorForward);
        m_debugEditLocalX = localX;
        m_debugEditLocalY = localZ;

        const float halfSize = placement.gridSize * 0.5f;
        const float cellSize = placement.gridSize * 0.5f;

        constexpr float kCellHitPadding = 3.0f;
        if (localX < -halfSize - kCellHitPadding || localX > halfSize + kCellHitPadding
            || localZ < -halfSize - kCellHitPadding || localZ > halfSize + kCellHitPadding) {
            return false;
        }
        m_debugEditInsideWall = true;

        const float clampedLocalX = std::clamp(localX, -halfSize + 0.001f, halfSize - 0.001f);
        const float clampedLocalZ = std::clamp(localZ, -halfSize + 0.001f, halfSize - 0.001f);
        const int column = std::clamp(
            static_cast<int>((clampedLocalX + halfSize) / cellSize),
            0,
            1);
        const int row = std::clamp(
            static_cast<int>((halfSize - clampedLocalZ) / cellSize),
            0,
            1);

        cellIndex = row * 2 + column;
        return true;
    }

    const Vector3 wallForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
    const float denominator = rayDirection.Dot(wallForward);
    if (std::abs(denominator) <= 0.000001f) {
        return false;
    }

    const float t = (placement.position - nearPoint).Dot(wallForward) / denominator;
    if (t < 0.0f) {
        return false;
    }
    m_debugEditPlaneHit = true;

    const Vector3 hitPosition = nearPoint + rayDirection * t;
    // セル番号は壁ローカル(見た目・当たり判定・パターン適用と同じ向き)で求める。
    // 見る側で左右を反転すると、壁の裏側から編集した時に選択表示が左右逆になる。
    const Vector3 wallRight = BuildingManager::GetWallRight(placement.yawQuarterTurns);
    const Vector3 toHit = hitPosition - placement.position;
    const float localX = toHit.Dot(wallRight);
    const float localY = toHit.y;
    m_debugEditLocalX = localX;
    m_debugEditLocalY = localY;
    const float halfSize = placement.gridSize * 0.5f;
    const float cellSize = placement.gridSize / 3.0f;
    const float halfHeight = placement.Rise() * 0.5f;   // 縦は壁の高さ(フリービルドの試しでは横より低い)
    const float cellHeight = placement.Rise() / 3.0f;

    constexpr float kCellHitPadding = 3.0f;
    if (localX < -halfSize - kCellHitPadding || localX > halfSize + kCellHitPadding
        || localY < -halfHeight - kCellHitPadding || localY > halfHeight + kCellHitPadding) {
        return false;
    }
    m_debugEditInsideWall = true;

    const float clampedLocalX = std::clamp(localX, -halfSize + 0.001f, halfSize - 0.001f);
    const float clampedLocalY = std::clamp(localY, -halfHeight + 0.001f, halfHeight - 0.001f);
    const int column = std::clamp(
        static_cast<int>((clampedLocalX + halfSize) / cellSize),
        0,
        2);
    const int row = std::clamp(
        static_cast<int>((halfHeight - clampedLocalY) / cellHeight),
        0,
        2);

    cellIndex = row * 3 + column;
    return true;
}

bool GameScene::ApplySelectedEditPattern()
{
    if (!m_editTargetWallComponent) {
        return false;
    }

    BuildingPieceComponent* editedComponent = m_editTargetWallComponent;
    BuildingPiecePlacement editedPlacement = m_editTargetWallComponent->GetPlacement();
    const bool isFloor = (editedPlacement.type == BuildingType::Floor);
    const EditPatterns::Kind kind = isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall;

    // 選んだマスを形のビットにし、EditPatterns.txt の決まりで使える形なら何でも開ける
    // (docs/編集の見直し_仕様書.md §2・§3。今までの「3つの形だけ」はやめた)。
    const std::uint16_t mask = GetSelectedEditMask();
    if (mask == 0) {
        // 選んでいるマスを全部外して決めた: 穴が開いていれば全部閉じる(右クリックの「元に戻す」と同じ)。
        // 何も開いていない物で何も選ばなかった時は、今までどおり何もしない(docs/練習場と編集の直し_仕様書.md §2.4)。
        const bool hadHoles = std::any_of(m_editStartCells.begin(), m_editStartCells.end(), [](bool on) { return on; });
        return hadHoles && ResetCurrentEditTarget();
    }
    UpdateEditPatternBodyParams();
    auto& catalog = EditPatterns::Get();
    if (!catalog.IsAllowed(kind, mask)) {
        // 全部のマスを選んだ時は、どうすればよいかも言う文にする(§2.5)。
        const std::uint16_t allMask = static_cast<std::uint16_t>((1u << (isFloor ? EditPatterns::kFloorCells : EditPatterns::kWallCells)) - 1u);
        // 壁の通れない形(窓など)は、通れないから使えないと言う(2026-11-13 依頼者確定。通れる形だけ編集できる)。
        m_lastEditDenyReason = (mask == allMask) ? EditDenyReason::AllCells
            : (!isFloor && !catalog.GetInfo(kind, mask).passable) ? EditDenyReason::NotPassable
            : EditDenyReason::Pattern;
        m_lastEditMessage = (mask == allMask) ? "Edit Denied (All Cells)" : "Edit Denied";
        return false;
    }

    if (isFloor) {
        for (std::size_t index = 0; index < editedPlacement.floorCells.size(); ++index) {
            editedPlacement.floorCells[index] = ((mask >> index) & 1u) == 0;
        }
    }
    else {
        for (std::size_t index = 0; index < editedPlacement.wallCells.size(); ++index) {
            editedPlacement.wallCells[index] = ((mask >> index) & 1u) == 0;
        }
    }

    // 残る塊のどれかが何にも接していない(宙に浮く)形にはしない(docs/宙に浮く編集とホイール切り替え_仕様書.md §1)。
    // 全部残す(元に戻す)は mask == 0 で上で抜けるので、ここには来ない。
    m_editFloatingNeighbors.clear();
    if (m_buildingManager.FindFloatingEditCells(editedComponent, editedPlacement, m_editFloatingCells)) {
        m_lastEditDenyReason = EditDenyReason::Floating;
        m_lastEditMessage = "Edit Denied (Floating)";
        return false;
    }
    // 周りのピースが浮く形にもしない(隣の壁に接していた「上の段だけ」の壁などが浮いていた。2026-11-11 依頼者指摘)。
    if (m_buildingManager.FindNeighborsFloatingAfterEdit(editedComponent, editedPlacement, m_editFloatingNeighbors)) {
        m_editFloatingCells.fill(false);
        m_lastEditDenyReason = EditDenyReason::Floating;
        m_lastEditMessage = "Edit Denied (Floating)";
        return false;
    }
    m_lastEditDenyReason = EditDenyReason::None;

    m_buildingManager.UpdatePiecePlacement(editedComponent, editedPlacement);
    m_buildingManager.CollapseUnsupportedPieces();
    if (!m_buildingManager.FindRecordByComponent(editedComponent)) {
        m_editTargetWallComponent = nullptr;
    }
    m_lastEditMessage = isFloor ? "Floor Edit Applied" : "Edit Applied";
    SoundManager::PlaySE(SeId::Edit);
    // 練習のやることリストの edit:applied。
    m_lessonEditApplied = true;

    return true;
}

bool GameScene::ResetCurrentEditTarget()
{
    if (!m_editTargetWallComponent) {
        return false;
    }

    BuildingPiecePlacement editedPlacement = m_editTargetWallComponent->GetPlacement();
    if (editedPlacement.type == BuildingType::Floor) {
        editedPlacement.floorCells = {
            true, true,
            true, true
        };
        m_lastEditMessage = "Floor Reset";
    }
    else if (editedPlacement.type == BuildingType::Wall) {
        editedPlacement.wallCells = {
            true, true, true,
            true, true, true,
            true, true, true
        };
        m_lastEditMessage = "Wall Reset";
    }
    else {
        return false;
    }

    BuildingPieceComponent* editedComponent = m_editTargetWallComponent;
    m_buildingManager.UpdatePiecePlacement(editedComponent, editedPlacement);
    m_buildingManager.CollapseUnsupportedPieces();
    if (!m_buildingManager.FindRecordByComponent(editedComponent)) {
        m_editTargetWallComponent = nullptr;
    }
    SoundManager::PlaySE(SeId::Edit);
    if (m_playerAnimationComponent) {
        m_playerAnimationComponent->PlayOverlayClip(kEditTapClipName);
    }
    return true;
}

bool GameScene::IsSelectedPattern(const std::array<bool, 9>& pattern) const
{
    for (std::size_t index = 0; index < m_selectedEditCells.size(); ++index) {
        if (m_selectedEditCells[index] != pattern[index]) {
            return false;
        }
    }
    return true;
}

std::string GameScene::BuildSelectedCellsText() const
{
    std::ostringstream stream;
    bool first = true;
    stream << "{";
    for (std::size_t index = 0; index < m_selectedEditCells.size(); ++index) {
        if (!m_selectedEditCells[index]) {
            continue;
        }

        if (!first) {
            stream << ",";
        }
        stream << (index + 1);
        first = false;
    }
    stream << "}";
    return stream.str();
}

// =============================================================
//  編集の見直し(docs/編集の見直し_仕様書.md)
// =============================================================

void GameScene::LoadEditPatterns()
{
    m_editPatternsLog.clear();
    EditPatterns::Get().Load(kEditPatternsFileName, m_editPatternsLog);
    UpdateEditPatternBodyParams();
#if GAME_ENABLE_IMGUI
    // リストの名前・編集リストの表示と操作の札の字を HUD の文字へ焼くよう頼む。
    for (const char* text : { kHudTextEditListWall, kHudTextEditListFloor, kHudTextPassable, kHudTextNotPassable,
                              kHudTextFallthrough, kHudTextEditDrag, kHudTextEditPattern, kHudTextEditConfirmExit, kHudTextEditCancel, kHudTextEditDecide,
                              kHudTextEditPatternNone, kHudTextEditListEmpty, kHudTextWheelSwitch, kEditWarningFloating,
                              kEditWarningAllCells, kEditWarningPatternNoDrag }) {
        ImGuiSystem::RequestHudGlyphs(text);
    }
    for (int k = 0; k < 2; ++k) {
        for (const EditPatterns::ListEntry& entry : EditPatterns::Get().GetList(static_cast<EditPatterns::Kind>(k))) {
            ImGuiSystem::RequestHudGlyphs(entry.name.c_str());
        }
    }
#endif
}

void GameScene::UpdateEditPatternBodyParams()
{
    // 通れるかは「体の直径」と「体の高さ(脚・胴の上端。壁は頭の段と当たらない)」を、
    // マス(グリッドの大きさ / 3)で何マス分かで決める。実際の当たり判定と同じ大きさを使う。
    const PlayerBodyShape& shape = m_buildingManager.GetPlayerBodyShape();
    EditPatterns::Get().SetBodyParams(m_buildGridSpacing, GetPlayerBodyRadius() * 2.0f,
        std::max(shape.legTop, shape.torsoTop), GetPlacementLevelHeight());
}

int GameScene::GetEditTargetKindIndex() const
{
    return (m_editTargetWallComponent && m_editTargetWallComponent->GetPlacement().type == BuildingType::Floor) ? 1 : 0;
}

std::uint16_t GameScene::GetSelectedEditMask() const
{
    const int cells = (GetEditTargetKindIndex() == 1) ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
    std::uint16_t mask = 0;
    for (int i = 0; i < cells; ++i) {
        if (m_selectedEditCells[static_cast<std::size_t>(i)]) {
            mask |= static_cast<std::uint16_t>(1u << i);
        }
    }
    return mask;
}

// -----------------------------
//  リストの形は「プレイヤーから見た形」(§4.3)。対象のマスの番号(壁・床の向き基準)へ当てはめて
//  m_selectedEditCells に入れる(見せる・決定するのは今までの選択と同じ仕組み)。
//   壁: 画面の右と壁の右が逆向きなら(裏から見ている)左右反転する。
//   床: 各マスの中心が画面の右/左・奥/手前のどちらにあるかで、リストの 2x2 のどのマスかを決める。
// -----------------------------
void GameScene::ApplyEditListSelection()
{
    if (!m_editTargetWallComponent) {
        return;
    }
    const BuildingPiecePlacement& placement = m_editTargetWallComponent->GetPlacement();
    const int kind = GetEditTargetKindIndex();
    const std::vector<EditPatterns::ListEntry> list = EditPatterns::Get().GetList(static_cast<EditPatterns::Kind>(kind));
    const int count = static_cast<int>(list.size());
    m_editPatternIndex[kind] = std::clamp(m_editPatternIndex[kind], -1, count - 1);
    if (m_editPatternIndex[kind] < 0) {
        // お手本なし: 編集を始めた時の選び方(今開いている穴)へ戻す。
        ResetEditSelection();
        return;
    }
    // お手本を選んだ時は、選んでいるマスをその形に置き換える(前の穴は足さない。§2.3)。
    ClearEditSelection();
    const std::uint16_t viewMask = list[static_cast<std::size_t>(m_editPatternIndex[kind])].mask;

    Vector3 cameraForward = CalculateCameraForward();
    cameraForward.y = 0.0f;
    if (cameraForward.LengthSquared() < 1e-6f) {
        cameraForward = Vector3(0.0f, 0.0f, 1.0f);
    }
    cameraForward.Normalize();
    const Vector3 cameraRight = RightFromForward(cameraForward);

    if (kind == 0) {
        const Vector3 wallRight = BuildingManager::GetWallRight(placement.yawQuarterTurns);
        const bool mirrored = cameraRight.Dot(wallRight) < 0.0f;
        const std::uint16_t pieceMask = mirrored
            ? EditPatterns::Catalog::Mirror(EditPatterns::Kind::Wall, viewMask) : viewMask;
        for (int i = 0; i < EditPatterns::kWallCells; ++i) {
            m_selectedEditCells[static_cast<std::size_t>(i)] = ((pieceMask >> i) & 1u) != 0;
        }
        return;
    }

    const Vector3 floorForward = DirectionFromYawQuarterTurns(placement.yawQuarterTurns);
    const Vector3 floorRight = RightFromForward(floorForward);
    for (int row = 0; row < 2; ++row) {
        for (int column = 0; column < 2; ++column) {
            // マスの中心(床の中心から)。行0 = 床の前、列0 = 床の左。
            const Vector3 offset = floorRight * (static_cast<float>(column) - 0.5f)
                + floorForward * (0.5f - static_cast<float>(row));
            const int viewColumn = (offset.Dot(cameraRight) > 0.0f) ? 1 : 0;
            const int viewRow = (offset.Dot(cameraForward) > 0.0f) ? 0 : 1;
            m_selectedEditCells[static_cast<std::size_t>(row * 2 + column)]
                = ((viewMask >> (viewRow * 2 + viewColumn)) & 1u) != 0;
        }
    }
}

void GameScene::NotifyEditPatternDenied()
{
    // 選んだマスを赤く点滅させ、画面上部に理由を出し、置けない時の音を鳴らす(§3.3)。
    // 宙に浮く形の時は、浮く塊のマスだけを点滅させる(docs/宙に浮く編集とホイール切り替え_仕様書.md §1.3)。
    const bool floating = (m_lastEditDenyReason == EditDenyReason::Floating);
    const bool allCells = (m_lastEditDenyReason == EditDenyReason::AllCells);
    if (m_editTargetWallComponent) {
        m_editTargetWallComponent->FlashDeniedEditCells(floating ? m_editFloatingCells : m_selectedEditCells);
    }
    // 周りのピースが浮く時の文(「右の壁が宙に浮くので、この形にはできない」)。向きは編集している壁から見て、プレイヤーの視点で決める。
    const char* floatingText = kEditWarningFloating;
    if (floating && !m_editFloatingNeighbors.empty() && m_editTargetWallComponent) {
        Vector3 cameraForward = CalculateCameraForward();
        cameraForward.y = 0.0f;
        if (cameraForward.LengthSquared() < 1e-6f) {
            cameraForward = Vector3(0.0f, 0.0f, 1.0f);
        }
        cameraForward.Normalize();
        const Vector3 cameraRight = RightFromForward(cameraForward);
        const Vector3 origin = m_editTargetWallComponent->GetPlacement().position;
        // 物(壁・床)ごとに、出てきた順に向きをためる(同じ向きは1回だけ)。
        std::vector<std::string> wallDirs;
        std::vector<std::string> floorDirs;
        std::vector<std::string> stairsDirs;
        for (const BuildingManager::FloatingPiece& piece : m_editFloatingNeighbors) {
            const BuildingPieceRecord* record = piece.component ? m_buildingManager.FindRecordByComponent(piece.component) : nullptr;
            if (!record) {
                continue;
            }
            piece.component->FlashDeniedEditCells(piece.cells);
            const Vector3 d = record->placement.position - origin;
            const float side = d.Dot(cameraRight);
            const float depth = d.Dot(cameraForward);
            const char* dir = nullptr;
            if (std::abs(d.y) >= std::max(std::abs(side), std::abs(depth))) {
                dir = (d.y > 0.0f) ? kEditWarningDirUp : kEditWarningDirDown;
            }
            else if (std::abs(side) >= std::abs(depth)) {
                dir = (side > 0.0f) ? kEditWarningDirRight : kEditWarningDirLeft;
            }
            else {
                dir = (depth > 0.0f) ? kEditWarningDirFar : kEditWarningDirNear;
            }
            std::vector<std::string>& dirs = (record->placement.type == BuildingType::Floor) ? floorDirs
                : (record->placement.type == BuildingType::Stairs) ? stairsDirs : wallDirs;
            if (std::find(dirs.begin(), dirs.end(), dir) == dirs.end()) {
                dirs.push_back(dir);
            }
        }
        std::string subject;
        const auto appendGroup = [&subject](const std::vector<std::string>& dirs, const char* ofKind) {
            if (dirs.empty()) {
                return;
            }
            if (!subject.empty()) {
                subject += kEditWarningAnd;
            }
            for (std::size_t i = 0; i < dirs.size(); ++i) {
                if (i > 0) {
                    subject += kEditWarningAnd;
                }
                subject += dirs[i];
            }
            subject += ofKind;
        };
        appendGroup(wallDirs, kEditWarningOfWall);
        appendGroup(floorDirs, kEditWarningOfFloor);
        appendGroup(stairsDirs, kEditWarningOfStairs);
        if (!subject.empty()) {
            char buffer[256] = {};
            std::snprintf(buffer, sizeof(buffer), kEditWarningNeighborFloatingFormat, subject.c_str());
            m_editNeighborFloatingText = buffer;
            floatingText = m_editNeighborFloatingText.c_str();
        }
    }
    if (m_gameState == GameState::Playing) {
        const bool notPassable = (m_lastEditDenyReason == EditDenyReason::NotPassable);
        ShowStageWarning(floating ? floatingText : allCells ? kEditWarningAllCells
            : notPassable ? kEditWarningNotPassable : kEditWarningPatternDenied);
    }
    SoundManager::PlaySE(SeId::BuildDenied);
    m_lastEditMessage = floating ? "Edit Denied (Floating)" : allCells ? "Edit Denied (All Cells)" : "Edit Denied";
}
