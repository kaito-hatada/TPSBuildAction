// -----------------------------
//  GameScene のうち、練習のやることリスト(LESSON / STEP)と目印(GHOST)の進み方をまとめたファイル。
//  欄の描画は GameSceneDraw.cpp の DrawLessonUI。
//  仕様: docs/練習場と編集の直し_仕様書.md §3
// -----------------------------
#include "GameSceneInternal.h"

#include "GameObject/Building/EditPatterns.h"
#include "scene/StageEditor/StageEditorController.h"
#include "system/Sound/SoundManager.h"

#if GAME_ENABLE_IMGUI
#include "system/ImGuiSystem.h"
#endif

namespace
{

// 「OK！」を出す秒数・全部終わった時の文を出す秒数・続けて ✓ が付く時の間。
constexpr float kLessonOkSeconds = 1.0f;
// setup=focus:lastbuilt で、壊す相手を黄色く光らせる秒数(札を閉じた後もしばらく光る)。
constexpr float kLessonFocusFlashSeconds = 4.0f;
constexpr float kLessonDoneTextSeconds = 3.0f;
constexpr float kLessonStepGapSeconds = 0.45f;

bool IsInsideLessonBox(const Vector3& p, const Vector3& lo, const Vector3& hi)
{
    return p.x >= lo.x && p.x <= hi.x && p.y >= lo.y && p.y <= hi.y && p.z >= lo.z && p.z <= hi.z;
}

// "x,y,z..x,y,z" を読む(StageObjects の area と同じ書き方)。
bool ParseLessonBox(const std::string& text, Vector3& lo, Vector3& hi)
{
    // "300..270" を %f で読むと "300." まで数に取られるので、".." で先に分ける。
    const std::size_t dots = text.find("..");
    if (dots == std::string::npos) {
        return false;
    }
    float v[6] = {};
    if (sscanf_s(text.substr(0, dots).c_str(), "%f,%f,%f", &v[0], &v[1], &v[2]) != 3
        || sscanf_s(text.substr(dots + 2).c_str(), "%f,%f,%f", &v[3], &v[4], &v[5]) != 3) {
        return false;
    }
    lo = Vector3(std::min(v[0], v[3]), std::min(v[1], v[4]), std::min(v[2], v[5]));
    hi = Vector3(std::max(v[0], v[3]), std::max(v[1], v[4]), std::max(v[2], v[5]));
    return true;
}

std::string TrimLesson(const std::string& text)
{
    const std::size_t first = text.find_first_not_of(" \t");
    if (first == std::string::npos) {
        return std::string();
    }
    const std::size_t last = text.find_last_not_of(" \t");
    return text.substr(first, last - first + 1);
}

bool IsEditGhost(GhostKind kind)
{
    return kind == GhostKind::EditWall || kind == GhostKind::EditFloor;
}

BuildingType GhostPieceType(GhostKind kind)
{
    switch (kind) {
    case GhostKind::Floor:
    case GhostKind::EditFloor:
        return BuildingType::Floor;
    case GhostKind::Stairs:
        return BuildingType::Stairs;
    default:
        return BuildingType::Wall;
    }
}

}

// -----------------------------
//  目印の場所のピースの置き方。建築と同じ変換(CreateWallPlacementAtGrid など)で作る。
// -----------------------------
BuildingPiecePlacement GameScene::MakeLessonGhostPlacement(const GhostDef& ghost) const
{
    const BuildingGridCoord coord{ ghost.gridX, ghost.gridY, ghost.gridZ };
    const BuildingType type = GhostPieceType(ghost.kind);
    BuildingPiecePlacement placement = (type == BuildingType::Wall)
        ? CreateWallPlacementAtGrid(coord, ghost.yaw)
        : CreateFloorOrStairsPlacementAtGrid(type, coord, ghost.yaw);
    // 見た目はプレイヤーが置いた時と同じ(壁・床は編集できる木、階段はただの1枚)。
    placement.isEditable = (type != BuildingType::Stairs);
    placement.isFixedGeometry = false;
    return placement;
}

// -----------------------------
//  開ける目印の対象。その場所にある同じ種類の壁・床(ステージの物でもプレイヤーの物でもよい)。
//  向き 0/2・1/3 は同じ線に乗るので、位置と向きの偶奇で比べる。
// -----------------------------
BuildingPieceComponent* GameScene::FindLessonGhostTarget(const GhostDef& ghost) const
{
    const BuildingPiecePlacement want = MakeLessonGhostPlacement(ghost);
    const float tolerance = std::max(1.0f, m_buildGridSpacing) * 0.3f;
    for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
        if (!rec.component || !rec.gameObject || rec.gameObject->IsDestroyRequested()) {
            continue;
        }
        const BuildingPiecePlacement& p = rec.component->GetPlacement();
        if (p.type != want.type || p.isMarker || p.isRespawnZone) {
            continue;
        }
        if (p.type == BuildingType::Wall && (p.yawQuarterTurns % 2) != (want.yawQuarterTurns % 2)) {
            continue;
        }
        const Vector3 d = p.position - want.position;
        if (std::abs(d.x) <= tolerance && std::abs(d.y) <= tolerance && std::abs(d.z) <= tolerance) {
            return rec.component;
        }
    }
    return nullptr;
}

// 開ける目印の対象のピースに、通れる穴(床なら落ちられる穴)が開いているか。
bool GameScene::IsLessonGhostOpened(const GhostDef& ghost) const
{
    if (!IsEditGhost(ghost.kind)) {
        return false;
    }
    const BuildingPieceComponent* target = FindLessonGhostTarget(ghost);
    if (!target) {
        return false;
    }
    const bool isFloor = (ghost.kind == GhostKind::EditFloor);
    const BuildingPiecePlacement& p = target->GetPlacement();
    const int cells = isFloor ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
    std::uint16_t openMask = 0;
    for (int i = 0; i < cells; ++i) {
        const bool on = isFloor ? p.floorCells[static_cast<std::size_t>(i)] : p.wallCells[static_cast<std::size_t>(i)];
        if (!on) {
            openMask = static_cast<std::uint16_t>(openMask | (1u << i));
        }
    }
    const EditPatterns::Info info = EditPatterns::Get().GetInfo(isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall, openMask);
    return isFloor ? info.fallthrough : info.passable;
}

bool GameScene::IsLessonGhostDone(const GhostDef& ghost) const
{
    if (IsEditGhost(ghost.kind)) {
        // 開ける目印: そのマスが全部開いている。
        const BuildingPieceComponent* target = FindLessonGhostTarget(ghost);
        if (!target) {
            return false;
        }
        const bool isFloor = (ghost.kind == GhostKind::EditFloor);
        std::uint16_t mask = 0;
        if (!EditPatterns::Catalog::ParseShape(isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall, ghost.cells, mask)
            || mask == 0) {
            return false;
        }
        const BuildingPiecePlacement& p = target->GetPlacement();
        const int cells = isFloor ? EditPatterns::kFloorCells : EditPatterns::kWallCells;
        for (int i = 0; i < cells; ++i) {
            if (((mask >> i) & 1u) == 0) {
                continue;
            }
            const bool on = isFloor ? p.floorCells[static_cast<std::size_t>(i)] : p.wallCells[static_cast<std::size_t>(i)];
            if (on) {
                return false;
            }
        }
        return true;
    }

    // 置く目印: プレイヤーが置いた同じ種類のピースが、その場所にある(階段・床は向きを問わない)。
    const BuildingPiecePlacement want = MakeLessonGhostPlacement(ghost);
    const float tolerance = std::max(1.0f, m_buildGridSpacing) * 0.3f;
    for (const BuildingPieceRecord& rec : m_buildingManager.GetPieces()) {
        if (!rec.component || !rec.gameObject || rec.gameObject->IsDestroyRequested() || !rec.component->IsPlayerPlaced()) {
            continue;
        }
        const BuildingPiecePlacement& p = rec.component->GetPlacement();
        if (p.type != want.type) {
            continue;
        }
        if (p.type == BuildingType::Wall && (p.yawQuarterTurns % 2) != (want.yawQuarterTurns % 2)) {
            continue;
        }
        const Vector3 d = p.position - want.position;
        if (std::abs(d.x) <= tolerance && std::abs(d.y) <= tolerance && std::abs(d.z) <= tolerance) {
            return true;
        }
    }
    return false;
}

// -----------------------------
//  行の条件。「A|B」はどちらか一方を満たせばよい。
// -----------------------------
bool GameScene::IsLessonConditionMet(const std::string& condition) const
{
    std::stringstream alternatives(condition);
    std::string part;
    while (std::getline(alternatives, part, '|')) {
        part = TrimLesson(part);
        const std::size_t colon = part.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const std::string type = part.substr(0, colon);
        const std::string arg = TrimLesson(part.substr(colon + 1));
        bool met = false;
        if (type == "build") {
            const bool building = m_isBuildingMode && !m_isWallEditMode;
            if (arg == "wall") {
                met = building && (m_buildPieceMode == BuildPieceMode::EditableWall || m_buildPieceMode == BuildPieceMode::PlainWall);
            }
            else if (arg == "floor") {
                met = building && (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor);
            }
            else if (arg == "stairs") {
                met = building && m_buildPieceMode == BuildPieceMode::PlainStairs;
            }
        }
        else if (type == "ghost") {
            for (const GhostDef& ghost : m_stageObjects.ghosts) {
                if (ghost.name == arg) {
                    met = IsLessonGhostDone(ghost);
                    break;
                }
            }
        }
        else if (type == "open") {
            // open:目印の名前 … その壁に通れる穴(床なら落ちられる穴)が開いた。形は黄色いマスと違ってよい。
            for (const GhostDef& ghost : m_stageObjects.ghosts) {
                if (ghost.name == arg) {
                    met = IsLessonGhostOpened(ghost);
                    break;
                }
            }
        }
        else if (type == "area") {
            Vector3 lo, hi;
            if (m_playerObject && ParseLessonBox(arg, lo, hi)) {
                met = IsInsideLessonBox(m_playerObject->GetTransform().GetPosition(), lo, hi);
            }
        }
        else if (type == "edit") {
            // 「一度やったか」で見る(その行より前にやっていても数える。§3.5)。
            if (arg == "start") {
                met = m_lessonEditStarted;
            }
            else if (arg == "pattern") {
                met = m_editPatternChosen;
            }
            else if (arg == "applied") {
                met = m_lessonEditApplied;
            }
        }
        else if (type == "move") {
            // move:距離 … この行を出してから歩いた距離(グリッド 90 の数。ステージの倍率を掛ける。2026-12-07)。
            met = m_lessonMoveDistance >= static_cast<float>(std::atof(arg.c_str())) * m_stageScale.h;
        }
        else if (type == "switch") {
            // switch:N … この行を出してから、持っていた建築と違う種類を N 種類以上持った(2026-12-07)。
            met = static_cast<int>(m_lessonSwitchKinds.size()) >= std::atoi(arg.c_str());
        }
        else if (type == "camera") {
            // camera:角度 … この行を出してからカメラを動かした角度の合計(左右と上下。2026-12-07 依頼者「15°以上動かしたら」)。
            met = m_lessonCameraTurnDegrees >= static_cast<float>(std::atof(arg.c_str()));
        }
        else if (type == "destroy") {
            // destroy:any … この挑戦の間に X で何か壊した(その行より前でも数える)。
            met = m_lessonDestroyed;
        }
        if (met) {
            return true;
        }
    }
    return false;
}

std::vector<const StepDef*> GameScene::GetLessonSteps(int lessonIndex) const
{
    std::vector<const StepDef*> steps;
    if (lessonIndex < 0 || lessonIndex >= static_cast<int>(m_stageObjects.lessons.size())) {
        return steps;
    }
    const std::string& name = m_stageObjects.lessons[static_cast<std::size_t>(lessonIndex)].name;
    for (const StepDef& step : m_stageObjects.steps) {
        if (step.lesson == name) {
            steps.push_back(&step);
        }
    }
    std::stable_sort(steps.begin(), steps.end(), [](const StepDef* a, const StepDef* b) { return a->order < b->order; });
    return steps;
}

bool GameScene::IsLessonKeyFlashing(const char* key) const
{
    if (!key || m_lessonFlashKey.empty()) {
        return false;
    }
    if (m_lessonFlashKey == key) {
        return true;
    }
    // 「床に切り替えよう」のような切り替えの行(key=wheel・done=build:floor など)は、切り替えた先の種類の札
    // (建築バーの床・階段)も光らせる(2026-11-11 依頼者指摘。コントローラーは RB を押す文なので床の札が光らないと分からない)。
    return m_lessonFlashKey == "wheel" && !m_lessonFlashBuildTarget.empty() && m_lessonFlashBuildTarget == key;
}

void GameScene::ResetLessonState()
{
    m_lessonRuntime.assign(m_stageObjects.lessons.size(), LessonRuntime());
    m_activeLessonIndex = -1;
    m_lessonOkRemaining = 0.0f;
    m_lessonDoneTextRemaining = 0.0f;
    m_lessonStepCooldown = 0.0f;
    m_lessonEditStarted = false;
    m_lessonEditApplied = false;
    m_lessonDestroyed = false;
    m_editPatternChosen = false;
    m_lessonFlashKey.clear();
    m_lessonFlashBuildTarget.clear();
    m_lessonCardOpen = false;
    m_lessonCardShownSeconds = 0.0f;
    GameSettings::GetInstance().SetBlockedActions(0);
    UpdateLessonGhostVisibility(false);
}

// -----------------------------
//  説明の札(STEP の intro)と、入力を絞る(allow)。
//  第2回審査会の指摘「見てほしい順に1つずつフォーカスする。フォーカスを移す時は決定を押して次へ。
//  その間は入力を絞る」(docs/第3回審査会_指示文.md §1.3。2026-11-26 依頼者「おすすめで作る」)。
// -----------------------------
const StepDef* GameScene::GetCurrentLessonStep() const
{
    if (m_activeLessonIndex < 0 || m_activeLessonIndex >= static_cast<int>(m_lessonRuntime.size())) {
        return nullptr;
    }
    const LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)];
    if (runtime.finished) {
        return nullptr;
    }
    const std::vector<const StepDef*> steps = GetLessonSteps(m_activeLessonIndex);
    if (runtime.doneCount < 0 || runtime.doneCount >= static_cast<int>(steps.size())) {
        return nullptr;
    }
    // delay= / start= を待っている間は、まだ出さない(札・下の大きな文・入力の絞りも無し)。
    if (runtime.readyFor != runtime.doneCount) {
        return nullptr;
    }
    return steps[static_cast<std::size_t>(runtime.doneCount)];
}

bool GameScene::IsLessonStepShown(int lessonIndex, int stepIndex) const
{
    if (lessonIndex < 0 || lessonIndex >= static_cast<int>(m_lessonRuntime.size())) {
        return false;
    }
    const LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(lessonIndex)];
    return stepIndex != runtime.doneCount || runtime.finished || runtime.readyFor == runtime.doneCount;
}

// move: / camera: の条件のために、今の行を出してから歩いた距離・カメラを動かした角度を数える。
void GameScene::UpdateLessonTracking()
{
    if (!m_playerObject) {
        return;
    }
    const Vector3 p = m_playerObject->GetTransform().GetPosition();
    const float yaw = m_tpsCamera ? m_tpsCamera->GetYaw() : 0.0f;
    const float pitch = m_tpsCamera ? m_tpsCamera->GetPitch() : 0.0f;
    if (m_lessonTrackValid) {
        const float dx = p.x - m_lessonTrackPos.x;
        const float dz = p.z - m_lessonTrackPos.z;
        const float step = std::sqrt(dx * dx + dz * dz);
        // やられて戻った時などの大きな飛びは数えない。
        if (step < 200.0f) {
            m_lessonMoveDistance += step;
        }
        float dyaw = yaw - m_lessonTrackYaw;
        while (dyaw > DirectX::XM_PI) dyaw -= DirectX::XM_2PI;
        while (dyaw < -DirectX::XM_PI) dyaw += DirectX::XM_2PI;
        m_lessonCameraTurnDegrees += DirectX::XMConvertToDegrees(std::abs(dyaw) + std::abs(pitch - m_lessonTrackPitch));
    }
    m_lessonTrackPos = p;
    m_lessonTrackYaw = yaw;
    m_lessonTrackPitch = pitch;
    m_lessonTrackValid = true;
    // switch: の条件。持っている建築の種類を覚える(この行を出した時に持っていた種類は数えない)。
    const int kind = GetLessonHeldBuildKind();
    if (kind >= 0 && kind != m_lessonSwitchStartKind) {
        m_lessonSwitchKinds.insert(kind);
    }
}

void GameScene::ResetLessonTracking()
{
    m_lessonMoveDistance = 0.0f;
    m_lessonCameraTurnDegrees = 0.0f;
    m_lessonTrackValid = false;
    m_lessonSwitchKinds.clear();
    m_lessonSwitchStartKind = GetLessonHeldBuildKind();
}

// 今持っている建築の種類(0 壁 / 1 床 / 2 階段。素手・編集中は -1)。
int GameScene::GetLessonHeldBuildKind() const
{
    if (!m_isBuildingMode || m_isWallEditMode) {
        return -1;
    }
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
    case BuildPieceMode::PlainWall: return 0;
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor: return 1;
    case BuildPieceMode::PlainStairs: return 2;
    }
    return -1;
}

// 台本で動かしている間は、札をすぐ閉じ・入力を絞らない(LESSON_CARD_AUTO 0 の時だけ確かめる)。進めない所・準備も同じ。
bool GameScene::IsLessonScriptBypass() const
{
#if GAME_ENABLE_DEBUG_UI
    return m_debugScriptActive && m_debugLessonCardAuto;
#else
    return false;
#endif
}

// カメラを、その点が画面の真ん中(カーソル)に来る向きにする。
void GameScene::AimLessonCameraAt(const Vector3& target)
{
    if (!m_tpsCamera) {
        return;
    }
    const Vector3 origin = m_tpsCamera->GetAimOrigin();
    const Vector3 d = target - origin;
    const float horizontal = std::sqrt(d.x * d.x + d.z * d.z);
    if (horizontal < 1.0f && std::abs(d.y) < 1.0f) {
        return;
    }
    m_tpsCamera->SetYaw(std::atan2(d.x, d.z));
    m_tpsCamera->SetPitch(std::atan2(d.y, std::max(1.0f, horizontal)));
}

// -----------------------------
//  行を出す前にそろえる状態(STEP の setup=。2026-12-07 依頼者「建築の状態を説明してから」「壊す建築をフォーカスして」)。
// -----------------------------
void GameScene::RunLessonStepSetup(const StepDef& step)
{
    if (step.setup.empty() || IsLessonScriptBypass()) {
        return;
    }
    std::stringstream list(step.setup);
    std::string item;
    while (std::getline(list, item, ',')) {
        item = TrimLesson(item);
        if (item == "build:wall" || item == "build:floor" || item == "build:stairs") {
            if (m_isWallEditMode) {
                CancelWallEdit();
            }
            m_buildPieceMode = (item == "build:wall") ? BuildPieceMode::EditableWall
                : (item == "build:floor") ? BuildPieceMode::EditableFloor : BuildPieceMode::PlainStairs;
            m_isBuildingMode = true;
            if (m_playerControllerComponent && m_playerControllerComponent->IsDashActive()) {
                m_playerControllerComponent->CancelDash();
                m_dashRestoreBuild = false;
            }
            RefreshWallPreview();
            m_lessonSwitchStartKind = GetLessonHeldBuildKind();
        }
        else if (item == "focus:preview") {
            RefreshWallPreview();
            if (m_isBuildingMode && m_wallPreviewHasTarget) {
                AimLessonCameraAt(m_wallPreviewPlacement.position);
                RefreshWallPreview();
            }
        }
        else if (item == "focus:lastbuilt") {
            // 最後に建てた(今も残っている)自分の建築へカメラを向け、黄色く光らせる。壊す相手が分かるように。
            const std::vector<BuildingPieceRecord>& pieces = m_buildingManager.GetPieces();
            for (auto it = pieces.rbegin(); it != pieces.rend(); ++it) {
                if (it->component && it->component->IsPlayerPlaced() && !it->placement.isMarker) {
                    AimLessonCameraAt(it->placement.position);
                    it->component->FlashStopHighlight(kLessonFocusFlashSeconds);
                    m_lessonFocusPiece = it->component;
                    break;
                }
            }
        }
        else if (item == "focus:breakable") {
            // 一番近い「壊せる」ステージのピースへカメラを向け、その行の間ずっと黄色く光らせる
            // (2026-12-07 依頼者「元々置いてある壁をフォーカスして壊すように促す」。光らせ続けるのは UpdateLessonFocusFlash)。
            const Vector3 p = m_playerObject ? m_playerObject->GetTransform().GetPosition() : Vector3();
            const BuildingPieceRecord* best = nullptr;
            float bestDist = FLT_MAX;
            for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
                if (!record.component || record.component->IsPlayerPlaced() || !record.placement.isBreakable || record.placement.isMarker) {
                    continue;
                }
                const float d = (record.placement.position - p).LengthSquared();
                if (d < bestDist) {
                    bestDist = d;
                    best = &record;
                }
            }
            if (best) {
                AimLessonCameraAt(best->placement.position);
                best->component->FlashStopHighlight(kLessonFocusFlashSeconds);
                m_lessonFocusPiece = best->component;
            }
        }
    }
}

// -----------------------------
//  focus: で向けたピースを、その行の間(壊すまで)光らせ続ける(2026-12-07 依頼者「どれが光っているか分からなくなる」)。
// -----------------------------
void GameScene::UpdateLessonFocusFlash(const StepDef* currentStep)
{
    if (!m_lessonFocusPiece) {
        return;
    }
    const bool keep = currentStep && currentStep->setup.find("focus:") != std::string::npos
        && currentStep->setup.find("focus:preview") == std::string::npos;
    if (!keep || !m_buildingManager.FindRecordByComponent(m_lessonFocusPiece)) {
        m_lessonFocusPiece = nullptr;
        return;
    }
    m_lessonFocusPiece->KeepStopHighlight();
}

// -----------------------------
//  進めない所(LESSON の block=)。その行ができるまで入ろうとすると押し戻し、警告文を出す(2026-12-07)。
// -----------------------------
void GameScene::UpdateLessonBlocks(float deltaSeconds)
{
    m_lessonBlockWarnCooldown = std::max(0.0f, m_lessonBlockWarnCooldown - deltaSeconds);
    if (!m_playerObject || IsLessonScriptBypass()) {
        return;
    }
    const Vector3 p = m_playerObject->GetTransform().GetPosition();
    for (std::size_t i = 0; i < m_stageObjects.lessons.size(); ++i) {
        const LessonDef& lesson = m_stageObjects.lessons[i];
        if ((lesson.blockMax - lesson.blockMin).LengthSquared() <= 0.0f || i >= m_lessonRuntime.size()) {
            continue;
        }
        const LessonRuntime& runtime = m_lessonRuntime[i];
        const bool open = runtime.finished || (lesson.blockUntil > 0 && runtime.doneCount >= lesson.blockUntil);
        if (open || !IsInsideLessonBox(p, lesson.blockMin, lesson.blockMax)) {
            continue;
        }
        if (m_lessonBlockSafeValid) {
            m_playerObject->GetTransform().SetPosition(m_lessonBlockSafePos);
            if (m_playerBuildingCollisionComponent) {
                m_playerBuildingCollisionComponent->ForgetPreviousPosition();
            }
        }
        if (m_lessonBlockWarnCooldown <= 0.0f) {
            ShowStageWarning(lesson.blockText.empty() ? reinterpret_cast<const char*>(u8"やることをしよう！") : lesson.blockText.c_str());
            m_lessonBlockWarnCooldown = 2.0f;
        }
        return;
    }
    m_lessonBlockSafePos = p;
    m_lessonBlockSafeValid = true;
}

void GameScene::CloseLessonCard()
{
    if (!m_lessonCardOpen) {
        return;
    }
    m_lessonCardOpen = false;
    m_lessonCardShownSeconds = 0.0f;
    // 閉じた押しで、続けて置く・跳ぶなどが始まらないようにする。
    m_buildHoldArmed = false;
    m_buildPressAction = InputAction::Count;
    SoundManager::PlaySE(SeId::UiSelect);
    ApplyLessonInputBlock();
}

void GameScene::SkipActiveLesson()
{
    if (m_activeLessonIndex >= 0 && m_activeLessonIndex < static_cast<int>(m_lessonRuntime.size())) {
        LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)];
        runtime.finished = true;
        runtime.doneCount = static_cast<int>(GetLessonSteps(m_activeLessonIndex).size());
        m_activeLessonIndex = -1;
    }
    m_lessonCardOpen = false;
    m_lessonCardShownSeconds = 0.0f;
    m_buildHoldArmed = false;
    m_buildPressAction = InputAction::Count;
    SoundManager::PlaySE(SeId::UiSelect);
    GameSettings::GetInstance().SetBlockedActions(0);
    UpdateLessonGhostVisibility(false);
}

void GameScene::UpdateLessonCardInput(float deltaSeconds)
{
    if (!m_lessonCardOpen) {
        return;
    }
    m_lessonCardShownSeconds += std::max(0.0f, deltaSeconds);
#if GAME_ENABLE_DEBUG_UI
    // 台本で動かしている間は、札を確かめる台本(LESSON_CARD_AUTO 0)のほかはすぐ閉じる(通しの台本が止まらないように)。
    if (m_debugScriptActive && m_debugLessonCardAuto) {
        CloseLessonCard();
        return;
    }
#endif
    // 前の行を終えた押し(Space で跳んだ・左クリックで置いた)で、すぐ閉じないように少し待つ。
    constexpr float kLessonCardMinSeconds = 0.4f;
    if (m_lessonCardShownSeconds < kLessonCardMinSeconds) {
        return;
    }
    auto& input = CDirectInput::GetInstance();
    const auto& pad = GamepadInput::GetInstance();
    if (input.CheckKeyBufferTrigger(DIK_BACK) || pad.IsTriggered(PadButton::View)) {
        SkipActiveLesson();
        return;
    }
    if (input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE) || input.GetMouseLButtonTrigger()
        || pad.IsTriggered(PadButton::A)) {
        CloseLessonCard();
        return;
    }
    TryCloseLessonCardByBuildButton();
}

// -----------------------------
//  建築を持ち替える行(done が build: / switch:)の札は、その建築のボタンでも閉じ、押した建築をそのまま持つ
//  (2026-12-07 依頼者「壁建築ボタンを押したら次へ」「V・R を押して次の練習を出す」)。
//  閉じられるのは allow= で使える建築のボタンだけ。今持っている種類のボタン(押すと建築をやめる)は除く。
// -----------------------------
bool GameScene::TryCloseLessonCardByBuildButton()
{
    const StepDef* step = GetCurrentLessonStep();
    if (!step || (step->done.rfind("build:", 0) != 0 && step->done.rfind("switch:", 0) != 0)) {
        return false;
    }
    const auto allowed = [&](const char* group) {
        if (step->allow.empty()) {
            return true;
        }
        std::stringstream list(step->allow);
        std::string name;
        while (std::getline(list, name, ',')) {
            name = TrimLesson(name);
            if (name == group || name == "build") {
                return true;
            }
        }
        return false;
    };
    auto& settings = GameSettings::GetInstance();
    const int held = GetLessonHeldBuildKind();
    struct Button { const char* group; InputAction action; BuildPieceMode mode; int kind; };
    static const Button kButtons[] = {
        { "wall", InputAction::BuildWall, BuildPieceMode::EditableWall, 0 },
        { "floor", InputAction::BuildFloor, BuildPieceMode::EditableFloor, 1 },
        { "stairs", InputAction::BuildStair, BuildPieceMode::PlainStairs, 2 },
    };
    for (const Button& b : kButtons) {
        if (b.kind == held || !allowed(b.group)) {
            continue;
        }
        if (settings.IsActionTriggered(b.action) || settings.IsPadActionTriggered(b.action)) {
            CloseLessonCard();
            ActivateBuildPieceMode(b.mode);
            return true;
        }
    }
    // RB / LB(種類を次 / 前)。コントローラーでは壁・床・階段のボタンが初めは無いので、どれかの建築のボタンを
    // 使ってよい行なら RB / LB でも閉じる(2026-12-10 依頼者・案X)。
    const bool cycleAllowed = allowed("cycle") || allowed("wall") || allowed("floor") || allowed("stairs");
    const bool cycleNext = settings.IsActionTriggered(InputAction::CycleBuild) || settings.IsPadActionTriggered(InputAction::CycleBuild);
    const bool cyclePrev = settings.IsActionTriggered(InputAction::CycleBuildPrev) || settings.IsPadActionTriggered(InputAction::CycleBuildPrev);
    if (cycleAllowed && (cycleNext || cyclePrev)) {
        BuildPieceMode next = m_buildPieceMode;
        if (m_isBuildingMode) {
            const BuildPieceMode order[] = { BuildPieceMode::EditableWall, BuildPieceMode::EditableFloor, BuildPieceMode::PlainStairs };
            int index = (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor) ? 1
                : (m_buildPieceMode == BuildPieceMode::PlainStairs) ? 2 : 0;
            index = (index + (cycleNext ? 1 : 2)) % 3;
            next = order[index];
        }
        CloseLessonCard();
        ActivateBuildPieceMode(next);
        return true;
    }
    return false;
}

void GameScene::ApplyLessonInputBlock()
{
    std::uint32_t mask = 0;
    const bool playing = (m_gameState == GameState::Playing) && !m_isDying && m_stageCueActive < 0;
    const StepDef* step = (playing && !m_lessonCardOpen) ? GetCurrentLessonStep() : nullptr;
    bool scriptBypass = false;
#if GAME_ENABLE_DEBUG_UI
    // 台本で動かしている間は、札を確かめる台本(LESSON_CARD_AUTO 0)のほかは絞らない(ほかの台本の操作を止めないように)。
    scriptBypass = m_debugScriptActive && m_debugLessonCardAuto;
#endif
    if (step && !step->allow.empty() && !scriptBypass) {
        // 絞る対象の操作(ポーズ・カメラは絞らない)。
        struct Group { const char* name; std::initializer_list<InputAction> actions; };
        static const Group kGroups[] = {
            { "move", { InputAction::MoveForward, InputAction::MoveBackward, InputAction::MoveLeft, InputAction::MoveRight } },
            { "jump", { InputAction::Jump, InputAction::Climb } },
            { "dash", { InputAction::Sprint, InputAction::Crouch } },
            { "build", { InputAction::BuildWall, InputAction::BuildFloor, InputAction::BuildStair, InputAction::CycleBuild,
                         InputAction::CycleBuildPrev, InputAction::CancelBuild, InputAction::UndoBuild } },
            { "place", { InputAction::ConfirmEdit } },
            { "edit", { InputAction::Edit, InputAction::ConfirmEdit, InputAction::ResetEdit, InputAction::SwitchEditMode } },
            { "destroy", { InputAction::Destroy } },
            // 建築のボタンを1つずつ(2026-12-07 依頼者「指定したボタン以外は入力できないように」)。
            // コントローラーは初め壁・床・階段のボタンが無く RB / LB で持つので、どれかを許す行では RB / LB も使える
            // (2026-12-10 依頼者・案X。キーマウではホイールの切り替えも効くようになる)。
            { "wall", { InputAction::BuildWall, InputAction::CycleBuild, InputAction::CycleBuildPrev } },
            { "floor", { InputAction::BuildFloor, InputAction::CycleBuild, InputAction::CycleBuildPrev } },
            { "stairs", { InputAction::BuildStair, InputAction::CycleBuild, InputAction::CycleBuildPrev } },
            { "cycle", { InputAction::CycleBuild, InputAction::CycleBuildPrev } },
        };
        for (const Group& g : kGroups) {
            for (InputAction a : g.actions) {
                mask |= 1u << static_cast<std::uint32_t>(a);
            }
        }
        std::stringstream allowed(step->allow);
        std::string name;
        while (std::getline(allowed, name, ',')) {
            name = TrimLesson(name);
            for (const Group& g : kGroups) {
                if (name == g.name) {
                    for (InputAction a : g.actions) {
                        mask &= ~(1u << static_cast<std::uint32_t>(a));
                    }
                }
            }
        }
    }
    GameSettings::GetInstance().SetBlockedActions(mask);
}

// -----------------------------
//  目印(置く目印)の見た目を作る。開ける目印は対象のピースへ黄色いマスを付けるだけなので作らない。
// -----------------------------
void GameScene::RebuildLessonGhosts()
{
    // 前に付けた黄色いマスを外す(作り直しで別のピースが対象になることがある)。
    for (BuildingPieceComponent* target : m_lessonHintTargets) {
        if (m_buildingManager.FindRecordByComponent(target)) {
            target->SetHintCells({}, false);
        }
    }
    m_lessonHintTargets.clear();
    m_lessonGhostObjects.assign(m_stageObjects.ghosts.size(), nullptr);
    for (std::size_t i = 0; i < m_stageObjects.ghosts.size(); ++i) {
        const GhostDef& ghost = m_stageObjects.ghosts[i];
        if (IsEditGhost(ghost.kind)) {
            continue;
        }
        GameObject* obj = CreateGameObject("LessonGhost");
        auto* comp = obj ? obj->AddComponent<BuildingPieceComponent>() : nullptr;
        if (!comp) {
            if (obj) {
                obj->Destroy();
            }
            continue;
        }
        comp->SetPreview(true);
        comp->SetPreviewStyle(BuildingPreviewStyle::Hint);
        comp->SetMaterialKind(BuildingMaterialKind::Build);
        comp->SetPlacement(MakeLessonGhostPlacement(ghost));
        obj->SetActive(false);
        m_stageObjectGameObjects.push_back(obj);
        m_lessonGhostObjects[i] = obj;
    }
    if (m_lessonRuntime.size() != m_stageObjects.lessons.size()) {
        m_lessonRuntime.assign(m_stageObjects.lessons.size(), LessonRuntime());
        m_activeLessonIndex = -1;
    }
    if (m_activeLessonIndex >= static_cast<int>(m_stageObjects.lessons.size())) {
        m_activeLessonIndex = -1;
    }
#if GAME_ENABLE_IMGUI
    // 説明の札と下寄りの行は大きい字(Large)で出すので、使う字を先に焼いておく(途中で焼き直すと止まるため)。
    ImGuiSystem::RequestHudGlyphs(reinterpret_cast<const char*>(u8"次へ 練習を飛ばす 決定 やること"));
    for (const StepDef& step : m_stageObjects.steps) {
        for (const std::string* text : { &step.text, &step.padText, &step.intro, &step.padIntro }) {
            if (!text->empty()) {
                ImGuiSystem::RequestHudGlyphs(ExpandInputTokens(*text, false).c_str());
                ImGuiSystem::RequestHudGlyphs(ExpandInputTokens(*text, true).c_str());
            }
        }
    }
    for (const LessonDef& lesson : m_stageObjects.lessons) {
        ImGuiSystem::RequestHudGlyphs(lesson.title.c_str());
    }
#endif
}

// -----------------------------
//  目印を出す/消す。出すのは「今の行」の目印だけ(エディタで止まっている間は全部)。
// -----------------------------
void GameScene::UpdateLessonGhostVisibility(bool showAll)
{
    // 今の行("LESSON名:行の番号")。
    std::string currentStep;
    std::string currentLesson;
    int currentOrder = 0;
    if (!showAll && m_activeLessonIndex >= 0 && m_activeLessonIndex < static_cast<int>(m_lessonRuntime.size())
        && !m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)].finished) {
        const std::vector<const StepDef*> steps = GetLessonSteps(m_activeLessonIndex);
        const int done = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)].doneCount;
        if (done >= 0 && done < static_cast<int>(steps.size()) && m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)].readyFor == done) {
            currentLesson = steps[static_cast<std::size_t>(done)]->lesson;
            currentOrder = steps[static_cast<std::size_t>(done)]->order;
            currentStep = currentLesson + ":" + std::to_string(currentOrder);
        }
    }

    // 黄色いマスは毎回付け直す(対象のピースが消えたり変わったりするため)。
    for (BuildingPieceComponent* target : m_lessonHintTargets) {
        if (m_buildingManager.FindRecordByComponent(target)) {
            target->SetHintCells({}, false);
        }
    }
    m_lessonHintTargets.clear();

    for (std::size_t i = 0; i < m_stageObjects.ghosts.size(); ++i) {
        const GhostDef& ghost = m_stageObjects.ghosts[i];
        const bool shown = showAll || (!currentStep.empty() && ghost.step == currentStep);
        if (IsEditGhost(ghost.kind)) {
            BuildingPieceComponent* target = FindLessonGhostTarget(ghost);
            // 開けるマスは、その行より前でも、そのピースの編集を始めたら出す(どこを開ければよいか最初から分かるように)。
            bool shownWhileEditing = false;
            if (!shown && !currentStep.empty() && target && m_isWallEditMode && m_editTargetWallComponent == target) {
                const std::size_t colon = ghost.step.rfind(':');
                shownWhileEditing = colon != std::string::npos && ghost.step.substr(0, colon) == currentLesson
                    && currentOrder < std::atoi(ghost.step.c_str() + colon + 1);
            }
            if (!shown && !shownWhileEditing) {
                continue;
            }
            std::uint16_t mask = 0;
            const bool isFloor = (ghost.kind == GhostKind::EditFloor);
            if (!target || !EditPatterns::Catalog::ParseShape(isFloor ? EditPatterns::Kind::Floor : EditPatterns::Kind::Wall, ghost.cells, mask)) {
                continue;
            }
            std::array<bool, 9> cells{};
            for (std::size_t c = 0; c < cells.size(); ++c) {
                cells[c] = ((mask >> c) & 1u) != 0;
            }
            target->SetHintCells(cells, true);
            m_lessonHintTargets.push_back(target);
            continue;
        }
        GameObject* obj = (i < m_lessonGhostObjects.size()) ? m_lessonGhostObjects[i] : nullptr;
        if (!obj) {
            continue;
        }
        bool visible = shown && (showAll || !IsLessonGhostDone(ghost));
        // 建築のプレビューがちょうど目印の所に出ている間は、面が重なってちらつくので目印を隠す(水色のプレビューだけ見せる)。
        if (visible && !showAll && m_isBuildingMode && m_wallPreviewHasTarget) {
            const BuildingPiecePlacement want = MakeLessonGhostPlacement(ghost);
            const Vector3 d = m_wallPreviewPlacement.position - want.position;
            if (m_wallPreviewPlacement.type == want.type && d.LengthSquared() < 1.0f) {
                visible = false;
            }
        }
        obj->SetActive(visible);
    }
}

// -----------------------------
//  やることリストの進み方(§3.2・§3.5)。
//  範囲に入ったリストを出し始め、今の行の条件を満たしたら ✓ を付けて次の行へ(1行ずつ順番に)。
// -----------------------------
void GameScene::UpdateLessons(float deltaSeconds)
{
    const float dt = std::max(0.0f, deltaSeconds);
    m_lessonOkRemaining = std::max(0.0f, m_lessonOkRemaining - dt);
    m_lessonStepCooldown = std::max(0.0f, m_lessonStepCooldown - dt);
    if (m_lessonDoneTextRemaining > 0.0f) {
        m_lessonDoneTextRemaining = std::max(0.0f, m_lessonDoneTextRemaining - dt);
        if (m_lessonDoneTextRemaining <= 0.0f) {
            m_activeLessonIndex = -1;   // 文を出し終えたら欄を閉じる
        }
    }
    m_lessonFlashKey.clear();
    m_lessonFlashBuildTarget.clear();

    if (!m_stageObjectsActive || m_stageObjects.lessons.empty()) {
        m_activeLessonIndex = -1;
        UpdateLessonGhostVisibility(false);
        return;
    }
    if (m_lessonRuntime.size() != m_stageObjects.lessons.size()) {
        m_lessonRuntime.assign(m_stageObjects.lessons.size(), LessonRuntime());
        m_activeLessonIndex = -1;
    }

    // 演出の間・やられている間・クリア後は進めない(欄はそのまま)。
    const bool playing = (m_gameState == GameState::Playing) && !m_isDying && m_stageCueActive < 0 && m_playerObject;
    if (playing && !m_lessonCardOpen) {
        UpdateLessonBlocks(dt);
    }
    if (playing && m_lessonDoneTextRemaining <= 0.0f) {
        // 範囲に入った、まだ終わっていないリストを出す(大きさ0の範囲は、いつも範囲内)。
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        for (std::size_t i = 0; i < m_stageObjects.lessons.size(); ++i) {
            const LessonDef& lesson = m_stageObjects.lessons[i];
            LessonRuntime& runtime = m_lessonRuntime[i];
            if (runtime.finished || static_cast<int>(i) == m_activeLessonIndex) {
                continue;
            }
            const Vector3 size = lesson.areaMax - lesson.areaMin;
            const bool always = size.x <= 0.0f || size.y <= 0.0f || size.z <= 0.0f;
            if (always || IsInsideLessonBox(p, lesson.areaMin, lesson.areaMax)) {
                runtime.started = true;
                m_activeLessonIndex = static_cast<int>(i);
                break;
            }
        }
    }

    if (m_activeLessonIndex >= 0 && m_activeLessonIndex < static_cast<int>(m_lessonRuntime.size())) {
        LessonRuntime& runtime = m_lessonRuntime[static_cast<std::size_t>(m_activeLessonIndex)];
        const std::vector<const StepDef*> steps = GetLessonSteps(m_activeLessonIndex);
        // この行を出すのを待つ(delay= の秒数・start= の条件。2026-12-07)。待っている間は札も ✓ も見ない。
        if (!runtime.finished && runtime.doneCount < static_cast<int>(steps.size()) && runtime.readyFor != runtime.doneCount) {
            const StepDef& next = *steps[static_cast<std::size_t>(runtime.doneCount)];
            if (playing) {
                runtime.waitElapsed += dt;
            }
            const bool delayOk = runtime.waitElapsed >= next.delay;
            const bool startOk = next.start.empty() || (playing && IsLessonConditionMet(next.start));
            if (playing && delayOk && startOk) {
                runtime.readyFor = runtime.doneCount;
                ResetLessonTracking();
                RunLessonStepSetup(next);
            }
        }
        const bool stepReady = runtime.finished || runtime.readyFor == runtime.doneCount;
        if (playing && stepReady) {
            UpdateLessonTracking();
        }
        // この行に説明があり、まだ出していなければ、✓ を見る前に札を出す(「OK！」を見せてから)。
        const bool needIntro = stepReady && !runtime.finished && playing && m_lessonStepCooldown <= 0.0f && m_lessonOkRemaining <= 0.0f
            && runtime.doneCount < static_cast<int>(steps.size())
            && !steps[static_cast<std::size_t>(runtime.doneCount)]->intro.empty()
            && runtime.introShownFor != runtime.doneCount;
        if (needIntro) {
            runtime.introShownFor = runtime.doneCount;
            m_lessonCardOpen = true;
            m_lessonCardShownSeconds = 0.0f;
        }
        const bool introPending = !runtime.finished && runtime.doneCount < static_cast<int>(steps.size())
            && !steps[static_cast<std::size_t>(runtime.doneCount)]->intro.empty()
            && runtime.introShownFor != runtime.doneCount;
        if (stepReady && !runtime.finished && playing && !m_lessonCardOpen && !introPending && m_lessonStepCooldown <= 0.0f
            && runtime.doneCount < static_cast<int>(steps.size())
            && IsLessonConditionMet(steps[static_cast<std::size_t>(runtime.doneCount)]->done)) {
            ++runtime.doneCount;
            runtime.waitElapsed = 0.0f;
            m_lessonOkRemaining = kLessonOkSeconds;
            m_lessonStepCooldown = kLessonStepGapSeconds;
            SoundManager::PlaySE(SeId::LessonStep);
            if (runtime.doneCount >= static_cast<int>(steps.size())) {
                runtime.finished = true;
                m_lessonDoneTextRemaining = kLessonDoneTextSeconds;
            }
        }
        if (runtime.readyFor == runtime.doneCount && !runtime.finished && runtime.doneCount < static_cast<int>(steps.size())) {
            const StepDef& step = *steps[static_cast<std::size_t>(runtime.doneCount)];
            m_lessonFlashKey = step.key;
            // done が build:wall / build:floor / build:stairs の行は、その種類の札も光らせる(IsLessonKeyFlashing)。
            m_lessonFlashBuildTarget.clear();
            for (const char* kind : { "wall", "floor", "stairs" }) {
                if (step.done.find(std::string("build:") + kind) != std::string::npos) {
                    m_lessonFlashBuildTarget = kind;
                }
            }
        }
    }
    UpdateLessonFocusFlash(playing ? GetCurrentLessonStep() : nullptr);
    UpdateLessonGhostVisibility(false);
    ApplyLessonInputBlock();
}
