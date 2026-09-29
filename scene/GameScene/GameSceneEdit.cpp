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
    const float editReach = m_editDistance + m_buildGridSpacing * 0.5f;
    return m_buildingManager.FindEditableWallInFront(
        playerPosition,
        forward,
        editReach,
        lateralRange);
}

BuildingPieceRecord* GameScene::FindEditablePieceUnderCursor()
{
    const Vector3 cameraPosition = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float editReach = m_tpsCameraDistance + m_editDistance + m_buildGridSpacing * 0.5f;

    return m_buildingManager.FindEditablePieceAlongRay(
        cameraPosition,
        aimDirection,
        editReach);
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

    return m_buildingManager.FindDestructiblePieceAlongRay(
        cameraPosition,
        aimDirection,
        m_buildMaxDistance,
        lateralRange);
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

    if (!m_buildingManager.DestroyPieceAtGrid(type, gridCoord)) {
        return false;
    }

    RefreshWallPreview();
    SoundManager::PlaySE(SeId::Destroy);
    return true;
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

    m_isBuildingMode = false;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }
    m_isWallEditMode = true;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = targetRecord->component;
    m_lastEditMessage.clear();
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(false);
    }
    ResetEditSelection();

    // 編集開始時のカーソルは、どの壁を編集する場合も必ず3x3マスの真ん中
    // (index 4)になるようにする。実際のマウスカーソルを対象壁の中心の
    // 画面座標へ動かし、次フレーム以降のTryGetEditCellFromAimも自然に
    // 真ん中を指すようにする(Fortnite等の編集開始時の挙動に合わせる)。
    m_hoveredEditCell = (targetRecord->placement.type == BuildingType::Floor) ? 0 : 4;
    CenterMouseCursorOnWall(targetRecord->component->GetPlacement());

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

    if (screenPos.x < 0.0f || screenPos.x > vpW
        || screenPos.y < 0.0f || screenPos.y > vpH) {
        // 壁の中心が画面外(カメラの裏側等)の場合は、無理にカーソルを動かさない。
        return;
    }

    // パネル原点を足してウィンドウクライアント座標へ戻す。
    POINT clientPoint{
        static_cast<LONG>(screenPos.x + vpX),
        static_cast<LONG>(screenPos.y + vpY) };
    ClientToScreen(Application::GetWindow(), &clientPoint);
    if (!CDirectInput::IsAutomationLaunch()) {   // 自走検証中は依頼者のマウスを動かさない
        SetCursorPos(clientPoint.x, clientPoint.y);
    }
}

void GameScene::CancelWallEdit()
{
    if (m_editTargetWallComponent) {
        m_editTargetWallComponent->SetEditOverlayVisible(false);
    }

    m_isWallEditMode = false;
    m_isSelectingEditCells = false;
    m_editTargetWallComponent = nullptr;
    m_hoveredEditCell = -1;
    if (m_tpsCamera) {
        m_tpsCamera->SetMouseLookEnabled(true);
    }
    ResetEditSelection();
}

void GameScene::ResetEditSelection()
{
    m_selectedEditCells = {
        false, false, false,
        false, false, false,
        false, false, false
    };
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
    if (cellIndex >= 0 && cellIndex < static_cast<int>(m_selectedEditCells.size())) {
        // 新しく選んだマスごとに、鉛筆で突く動きを重ねる（参考: Fortnite）
        if (!m_selectedEditCells[cellIndex] && m_playerAnimationComponent) {
            m_playerAnimationComponent->PlayOverlayClip(kEditTapClipName);
        }
        m_selectedEditCells[cellIndex] = true;
    }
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

    const float mouseX = static_cast<float>(CDirectInput::GetInstance().GetMousePosX()) - vpX;
    const float mouseY = static_cast<float>(CDirectInput::GetInstance().GetMousePosY()) - vpY;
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

    constexpr float kCellHitPadding = 3.0f;
    if (localX < -halfSize - kCellHitPadding || localX > halfSize + kCellHitPadding
        || localY < -halfSize - kCellHitPadding || localY > halfSize + kCellHitPadding) {
        return false;
    }
    m_debugEditInsideWall = true;

    const float clampedLocalX = std::clamp(localX, -halfSize + 0.001f, halfSize - 0.001f);
    const float clampedLocalY = std::clamp(localY, -halfSize + 0.001f, halfSize - 0.001f);
    const int column = std::clamp(
        static_cast<int>((clampedLocalX + halfSize) / cellSize),
        0,
        2);
    const int row = std::clamp(
        static_cast<int>((halfSize - clampedLocalY) / cellSize),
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
    if (editedPlacement.type == BuildingType::Floor) {
        std::array<bool, 4> selectedFloorCells = {
            m_selectedEditCells[0],
            m_selectedEditCells[1],
            m_selectedEditCells[2],
            m_selectedEditCells[3]
        };

        const int selectedCount = static_cast<int>(std::count(selectedFloorCells.begin(), selectedFloorCells.end(), true));
        const bool adjacentTwo =
            selectedCount == 2
            && ((selectedFloorCells[0] && selectedFloorCells[1])
                || (selectedFloorCells[0] && selectedFloorCells[2])
                || (selectedFloorCells[1] && selectedFloorCells[3])
                || (selectedFloorCells[2] && selectedFloorCells[3]));
        const bool validFloorPattern =
            selectedCount == 1
            || adjacentTwo
            || selectedCount == 3;

        if (!validFloorPattern) {
            return false;
        }

        for (std::size_t index = 0; index < editedPlacement.floorCells.size(); ++index) {
            editedPlacement.floorCells[index] = !selectedFloorCells[index];
        }

        m_buildingManager.UpdatePiecePlacement(editedComponent, editedPlacement);
        m_buildingManager.CollapseUnsupportedPieces();
        if (!m_buildingManager.FindRecordByComponent(editedComponent)) {
            m_editTargetWallComponent = nullptr;
        }
        m_lastEditMessage = "Floor Edit Applied";
        SoundManager::PlaySE(SeId::Edit);
        return true;
    }

    const std::array<bool, 9> centerPattern = {
        false, false, false,
        false, true, false,
        false, false, false
    };
    const std::array<bool, 9> leftLowerPattern = {
        false, false, false,
        true, true, false,
        true, true, false
    };
    const std::array<bool, 9> rightLowerPattern = {
        false, false, false,
        false, true, true,
        false, true, true
    };

    if (IsSelectedPattern(centerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            true, false, true,
            true, true, true
        };
    }
    else if (IsSelectedPattern(leftLowerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            false, false, true,
            false, false, true
        };
    }
    else if (IsSelectedPattern(rightLowerPattern)) {
        editedPlacement.wallCells = {
            true, true, true,
            true, false, false,
            true, false, false
        };
    }
    else {
        return false;
    }

    m_buildingManager.UpdatePiecePlacement(editedComponent, editedPlacement);
    m_buildingManager.CollapseUnsupportedPieces();
    if (!m_buildingManager.FindRecordByComponent(editedComponent)) {
        m_editTargetWallComponent = nullptr;
    }
    m_lastEditMessage = "Edit Applied";
    SoundManager::PlaySE(SeId::Edit);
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
