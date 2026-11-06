// -----------------------------
//  ステージ配置(StageLayout.txt)の保存と読み込み、ステージ用ピースの生成。
//  GameScene の一部。分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------

#include "scene/GameScene/GameSceneInternal.h"

using namespace GameSceneInternal;

// -----------------------------
//  ステージ配置(Plain Wall/Floor/Stairs)をファイルへ保存する。
//  Playerが自由に建築する編集可能な壁(isEditable=true)は保存対象外。
// -----------------------------
bool GameScene::WriteStageLayoutPlacements(const std::vector<BuildingPiecePlacement>& placements) const
{
    std::ofstream file(GetActiveStageLayoutFileName());
    if (!file) {
        return false;
    }

    for (const BuildingPiecePlacement& placement : placements) {
        file << static_cast<int>(placement.type) << ' '
            << placement.position.x << ' ' << placement.position.y << ' ' << placement.position.z << ' '
            << placement.size.x << ' ' << placement.size.y << ' ' << placement.size.z << ' '
            << placement.yawQuarterTurns;
        // 末尾の任意の追記。追記が無い行は今までどおり8トークンなので、旧フォーマットのファイルもそのまま読める。
        //  EDITABLE           … 編集できる壁/床(新チュートリアルのみ。穴は保存しない)
        //  RESPAWNZONE rx ry rz … リスポーンゾーン
        //  GLASS              … 半透明(ガラス)の見た目のステージの壁
        if (placement.isEditable && !placement.isRespawnZone) {
            file << " EDITABLE";
        }
        if (placement.isRespawnZone) {
            file << " RESPAWNZONE " << placement.respawnPoint.x << ' '
                << placement.respawnPoint.y << ' ' << placement.respawnPoint.z;
        }
        if (placement.isGlass) {
            file << " GLASS";
        }
        //  BREAKABLE          … 砲台の弾で壊れるステージの壁/床(docs/砲台_仕様書.md §3)
        if (placement.isBreakable && !placement.isRespawnZone) {
            file << " BREAKABLE";
        }
        file << '\n';
    }

    return true;
}

bool GameScene::SaveStageLayout() const
{
    std::vector<BuildingPiecePlacement> placements;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.placement.isEditable) {
            placements.push_back(record.placement);
        }
    }
    return WriteStageLayoutPlacements(placements);
}

// -----------------------------
//  placement からステージ形状ピースを1つ生成する。gridCoord / gridSize / wallThickness は
//  position・size から導出する(LoadStageLayout の生成手順と共通化した本体)。
// -----------------------------
BuildingPieceComponent* GameScene::CreateStagePiece(const BuildingPiecePlacement& placementIn, bool editable)
{
    BuildingPiecePlacement placement = placementIn;
    placement.isEditable = editable;
    placement.isFixedGeometry = true;
    placement.type = static_cast<BuildingType>(std::clamp(static_cast<int>(placement.type), 0, 2));

    const Vector3 position = placement.position;
    const Vector3 size = placement.size;

    if (placement.type == BuildingType::Wall) {
        placement.gridSize = std::max(size.x, size.y);
        placement.wallThickness = size.z;
        const bool wallRunsAlongZ = (std::abs(placement.yawQuarterTurns) % 2) != 0;
        if (wallRunsAlongZ) {
            placement.gridCoord.x = static_cast<int>(std::round(position.x / placement.gridSize));
            placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
        }
        else {
            placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
            placement.gridCoord.z = static_cast<int>(std::round(position.z / placement.gridSize));
        }
        placement.gridCoord.y = static_cast<int>(std::round((position.y - kBuildingGroundY) / placement.gridSize - 0.5f));
    }
    else {
        placement.gridSize = std::max(size.x, size.z);
        placement.wallThickness = size.y;
        placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
        placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
        if (placement.type == BuildingType::Stairs) {
            placement.gridCoord.y = static_cast<int>(std::round((position.y - placement.gridSize * 0.5f) / placement.gridSize));
        }
        else {
            placement.gridCoord.y = static_cast<int>(std::round((position.y + size.y * 0.5f) / placement.gridSize));
        }
    }

    GameObject* pieceObject = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
    if (!pieceObject) {
        return nullptr;
    }
    auto* pieceComponent = pieceObject->AddComponent<BuildingPieceComponent>();
    if (!pieceComponent) {
        pieceObject->Destroy();
        return nullptr;
    }

    Color pieceColor = kPlainWallColor;
    if (placement.type == BuildingType::Floor) {
        pieceColor = kPlainFloorColor;
    }
    else if (placement.type == BuildingType::Stairs) {
        pieceColor = kPlainStairsColor;
    }
    // 編集可能ピースは、編集不可の Plain ピースと見分けが付くよう建築色にする。
    if (editable) {
        pieceColor = kWallPlacedColor;
    }

    pieceComponent->SetPreview(false);
    pieceComponent->SetPlacement(placement);
    pieceComponent->ResetWallCells();
    pieceComponent->ResetFloorCells();
    pieceComponent->SetColor(pieceColor);

    placement.wallCells = pieceComponent->GetWallCells();
    placement.floorCells = pieceComponent->GetFloorCells();
    m_buildingManager.RegisterPlacedPiece(pieceObject, pieceComponent, placement);
    return pieceComponent;
}

bool GameScene::RemoveStagePiece(BuildingPieceComponent* component)
{
    return m_buildingManager.RemovePiece(component);
}

// -----------------------------
//  ステージ配置(Plain Wall/Floor/Stairs)をファイルから読み込む。
// -----------------------------
bool GameScene::LoadStageLayout()
{
    std::ifstream file(GetActiveStageLayoutFileName());
    if (!file) {
        return false;
    }

    // 1行ずつ読む(トークンストリームの tellg/seekg で「次の行の先頭を覗いて戻す」方式は、
    // 実運用の StageLayout ではないパターン(末尾の改行有無など)で稀に読み違える恐れがあったため、
    // 行の外側へは影響しない istringstream での判定に変更した)。
    std::string line;
    while (std::getline(file, line)) {
        std::istringstream lineStream(line);
        int typeValue = 0;
        Vector3 position;
        Vector3 size;
        int yawQuarterTurns = 0;
        if (!(lineStream >> typeValue >> position.x >> position.y >> position.z
            >> size.x >> size.y >> size.z >> yawQuarterTurns)) {
            continue;   // 空行・壊れた行は読み飛ばす。
        }

        BuildingPiecePlacement placement;
        placement.type = static_cast<BuildingType>(std::clamp(typeValue, 0, 2));
        placement.position = position;
        placement.size = size;
        placement.yawQuarterTurns = yawQuarterTurns;

        // 任意の追記(EDITABLE / RESPAWNZONE rx ry rz / GLASS。順不同)。同じ行の中だけを
        // 見るので、次の行の読み取りには一切影響しない。
        bool editable = false;
        std::string extraTag;
        while (lineStream >> extraTag) {
            if (extraTag == "EDITABLE") {
                editable = true;
            }
            else if (extraTag == "GLASS") {
                placement.isGlass = true;
            }
            else if (extraTag == "BREAKABLE") {
                placement.isBreakable = true;
            }
            else if (extraTag == "RESPAWNZONE") {
                Vector3 respawnPoint;
                if (lineStream >> respawnPoint.x >> respawnPoint.y >> respawnPoint.z) {
                    placement.isMarker = true;
                    placement.isRespawnZone = true;
                    placement.respawnPoint = respawnPoint;
                }
            }
        }

        CreateStagePiece(placement, editable && !placement.isRespawnZone);
    }

    // もう一度遊ぶ時に戻す、ステージの編集できるピースの最初の形。
    m_stageStartEditablePieces = CaptureEditablePieces();
    return true;
}

const std::string& GameScene::GetActiveStageLayoutFileName() const
{
    return m_stageLayoutFileName;
}

std::string GameScene::GetActiveStageHierarchyFileName() const
{
    // "StageLayout.txt" -> "StageLayout.hierarchy.txt"(拡張子が無ければ末尾に付ける)。
    const std::string& base = m_stageLayoutFileName;
    const std::size_t dot = base.rfind(".txt");
    if (dot != std::string::npos && dot == base.size() - 4) {
        return base.substr(0, dot) + ".hierarchy.txt";
    }
    return base + ".hierarchy.txt";
}
