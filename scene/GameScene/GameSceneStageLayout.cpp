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

    // 書く数は、いつもグリッド 90・1段 90 の時の数(今の倍率で割って戻す。2026-11-22)。
    const StageScale::Factor toFile = m_stageScale.Inverse();
    for (const BuildingPiecePlacement& placementInMemory : placements) {
        BuildingPiecePlacement placement = placementInMemory;
        StageScale::ScalePlacement(placement, toFile);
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
    FinalizeStagePlacement(placement);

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
//  ステージ配置のファイルを読む(ファイルの数のまま。グリッド 90・1段 90)。編集できるかは second。
// -----------------------------
namespace
{
bool ReadStageLayoutFile(const std::string& path, std::vector<std::pair<BuildingPiecePlacement, bool>>& out)
{
    std::ifstream file(path);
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

        out.emplace_back(placement, editable && !placement.isRespawnZone);
    }
    return true;
}
}

// -----------------------------
//  ステージ配置(Plain Wall/Floor/Stairs)をファイルから読み込む。
// -----------------------------
bool GameScene::LoadStageLayout()
{
    std::vector<std::pair<BuildingPiecePlacement, bool>> placements;
    if (!ReadStageLayoutFile(GetActiveStageLayoutFileName(), placements)) {
        return false;
    }
    for (auto& entry : placements) {
        // ファイルの数(グリッド 90・1段 90)に今の倍率を掛けて置く(2026-11-22)。
        StageScale::ScalePlacement(entry.first, m_stageScale);
        CreateStagePiece(entry.first, entry.second);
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

// -----------------------------
//  ステージのピースの gridSize・1段の高さ・マスの番号を、位置と大きさから決める。
//  倍率が掛かっていて1段の高さがグリッドと違う時は levelHeight を持たせる(階段の傾き・段の数え方。2026-11-22)。
// -----------------------------
void GameScene::FinalizeStagePlacement(BuildingPiecePlacement& placement) const
{
    const Vector3 position = placement.position;
    const Vector3 size = placement.size;
    const bool scaled = !m_stageScale.IsIdentity();
    const float stageRise = StageScale::kAuthoredRise * m_stageScale.v;
    placement.levelHeight = 0.0f;

    if (placement.type == BuildingType::Wall) {
        // 壁の幅が1マス(倍率が掛かっている時は高さがマスと違うことがあるので、幅で決める)。
        placement.gridSize = scaled ? size.x : std::max(size.x, size.y);
        placement.wallThickness = size.z;
        if (scaled && std::abs(size.y - placement.gridSize) > 0.01f) {
            placement.levelHeight = size.y;
        }
        const bool wallRunsAlongZ = (std::abs(placement.yawQuarterTurns) % 2) != 0;
        if (wallRunsAlongZ) {
            placement.gridCoord.x = static_cast<int>(std::round(position.x / placement.gridSize));
            placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
        }
        else {
            placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
            placement.gridCoord.z = static_cast<int>(std::round(position.z / placement.gridSize));
        }
        placement.gridCoord.y = static_cast<int>(std::round((position.y - kBuildingGroundY) / placement.Rise() - 0.5f));
    }
    else {
        placement.gridSize = std::max(size.x, size.z);
        placement.wallThickness = size.y;
        if (scaled && !placement.isRespawnZone && !placement.isMarker && std::abs(stageRise - placement.gridSize) > 0.01f) {
            placement.levelHeight = stageRise;
        }
        placement.gridCoord.x = static_cast<int>(std::floor(position.x / placement.gridSize));
        placement.gridCoord.z = static_cast<int>(std::floor(position.z / placement.gridSize));
        const float rise = placement.Rise();
        if (placement.type == BuildingType::Stairs) {
            placement.gridCoord.y = static_cast<int>(std::round((position.y - rise * 0.5f) / rise));
        }
        else {
            placement.gridCoord.y = static_cast<int>(std::round((position.y + size.y * 0.5f) / rise));
        }
    }
}

// -----------------------------
//  ステージの倍率(2026-11-22。docs/第3回審査会/ステージの倍率.md)。objects を使うステージだけ、
//  今のグリッド ÷ 90(横)・今の1段の高さ ÷ 90(縦)。ほか(フリービルド・プロトタイプ・自走検証の古いテスト用ステージ)は 1。
// -----------------------------
StageScale::Factor GameScene::ComputeStageScale() const
{
    if (m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesObjectsFile) {
        return StageScale::Factor();
    }
    return StageScale::FromGrid(m_buildGridSpacing, m_buildLevelHeight);
}

// -----------------------------
//  グリッド・壁の高さが変わって倍率が変わった時、ステージをその場で新しい倍率にする(ファイルから読み直さないので、
//  エディタで直している途中の物もそのまま)。ピース・ステージオブジェクト・やり直しの控え・キャラの位置を、
//  前の倍率に対する比で掛け直す。動く壁などは最初の状態に戻す(位置の数が変わるため)。
// -----------------------------
void GameScene::RebuildStageForScale()
{
    if (!m_stageBuilt) {
        return;
    }
    const StageScale::Factor next = ComputeStageScale();
    if (next == m_stageScale) {
        return;
    }
    // 前の倍率で割ってファイルの数へ戻し(小数4桁へ丸める)、新しい倍率を掛ける。比を掛け重ねないので、何度変えても誤差がたまらない。
    const StageScale::Factor toFile = m_stageScale.Inverse();
    StageScale::Factor ratio;   // キャラの位置を移す比
    ratio.h = next.h / m_stageScale.h;
    ratio.v = next.v / m_stageScale.v;
    const StageScale::Factor previous = m_stageScale;
    m_stageScale = next;
    const auto rescalePlacement = [&](BuildingPiecePlacement& placement) {
        StageScale::ScalePlacement(placement, toFile);
        StageScale::ScalePlacement(placement, next);
        FinalizeStagePlacement(placement);
    };

    // ステージのピース(固定の形)。プレイヤーの建築は RefreshPlacedWallsForGridSettings が作り直す。
    std::vector<std::pair<BuildingPieceComponent*, BuildingPiecePlacement>> updates;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.component || !record.placement.isFixedGeometry) {
            continue;
        }
        BuildingPiecePlacement placement = record.placement;
        rescalePlacement(placement);
        updates.emplace_back(record.component, placement);
    }
    for (const auto& update : updates) {
        m_buildingManager.UpdatePiecePlacement(update.first, update.second);
    }
    for (BuildingPiecePlacement& placement : m_stageStartEditablePieces) {
        rescalePlacement(placement);
    }
    for (BrokenStagePiece& broken : m_brokenStagePieces) {
        rescalePlacement(broken.placement);
    }

    // ステージオブジェクト(スタート・ゴール・動く壁・とげ・砲台・範囲など)。
    if (m_stageObjectsActive) {
        StageScale::ScaleObjects(m_stageObjects, toFile);
        StageScale::ScaleObjects(m_stageObjects, next);
        if (m_hasEditorSpawnOverride) {
            m_editorSpawnOverride = ratio.Point(m_editorSpawnOverride);
        }
        ApplyStageObjectSpawnGoal();
        RebuildStageObjectRuntime();
        ResetStageObjectState();
    }

    // キャラは同じマスの所へ(足元の高さも段に合わせる)。
    if (m_playerObject) {
        const Vector3 position = m_playerObject->GetTransform().GetPosition();
        m_playerObject->GetTransform().SetPosition(ratio.Point(position));
        if (m_playerBuildingCollisionComponent) {
            m_playerBuildingCollisionComponent->ForgetPreviousPosition();
        }
    }
#if GAME_ENABLE_DEBUG_UI
    if (m_editor) {
        m_editor->OnStageScaled(previous, next);
    }
#endif
}

// -----------------------------
//  全部のステージのピースが、今のグリッドの線と段に乗っているか(ずれている数。台本の ASSERT_STAGE_ALIGNED)。
//  壁: 位置・幅・高さが、同じマスの番号に置いた自分の壁と同じ。床: x・z の真ん中と上面の高さ(半分の床は z と上面)。
//  階段: 位置と1段の高さ。復活の範囲などの印は数えない。
// -----------------------------
int GameScene::CountMisalignedStagePieces(std::string* firstMisaligned) const
{
    // 許す差: グリッド 90 で 0.6(ファイルの数の小数のずれ)を、倍率に合わせて大きくする。
    const float kTolerance = 0.6f * std::max(1.0f, std::max(m_stageScale.h, m_stageScale.v));
    const float grid = std::max(1.0f, m_buildGridSpacing);
    const float rise = std::max(1.0f, m_buildLevelHeight);
    int count = 0;
    const auto note = [&](const BuildingPiecePlacement& p, const char* what) {
        ++count;
        if (firstMisaligned && firstMisaligned->empty()) {
            char buffer[200] = {};
            std::snprintf(buffer, sizeof(buffer), "%s type%d pos(%.2f,%.2f,%.2f) size(%.2f,%.2f,%.2f)", what,
                static_cast<int>(p.type), p.position.x, p.position.y, p.position.z, p.size.x, p.size.y, p.size.z);
            *firstMisaligned = buffer;
        }
    };
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        const BuildingPiecePlacement& p = record.placement;
        if (!record.component || !p.isFixedGeometry || p.isMarker || p.isRespawnZone) {
            continue;
        }
        if (std::abs(p.Rise() - rise) > kTolerance) {
            note(p, "rise");
            continue;
        }
        if (p.type == BuildingType::Wall) {
            const BuildingPiecePlacement expected = CreateWallPlacementAtGrid(p.gridCoord, p.yawQuarterTurns);
            if ((p.position - expected.position).Length() > kTolerance
                || std::abs(p.size.x - grid) > kTolerance || std::abs(p.size.y - rise) > kTolerance) {
                note(p, "wall");
            }
            continue;
        }
        const BuildingPiecePlacement expected = CreateFloorOrStairsPlacementAtGrid(p.type, p.gridCoord, p.yawQuarterTurns);
        if (p.type == BuildingType::Stairs) {
            if ((p.position - expected.position).Length() > kTolerance || std::abs(p.size.x - grid) > kTolerance) {
                note(p, "stairs");
            }
            continue;
        }
        // 床: 上面の高さ(段)と、マスの真ん中(半分の床は、横幅が半マスで、マスの中の左右どちらかの半分、またはマスの真ん中の細い橋。チュートリアル1 の吊り橋)。
        const float top = p.position.y + p.size.y * 0.5f;
        const float expectedTop = kBuildingGroundY + static_cast<float>(p.gridCoord.y) * rise;
        const bool half = std::abs(p.size.x - grid * 0.5f) < kTolerance;
        const bool fullSize = std::abs(p.size.x - grid) < kTolerance && std::abs(p.size.z - grid) < kTolerance;
        bool ok = std::abs(top - expectedTop) <= kTolerance;
        if (fullSize) {
            ok = ok && std::abs(p.position.x - expected.position.x) <= kTolerance && std::abs(p.position.z - expected.position.z) <= kTolerance;
        }
        else if (half) {
            const float cellMinX = static_cast<float>(p.gridCoord.x) * grid;
            const float offsetX = p.position.x - cellMinX;
            ok = ok && (std::abs(offsetX - grid * 0.25f) <= kTolerance || std::abs(offsetX - grid * 0.75f) <= kTolerance
                || std::abs(offsetX - grid * 0.5f) <= kTolerance)
                && std::abs(p.position.z - expected.position.z) <= kTolerance;
        }
        else {
            ok = false;
        }
        if (!ok) {
            note(p, "floor");
        }
    }
    return count;
}

// -----------------------------
//  1段の高さの倍率と、それに合わせたジャンプ・登れる段差(2026-11-22)。
//  ジャンプの初めの速さと重力に同じ倍率を掛ける: 高さ(速さ² ÷ 2重力)は倍率倍、空にいる時間(2速さ ÷ 重力)は同じ。
//  速さはマス/秒で合わせているので、跳んで進むマス数も同じになる(渡れる隙間がグリッドで変わらない)。
// -----------------------------
float GameScene::GetLevelHeightScale() const
{
    return std::max(0.1f, std::max(1.0f, m_buildLevelHeight) / StageScale::kAuthoredRise);
}

float GameScene::GetScaledJumpPower() const
{
    return m_playerJumpPower * GetLevelHeightScale();
}

float GameScene::GetScaledGravity() const
{
    return m_playerGravity * GetLevelHeightScale();
}

float GameScene::GetScaledStairsStepUpHeight() const
{
    return m_playerStairsStepUpHeight * GetLevelHeightScale();
}

// 建築・編集の届く距離は設定の値(グリッド 90 の時の長さ)に 今のグリッド ÷ 90 を掛ける。グリッドが 90 より小さくても縮めない。
// 照準を打ち切る長さ・置けるかの距離・壊す/編集の照準の全部がこの値を使う(2026-11-22 依頼者確定)。
float GameScene::GetScaledBuildMaxDistance() const
{
    return m_buildMaxDistance * std::max(1.0f, m_buildGridSpacing / StageScale::kAuthoredGrid);
}

float GameScene::GetScaledEditDistance() const
{
    return m_editDistance * std::max(1.0f, m_buildGridSpacing / StageScale::kAuthoredGrid);
}

// -----------------------------
//  今置いてあるステージのピースが、ファイルの数に今の倍率を掛けた物と全部同じか(台本の ASSERT_STAGE_MATCHES_FILE)。
//  種類・向き・位置・大きさ・印(編集できる・ガラス・壊せる・復活の範囲)が合わない数(足りない + 余分)を返す。
//  途中で倍率を変えた時(その場で掛け直した時)も、ファイルから読み直した時と同じになっているかを確かめる。
// -----------------------------
int GameScene::CountStagePiecesMismatchingFile(std::string* firstMismatch) const
{
    constexpr float kTolerance = 0.5f;
    std::vector<std::pair<BuildingPiecePlacement, bool>> fromFile;
    if (!ReadStageLayoutFile(GetActiveStageLayoutFileName(), fromFile)) {
        if (firstMismatch) *firstMismatch = "layout file not found";
        return -1;
    }
    std::vector<const BuildingPieceRecord*> current;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.component && record.placement.isFixedGeometry
            // エディタのスタート・ゴールの目印(小さな床)はファイルの配置に無い(objects の SPAWN / GOAL)。
            && !(record.placement.isMarker && !record.placement.isRespawnZone)) {
            current.push_back(&record);
        }
    }
    std::vector<bool> used(current.size(), false);
    int mismatches = 0;
    const auto note = [&](const std::string& text) {
        ++mismatches;
        if (firstMismatch && firstMismatch->empty()) *firstMismatch = text;
    };
    for (auto& entry : fromFile) {
        BuildingPiecePlacement expected = entry.first;
        StageScale::ScalePlacement(expected, m_stageScale);
        bool found = false;
        for (std::size_t i = 0; i < current.size(); ++i) {
            if (used[i]) continue;
            const BuildingPiecePlacement& p = current[i]->placement;
            if (p.type != expected.type || ((p.yawQuarterTurns % 4 + 4) % 4) != ((expected.yawQuarterTurns % 4 + 4) % 4)
                || p.isEditable != entry.second || p.isGlass != expected.isGlass || p.isBreakable != expected.isBreakable
                || p.isRespawnZone != expected.isRespawnZone) {
                continue;
            }
            if ((p.position - expected.position).Length() > kTolerance || (p.size - expected.size).Length() > kTolerance) {
                continue;
            }
            if (p.isRespawnZone && (p.respawnPoint - expected.respawnPoint).Length() > kTolerance) {
                continue;
            }
            used[i] = true;
            found = true;
            break;
        }
        if (!found) {
            char buffer[200] = {};
            std::snprintf(buffer, sizeof(buffer), "missing type%d pos(%.2f,%.2f,%.2f) size(%.2f,%.2f,%.2f)",
                static_cast<int>(expected.type), expected.position.x, expected.position.y, expected.position.z,
                expected.size.x, expected.size.y, expected.size.z);
            note(buffer);
        }
    }
    for (std::size_t i = 0; i < current.size(); ++i) {
        if (!used[i]) {
            const BuildingPiecePlacement& p = current[i]->placement;
            char buffer[200] = {};
            std::snprintf(buffer, sizeof(buffer), "extra type%d pos(%.2f,%.2f,%.2f)", static_cast<int>(p.type),
                p.position.x, p.position.y, p.position.z);
            note(buffer);
        }
    }
    return mismatches;
}
