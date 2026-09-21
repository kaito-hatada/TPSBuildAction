// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include "GameScene.h"

#include <algorithm>
#include <chrono>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "Application.h"
#include "system/C3DShape.h"
#include "Component/Building/BuildingGridRenderComponent.h"
#include "Component/Building/BuildingPieceComponent.h"
#include "Component/Debug/TransformDebugControlComponent.h"
#include "Component/Player/PlayerAnimationComponent.h"
#include "Component/Player/PlayerBuildingCollisionComponent.h"
#include "Component/Player/PlayerControllerComponent.h"
#include "Component/Player/PlayerGroundCollisionComponent.h"
#include "Component/Renderer/GroundRenderComponent.h"
#include "Component/Renderer/SpikeFieldRenderComponent.h"
#include "Component/Renderer/GoalFlagRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingPlacementResolver.h"
#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Core/GameObject.h"
#include "GameObject/Player/PlayerFactory.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/CameraManager.h"
#include "system/CDirectInput.h"
#include "system/GameSettings.h"
#include "system/Scene/scenemanager.h"
#include "system/ShadowMap.h"
#include "system/SkyRenderer.h"
#include "system/Sound/SoundManager.h"
#include "system/utility.h"
#include "scene/LoadingScene.h"
#include "scene/StageClearScene.h"
#include "scene/StageEditorController.h"

#if GAME_ENABLE_DEBUG_CAMERA
#include "system/DebugFreeCamera.h"
#endif

#if GAME_ENABLE_DEBUG_UI
#include <filesystem>
#include <wincodec.h>
#include <ScreenGrab.h>
#include "system/DebugUI.h"
#include "system/renderer.h"
#endif

#if GAME_ENABLE_GAME_UI
#include <vector>
#include "system/ImGuiSystem.h"
#include "system/imgui/imgui.h"
#endif

#pragma endregion

// -----------------------------
//  このファイル内だけで使用する定数をまとめる。
// -----------------------------
#pragma region 内部処理

namespace
{

// Y=-5(上面-3)は、Plain Floor(y=-1、厚み2→上面0/下面-2)の下面より低く保ち、
// 装飾用地面とPlain Floorの上面が同じ高さになって起きていたZファイティング
// (カメラを動かすと地面がチカチカする不具合)を避けるための値。
const Vector3 kGroundInitialPosition(0.0f, -5.0f, 0.0f);
const Vector3 kGroundInitialSize(1200.0f, 4.0f, 1200.0f);
const Vector3 kFreeBuildGroundSize(3600.0f, 4.0f, 3600.0f);
const Color kGroundInitialColor(0.22f, 0.30f, 0.24f,    1.0f);

constexpr float kPlayerFootOffset = 0.0f;

// ---- 新チュートリアル(TutorialStageLayout.txt + .objects.txt) ----
// スタート・ゴールなどは objects ファイルが正。ここはファイルが無い時の保険の値
// (docs/チュートリアルステージ_配置図.html と同じ値)。
const Vector3 kTutorialSpawnPosition(135.0f, 90.0f, 135.0f);
const Vector3 kTutorialGoalPosition(135.0f, 90.0f, 2925.0f);
const Vector3 kTutorialGroundPosition(1035.0f, -5.0f, 1575.0f);
const Vector3 kTutorialGroundSize(3200.0f, 4.0f, 3800.0f);

// ---- プロトタイプ(最初に作ったチュートリアル。4ピラー) ----
// 幅3マスの通路が3回曲がるS字ルート(1マス=90)。座標は StageLayout.txt と対応させる。
//  A 視線誘導  : 列0-2 / 行0-8 の地面。スタートと低い柵(ジャンプ)。
//  B 行動誘導  : 行6-8 を+Xへ。見本の階段(列5)の先の列6へ2段目を建て、高さ180の崖(x=630)を登る。
//  C 即時FB    : 列9-11 を+Zへ。高台の上で、行11-14 の溝(4マス)に床を架ける。
//  D 段階的理解: 行17-19 を-Xへ。x=630 の編集壁を開けた先にゴール。
const Vector3 kPrototypeSpawnPosition(135.0f, kPlayerFootOffset, 200.0f);
const Vector3 kPrototypeGoalPosition(405.0f, 180.0f, 1665.0f);
// 装飾用地面は接地判定の範囲も兼ねるため、ステージ全体(x0-1080 / z0-1800)を覆う。
const Vector3 kPrototypeGroundPosition(540.0f, -5.0f, 900.0f);
const Vector3 kPrototypeGroundSize(2400.0f, 4.0f, 2800.0f);
// 行動誘導の矢印が順に指す中継地点(角1・角2・角3)。全て通過したらゴールを指す。
const Vector3 kPrototypeGuideWaypoints[] = {
    Vector3(135.0f, 0.0f, 675.0f),
    Vector3(945.0f, 180.0f, 675.0f),
    Vector3(945.0f, 180.0f, 1665.0f),
};
// Cの溝(XZ範囲)。落ちたら溝の手前へ戻し、すぐ架け直せるようにする。
const Vector3 kPrototypeTrenchMin(810.0f, 0.0f, 990.0f);
const Vector3 kPrototypeTrenchMax(1080.0f, 0.0f, 1350.0f);
const Vector3 kPrototypeTrenchRetryPosition(945.0f, 180.0f, 900.0f);
constexpr float kPrototypePlatformTopY = 180.0f;
// Cの溝の手前と奥の縁に引く注意色の線(見た目だけの薄い板)。
const Color kPrototypeEdgeStripeColor(0.95f, 0.45f, 0.10f, 1.0f);
// Cの溝の底(落ちた先)に敷くとげのトラップ(見た目だけ)。
// 底の地面と同じ見た目だと「降りてもよい場所」に見えるため、素材を変えて
// 「落ちてはいけない」と分かるようにする。当たり判定・建築判定には関わらない。
// 地面の上面。地面の位置・厚みを変えても追従するよう、直接書かず計算で出す。
const float kPrototypeGroundTopY = kPrototypeGroundPosition.y + kPrototypeGroundSize.y * 0.5f;
constexpr float kPrototypeTrenchFloorThickness = 6.0f; // とげの土台(暗い板)の厚み。
// 溝の深さ(高台180 - 底3 = 約177)の上から見下ろして形が分かる大きさにする。
constexpr float kPrototypeSpikeRadius = 18.0f;
constexpr float kPrototypeSpikeHeight = 70.0f;
constexpr float kPrototypeSpikeSpacing = 50.0f;
const Color kPrototypeTrenchFloorColor(0.16f, 0.13f, 0.12f, 1.0f); // 焦げた鉄板のような暗色。
const Color kPrototypeSpikeColor(0.82f, 0.84f, 0.88f, 1.0f);       // 金属質の明るい灰色。

// ---- ライフ制と、やられた時の即時フィードバック ----
// 死因ごとの表示文言(HUDの中央上寄り)と、スクリプト(KILL_PLAYER)用の名前。
// 死ぬ条件を増やす時は GameScene::DeathCause と、ここに1行足す(文言の漢字は ImGuiSystem.cpp の kHudKanjiUtf8 にも足す)。
struct DeathCauseInfo
{
    const char* message;
    const char* scriptName;
};
constexpr DeathCauseInfo kDeathCauseInfos[] = {
    // 串刺しになって死んだ
    { "\xE4\xB8\xB2\xE5\x88\xBA\xE3\x81\x97\xE3\x81\xAB\xE3\x81\xAA\xE3\x81\xA3\xE3\x81\xA6\xE6\xAD\xBB\xE3\x82\x93\xE3\x81\xA0", "spike" },
    // 落下して死んだ
    { "\xE8\x90\xBD\xE4\xB8\x8B\xE3\x81\x97\xE3\x81\xA6\xE6\xAD\xBB\xE3\x82\x93\xE3\x81\xA0", "fall" },
    // 押しつぶされて死んだ
    { "\xE6\x8A\xBC\xE3\x81\x97\xE3\x81\xA4\xE3\x81\xB6\xE3\x81\x95\xE3\x82\x8C\xE3\x81\xA6\xE6\xAD\xBB\xE3\x82\x93\xE3\x81\xA0", "crush" },
};
static_assert(std::size(kDeathCauseInfos) == static_cast<std::size_t>(GameScene::DeathCause::Count),
    "kDeathCauseInfos must have one entry per GameScene::DeathCause");
constexpr float kDeathRespawnDelaySeconds = 1.2f;  // やられてから復活するまで(死因を読ませる間)
constexpr float kDeathMessageSeconds = 2.4f;       // 死因の表示時間(復活後も少し残す)
// リスポーン演出(B3 の After = Death Feedback ON の時だけ)。
constexpr float kRespawnInvincibleSeconds = 2.0f;  // 復活してから、とげで死なない時間(落下は対象外)
constexpr float kRespawnBlinkPeriodSeconds = 0.16f; // 無敵中の点滅の周期(半分の間だけ消える)
constexpr float kRespawnFocusArmFraction = 0.2f;   // 復活直後のカメラの寄り(アームの長さの割合)。約1秒で元へ引く(9/15 もっと寄る指定で 0.35→0.2)
constexpr int kMaxLifeStock = 9;

const DeathCauseInfo& GetDeathCauseInfo(GameScene::DeathCause cause)
{
    const std::size_t index = std::min(static_cast<std::size_t>(cause), std::size(kDeathCauseInfos) - 1);
    return kDeathCauseInfos[index];
}

// 自動テスト(DebugScript / EditorScript)が前提にしている旧レイアウト用の値。
// スタート部屋(5x5Grid)の中央セル(2,2)と、Grid(6,11)のゴール。
const Vector3 kLegacyTestSpawnPosition(225.0f, kPlayerFootOffset, 225.0f);
const Vector3 kLegacyTestGoalPosition(585.0f, 0.0f, 1035.0f);
// モデルは Y-up でそのまま直立するため X/Z 回転は 0。Y=180 は見た目の正面補正。
const Vector3 kPlayerInitialRotationDegrees(0.0f, 180.0f, 0.0f);
// Scale は素直に Y=身長 / X=横幅 / Z=前後厚み(モデルローカル軸そのまま)。
const Vector3 kPlayerInitialScale(12.0f, 12.0f, 12.0f);

constexpr float kBuildingGroundY = 0.0f;

// 仕様確認用の編集壁4枚(CreateDesignedEditableWalls)を生成するか。
// 新ステージ制作中は false。Tutorial 仕様の編集チュートリアルに戻す時は true。
constexpr bool kSpawnDesignedEditableWalls = false;
constexpr int kBuildGridHalfLineCount = 4;
constexpr int kBuildGridVerticalCellCount = 4;
constexpr float kMinimumGridSize = 90.0f;
constexpr float kMaximumGridSize = 600.0f;
constexpr std::size_t kMaxWallCount = 64;
constexpr const char* kDebugSettingsFileName = "GameSceneDebugSettings.txt";
constexpr const char* kPlayerPrsSettingsFileName = "PlayerPRSSettings.txt";
constexpr const char* kStageEditerAutoStopEnvVar = "TPS_STAGE_EDITER_AUTO_STOP";
constexpr const char* kStageEditerAutoApplyDialogEnvVar = "TPS_STAGE_EDITER_AUTO_OPEN_APPLY";

constexpr const char* kUiKeyChangeCanceled = "\xE3\x82\xAD\xE3\x83\xBC\xE5\xA4\x89\xE6\x9B\xB4\xE3\x82\x92\xE3\x82\xAD\xE3\x83\xA3\xE3\x83\xB3\xE3\x82\xBB\xE3\x83\xAB\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F\xE3\x80\x82";
constexpr const char* kUiSettingsApplied = "\xE8\xA8\xAD\xE5\xAE\x9A\xE3\x82\x92\xE5\x8F\x8D\xE6\x98\xA0\xE3\x81\x97\xE3\x81\xA6\xE4\xBF\x9D\xE5\xAD\x98\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F\xE3\x80\x82";
constexpr const char* kUiPressKeyForBinding = "\x20\xE3\x81\xAB\xE5\x89\xB2\xE3\x82\x8A\xE5\xBD\x93\xE3\x81\xA6\xE3\x82\x8B\xE3\x82\xAD\xE3\x83\xBC\xE3\x82\x92\xE6\x8A\xBC\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x8F\xE3\x81\xA0\xE3\x81\x95\xE3\x81\x84\xE3\x80\x82";
constexpr const char* kUiKeyAlreadyAssigned = "\xE3\x81\x9D\xE3\x81\xAE\xE3\x82\xAD\xE3\x83\xBC\xE3\x81\xAF\xE3\x81\x99\xE3\x81\xA7\xE3\x81\xAB\xE5\x89\xB2\xE3\x82\x8A\xE5\xBD\x93\xE3\x81\xA6\xE3\x82\x89\xE3\x82\x8C\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";
constexpr const char* kUiNoSettingsInTab = "\xE3\x81\x93\xE3\x81\xAE\xE3\x82\xBF\xE3\x83\x96\xE3\x81\xAB\xE3\x81\xAF\xE7\x8F\xBE\xE5\x9C\xA8\xE5\xA4\x89\xE6\x9B\xB4\xE3\x81\xA7\xE3\x81\x8D\xE3\x82\x8B\xE9\xA0\x85\xE7\x9B\xAE\xE3\x81\x8C\xE3\x81\x82\xE3\x82\x8A\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93\xE3\x80\x82";
constexpr const char* kUiMouseSensitivityHelp = "\xE3\x83\x9E\xE3\x82\xA6\xE3\x82\xB9\xE8\xA6\x96\xE7\x82\xB9\xE6\x84\x9F\xE5\xBA\xA6\xE3\x82\x92\x30\x25\xE3\x81\x8B\xE3\x82\x89\x31\x30\x30\x25\xE3\x81\xAE\xE7\xAF\x84\xE5\x9B\xB2\xE3\x81\xA7\xE8\xAA\xBF\xE6\x95\xB4\xE3\x81\xA7\xE3\x81\x8D\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82\xE3\x82\xB9\xE3\x83\xA9\xE3\x82\xA4\xE3\x83\x80\xE3\x83\xBC\xE3\x82\x92\xE9\x81\xB8\xE6\x8A\x9E\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x8B\xE3\x82\x89\xE5\xB7\xA6\xE7\x9F\xA2\xE5\x8D\xB0\x2F\xE5\x8F\xB3\xE7\x9F\xA2\xE5\x8D\xB0\xE3\x82\xAD\xE3\x83\xBC\xE3\x82\x92\xE6\x8A\xBC\xE3\x81\x99\xE3\x81\xA8\xE3\x80\x81\x31\x25\xE3\x81\x9A\xE3\x81\xA4\xE5\xA4\x89\xE6\x9B\xB4\xE3\x81\xA7\xE3\x81\x8D\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";
constexpr const char* kUiWaitingForKey = "\xE3\x82\xAD\xE3\x83\xBC\xE5\x85\xA5\xE5\x8A\x9B\xE5\xBE\x85\xE3\x81\xA1";
constexpr const char* kUiWaitingForKeyEllipsis = "\xE3\x82\xAD\xE3\x83\xBC\xE5\x85\xA5\xE5\x8A\x9B\xE5\xBE\x85\xE3\x81\xA1\x2E\x2E\x2E";
constexpr const char* kUiEscCancelsKeyChange = "\x45\x53\x43\xE3\x82\x92\xE6\x8A\xBC\xE3\x81\x99\xE3\x81\xA8\xE7\x8F\xBE\xE5\x9C\xA8\xE3\x81\xAE\xE3\x82\xAD\xE3\x83\xBC\xE5\xA4\x89\xE6\x9B\xB4\xE3\x82\x92\xE3\x82\xAD\xE3\x83\xA3\xE3\x83\xB3\xE3\x82\xBB\xE3\x83\xAB\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";
constexpr const char* kUiKeyboardHelp = "\xE5\xA4\x89\xE6\x9B\xB4\xE3\x81\x97\xE3\x81\x9F\xE3\x81\x84\xE3\x82\xAD\xE3\x83\xBC\xE6\x9E\xA0\xE3\x82\x92\xE5\xB7\xA6\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF\xE3\x81\xA7\xE9\x81\xB8\xE6\x8A\x9E\xE3\x81\x97\xE3\x80\x81\xE3\x81\x9D\xE3\x81\xAE\xE5\xBE\x8C\xE3\x81\xAB\xE5\x89\xB2\xE3\x82\x8A\xE5\xBD\x93\xE3\x81\xA6\xE3\x81\x9F\xE3\x81\x84\xE3\x82\xAD\xE3\x83\xBC\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\xAF\xE3\x83\x9E\xE3\x82\xA6\xE3\x82\xB9\xE3\x83\x9C\xE3\x82\xBF\xE3\x83\xB3\xE3\x82\x92\xE6\x8A\xBC\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x8F\xE3\x81\xA0\xE3\x81\x95\xE3\x81\x84\xE3\x80\x82\x4D\x6F\x75\x73\x65\x20\x34\x20\x2F\x20\x4D\x6F\x75\x73\x65\x20\x35\xE3\x81\xAB\xE3\x82\x82\xE5\xAF\xBE\xE5\xBF\x9C\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";
constexpr const char* kUiBindingCleared = "\x20\xE3\x81\xAE\xE5\x89\xB2\xE3\x82\x8A\xE5\xBD\x93\xE3\x81\xA6\xE3\x82\x92\xE8\xA7\xA3\xE9\x99\xA4\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F\xE3\x80\x82";
constexpr const char* kUiRestartConfirm = "\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE3\x82\x92\xE6\x9C\x80\xE5\x88\x9D\xE3\x81\x8B\xE3\x82\x89\xE3\x82\x84\xE3\x82\x8A\xE7\x9B\xB4\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x99\xE3\x81\x8B\xEF\xBC\x9F";
constexpr const char* kUiReturnToTitleConfirm = "\xE3\x82\xBF\xE3\x82\xA4\xE3\x83\x88\xE3\x83\xAB\xE3\x81\xB8\xE6\x88\xBB\xE3\x82\x8A\xE3\x81\xBE\xE3\x81\x99\xE3\x81\x8B\xEF\xBC\x9F";
constexpr const char* kUiResetBindingsConfirm = "\xE3\x81\x99\xE3\x81\xB9\xE3\x81\xA6\xE3\x81\xAE\xE3\x82\xAD\xE3\x83\xBC\xE8\xA8\xAD\xE5\xAE\x9A\xE3\x82\x92\xE5\x88\x9D\xE6\x9C\x9F\xE7\x8A\xB6\xE6\x85\x8B\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x99\xE3\x81\x8B\xEF\xBC\x9F";
constexpr const char* kUiBindingsReset = "\xE3\x82\xAD\xE3\x83\xBC\xE8\xA8\xAD\xE5\xAE\x9A\xE3\x82\x92\xE5\x88\x9D\xE6\x9C\x9F\xE7\x8A\xB6\xE6\x85\x8B\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x97\xE3\x81\xBE\xE3\x81\x97\xE3\x81\x9F\xE3\x80\x82\xE4\xBF\x9D\xE5\xAD\x98\xE3\x81\x99\xE3\x82\x8B\xE3\x81\xAB\xE3\x81\xAF\x41\x50\x50\x4C\x59\xE3\x82\x92\xE6\x8A\xBC\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x8F\xE3\x81\xA0\xE3\x81\x95\xE3\x81\x84\xE3\x80\x82";
constexpr const char* kUiBindingConflictTitle = "\xE3\x82\xAD\xE3\x83\xBC\xE3\x81\x8C\xE9\x87\x8D\xE8\xA4\x87\xE3\x81\x97\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99";
constexpr const char* kUiBindingConflictFormat = "\x25\x73\x20\xE3\x81\xAF\xE3\x81\x99\xE3\x81\xA7\xE3\x81\xAB\x20\x25\x73\x20\xE3\x81\xAB\xE5\x89\xB2\xE3\x82\x8A\xE5\xBD\x93\xE3\x81\xA6\xE3\x82\x89\xE3\x82\x8C\xE3\x81\xA6\xE3\x81\x84\xE3\x81\xBE\xE3\x81\x99\xE3\x80\x82";

const Color kWallPlacedColor(0.55f, 0.30f, 0.12f, 1.0f);
const Color kFloorPlacedColor(0.34f, 0.55f, 0.72f, 1.0f);
const Color kWallPreviewValidColor(0.10f, 0.80f, 0.45f, 0.55f);
const Color kWallPreviewInvalidColor(0.90f, 0.18f, 0.12f, 0.55f);
// 床を持って地面を狙った時に、そのマス1つ分へ重ねる赤。
const Color kAimedGroundColor(0.90f, 0.20f, 0.15f, 0.50f);
// 地面の目印の厚み(地面に埋まらないよう少し浮かせて描く)。
constexpr float kAimedGroundThickness = 3.0f;

// Plain Wall/Floor/Stairs(編集不可のステージ用ピース)は、Playerが建築する
// 編集可能な壁(茶色)と見分けが付くよう、種類ごとに別の色で表示する。
const Color kPlainWallColor(0.55f, 0.55f, 0.58f, 1.0f);
const Color kPlainFloorColor(0.45f, 0.40f, 0.32f, 1.0f);
const Color kPlainStairsColor(0.70f, 0.55f, 0.20f, 1.0f);

// Wall/Floor/Stairsの厚み調整範囲。
constexpr float kMinimumPieceThickness = 1.0f;
constexpr float kMinimumFloorThickness = 2.0f;
constexpr float kMaximumPieceThickness = 80.0f;
constexpr float kPlacementRearRejectGridScale = 0.15f;
constexpr float kPlacementWideSideForwardGridScale = 0.35f;
constexpr float kPlacementWideSideGridScale = 1.35f;
// 床の置き方(9/15 依頼者指定)の壁越し判定に使う、足元から肩までの高さ。見た目の身長(約55)の8割ほど。
constexpr float kPlayerShoulderHeight = 45.0f;
// 空中でこの角度より下を向いていたら「真下」とみなし、階段をキャラの真下に出す(0°=水平。カメラの下限は約−80°)。
constexpr float kStairsBelowAimPitchDegrees = -60.0f;

// ステージ上のスタート/ゴール目印は薄い板として表示する。
constexpr float kStageMarkerSize = 48.0f;
constexpr float kStageMarkerHeight = 6.0f;
const Color kStartMarkerColor(0.25f, 0.55f, 0.95f, 1.0f);
const Color kGoalMarkerColor(0.95f, 0.80f, 0.15f, 1.0f);

// ステージ配置(Plain Wall/Floor/Stairs)の保存先ファイル。
constexpr const char* kStageLayoutFileName = "StageLayout.txt";
constexpr const char* kTutorialStageLayoutFileName = "TutorialStageLayout.txt";

// -----------------------------
//  ステージごとの設定(読むファイルと、旧チュートリアル固有の処理を動かすか)。
// -----------------------------
struct StageProfile
{
    const char* layoutFile = kStageLayoutFileName;
    bool usesObjectsFile = false;        // <レイアウト名>.objects.txt を読む(ギミック・UI・スタート/ゴール)
    bool persistEditablePieces = false;  // エディタの Apply で編集できるピースも書き出す
    bool usesPrototypeScript = false;    // 旧チュートリアルの固定処理(溝のとげ・編集壁・矢印・カメラ演出)
};

const StageProfile& GetStageProfile(StageId id)
{
    static const StageProfile kTutorial{ kTutorialStageLayoutFileName, true, true, false };
    static const StageProfile kPrototype{ kStageLayoutFileName, false, false, true };
    static const StageProfile kFreeBuild{ kStageLayoutFileName, false, false, false };
    switch (id) {
    case StageId::Prototype: return kPrototype;
    case StageId::FreeBuild: return kFreeBuild;
    case StageId::Tutorial:
    default:                 return kTutorial;
    }
}

#if GAME_ENABLE_DEBUG_UI
// 自動テスト専用の旧レイアウト。本番の StageLayout.txt を作り替えてもテストが壊れないよう分離する。
// テスト中の Apply で原本を書き換えないよう、debug_output へ複製したものを読む。
constexpr const char* kTestStageLayoutFileName = "TestStageLayout.txt";
constexpr const char* kTestStageLayoutRuntimeFileName = "debug_output/TestStageLayout.runtime.txt";
constexpr const char* kTestStageHierarchyRuntimeFileName = "debug_output/TestStageLayout.runtime.hierarchy.txt";
// 立てると、自動テスト中でも本番の StageLayout.txt を読む(本番ステージの自走確認用)。
constexpr const char* kScriptUseStageLayoutEnvVar = "TPS_SCRIPT_USE_STAGE_LAYOUT";
#endif

float SnapGridSizeToMultipleOfThree(float value)
{
    const float clamped = std::clamp(value, kMinimumGridSize, kMaximumGridSize);
    return std::max(3.0f, std::round(clamped / 3.0f) * 3.0f);
}

Vector3 DirectionFromYawQuarterTurns(int yawQuarterTurns)
{
    switch ((yawQuarterTurns % 4 + 4) % 4) {
    case 1:
        return Vector3(1.0f, 0.0f, 0.0f);
    case 2:
        return Vector3(0.0f, 0.0f, -1.0f);
    case 3:
        return Vector3(-1.0f, 0.0f, 0.0f);
    default:
        return Vector3(0.0f, 0.0f, 1.0f);
    }
}

Vector3 RightFromForward(const Vector3& forward)
{
    return Vector3(forward.z, 0.0f, -forward.x);
}

bool IsAltCursorReleaseHeld()
{
    auto& input = CDirectInput::GetInstance();
    return input.CheckKeyBuffer(DIK_LMENU)
        || input.CheckKeyBuffer(DIK_RMENU)
        || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
}

bool IsEnvironmentFlagEnabled(const char* name)
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, name);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}

#if GAME_ENABLE_DEBUG_UI
std::string GetEnvironmentString(const char* name)
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, name);
    std::string result = (err == 0 && value != nullptr) ? std::string(value) : std::string();
    std::free(value);
    return result;
}

std::string PrepareTestStageLayoutFile()
{
    // 1プロセスで1回だけ複製する(テスト中の Apply → シーン再読込で書いた内容を保つため)。
    static bool prepared = false;
    if (!prepared) {
        std::error_code ec;
        std::filesystem::create_directories("debug_output", ec);
        std::filesystem::copy_file(kTestStageLayoutFileName, kTestStageLayoutRuntimeFileName,
            std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(kTestStageHierarchyRuntimeFileName, ec);
        prepared = true;
    }
    return kTestStageLayoutRuntimeFileName;
}
#endif

float DegreesToRadians(float degrees)
{
    return degrees * PI / 180.0f;
}

float RadiansToDegrees(float radians)
{
    return radians * 180.0f / PI;
}

}

#pragma endregion

// -----------------------------
//  デストラクタ。m_editor(StageEditorController)の完全型がここで見える。
// -----------------------------
GameScene::~GameScene() = default;

// -----------------------------
//  本編用Sceneの初期化入口。
// -----------------------------
void GameScene::OnInit()
{
    m_currentStageId = StageSelection::GetSelectedStageId();
    m_isStageEditerRuntime = StageSelection::IsStageEditerRuntime();
    m_isStageEditorEditor = StageSelection::IsStageEditorEditor();
#if GAME_ENABLE_DEBUG_UI
    // DebugStage.txt でのステージ上書き(自走検証)。読むレイアウトファイルも変わるので最初に決める。
    ApplyDebugStageOverrideIfPresent();
#endif
    m_stageLayoutFileName = m_isStageEditerRuntime && !StageSelection::GetRuntimeStageLayoutFileName().empty()
        ? StageSelection::GetRuntimeStageLayoutFileName()
        : GetStageProfile(m_currentStageId).layoutFile;
    m_applyToStageConfirmOpen = false;
    m_applyStageLayoutSelected = true;
    m_stageEditerRuntimeMessage.clear();
    m_pendingStageEditerAutoStopForDebug = m_isStageEditerRuntime && IsEnvironmentFlagEnabled(kStageEditerAutoStopEnvVar);
    m_stageEditerAutoStopFrameCount = 0;
    m_pendingStageEditerAutoApplyDialogForDebug = m_isStageEditerRuntime && IsEnvironmentFlagEnabled(kStageEditerAutoApplyDialogEnvVar);
    m_stageEditerAutoApplyDialogFrameCount = 0;

    // 本番ステージか、自動テスト用の旧レイアウトかを決める(スポーン/ゴールもそれに合わせる)。
    m_useLegacyTestStage = false;
#if GAME_ENABLE_DEBUG_UI
    if (!m_isStageEditerRuntime
        && (IsEnvironmentFlagEnabled("TPS_ENABLE_DEBUG_SCRIPT") || IsEnvironmentFlagEnabled("TPS_ENABLE_EDITOR_SCRIPT"))
        && !IsEnvironmentFlagEnabled(kScriptUseStageLayoutEnvVar)) {
        m_useLegacyTestStage = true;
        m_stageLayoutFileName = PrepareTestStageLayoutFile();
    }
    // 実レイアウトを使う自走検証で TPS_SCRIPT_LAYOUT_FILE=<パス> があれば、そのファイル(と同じ名前の .objects.txt)を読む。
    // 依頼者が調整中の TutorialStageLayout*.txt ではなく、テスト用に固定した写し(tests/)で回帰テストするため。
    if (!m_isStageEditerRuntime && !m_useLegacyTestStage
        && (IsEnvironmentFlagEnabled("TPS_ENABLE_DEBUG_SCRIPT") || IsEnvironmentFlagEnabled("TPS_ENABLE_EDITOR_SCRIPT"))) {
        char layoutOverride[260]{};
        const DWORD length = GetEnvironmentVariableA("TPS_SCRIPT_LAYOUT_FILE", layoutOverride, sizeof(layoutOverride));
        if (length > 0 && length < sizeof(layoutOverride) && GetStageProfile(m_currentStageId).usesObjectsFile) {
            m_stageLayoutFileName = layoutOverride;
        }
    }
#endif
    {
        const bool prototype = GetStageProfile(m_currentStageId).usesPrototypeScript;
        m_stageSpawnPosition = m_useLegacyTestStage ? kLegacyTestSpawnPosition
            : (prototype ? kPrototypeSpawnPosition : kTutorialSpawnPosition);
        m_stageGoalPosition = m_useLegacyTestStage ? kLegacyTestGoalPosition
            : (prototype ? kPrototypeGoalPosition : kTutorialGoalPosition);
    }
    m_goalPosition = m_stageGoalPosition;
    m_goalReachRadius = m_defaultGoalReachRadius;
    m_guideWaypointIndex = 0;

    GameSettings::GetInstance().Load();
    LoadDebugSettings();
    NormalizeBuildingGridSettings();

    // 根元判定のルート定義。StageEditer は有限の足場(編集不可ピース)だけを地面扱いにし、
    // 編集可能ピースが宙に浮かないようにする。通常プレイは従来どおり(グリッド層0 / isFixedGeometry)。
    m_buildingManager.SetRootMode(m_isStageEditorEditor
        ? BuildingManager::RootMode::StageGeometryOnly
        : BuildingManager::RootMode::GroundPlaneAndFixed);

    // 本番用Sceneに必要な最小リソースを準備する。
    CreateGroundObject();
    CreatePlayerObject();
    CreateBuildingObjects();
    CreateStageObjects();
    CreateTPSCamera();
    // objects ファイルの SPAWN の向き(度)を、スタート時のカメラの向きにする。
    if (m_stageObjectsActive && m_stageObjects.hasSpawn) {
        m_initialTpsCameraYaw = DegreesToRadians(m_stageObjects.spawnYaw);
    }

#if GAME_ENABLE_GAME_UI
    // 画面中央の建築カーソル(照準)用テクスチャ。Debug/Releaseどちらでも読み込む。
    m_cursorTextureReady = m_cursorTexture.Load(std::string("assets/texture/cursor_01.png"));
#endif

    // GameSceneはStageSelectSceneからのみ生成されるため、常にPlaying状態から始める。
    RestartStage();

    // BGMはSoundManager(Application直下)が管理するため、GameSceneが再生成
    // されても同じBGM_Gameが指定されていれば0秒から再生し直されない
    // (LoadingScene経由のTitle->Game遷移でBGMが途切れないことの確認になる)。
    SoundManager::PlayBGM(BgmId::Game, true);

#if GAME_ENABLE_DEBUG_CAMERA
    // Debug/Developでは自由移動カメラも登録し、F1でTPSCameraと切り替えられるようにする。
    CameraManager::RegisterCamera("GameDebugFreeCamera", std::make_unique<DebugFreeCamera>());
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

#if GAME_ENABLE_DEBUG_UI
    // 本番Sceneの状態確認だけを行うDebugUIを登録する。
    // StageEditerエディタモードでは、これらの大量のDebugウィンドウがエディタUIと
    // 重なって邪魔になるため登録しない(必要な情報はエディタのConsole/Inspectorで見る)。
    if (!m_isStageEditorEditor) {
        m_debugCallbackId = DebugUI::RedistDebugFunction([this]() {
            DrawDebugWindow();
            DrawPlayerInformationWindow();
            DrawBuildingDebugWindow();
            DrawCreateStageDebugWindow();
            DrawWallEditDebugWindow();
            DrawSoundDebugWindow();
            });
    }

    // AIが手動操作なしで検証できるよう、DebugScript.txtがあれば読み込んでおく。
    LoadDebugScriptIfPresent();

#if GAME_ENABLE_DEBUG_TOOLS
    // 遠隔検証サーバ(TCP)。環境変数 TPS_ENABLE_REMOTE=1 の時だけ窓口を開く。
    if (RemoteControlServer::IsEnabled()) {
        RemoteControlServer::GetInstance().Start();
        RemoteControlServer::GetInstance().SetSceneReady(true);
    }
#endif
#endif

    // StageEditer(SceneView/GameView 同時表示エディタ)モードでは、
    //  - SceneBaseの一括描画(バックバッファへのフルスクリーン描画)を止め、
    //    m_editor が SceneView / GameView の2つのRenderTargetへ描き分ける。
    //  - 起動直後は Play していない状態(GameObject更新を凍結)から始める。
    if (m_isStageEditorEditor) {
        m_editor = std::make_unique<StageEditorController>(*this);
        SetGameObjectDrawEnabled(false);
        SetGameObjectUpdateEnabled(false);
        // ライブ建築用の縦グリッド表示はエディタのSceneViewでは邪魔なので隠す。
        m_isBuildGridVisible = false;
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetVisible(false);
        }
    }

#if GAME_ENABLE_DEBUG_UI
    // F13: エディタ自走検証スクリプト(TPS_ENABLE_EDITOR_SCRIPT=1 の時だけ)。
    LoadEditorScriptIfPresent();
#endif
}

// -----------------------------
//  Debug調整値の保存・読込処理をまとめる。
// -----------------------------
#pragma region DebugSettings

// -----------------------------
//  ImGuiで調整した値をファイルから読み込む。
// -----------------------------
bool GameScene::LoadDebugSettings()
{
    std::ifstream file(kDebugSettingsFileName);
    if (!file) {
        return false;
    }

    std::string key;
    float value = 0.0f;
    while (file >> key >> value) {
        if (key == "TPSCameraDistance") {
            m_tpsCameraDistance = std::clamp(value, 60.0f, 500.0f);
        }
        else if (key == "TPSCameraTargetHeight") {
            m_tpsCameraTargetHeight = std::clamp(value, 10.0f, 160.0f);
        }
        else if (key == "TPSMouseSensitivity") {
            m_tpsMouseSensitivity = std::clamp(value, 0.0001f, 0.02f);
        }
        else if (key == "PlayerMoveSpeed") {
            m_playerMoveSpeed = std::clamp(value, 1.0f, 600.0f);
        }
        else if (key == "PlayerSprintSpeed") {
            m_playerSprintSpeed = std::clamp(value, 1.0f, 900.0f);
        }
        else if (key == "PlayerJumpPower") {
            m_playerJumpPower = std::clamp(value, 0.0f, 1200.0f);
        }
        else if (key == "PlayerGravity") {
            m_playerGravity = std::clamp(value, 0.0f, 2400.0f);
        }
        else if (key == "PlayerYawFollowDeadzoneDegrees") {
            m_playerYawFollowDeadzoneDegrees = std::clamp(value, 0.0f, 180.0f);
        }
        else if (key == "PlayerYawFollowTurnSpeedDegrees") {
            m_playerYawFollowTurnSpeedDegrees = std::clamp(value, 1.0f, 3600.0f);
        }
        else if (key == "PlayerCollisionRadius") {
            m_playerCollisionRadius = std::clamp(value, 1.0f, 120.0f);
        }
        else if (key == "PlayerCollisionHeight") {
            m_playerCollisionHeight = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "PlayerCollisionVisible") {
            m_showPlayerCollision = value != 0.0f;
        }
        else if (key == "PlayerFootSupportMargin") {
            m_playerFootSupportMargin = std::clamp(value, 0.0f, 120.0f);
        }
        else if (key == "PlayerStairsStepUpHeight") {
            m_playerStairsStepUpHeight = std::clamp(value, 0.0f, 90.0f);
        }
        else if (key == "PlayerSupportCircleVisible") {
            m_showPlayerSupportCircle = value != 0.0f;
        }
        else if (key == "PlayerHeadCircleVisible") {
            m_showPlayerHeadCircle = value != 0.0f;
        }
        else if (key == "PlayerVisualHeightLineVisible") {
            m_showPlayerVisualHeightLine = value != 0.0f;
        }
        else if (key == "PlayerStepLineVisible") {
            m_showPlayerStepLine = value != 0.0f;
        }
        else if (key == "BuildGridVisible") {
            m_isBuildGridVisible = value != 0.0f;
        }
        else if (key == "GridSize") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "BuildGridSpacing") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallThickness") {
            m_wallThickness = std::clamp(value, kMinimumPieceThickness, kMaximumPieceThickness);
        }
        else if (key == "FloorThickness") {
            m_floorThickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
        }
        else if (key == "StairsThickness") {
            m_stairsThickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
        }
        else if (key == "PlainThickness") {
            // 旧設定との互換。個別キーが後ろにあればそちらで上書きされる。
            const float thickness = std::clamp(value, kMinimumFloorThickness, kMaximumPieceThickness);
            m_floorThickness = thickness;
            m_stairsThickness = thickness;
        }
        else if (key == "BuildDistance") {
            m_buildDistance = std::clamp(value, 40.0f, 900.0f);
        }
        else if (key == "BuildMaxDistance") {
            m_buildMaxDistance = std::clamp(value, 80.0f, 1200.0f);
        }
        else if (key == "EditDistance") {
            m_editDistance = std::clamp(value, 1.0f, 900.0f);
        }
        else if (key == "TimeLimit") {
            m_stageTimeLimitSeconds = std::clamp(value, 1.0f, 300.0f);
        }
        else if (key == "TimerEnabled") {
            m_stageTimerEnabled = value != 0.0f;
        }
        else if (key == "ShadowEnabled") {
            ShadowMap::GetSettings().enabled = value != 0.0f;
        }
        else if (key == "ShadowMapSize") {
            int size = static_cast<int>(std::lround(value));
            if (size >= 3072) size = 4096;
            else if (size >= 1536) size = 2048;
            else size = 1024;
            ShadowMap::GetSettings().mapSize = size;
        }
        else if (key == "ShadowHalfExtent") {
            ShadowMap::GetSettings().halfExtent = std::clamp(value, 100.0f, 5000.0f);
        }
        else if (key == "ShadowDepthBias") {
            ShadowMap::GetSettings().depthBias = std::clamp(value, 0.0f, 0.05f);
        }
        else if (key == "ShadowSlopeBias") {
            ShadowMap::GetSettings().slopeBias = std::clamp(value, 0.0f, 20.0f);
        }
        else if (key == "ShadowNormalOffset") {
            ShadowMap::GetSettings().normalOffset = std::clamp(value, 0.0f, 20.0f);
        }
        else if (key == "ShadowStrength") {
            ShadowMap::GetSettings().strength = std::clamp(value, 0.0f, 1.0f);
        }
        else if (key == "ShadowEdgeFade") {
            ShadowMap::GetSettings().edgeFade = std::clamp(value, 0.0f, 1.0f);
        }
        else if (key == "LifeStock") {
            m_lifeStock = std::clamp(static_cast<int>(std::lround(value)), 1, kMaxLifeStock);
            m_livesRemaining = m_lifeStock;
        }
        else if (key == "EditorAutoPauseOnEdit") {
            m_editorAutoPauseOnEdit = value != 0.0f;
        }
        else if (key == "CameraCueEnabled") { m_cameraCueEnabled = value != 0.0f; }
        else if (key == "CameraCueLockInput") { m_cameraCueLockInput = value != 0.0f; }
        else if (key == "CameraCueTriggerMinX") { m_cameraCueTriggerMin.x = value; }
        else if (key == "CameraCueTriggerMinY") { m_cameraCueTriggerMin.y = value; }
        else if (key == "CameraCueTriggerMinZ") { m_cameraCueTriggerMin.z = value; }
        else if (key == "CameraCueTriggerMaxX") { m_cameraCueTriggerMax.x = value; }
        else if (key == "CameraCueTriggerMaxY") { m_cameraCueTriggerMax.y = value; }
        else if (key == "CameraCueTriggerMaxZ") { m_cameraCueTriggerMax.z = value; }
        else if (key == "CameraCueLookX") { m_cameraCueLookTarget.x = value; }
        else if (key == "CameraCueLookY") { m_cameraCueLookTarget.y = value; }
        else if (key == "CameraCueLookZ") { m_cameraCueLookTarget.z = value; }
        else if (key == "CameraCueTurnSeconds") { m_cameraCueTurnSeconds = std::clamp(value, 0.05f, 5.0f); }
        else if (key == "CameraCueHoldSeconds") { m_cameraCueHoldSeconds = std::clamp(value, 0.0f, 10.0f); }
        else if (key == "CameraCueReturnSeconds") { m_cameraCueReturnSeconds = std::clamp(value, 0.05f, 5.0f); }
        else if (key == "WallSizeX") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeY") {
            m_buildGridSpacing = SnapGridSizeToMultipleOfThree(value);
        }
        else if (key == "WallSizeZ") {
            m_wallThickness = std::clamp(value, kMinimumPieceThickness, kMaximumPieceThickness);
        }
    }

    NormalizeBuildingGridSettings();
    return true;
}

// -----------------------------
//  ImGuiで調整した値をファイルへ保存する。
// -----------------------------
bool GameScene::SaveDebugSettings() const
{
    std::ofstream file(kDebugSettingsFileName);
    if (!file) {
        return false;
    }

    file << "TPSCameraDistance " << m_tpsCameraDistance << '\n';
    file << "TPSCameraTargetHeight " << m_tpsCameraTargetHeight << '\n';
    file << "TPSMouseSensitivity " << m_tpsMouseSensitivity << '\n';
    file << "PlayerMoveSpeed " << m_playerMoveSpeed << '\n';
    file << "PlayerSprintSpeed " << m_playerSprintSpeed << '\n';
    file << "PlayerJumpPower " << m_playerJumpPower << '\n';
    file << "PlayerGravity " << m_playerGravity << '\n';
    file << "PlayerYawFollowDeadzoneDegrees " << m_playerYawFollowDeadzoneDegrees << '\n';
    file << "PlayerYawFollowTurnSpeedDegrees " << m_playerYawFollowTurnSpeedDegrees << '\n';
    file << "PlayerCollisionRadius " << m_playerCollisionRadius << '\n';
    file << "PlayerCollisionHeight " << m_playerCollisionHeight << '\n';
    file << "PlayerCollisionVisible " << (m_showPlayerCollision ? 1 : 0) << '\n';
    file << "PlayerFootSupportMargin " << m_playerFootSupportMargin << '\n';
    file << "PlayerStairsStepUpHeight " << m_playerStairsStepUpHeight << '\n';
    file << "PlayerSupportCircleVisible " << (m_showPlayerSupportCircle ? 1 : 0) << '\n';
    file << "PlayerHeadCircleVisible " << (m_showPlayerHeadCircle ? 1 : 0) << '\n';
    file << "PlayerVisualHeightLineVisible " << (m_showPlayerVisualHeightLine ? 1 : 0) << '\n';
    file << "PlayerStepLineVisible " << (m_showPlayerStepLine ? 1 : 0) << '\n';
    file << "BuildGridVisible " << (m_isBuildGridVisible ? 1 : 0) << '\n';
    file << "GridSize " << m_buildGridSpacing << '\n';
    file << "WallThickness " << m_wallThickness << '\n';
    file << "PlainThickness " << m_floorThickness << '\n';
    file << "FloorThickness " << m_floorThickness << '\n';
    file << "StairsThickness " << m_stairsThickness << '\n';
    file << "BuildDistance " << m_buildDistance << '\n';
    file << "BuildMaxDistance " << m_buildMaxDistance << '\n';
    file << "EditDistance " << m_editDistance << '\n';
    file << "TimeLimit " << m_stageTimeLimitSeconds << '\n';
    file << "TimerEnabled " << (m_stageTimerEnabled ? 1 : 0) << '\n';
    {
        const auto& shadow = ShadowMap::GetSettings();
        file << "ShadowEnabled " << (shadow.enabled ? 1 : 0) << '\n';
        file << "ShadowMapSize " << shadow.mapSize << '\n';
        file << "ShadowHalfExtent " << shadow.halfExtent << '\n';
        file << "ShadowDepthBias " << shadow.depthBias << '\n';
        file << "ShadowSlopeBias " << shadow.slopeBias << '\n';
        file << "ShadowNormalOffset " << shadow.normalOffset << '\n';
        file << "ShadowStrength " << shadow.strength << '\n';
        file << "ShadowEdgeFade " << shadow.edgeFade << '\n';
    }
    file << "LifeStock " << m_lifeStock << '\n';
    file << "EditorAutoPauseOnEdit " << (m_editorAutoPauseOnEdit ? 1 : 0) << '\n';
    file << "CameraCueEnabled " << (m_cameraCueEnabled ? 1 : 0) << '\n';
    file << "CameraCueLockInput " << (m_cameraCueLockInput ? 1 : 0) << '\n';
    file << "CameraCueTriggerMinX " << m_cameraCueTriggerMin.x << '\n';
    file << "CameraCueTriggerMinY " << m_cameraCueTriggerMin.y << '\n';
    file << "CameraCueTriggerMinZ " << m_cameraCueTriggerMin.z << '\n';
    file << "CameraCueTriggerMaxX " << m_cameraCueTriggerMax.x << '\n';
    file << "CameraCueTriggerMaxY " << m_cameraCueTriggerMax.y << '\n';
    file << "CameraCueTriggerMaxZ " << m_cameraCueTriggerMax.z << '\n';
    file << "CameraCueLookX " << m_cameraCueLookTarget.x << '\n';
    file << "CameraCueLookY " << m_cameraCueLookTarget.y << '\n';
    file << "CameraCueLookZ " << m_cameraCueLookTarget.z << '\n';
    file << "CameraCueTurnSeconds " << m_cameraCueTurnSeconds << '\n';
    file << "CameraCueHoldSeconds " << m_cameraCueHoldSeconds << '\n';
    file << "CameraCueReturnSeconds " << m_cameraCueReturnSeconds << '\n';
    return true;
}

void GameScene::ApplyDebugSettings()
{
    NormalizeBuildingGridSettings();

    if (m_tpsCamera) {
        auto& settings = GameSettings::GetInstance();
        m_tpsMouseSensitivity = (settings.GetMouseSensitivityXScale() + settings.GetMouseSensitivityYScale()) * 0.5f;
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(settings.GetMouseSensitivityXScale(), settings.GetMouseSensitivityYScale());
    }
    ApplyPlayerDebugParameters();
    if (m_buildGridRenderComponent) {
        m_buildGridRenderComponent->SetSpacing(m_buildGridSpacing);
        m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        m_buildGridRenderComponent->SetVerticalCellCount(kBuildGridVerticalCellCount);
    }
    if (m_wallPreviewComponent) {
        m_wallPreviewComponent->SetSize(m_wallSize);
    }
    RefreshPlacedWallsForGridSettings();
    RefreshWallPreview();
}

#pragma endregion

// -----------------------------
//  Init処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

// -----------------------------
//  地面用GameObjectを作成する。
// -----------------------------
void GameScene::CreateGroundObject()
{
    // Playerが乗る地面をGameObjectとして生成する。
    m_groundObject = CreateGameObject("Ground");
    if (!m_groundObject) {
        return;
    }

    // 本番ステージは広いので、地面(接地判定の範囲も兼ねる)をステージ全体へ広げる。
    const bool useStageGround = !IsFreeBuildStage() && !m_useLegacyTestStage;
    const bool prototypeGround = GetStageProfile(m_currentStageId).usesPrototypeScript;
    m_groundObject->GetTransform().SetPosition(!useStageGround ? kGroundInitialPosition
        : (prototypeGround ? kPrototypeGroundPosition : kTutorialGroundPosition));

    m_groundRenderComponent = m_groundObject->AddComponent<GroundRenderComponent>();
    if (!m_groundRenderComponent) {
        return;
    }

    m_groundRenderComponent->SetSize(IsFreeBuildStage() ? kFreeBuildGroundSize
        : (!useStageGround ? kGroundInitialSize : (prototypeGround ? kPrototypeGroundSize : kTutorialGroundSize)));
    m_groundRenderComponent->SetColor(kGroundInitialColor);
}

// -----------------------------
//  Player用GameObjectを作成する。
// -----------------------------
void GameScene::CreatePlayerObject()
{
    // Playerに必要なComponent構成はPlayerFactoryへ任せ、Sceneは配置情報だけを渡す。
    PlayerCreateDesc desc;
    desc.position = m_stageSpawnPosition;
    desc.rotationDegrees = kPlayerInitialRotationDegrees;
    desc.scale = kPlayerInitialScale;
    desc.moveSpeed = m_playerMoveSpeed;
    desc.dashSpeedMultiplier = std::max(1.0f, m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
    desc.jumpVelocity = m_playerJumpPower;
    desc.controlCameraName = "TPSCamera";
    desc.groundObject = m_groundObject;
    desc.footOffset = kPlayerFootOffset;
    desc.gravity = m_playerGravity;
    desc.debugWindowName = "Player Information";

    const PlayerCreateResult result = PlayerFactory::Create(*this, desc);
    m_playerObject = result.gameObject;
    m_playerAnimationComponent = result.animationComponent;
    m_playerControllerComponent = result.controllerComponent;
    m_playerGroundCollisionComponent = result.groundCollisionComponent;
    m_playerTransformDebugComponent = result.transformDebugComponent;

    if (m_playerTransformDebugComponent) {
        m_playerTransformDebugComponent->SetDebugWindowEnabled(false);
        m_playerTransformDebugComponent->SetSaveFileName(kPlayerPrsSettingsFileName);
        m_playerTransformDebugComponent->LoadTransformFromFileIfExists();
    }

    // Player の姿勢は Yaw だけで表現する。Pitch/Roll は常に 0。
    // 旧 PlayerPRSSettings.txt には軸補正時代の RotationX≒90° が残っていることがあり、
    // それを読み込むとモデルが倒れるため、ここで X/Z 回転を落とす。
    if (m_playerObject) {
        Vector3 rotation = m_playerObject->GetTransform().GetRotation();
        rotation.x = 0.0f;
        rotation.z = 0.0f;
        m_playerObject->GetTransform().SetRotation(rotation);
    }
}

// -----------------------------
//  TPSCameraを作成する。
// -----------------------------
void GameScene::CreateTPSCamera()
{
    auto tpsCamera = std::make_unique<TPSCamera>();
    m_tpsCamera = tpsCamera.get();

    if (CameraManager::RegisterCamera("TPSCamera", std::move(tpsCamera)) && m_playerObject) {
        // Playerの少し上を注視し、TPSとして操作しやすい距離で追従する。
        m_tpsCamera->SetTarget(&m_playerObject->GetTransform());
        m_tpsCamera->SetDistance(m_tpsCameraDistance);
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
        m_tpsCamera->SetRequiresRightMouseButton(false);
        CameraManager::SetActiveCamera("TPSCamera");
        // 初期視点向きを控える。Stop / Clear・GameOver リトライ時にここへ戻す。
        m_initialTpsCameraYaw = m_tpsCamera->GetYaw();
        m_initialTpsCameraPitch = m_tpsCamera->GetPitch();
    }
}

// -----------------------------
//  建築システム用GameObjectを作成する。
// -----------------------------
void GameScene::CreateBuildingObjects()
{
    // 建築位置を読みやすくするため、床上にグリッド線を表示する。
    m_buildGridObject = CreateGameObject("BuildGrid");
    if (m_buildGridObject) {
        m_buildGridRenderComponent = m_buildGridObject->AddComponent<BuildingGridRenderComponent>();
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetSpacing(m_buildGridSpacing);
            m_buildGridRenderComponent->SetHalfLineCount(kBuildGridHalfLineCount);
            m_buildGridRenderComponent->SetVerticalCellCount(kBuildGridVerticalCellCount);
            m_buildGridRenderComponent->SetGroundY(kBuildingGroundY);
            m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        }
    }

    // 壁配置前に置き場所を確認できるよう、配置用プレビューを常時1つだけ持つ。
    m_wallPreviewObject = CreateGameObject("WallPreview");
    if (m_wallPreviewObject) {
        m_wallPreviewComponent = m_wallPreviewObject->AddComponent<BuildingPieceComponent>();
        if (m_wallPreviewComponent) {
            m_wallPreviewComponent->SetPreview(true);
            m_wallPreviewComponent->SetType(BuildingType::Wall);
            m_wallPreviewComponent->SetSize(m_wallSize);
            m_wallPreviewComponent->SetColor(kWallPreviewInvalidColor);
        }
        m_wallPreviewObject->SetActive(false);
    }

    // 床を持って地面を狙った時、地面のマス1つ分だけを赤く見せるための薄い板。
    // 地面は1枚の大きな板なので、そのまま赤くすると画面いっぱいが赤くなってしまう。
    m_groundAimHighlightObject = CreateGameObject("GroundAimHighlight");
    if (m_groundAimHighlightObject) {
        m_groundAimHighlightComponent = m_groundAimHighlightObject->AddComponent<BuildingPieceComponent>();
        if (m_groundAimHighlightComponent) {
            m_groundAimHighlightComponent->SetPreview(true);
            m_groundAimHighlightComponent->SetPreviewStyle(BuildingPreviewStyle::Blocked);
            m_groundAimHighlightComponent->SetType(BuildingType::Floor);
            m_groundAimHighlightComponent->SetColor(kAimedGroundColor);
        }
        m_groundAimHighlightObject->SetActive(false);
    }

    if (m_playerObject) {
        // Controller移動後に壁から押し戻し、配置した壁をゲーム上の障害物として使えるようにする。
        m_playerBuildingCollisionComponent = m_playerObject->AddComponent<PlayerBuildingCollisionComponent>();
        if (m_playerBuildingCollisionComponent) {
            m_playerBuildingCollisionComponent->SetBuildingManager(&m_buildingManager);
            m_playerBuildingCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
            m_playerBuildingCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
            m_playerBuildingCollisionComponent->SetGroundCollision(m_playerGroundCollisionComponent);
        }

        // Floor/Stairsの上に乗れるよう、地面判定Componentにも建築物管理を渡す。
        if (m_playerGroundCollisionComponent) {
            m_playerGroundCollisionComponent->SetBuildingManager(&m_buildingManager);
            m_playerGroundCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
            m_playerGroundCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
            m_playerGroundCollisionComponent->SetFootSupportMargin(m_playerFootSupportMargin);
        }
        m_buildingManager.SetStairsStepUpHeight(m_playerStairsStepUpHeight);
    }
}

// -----------------------------
//  スタート/ゴールの目印を作成する。
// -----------------------------
void GameScene::CreateStageObjects()
{
    if (IsFreeBuildStage()) {
        // 建築・編集検証用ステージは「地面だけ」にするため、
        // Start/Goal目印、StageLayout、仕様確認用の固定編集壁を生成しない。
        return;
    }

    // Startの目印。
    m_startMarkerObject = CreateGameObject("StartMarker");
    if (m_startMarkerObject) {
        m_startMarkerObject->GetTransform().SetPosition(
            Vector3(m_stageSpawnPosition.x, m_stageSpawnPosition.y + kStageMarkerHeight * 0.5f, m_stageSpawnPosition.z));
        auto* markerRender = m_startMarkerObject->AddComponent<GroundRenderComponent>();
        if (markerRender) {
            markerRender->SetSize(Vector3(kStageMarkerSize, kStageMarkerHeight, kStageMarkerSize));
            markerRender->SetColor(kStartMarkerColor);
        }
    }

    // Goalの目印。到達判定はm_goalPositionとm_goalReachRadiusで行う。
    m_goalMarkerObject = CreateGameObject("GoalMarker");
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(m_goalPosition.x, m_goalPosition.y + kStageMarkerHeight * 0.5f, m_goalPosition.z));
        // ゴールは旗で見せる(台座の板 + 竿 + 布)。台座は以前の目印の板と同じ大きさ・色。
        auto* flagRender = m_goalMarkerObject->AddComponent<GoalFlagRenderComponent>();
        if (flagRender) {
            flagRender->SetBaseSize(kStageMarkerSize, kStageMarkerHeight);
            flagRender->SetBaseColor(kGoalMarkerColor);
            // プロトタイプ: 布をZ方向へ伸ばし、ゾーンDの進行方向(-X)から布の面が正面に見えるようにする。
            // 新チュートリアルは objects ファイルの GOAL(clothYaw / pole)で上書きする。
            if (GetStageProfile(m_currentStageId).usesPrototypeScript || m_useLegacyTestStage) {
                flagRender->SetFacingYaw(DirectX::XM_PIDIV2);
            }
        }
    }

    // ステージ本体はPlain Wall/Floor/Stairsを使って手動で組み立てるため、
    // ここでは障害物を自動生成しない。保存済みレイアウトがあれば読み込む。
    LoadStageLayout();

    // 編集可能ピースは StageLayout.txt に保存されないため、ゾーンDの編集壁はコードで置く。
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript) {
        CreatePrototypeEditableWalls();
        CreatePrototypeEdgeStripes();
        CreatePrototypeTrenchSpikes();
    }

    // 新チュートリアル: ピース以外(スタート/ゴール・ギミック・UI・案内)を objects ファイルから読む。
    m_stageObjectsActive = !m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesObjectsFile;
    m_stageObjects = StageObjectSet();
    if (m_stageObjectsActive) {
        LoadStageObjects();
        ApplyStageObjectSpawnGoal();
    }
    RebuildStageObjectRuntime();

    // 仕様確認用の編集壁4枚(直線通路2枚+曲がり角2枚)は、新ステージ制作のため撤去。
    // 必要になったら kSpawnDesignedEditableWalls を true に戻す。
    if constexpr (kSpawnDesignedEditableWalls) {
        CreateDesignedEditableWalls();
    }
}

// -----------------------------
//  仕様書12〜26項で指定された編集壁4枚を固定ジオメトリとして配置する。
// -----------------------------
void GameScene::CreateDesignedEditableWalls()
{
    // 編集壁①: 直線通路(2,6)と(2,7)の間を塞ぐ(z=7のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 7, 0);
    // 編集壁②: 直線通路(2,8)と(2,9)の間を塞ぐ(z=9のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 9, 0);
    // 編集壁③: 曲がり角区間への進入(2,9)と(2,10)の間を塞ぐ(z=10のグリッド線、yaw0)。
    PlaceDesignedEditableWall(2, 10, 0);
    // 編集壁④: 曲がり角の出口(3,11)と(4,11)の間を塞ぐ(x=4のグリッド線、yaw1)。
    PlaceDesignedEditableWall(4, 11, 1);
}

// -----------------------------
//  ゾーンD: 高台(上面180 = グリッド層2)の通路を横切る編集壁3枚(x=7のグリッド線、yaw1)。
// -----------------------------
void GameScene::CreatePrototypeEditableWalls()
{
    for (int gridZ = 17; gridZ <= 19; ++gridZ) {
        PlaceDesignedEditableWall(7, gridZ, 1, 2);
    }
}

// -----------------------------
//  Cの溝の手前と奥の縁に注意色の線を引く。落ち込みは遠くから見えにくいため、
//  角2を曲がった時に溝の位置が分かるようにする。見た目だけの板で、当たり判定・建築判定には関わらない。
// -----------------------------
void GameScene::CreatePrototypeEdgeStripes()
{
    constexpr float kStripeDepth = 12.0f;
    constexpr float kStripeHeight = 1.0f;
    const float centerX = (kPrototypeTrenchMin.x + kPrototypeTrenchMax.x) * 0.5f;
    const float width = kPrototypeTrenchMax.x - kPrototypeTrenchMin.x;
    // 手前の縁は溝の手前側の床、奥の縁は溝の奥側の床の上に置く。
    const float stripeZs[] = {
        kPrototypeTrenchMin.z - kStripeDepth * 0.5f,
        kPrototypeTrenchMax.z + kStripeDepth * 0.5f,
    };
    for (const float stripeZ : stripeZs) {
        GameObject* stripe = CreateGameObject("TrenchEdgeStripe");
        if (!stripe) {
            continue;
        }
        stripe->GetTransform().SetPosition(Vector3(centerX, kPrototypePlatformTopY + kStripeHeight * 0.5f + 0.1f, stripeZ));
        auto* render = stripe->AddComponent<GroundRenderComponent>();
        if (render) {
            render->SetSize(Vector3(width, kStripeHeight, kStripeDepth));
            render->SetColor(kPrototypeEdgeStripeColor);
        }
    }
}

// -----------------------------
//  Cの溝の底に、とげのトラップを敷く。
//  溝の底が周りの地面と同じ見た目のままだと「降りて進む道」に見えてしまうため、
//  底だけ素材を変えて(暗い鉄板+上向きのとげ)「落ちてはいけない」と伝える。
//  見た目だけのオブジェクトで、当たり判定・建築判定・落下時の戻し処理には一切関わらない
//  (落下の検知は従来どおり UpdateTutorialGuide の kPrototypeTrenchRetryPosition で行う)。
// -----------------------------
void GameScene::CreatePrototypeTrenchSpikes()
{
    const float centerX = (kPrototypeTrenchMin.x + kPrototypeTrenchMax.x) * 0.5f;
    const float centerZ = (kPrototypeTrenchMin.z + kPrototypeTrenchMax.z) * 0.5f;
    const float width = kPrototypeTrenchMax.x - kPrototypeTrenchMin.x;
    const float depth = kPrototypeTrenchMax.z - kPrototypeTrenchMin.z;

    // とげの土台。地面の上に薄く重ねて置き、溝の底だけ色を変える。
    // 地面とのZ-fightingを避けるため、地面の上面より上に来るように積む。
    const float floorTopY = kPrototypeGroundTopY + kPrototypeTrenchFloorThickness;
    GameObject* trenchFloor = CreateGameObject("TrenchSpikeFloor");
    if (trenchFloor) {
        trenchFloor->GetTransform().SetPosition(
            Vector3(centerX, floorTopY - kPrototypeTrenchFloorThickness * 0.5f, centerZ));
        auto* render = trenchFloor->AddComponent<GroundRenderComponent>();
        if (render) {
            render->SetSize(Vector3(width, kPrototypeTrenchFloorThickness, depth));
            render->SetColor(kPrototypeTrenchFloorColor);
        }
    }

    // 土台の上に上向きのとげを敷き詰める。Transform位置がとげの根元になる。
    GameObject* spikes = CreateGameObject("TrenchSpikes");
    if (spikes) {
        spikes->GetTransform().SetPosition(Vector3(centerX, floorTopY, centerZ));
        auto* render = spikes->AddComponent<SpikeFieldRenderComponent>();
        if (render) {
            render->SetAreaSize(width, depth);
            render->SetSpikeSize(kPrototypeSpikeRadius, kPrototypeSpikeHeight);
            render->SetSpacing(kPrototypeSpikeSpacing);
            render->SetColor(kPrototypeSpikeColor);
        }
    }
}

// -----------------------------
//  指定したグリッド座標・向きへ、編集可能(isEditable=true)かつ固定ジオメトリ
//  (isFixedGeometry=true、ライブGrid設定変更の影響を受けない)の壁を1枚配置する。
//  TryPlacePreviewWallと同じ「GameObject作成→Component追加→BuildingManagerへ登録」
//  という既存の建築ピース生成経路をそのまま再利用する。
// -----------------------------
void GameScene::PlaceDesignedEditableWall(int gridX, int gridZ, int yawQuarterTurns, int gridY)
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.gridCoord = BuildingGridCoord{ gridX, gridY, gridZ };
    placement.yawQuarterTurns = yawQuarterTurns;
    placement.size = m_wallSize;
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    placement.isEditable = true;
    placement.isFixedGeometry = true;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, yawQuarterTurns);

    GameObject* wallObject = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
    if (!wallObject) {
        return;
    }

    auto* wallComponent = wallObject->AddComponent<BuildingPieceComponent>();
    if (!wallComponent) {
        wallObject->Destroy();
        return;
    }

    wallComponent->SetPreview(false);
    wallComponent->SetPlacement(placement);
    wallComponent->ResetWallCells();
    wallComponent->SetColor(kWallPlacedColor);

    placement.wallCells = wallComponent->GetWallCells();
    m_buildingManager.RegisterPlacedPiece(wallObject, wallComponent, placement);
}

void GameScene::SpawnEditablePiece(const BuildingPiecePlacement& placement)
{
    GameObject* obj = CreateGameObject(m_buildingManager.CreateObjectName(placement.type));
    if (!obj) {
        return;
    }
    auto* comp = obj->AddComponent<BuildingPieceComponent>();
    if (!comp) {
        obj->Destroy();
        return;
    }
    comp->SetPreview(false);
    comp->SetPlacement(placement);   // wallCells/floorCells・isEditable 込み
    comp->SetColor(kWallPlacedColor);
    m_buildingManager.RegisterPlacedPiece(obj, comp, placement);
}

std::vector<BuildingPiecePlacement> GameScene::CaptureEditablePieces() const
{
    std::vector<BuildingPiecePlacement> out;
    for (const BuildingPieceRecord& r : m_buildingManager.GetPieces()) {
        if (r.placement.isEditable && r.component) {
            out.push_back(r.placement);
        }
    }
    return out;
}

void GameScene::RestoreEditablePiecesTo(const std::vector<BuildingPiecePlacement>& snapshot)
{
    // ID を持たない編集壁は「type + gridCoord + yaw(90度単位)」で照合する。
    auto sameSlot = [](const BuildingPiecePlacement& a, const BuildingPiecePlacement& b) {
        return a.type == b.type
            && a.gridCoord.x == b.gridCoord.x
            && a.gridCoord.y == b.gridCoord.y
            && a.gridCoord.z == b.gridCoord.z
            && (((a.yawQuarterTurns % 4) + 4) % 4) == (((b.yawQuarterTurns % 4) + 4) % 4);
    };

    std::vector<bool> matched(snapshot.size(), false);
    std::vector<BuildingPieceComponent*> toRemove;

    for (const BuildingPieceRecord& r : m_buildingManager.GetPieces()) {
        if (!r.placement.isEditable || !r.component) {
            continue;
        }
        int found = -1;
        for (std::size_t i = 0; i < snapshot.size(); ++i) {
            if (!matched[i] && sameSlot(r.placement, snapshot[i])) {
                found = static_cast<int>(i);
                break;
            }
        }
        if (found < 0) {
            toRemove.push_back(r.component);   // Play 中に建てた壁 → 消す
        }
        else {
            matched[found] = true;
            m_buildingManager.UpdatePiecePlacement(r.component, snapshot[found]);
        }
    }

    if (m_editTargetWallComponent) {
        for (BuildingPieceComponent* c : toRemove) {
            if (c == m_editTargetWallComponent) {
                m_editTargetWallComponent = nullptr;
                m_isWallEditMode = false;
                m_isSelectingEditCells = false;
                break;
            }
        }
    }
    for (BuildingPieceComponent* c : toRemove) {
        m_buildingManager.RemovePiece(c);
    }

    // snapshot にあり現存しない = Play 中に壊された壁 → 再生成
    for (std::size_t i = 0; i < snapshot.size(); ++i) {
        if (!matched[i]) {
            SpawnEditablePiece(snapshot[i]);
        }
    }

    m_buildingManager.CollapseUnsupportedPieces();
}

#pragma endregion

// -----------------------------
//  本編用Sceneの更新入口。
// -----------------------------
void GameScene::OnUpdate(uint64_t deltatime)
{
    // カメラ距離制限の時間平滑用に、今フレームの秒数を控える(マイクロ秒→秒、上限0.1s)。
    m_cameraFrameSeconds = std::clamp(static_cast<float>(deltatime) / 1000000.0f, 0.0f, 0.1f);

    // 復活直後の無敵中はキャラを点滅させる。エディタの Stop・Clear・GameOver 等で
    // 消えたまま残らないよう、どの経路でも毎フレームここで決め直す。
    if (m_playerAnimationComponent) {
        const bool editorPlaying = !m_isStageEditorEditor || !m_editor || m_editor->IsPlaying();
        const bool blinking = editorPlaying && m_gameState == GameState::Playing && !m_isDying
            && IsRespawnInvincible();
        m_playerAnimationComponent->SetModelHidden(blinking
            && std::fmod(m_respawnInvincibleRemaining, kRespawnBlinkPeriodSeconds) < kRespawnBlinkPeriodSeconds * 0.5f);
    }

    // StageEditer(SceneView/GameView 同時表示エディタ)モードの分岐。
    //  - 常に m_editor->Update() を回す(Play中でも SceneView 編集・カメラ操作を止めない)。
    //  - Play していない間は GameObject 更新を凍結し、ゲーム進行(タイマー/ゴール判定/建築入力)へ
    //    落とさずここで抜ける。Play 中は通常の更新経路へそのまま進む。
    if (m_isStageEditorEditor && m_editor) {
#if GAME_ENABLE_DEBUG_UI
        // エディタUIの自走スクリーンショット確認用。前フレームの描画結果(ImGui込み)を
        // Renderer::Begin()のクリア前に撮るため、ここで処理する。
        CaptureDebugScreenshotIfPending();
#endif
        m_editor->Update(deltatime);
#if GAME_ENABLE_DEBUG_UI
        // F13: EditorScript.txt を 1 フレーム進める(Play 中でも Edit 中でも)。
        UpdateDebugScript(deltatime);
        // 遠隔検証サーバからのコマンドを1フレーム分進める。
        UpdateRemoteCommands(deltatime);
#endif
        GameSettings::GetInstance().SetInputSuppressed(m_editor->IsGameInputSuppressed());
        if (!m_editor->IsPlaying()) {
            SetGameObjectUpdateEnabled(false);
            // Edit(frozen)中はゲーム内 TPS カメラのマウス操作を必ず切る。
            //  これをしないと SceneView の右ドラッグ(オービット)で GameView のカメラも一緒に回る。
            if (m_tpsCamera) {
                m_tpsCamera->SetMouseLookEnabled(false);
            }
            CameraManager::Update(deltatime);
            UpdateCursorCaptureState();
            return;
        }
        // F3: Play 中 Pause / 1 Step。フリーズ中はゲーム進行を止め、SceneView 編集だけ生かす。
        if (m_editor->IsEditorFrozenByPause()) {
            SetGameObjectUpdateEnabled(false);
            CameraManager::Update(deltatime);
            UpdateCursorCaptureState();
            return;
        }
        m_editor->ConsumeStepFrameIfAny();
    }

    UpdatePauseUiInput();
    SetGameObjectUpdateEnabled(m_pauseUiState == PauseUiState::Gameplay);

#if GAME_ENABLE_DEBUG_UI
    // 直前フレームでSCREENSHOTが予約されていれば、今フレームのRenderer::Begin()が
    // バックバッファをクリアする前(=前フレームの描画結果がまだ残っている状態)で撮影する。
    // GameScene::OnDraw()はSceneBase::draw()内でDrawGameObjects()より先に呼ばれるため、
    // OnDraw側で撮影すると3Dオブジェクトが描かれる前のクリア直後を撮ってしまう。
    CaptureDebugScreenshotIfPending();
#endif

#if GAME_ENABLE_DEBUG_CAMERA
    // F1で本番用TPSCameraとDebugFreeCameraを切り替える。
    if (CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_F1)) {
        const bool debugCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
        CameraManager::SetActiveCamera(debugCameraActive ? "TPSCamera" : "GameDebugFreeCamera");
    }
    m_isDebugFreeCameraActive = CameraManager::IsActiveCamera("GameDebugFreeCamera");
#endif

    const bool altCursorReleaseHeld = IsAltCursorReleaseHeld() || m_isStageEditerRuntime;
    if (m_tpsCamera) {
        // エディタモードでは Play 中 かつ GameView パネルにフォーカスがある時だけカメラ操作を許可する
        // (Edit 中は上の非 Play 分岐で false 済み。ここへ来るのは Play 中のみ)。
        const bool editorAllowsMouseLook = !m_isStageEditorEditor || (m_editor && m_editor->IsGameViewFocused());
        m_tpsCamera->SetMouseLookEnabled(
            m_pauseUiState == PauseUiState::Gameplay && !m_isWallEditMode && !altCursorReleaseHeld && editorAllowsMouseLook);
    }

    if (m_pauseUiState != PauseUiState::Gameplay) {
        UpdateCursorCaptureState();
        return;
    }

    // とげゾーンのカメラ演出。再生中は上で許可したマウス視点操作と移動入力を止め、カメラの向きを上書きする。
    UpdateTutorialCameraCue(m_cameraFrameSeconds);
    // 新チュートリアルのカメラ演出(開始時のゴールへのドアップ・見本へ向ける等)。
    UpdateStageCamCues(m_cameraFrameSeconds);

    if (m_pendingStageEditerAutoStopForDebug) {
        ++m_stageEditerAutoStopFrameCount;
        if (m_stageEditerAutoStopFrameCount >= 90) {
            m_pendingStageEditerAutoStopForDebug = false;
            StopStageEditerRuntime();
            return;
        }
    }

    if (m_pendingStageEditerAutoApplyDialogForDebug) {
        ++m_stageEditerAutoApplyDialogFrameCount;
        if (m_stageEditerAutoApplyDialogFrameCount >= 90) {
            m_pendingStageEditerAutoApplyDialogForDebug = false;
            m_applyToStageConfirmOpen = true;
        }
    }

    // Active Cameraだけを更新する。TPSCameraはPlayerのTransformを追従する。
    CameraManager::Update(deltatime);

    // Camera方向を使って、壁建築のプレビューと入力を更新する。
    UpdateBuildingSystem();

    // Title/Clear/GameOverの入力待ちと、ゴール到達/落下判定を更新する。
    UpdateGameStateSystem(deltatime);

    // プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする(Alt押下中/壁編集中は解放)。
    UpdateCursorCaptureState();

#if GAME_ENABLE_DEBUG_UI
    // AIが手動操作なしで検証するためのデバッグスクリプトを1フレーム分進める。
    // エディタモードでは上の分岐で既に進めているため、ここでは二重に進めない。
    if (!m_isStageEditorEditor) {
        UpdateDebugScript(deltatime);
        UpdateRemoteCommands(deltatime);
    }
#endif
}

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

// -----------------------------
//  壁建築の入力・プレビュー・配置を更新する。
// -----------------------------
void GameScene::UpdateBuildingSystem()
{
    auto& settings = GameSettings::GetInstance();

    ApplyDebugSettings();

    if (m_gameState != GameState::Playing || m_isDying) {
        // Title/Clear/GameOver中と、やられた後の待ち時間中は建築・編集入力を受け付けない。
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        ClearAimedPieceHighlight();
        return;
    }

    if (settings.IsActionTriggered(InputAction::Edit)) {
        if (m_isWallEditMode) {
            CancelWallEdit();
        }
        else {
            TryBeginWallEdit();
        }
    }

    if (m_isWallEditMode) {
        UpdateWallEditSystem();
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
        // 編集モード中は「カーソルの先を赤くする」対象外(2026-09-17 依頼者確定)。
        ClearAimedPieceHighlight();
        return;
    }

    // 建築キー(壁/床/階段): 同じ種類を建築中にもう一度押すと建築モードを抜けてプレビューを消す。
    // 別の種類のキーならその種類へ切り替える(CreateStage Mode からは通常の建築へ戻す)。
    const auto toggleBuildPiece = [this](BuildPieceMode mode) {
        if (m_isBuildingMode && !m_isCreateStageMode && m_buildPieceMode == mode) {
            m_isBuildingMode = false;
            return;
        }
        ActivateBuildPieceMode(mode);
    };
    if (settings.IsActionTriggered(InputAction::BuildWall)) {
        toggleBuildPiece(BuildPieceMode::EditableWall);
    }
    if (settings.IsActionTriggered(InputAction::BuildFloor)) {
        toggleBuildPiece(BuildPieceMode::EditableFloor);
    }
    if (settings.IsActionTriggered(InputAction::BuildStair)) {
        toggleBuildPiece(BuildPieceMode::PlainStairs);
    }

    // [一時診断] プレビュー更新の所要時間を Play→Stop ログ(camera_probe_log)へ出す。
    const auto previewStart = std::chrono::steady_clock::now();
    RefreshWallPreview();
    m_debugPreviewMicros = std::chrono::duration<double, std::micro>(
        std::chrono::steady_clock::now() - previewStart).count();

    // 置けない時、カーソルの先の同じ種類のピース(床なら地面も)を赤くする。
    UpdateAimedPieceHighlight();

    if (m_isCreateStageMode) {
        // CreateStage Mode中は1/2/3キーでPlain Wall/Floor/Stairsを即座に配置する。
        auto& input = CDirectInput::GetInstance();
        if (input.CheckKeyBufferTrigger(DIK_1)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainWall);
        }
        else if (input.CheckKeyBufferTrigger(DIK_2)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainFloor);
        }
        else if (input.CheckKeyBufferTrigger(DIK_3)) {
            QuickPlaceStagePiece(BuildPieceMode::PlainStairs);
        }
    }

    if (m_isBuildingMode
        && (settings.IsActionTriggered(InputAction::ConfirmEdit) || CDirectInput::GetInstance().CheckKeyBufferTrigger(DIK_RETURN))) {
        TryPlacePreviewWall();
    }

    if (settings.IsActionTriggered(InputAction::UndoBuild)) {
        DeleteLastWall();
    }

    if (settings.IsActionTriggered(InputAction::Destroy)) {
        TryDestroyPieceUnderCursor();
    }
}

void GameScene::UpdateWallEditSystem()
{
    auto& settings = GameSettings::GetInstance();
    auto& input = CDirectInput::GetInstance();

    if (settings.IsActionTriggered(InputAction::ResetEdit)) {
        if (ResetCurrentEditTarget()) {
            CancelWallEdit();
        }
        return;
    }

    const bool selectingEditCell =
        settings.IsActionPressed(InputAction::ConfirmEdit)
        || input.GetMouseLButtonCheck();

    if (selectingEditCell) {
        m_isSelectingEditCells = true;
        SelectCurrentEditCell();
        RefreshEditOverlay();
        return;
    }

    if (m_isSelectingEditCells) {
        m_isSelectingEditCells = false;
        if (ApplySelectedEditPattern()) {
            CancelWallEdit();
        }
        else {
            ResetEditSelection();
            m_lastEditMessage = "Invalid Edit Pattern";
            RefreshEditOverlay();
        }
    }
    else {
        TryGetEditCellFromAim(m_hoveredEditCell);
    }
}

// -----------------------------
//  プレイ中はマウスカーソルを非表示+ウィンドウ内固定にする。
//  壁編集中(マウスでセルを狙う必要がある)は表示に戻すが、ウィンドウ外へ
//  出て操作不能にならないようウィンドウ内固定(ClipCursor)はそのまま維持する。
//  Altキーを押している間は非表示/固定の両方を解放する(デバッグ用の逃げ道)。
// -----------------------------
void GameScene::UpdateCursorCaptureState()
{
    auto& input = CDirectInput::GetInstance();

    // StageEditer エディタモードはゲーム進行状態(m_gameState)ではなく
    // エディタ自身の状態でカーソルを決める。
    //  隠す(+ウィンドウ内固定)のは「Play 中 かつ GameView パネルを操作中 かつ Alt 非押下」の時だけ。
    //  Edit(frozen)中・他パネル操作中・Alt 長押し中は常にカーソル表示。
    if (m_isStageEditorEditor && m_editor) {
        const bool altHeld = IsAltCursorReleaseHeld();
        const bool controllingGameView = m_editor->IsPlaying() && m_editor->IsGameViewFocused();
        // 壁編集モード中は編集セル選択にマウスを使うのでカーソルを出す(通常プレイと同じ挙動)。
        const bool hide = controllingGameView && !altHeld && !m_isWallEditMode;
        const bool confine = controllingGameView && !altHeld;
        input.UpdateCursorCapture(hide, confine);
        return;
    }

    const bool altHeld = IsAltCursorReleaseHeld() || m_isStageEditerRuntime;
    const bool isPlaying = (m_gameState == GameState::Playing && m_pauseUiState == PauseUiState::Gameplay);
    const bool shouldHide = isPlaying && !m_isWallEditMode && !altHeld;
    const bool shouldConfine = isPlaying && !altHeld;

    input.UpdateCursorCapture(shouldHide, shouldConfine);
}

// -----------------------------
//  壁プレビューの位置と配置可否を更新する。
// -----------------------------
void GameScene::RefreshWallPreview()
{
    if (!m_wallPreviewObject || !m_wallPreviewComponent) {
        return;
    }

    m_wallPreviewObject->SetActive(m_isBuildingMode);

    if (!m_isBuildingMode) {
        m_isWallPreviewPlaceable = false;
        return;
    }

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    m_wallPreviewHasTarget = TryCreatePreviewPlacement(m_wallPreviewPlacement);
    m_isWallPreviewPlaceable = m_wallPreviewHasTarget && IsWallPlacementAllowed(m_wallPreviewPlacement);
    // 床でカーソルの先に置ける場所が無い時(1マスより遠い・何にも当たらない)は、プレビューを出さない。
    if (!m_wallPreviewHasTarget) {
        m_wallPreviewObject->SetActive(false);
        return;
    }

    m_wallPreviewComponent->SetPlacement(m_wallPreviewPlacement);
    m_wallPreviewComponent->SetColor(m_isWallPreviewPlaceable ? kWallPreviewValidColor : kWallPreviewInvalidColor);
    // プレビューの素材は「実際に置いた時の素材」。通常プレイは建築素材(木)、
    // CreateStage Mode(開発用)は今までどおり単色のまま出す。
    m_wallPreviewComponent->SetMaterialKind(m_isCreateStageMode
        ? BuildingMaterialKind::Stage
        : BuildingMaterialKind::Build);
    m_wallPreviewComponent->SetPreviewStyle((m_isWallPreviewPlaceable && !m_isCreateStageMode)
        ? BuildingPreviewStyle::Placeable
        : BuildingPreviewStyle::Blocked);
}

// -----------------------------
//  建築を構えている間、カーソルの先にある「同じ種類」のピースを赤く見せる。
//  赤いプレビューだけだと「そこに何があるのか」が見えないため、置けない時は
//  プレビューを消して対象そのものを赤くする(2026-09-17 依頼者確定)。
// -----------------------------
void GameScene::UpdateAimedPieceHighlight()
{
    ClearAimedPieceHighlight();

    if (!m_isBuildingMode || m_isWallEditMode || m_isCreateStageMode || !m_playerObject) {
        return;
    }
    // 置ける時は水色のプレビューだけ出す(赤くしない)。
    if (m_isWallPreviewPlaceable) {
        return;
    }

    BuildingType heldType = BuildingType::Wall;
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor:
        heldType = BuildingType::Floor;
        break;
    case BuildPieceMode::PlainStairs:
        heldType = BuildingType::Stairs;
        break;
    default:
        heldType = BuildingType::Wall;
        break;
    }

    // 階段を持っていて、置けない理由が「そのマスに階段がある」時は、照準の線が当たるかどうか
    // (視点)に関係なく、いつもその階段を赤く染める(9/19 依頼者確定。赤いプレビューと入れ替わらない)。
    if (heldType == BuildingType::Stairs && m_wallPreviewHasTarget) {
        if (const BuildingPieceRecord* occupied = m_buildingManager.FindPieceAtGrid(
                BuildingType::Stairs, m_wallPreviewPlacement.gridCoord)) {
            if (!occupied->placement.isMarker && !occupied->placement.isRespawnZone && occupied->component) {
                occupied->component->SetAimed(true);
                if (m_wallPreviewObject) {
                    m_wallPreviewObject->SetActive(false);
                }
                return;
            }
        }
    }

    const Vector3 aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    // カーソルが届くのは「キャラから1マス以内」。レイはカメラから撃つので、
    // カメラ〜キャラの距離に1マス分を足した所で打ち切る。
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float maxDistance = (playerPosition - aimOrigin).Length() + gridSize * 1.5f;

    if (BuildingPieceRecord* record = m_buildingManager.FindPieceAlongRay(aimOrigin, aimDirection, maxDistance)) {
        const BuildingPiecePlacement& placement = record->placement;
        const bool isSameKind = (placement.type == heldType)
            && !placement.isMarker
            && !placement.isRespawnZone;
        if (isSameKind && record->component) {
            record->component->SetAimed(true);
            if (m_wallPreviewObject) {
                m_wallPreviewObject->SetActive(false);
            }
            return;
        }
    }

    // 床を持っている時は地面も対象。
    if (heldType == BuildingType::Floor
        && TryShowGroundAimHighlight(aimOrigin, aimDirection, maxDistance)) {
        if (m_wallPreviewObject) {
            m_wallPreviewObject->SetActive(false);
        }
    }
}

// -----------------------------
//  赤くしていたピース/地面の目印を元に戻す。ピースは破棄されている場合があるため
//  ポインタを持ち越さず、毎フレーム全ピースのフラグを落としてから付け直す。
// -----------------------------
void GameScene::ClearAimedPieceHighlight()
{
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.component) {
            record.component->SetAimed(false);
        }
    }
    if (m_groundAimHighlightObject) {
        m_groundAimHighlightObject->SetActive(false);
    }
}

// -----------------------------
//  地面(1枚の大きな板)を狙った時は、そのマス1つ分だけを赤い板で示す。
// -----------------------------
bool GameScene::TryShowGroundAimHighlight(const Vector3& origin, const Vector3& direction, float maxDistance)
{
    if (!m_groundAimHighlightObject || !m_groundAimHighlightComponent) {
        return false;
    }
    if (direction.y > -0.0001f) {
        return false;   // 下を向いていない＝地面に当たらない
    }

    const float distance = (kBuildingGroundY - origin.y) / direction.y;
    if (distance < 0.0f || distance > maxDistance) {
        return false;
    }

    const Vector3 hit = origin + direction * distance;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);

    BuildingPiecePlacement placement;
    placement.type = BuildingType::Floor;
    placement.size = Vector3(gridSize, kAimedGroundThickness, gridSize);
    placement.position = Vector3(
        (std::floor(hit.x / gridSize) + 0.5f) * gridSize,
        kBuildingGroundY + kAimedGroundThickness * 0.5f,
        (std::floor(hit.z / gridSize) + 0.5f) * gridSize);
    placement.isEditable = false;
    placement.isFixedGeometry = true;

    m_groundAimHighlightComponent->SetPlacement(placement);
    m_groundAimHighlightComponent->SetColor(kAimedGroundColor);
    m_groundAimHighlightObject->SetActive(true);
    return true;
}

// -----------------------------
//  現在のBuildPieceModeに応じてプレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreatePreviewPlacement() const
{
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
    case BuildPieceMode::PlainFloor:
        return CreateFloorOrStairsPlacement(BuildingType::Floor);
    case BuildPieceMode::PlainStairs:
        return CreateFloorOrStairsPlacement(BuildingType::Stairs);
    case BuildPieceMode::EditableWall:
    case BuildPieceMode::PlainWall:
    default:
        return CreateWallPreviewPlacement();
    }
}

bool GameScene::TryCreatePreviewPlacement(BuildingPiecePlacement& outPlacement) const
{
    // 通常プレイの床だけ、カーソル基準の新しい置き方にする(CreateStage Mode のステージ作りは従来どおり)。
    const bool isFloorMode = (m_buildPieceMode == BuildPieceMode::EditableFloor || m_buildPieceMode == BuildPieceMode::PlainFloor);
    if (isFloorMode && !m_isCreateStageMode) {
        return TryCreateCursorFloorPlacement(outPlacement);
    }
    const bool isWallMode = (m_buildPieceMode == BuildPieceMode::EditableWall || m_buildPieceMode == BuildPieceMode::PlainWall);
    if (isWallMode && !m_isCreateStageMode) {
        return TryCreateCursorWallPlacement(outPlacement);
    }

    outPlacement = CreatePreviewPlacement();
    return true;
}

// -----------------------------
//  壁の置き場所(9/16 依頼者指定: カーソルの所に置く)。
//  以前は既存ピースへの接続候補を「キャラからの近さ」で選んでいたため、照準の先ではなく
//  足元のマスの辺(斜めを見た時・マスの端に立った時は横の辺)に出ることがあった。
//  ① 空中で目の前の壁に向かっている時は、その壁の上に積む(従来どおり)。
//  ② 照準(Ray)はキャラから1マスで打ち切る。その中で既存の壁に当たったら、その壁の位置
//     (置けないので赤で出る)。1マスより先の壁は無視する = 遠くに赤プレビューを出さない。
//  ③ 置ける線はキャラの前の辺(今いるマスの前の辺)1本だけ。横は左右1マスまで。
//  ④ 段は、その辺の面と照準が交わる高さで決める(足元の段と、その1段上まで)。
//  ※ 階段は壁配置の遮蔽物にしない(階段越しには壁を置ける)。ただし範囲は上の1マスのまま。
// -----------------------------
bool GameScene::TryCreateCursorWallPlacement(BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }

    const auto applyMode = [&](BuildingPiecePlacement& placement) {
        placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
        placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    };

    constexpr float kWallReachGrid = 0.9f;
    constexpr float kStandingLayerEpsilon = 5.0f;
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float feetY = playerPosition.y - kPlayerFootOffset;
    const int standingLayer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kStandingLayerEpsilon) / gridSize));
    const Vector3 lookForward = CalculateCameraForward();
    const int yaw = CalculateYawQuarterTurnsFromForward(lookForward);
    const Vector3 aimOrigin = m_tpsCamera->GetAimOrigin();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    // 接地中は自分が立っている段まで。1段上(前の壁の上)に積めるのはジャンプ中だけ
    // (9/16 依頼者指定 ③)。
    const bool isGrounded = !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded();
    const int topLayer = standingLayer + (isGrounded ? 0 : 1);

    // 置ける線は「今いるマスの前の辺」1本だけ(9/16 依頼者指定 ②)。横は左右1マスまで残す。
    const bool wallRunsAlongZ = (yaw % 2) != 0;
    const float lookAxis = wallRunsAlongZ ? lookForward.x : lookForward.z;
    const int playerLineCell = static_cast<int>(std::floor((wallRunsAlongZ ? playerPosition.x : playerPosition.z) / gridSize));
    const int playerSpanCell = static_cast<int>(std::floor((wallRunsAlongZ ? playerPosition.z : playerPosition.x) / gridSize));
    const int allowedLine = (lookAxis >= 0.0f) ? playerLineCell + 1 : playerLineCell;

    // 足元の段の床の面に照準が当たる距離(見下ろしている時だけ)。
    float planeDistance = -1.0f;
    if (aimDirection.y < -0.0001f) {
        const float planeY = kBuildingGroundY + static_cast<float>(standingLayer) * gridSize;
        const float t = (planeY - aimOrigin.y) / aimDirection.y;
        if (t > 0.0f) {
            planeDistance = t;
        }
    }

    // ④ 照準(Ray)はキャラから1マスで打ち切る。以前は「カメラ距離+2マス」まで探していたため、
    //    何マスも先の壁に最初に当たってしまい、1マス以内の辺(左の壁とL字になる辺など)を選べなかった。
    const float maxReach = gridSize;
    const float skipDistance = std::max(0.0f, m_tpsCamera->GetDistance() - m_playerCollisionRadius);
    const float aimReachEnd = m_tpsCamera->GetDistance() + maxReach;
    const float wallSearchEnd = (planeDistance > 0.0f) ? std::min(planeDistance, aimReachEnd) : aimReachEnd;
    float wallHitDistance = 0.0f;
    const BuildingPieceRecord* hitWall = (wallSearchEnd > skipDistance)
        ? m_buildingManager.FindWallAlongRay(aimOrigin + aimDirection * skipDistance, aimDirection, wallSearchEnd - skipDistance, wallHitDistance)
        : nullptr;
    if (hitWall) {
        // 1マス以内の壁に当たった時だけ、その壁の位置(埋まっているので赤)。遠い壁・遠い段は無視する
        //  = 置けない場所に赤プレビューを出さない(③)。
        Vector3 toWall = hitWall->placement.position - playerPosition;
        toWall.y = 0.0f;
        const float nearLimit = maxReach * 1.5f;
        const int hitLayer = hitWall->placement.gridCoord.y;
        if (toWall.LengthSquared() <= nearLimit * nearLimit
            && hitLayer >= standingLayer && hitLayer <= topLayer) {
            outPlacement = CreateWallPlacementAtGrid(hitWall->placement.gridCoord, hitWall->placement.yawQuarterTurns);
            applyMode(outPlacement);
            return true;
        }
    }

    // 段は「候補の壁面と照準が交わる高さ」から決める(足元の段から topLayer まで)。
    //    以前は見上げ30度を超えた時だけ+1だったため、2段の壁の上側を狙っても下の段に出ていた。
    int layer = standingLayer + CalculateCursorVerticalLayerOffset();
    const float planeCoord = static_cast<float>(allowedLine) * gridSize;
    const float axisOrigin = wallRunsAlongZ ? aimOrigin.x : aimOrigin.z;
    const float axisDirection = wallRunsAlongZ ? aimDirection.x : aimDirection.z;
    if (std::abs(axisDirection) > 0.0001f) {
        const float t = (planeCoord - axisOrigin) / axisDirection;
        if (t > 0.0f) {
            const float hitY = aimOrigin.y + aimDirection.y * t;
            layer = static_cast<int>(std::floor((hitY - kBuildingGroundY) / gridSize));
        }
    }
    layer = std::clamp(layer, standingLayer, topLayer);

    // 照準の先の点(水平位置)。見下ろしている時は足元の段の床の面に当たる点を使う。
    Vector3 target = playerPosition + lookForward * (gridSize * kWallReachGrid);
    if (planeDistance > 0.0f) {
        target = aimOrigin + aimDirection * planeDistance;
    }
    BuildingGridCoord coord = WorldPositionToGridCoord(target, layer, yaw);

    int& line = wallRunsAlongZ ? coord.x : coord.z;
    int& span = wallRunsAlongZ ? coord.z : coord.x;
    line = allowedLine;
    span = std::clamp(span, playerSpanCell - 1, playerSpanCell + 1);

    // ① 壁越しには置かない。候補の辺との間に壁があれば、自分がいるマスの前の辺に戻す
    //    (階段は遮蔽物にしない = 階段越しには置ける。9/16 の例外はそのまま)。
    if (span != playerSpanCell && IsWallBlockedFromPlayer(coord, yaw)) {
        span = playerSpanCell;
    }

    // ④ ジャンプ中だけ、その列に壁があればその上に積む(カーソルの左右で列を選べるようにする。
    //    以前は正面の壁の列に固定されていて、右を向いても左の壁にしか出なかった)。
    if (!isGrounded) {
        if (const BuildingPieceRecord* topWall = m_buildingManager.FindHighestWallAtColumn(coord.x, coord.z, yaw)) {
            const int stackedLayer = topWall->placement.gridCoord.y + 1;
            if (stackedLayer > coord.y && stackedLayer <= topLayer) {
                coord.y = stackedLayer;
            }
        }
    }

    outPlacement = CreateWallPlacementAtGrid(coord, yaw);
    applyMode(outPlacement);
    return true;
}

// -----------------------------
//  候補の壁の位置との間に、別の壁が挟まっているかを返す(9/16 依頼者指定 ①: 壁越しには置けない)。
//  階段は遮蔽物にしない = 階段越しには今までどおり置ける。
// -----------------------------
bool GameScene::IsWallBlockedFromPlayer(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    if (!m_playerObject) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 candidate = GridCoordToWallWorldPosition(gridCoord, yawQuarterTurns);
    Vector3 toCandidate(candidate.x - playerPosition.x, 0.0f, candidate.z - playerPosition.z);
    const float distance = toCandidate.Length();
    if (distance <= 0.001f) {
        return false;
    }
    toCandidate.Normalize();

    // 候補の位置にある壁そのものに当たらないよう、少し手前で打ち切る。
    const float searchLength = distance - (m_wallThickness * 0.5f + 2.0f);
    if (searchLength <= 0.0f) {
        return false;
    }

    const Vector3 shoulderOrigin(
        playerPosition.x,
        playerPosition.y - kPlayerFootOffset + kPlayerShoulderHeight,
        playerPosition.z);
    float blockDistance = 0.0f;
    return m_buildingManager.FindWallAlongRay(shoulderOrigin, toCandidate, searchLength, blockDistance) != nullptr;
}

// -----------------------------
//  床の置き場所(9/15 依頼者指定)。
//  ① 届くのはキャラのいるマスとその周り1マス(上下も1段)まで。
//  ② まずカーソルが指すマスに出す。1マスより遠い／床の高さの面に当たらない時は置けない(false)。
//  ③ 壁越しには置けない。ただし肩〜頭が壁の上端より上に出ている時は、壁の奥の上端の高さに置く。
//  ④ カーソルが壁に当たったら、壁の真ん中より下なら手前の下側、上(または見上げている)なら手前の上側。
// -----------------------------
bool GameScene::TryCreateCursorFloorPlacement(BuildingPiecePlacement& outPlacement) const
{
    if (!m_playerObject || !m_tpsCamera) {
        return false;
    }

    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float feetY = playerPosition.y - kPlayerFootOffset;
    const float shoulderY = feetY + kPlayerShoulderHeight;
    const int playerCellX = static_cast<int>(std::floor(playerPosition.x / gridSize));
    const int playerCellZ = static_cast<int>(std::floor(playerPosition.z / gridSize));
    // 足元の段 = 足元以下で一番近い床の高さ。ジャンプ中に四捨五入すると足より上の段になり、
    // 見下ろしたカーソルが壁より手前のその面に当たってしまうため切り捨てる(床の上面ぴったりの誤差分だけ余裕を持たせる)。
    constexpr float kStandingLayerEpsilon = 5.0f;
    const int standingLayer = static_cast<int>(std::floor((feetY - kBuildingGroundY + kStandingLayerEpsilon) / gridSize));

    // 照準の線は、肩越しオフセットを除いたカメラ位置から注視点(キャラ)を通ってカーソルの方向へ伸びる。
    const Vector3 aimOrigin = m_tpsCamera->GetAimOrigin();
    const Vector3 aimDirection = CalculateCursorAimDirection();
    const bool lookingUp = aimDirection.y > 0.0f;

    const auto tryMakeFloor = [&](int cellX, int layer, int cellZ) {
        if (std::abs(cellX - playerCellX) > 1 || std::abs(cellZ - playerCellZ) > 1 || std::abs(layer - standingLayer) > 1) {
            return false;   // ① キャラの周り1マスより遠い
        }
        outPlacement = CreateFloorOrStairsPlacementAtGrid(BuildingType::Floor, BuildingGridCoord{ cellX, layer, cellZ }, 0);
        return true;
    };

    // 壁の手前(キャラ側)と奥のマス。壁はグリッド線上にあり、yaw 1/3 は X の線、yaw 0/2 は Z の線。
    const auto getWallSideCells = [&](const BuildingPiecePlacement& wall, int& nearX, int& nearZ, int& farX, int& farZ) {
        const BuildingGridCoord& coord = wall.gridCoord;
        if ((std::abs(wall.yawQuarterTurns) % 2) != 0) {
            const bool playerOnLowSide = playerPosition.x < static_cast<float>(coord.x) * gridSize;
            nearX = playerOnLowSide ? coord.x - 1 : coord.x;
            farX = playerOnLowSide ? coord.x : coord.x - 1;
            nearZ = coord.z;
            farZ = coord.z;
        }
        else {
            const bool playerOnLowSide = playerPosition.z < static_cast<float>(coord.z) * gridSize;
            nearZ = playerOnLowSide ? coord.z - 1 : coord.z;
            farZ = playerOnLowSide ? coord.z : coord.z - 1;
            nearX = coord.x;
            farX = coord.x;
        }
    };

    // カーソルが床の高さの面(見下ろし=足元の段 / 見上げ=頭上の段)に当たる距離。
    const int planeLayer = standingLayer + (lookingUp ? 1 : 0);
    const float planeY = kBuildingGroundY + static_cast<float>(planeLayer) * gridSize;
    float planeDistance = -1.0f;
    if (std::abs(aimDirection.y) > 0.0001f) {
        const float t = (planeY - aimOrigin.y) / aimDirection.y;
        if (t > 0.0f) {
            planeDistance = t;
        }
    }

    // ④ 床の面より手前でカーソルが壁に当たったら、その壁を基準にする。
    //    カメラからキャラまでの間(キャラの後ろ)にある壁は対象外にする。
    const float skipDistance = std::max(0.0f, m_tpsCamera->GetDistance() - m_playerCollisionRadius);
    const float wallSearchEnd = (planeDistance > 0.0f)
        ? planeDistance
        : m_tpsCamera->GetDistance() + gridSize * 3.0f;
    float wallHitDistance = 0.0f;
    const BuildingPieceRecord* hitWall = (wallSearchEnd > skipDistance)
        ? m_buildingManager.FindWallAlongRay(aimOrigin + aimDirection * skipDistance, aimDirection, wallSearchEnd - skipDistance, wallHitDistance)
        : nullptr;
    if (hitWall) {
        const BuildingPiecePlacement& wall = hitWall->placement;
        int nearX = 0, nearZ = 0, farX = 0, farZ = 0;
        getWallSideCells(wall, nearX, nearZ, farX, farZ);
        const float wallBottomY = kBuildingGroundY + static_cast<float>(wall.gridCoord.y) * gridSize;
        if (shoulderY > wallBottomY + gridSize) {
            // ③ 例外: 肩〜頭が壁の上端より上に出ている時は、壁の奥の上端の高さに置く。
            return tryMakeFloor(farX, wall.gridCoord.y + 1, farZ);
        }
        const float hitY = aimOrigin.y + aimDirection.y * (skipDistance + wallHitDistance);
        const bool upperSide = lookingUp || hitY > wallBottomY + gridSize * 0.5f;
        return tryMakeFloor(nearX, wall.gridCoord.y + (upperSide ? 1 : 0), nearZ);
    }

    if (planeDistance <= 0.0f) {
        return false;   // ② 床の高さの面に当たらない(水平に近い)= 置けない
    }

    const Vector3 planeHit = aimOrigin + aimDirection * planeDistance;
    const int cellX = static_cast<int>(std::floor(planeHit.x / gridSize));
    const int cellZ = static_cast<int>(std::floor(planeHit.z / gridSize));
    int layer = planeLayer;

    // ③ キャラとそのマスの間に壁があれば壁越し。肩の高さで当たれば置けない。
    //    肩より下だけに当たる(肩〜頭が壁の上端より上に出ている)なら、壁の奥の上端の高さに置く。
    if (cellX != playerCellX || cellZ != playerCellZ) {
        Vector3 toTarget(
            (static_cast<float>(cellX) + 0.5f) * gridSize - playerPosition.x,
            0.0f,
            (static_cast<float>(cellZ) + 0.5f) * gridSize - playerPosition.z);
        const float length = toTarget.Length();
        if (length > 0.001f) {
            toTarget.Normalize();
            float blockDistance = 0.0f;
            const Vector3 shoulderOrigin(playerPosition.x, shoulderY, playerPosition.z);
            if (const BuildingPieceRecord* blockingWall = m_buildingManager.FindWallAlongRay(shoulderOrigin, toTarget, length, blockDistance)) {
                if (lookingUp) {
                    // ④ 見上げている時は、壁越しではなく手前の上側に出す。
                    int nearX = 0, nearZ = 0, farX = 0, farZ = 0;
                    getWallSideCells(blockingWall->placement, nearX, nearZ, farX, farZ);
                    return tryMakeFloor(nearX, blockingWall->placement.gridCoord.y + 1, nearZ);
                }
                return false;
            }
            const Vector3 feetOrigin(playerPosition.x, feetY + 5.0f, playerPosition.z);
            if (const BuildingPieceRecord* lowWall = m_buildingManager.FindWallAlongRay(feetOrigin, toTarget, length, blockDistance)) {
                layer = lowWall->placement.gridCoord.y + 1;
            }
        }
    }

    // 階段の途中に立っていて、その階段の上る側のすぐ先のマスを狙ったら、階段の上面の高さで続けて出す
    // (9/16 依頼者指定 案②)。横・下る側のマスは足元の段(地面)のまま。
    if (const BuildingPieceRecord* standingStairs = m_buildingManager.FindPieceAtGrid(
            BuildingType::Stairs, BuildingGridCoord{ playerCellX, standingLayer, playerCellZ })) {
        const Vector3 uphill = BuildingManager::GetWallForward(standingStairs->placement.yawQuarterTurns);
        const int aheadX = playerCellX + static_cast<int>(std::lround(uphill.x));
        const int aheadZ = playerCellZ + static_cast<int>(std::lround(uphill.z));
        if (cellX == aheadX && cellZ == aheadZ && layer == standingStairs->placement.gridCoord.y) {
            layer = standingStairs->placement.gridCoord.y + 1;
        }
    }

    // 照準が階段のあるマスに当たったら、階段の中(下)ではなく階段の上面の段に出す(9/16 依頼者指定)。
    if (m_buildingManager.FindPieceAtGrid(BuildingType::Stairs, BuildingGridCoord{ cellX, layer, cellZ })) {
        ++layer;
    }

    return tryMakeFloor(cellX, layer, cellZ);
}

// -----------------------------
//  現在の入力状態から壁プレビュー配置情報を作る。
// -----------------------------
BuildingPiecePlacement GameScene::CreateWallPreviewPlacement() const
{
    BuildingPiecePlacement placement;
    if (!TryCreateAttachedWallPlacement(placement) && !TryCreateStackedWallPlacement(placement)) {
        placement = CreateGroundWallPlacement();
    }

    // Plain Wall Modeなら編集不可のただの壁として配置する。
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
    placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    return placement;
}

// -----------------------------
//  Playerが立っている高さに上面を合わせて、Floor/Stairsを配置する。
// -----------------------------
BuildingPiecePlacement GameScene::CreateFloorOrStairsPlacement(BuildingType type) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    // 空中で真下(−60°より下)を向いている時は、階段をキャラの真下のマスに、足元の段で出す
    // (そのまま着地できる。9/15 依頼者指定)。地面に立っている時は従来どおり1マス先。
    if (type == BuildingType::Stairs && !m_isCreateStageMode && m_playerObject
        && m_playerGroundCollisionComponent && !m_playerGroundCollisionComponent->IsGrounded()
        && CalculateCursorAimDirection().y <= std::sin(DegreesToRadians(kStairsBelowAimPitchDegrees))) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        const float feetY = playerPosition.y - kPlayerFootOffset;
        const BuildingGridCoord belowCoord{
            static_cast<int>(std::floor(playerPosition.x / gridSize)),
            static_cast<int>(std::floor((feetY - kBuildingGroundY) / gridSize)),
            static_cast<int>(std::floor(playerPosition.z / gridSize)) };
        return CreateFloorOrStairsPlacementAtGrid(
            type, belowCoord, CalculateYawQuarterTurnsFromForward(CalculateCameraForward()));
    }
    if (type == BuildingType::Floor) {
        BuildingPiecePlacement attachedPlacement;
        if (TryCreateAttachedFloorPlacement(attachedPlacement)) {
            return attachedPlacement;
        }
    }

    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    float standingY = 0.0f;
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
        standingY = basePosition.y;
    }

    // カーソル(カメラ)が向いている水平方向を建築候補の方向として使う。
    // Playerの体の向きはカメラ追従に遊び(デッドゾーン)があり最大45度ずれるため、
    // 画面中央のカーソルと候補位置を一致させるにはカメラ向きを直接使う必要がある。
    const Vector3 forward = CalculateCameraForward();
    // Fortnite同様、置ける場所は常にPlayerの正面&一番近いグリッド1マスにする。
    // (Build Distanceのような固定距離ではなく、現在いるセルから見て必ず1マス先に
    // スナップさせることで、距離設定や立ち位置に関わらず狙った位置へ安定して置ける)
    const Vector3 targetPosition = basePosition + forward * gridSize;

    int gridX = static_cast<int>(std::floor(targetPosition.x / gridSize));
    int gridZ = static_cast<int>(std::floor(targetPosition.z / gridSize));

    // 階段は壁越しに置けないようにする(9/16 依頼者指定 ①)。1マス先との間に壁があれば、
    // キャラが立っているマスに出す(床の TryCreateCursorFloorPlacement と同じ考え方)。
    if (type == BuildingType::Stairs && !m_isCreateStageMode && m_playerObject) {
        const int playerCellX = static_cast<int>(std::floor(basePosition.x / gridSize));
        const int playerCellZ = static_cast<int>(std::floor(basePosition.z / gridSize));
        if (gridX != playerCellX || gridZ != playerCellZ) {
            Vector3 toTarget(
                (static_cast<float>(gridX) + 0.5f) * gridSize - basePosition.x,
                0.0f,
                (static_cast<float>(gridZ) + 0.5f) * gridSize - basePosition.z);
            const float length = toTarget.Length();
            if (length > 0.001f) {
                toTarget.Normalize();
                const Vector3 shoulderOrigin(
                    basePosition.x,
                    basePosition.y - kPlayerFootOffset + kPlayerShoulderHeight,
                    basePosition.z);
                float blockDistance = 0.0f;
                if (m_buildingManager.FindWallAlongRay(shoulderOrigin, toTarget, length, blockDistance)) {
                    gridX = playerCellX;
                    gridZ = playerCellZ;
                }
            }
        }
    }

    // Floor/Stairsは壁と同じグリッド層(gridSize単位)の境界にスナップする。
    // これにより、1つの壁ピースの一番下・一番上のどちらにもぴったり接続できる。
    // カーソルを見上げている間は、Playerが今いる層ではなく1段上(頭上の床/天井)を
    // 候補にする(動画20〜23秒付近の「見上げると頭上の床候補に変わる」挙動)。
    // Stairsは連続設置(登りながら次々に置く)の安定性を優先し、見上げ動作による
    // 層オフセットの対象からは除外する(見上げただけで1段飛ばしになり、
    // 登れない隙間ができてしまうため)。
    const int verticalLayerOffset = (type == BuildingType::Floor) ? CalculateCursorVerticalLayerOffset() : 0;
    int gridY = 0;
    if (m_isCreateStageMode) {
        // ステージ作りは従来どおり四捨五入(常に地面や床の上に立って組むため差が出ない)。
        gridY = static_cast<int>(std::round(standingY / gridSize));
    }
    else {
        // 通常プレイは足元の段(切り捨て)に固定する。四捨五入だと地面からジャンプしただけで
        // 跳躍の頂点が1マスの半分を超えて1段上の層に切り替わり、着地するとキャラの頭上に
        // 階段/床ができて「階段の下に行く」状態になる(9/17 依頼者指摘)。
        gridY = static_cast<int>(std::floor((standingY - kBuildingGroundY) / gridSize));
        // ただし階段の上に立っている間は1段上に出す(登りながら続けて置けるようにするため)。
        if (type == BuildingType::Stairs) {
            const int playerCellX = static_cast<int>(std::floor(basePosition.x / gridSize));
            const int playerCellZ = static_cast<int>(std::floor(basePosition.z / gridSize));
            if (m_buildingManager.FindPieceAtGrid(
                    BuildingType::Stairs, BuildingGridCoord{ playerCellX, gridY, playerCellZ }) != nullptr) {
                ++gridY;
            }
        }
    }
    gridY += verticalLayerOffset;
    return CreateFloorOrStairsPlacementAtGrid(
        type,
        BuildingGridCoord{ gridX, gridY, gridZ },
        (type == BuildingType::Stairs) ? CalculateYawQuarterTurnsFromForward(forward) : 0);
}

BuildingPiecePlacement GameScene::CreateGroundWallPlacement() const
{
    Vector3 basePosition(0.0f, 0.0f, 0.0f);
    if (m_playerObject) {
        basePosition = m_playerObject->GetTransform().GetPosition();
    }

    // カーソル(カメラ)が向いている水平方向を建築候補の方向として使う
    // (CreateFloorOrStairsPlacementと同じ理由。Playerの体の向きには追従の遊びがある)。
    const Vector3 forward = CalculateCameraForward();
    // Fortnite同様、置ける場所は常にPlayerの正面&一番近いグリッド1マスにする。
    // (Build Distanceのような固定距離ではなく、現在いるセルから見て必ず1マス先に
    // スナップさせることで、距離設定や立ち位置に関わらず狙った位置へ安定して置ける)
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    Vector3 targetPosition = basePosition + forward * gridSize;

    // Playerが今いるグリッド層を基準にし、カーソルを見上げている間は1段上を候補にする
    // (以前は常に層0固定だったため、高い場所に立っている時に壁が置けなかった)。
    const int baseLayerY = static_cast<int>(std::floor((basePosition.y - kBuildingGroundY) / gridSize));
    const int gridY = baseLayerY + CalculateCursorVerticalLayerOffset();

    const BuildingGridCoord gridCoord = WorldPositionToGridCoord(targetPosition, gridY, m_wallYawQuarterTurns);
    return CreateWallPlacementAtGrid(gridCoord, m_wallYawQuarterTurns);
}

bool GameScene::TryCreateStackedWallPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject || !m_playerGroundCollisionComponent || m_playerGroundCollisionComponent->IsGrounded()) {
        return false;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    const float lateralRange = std::max(1.0f, m_buildGridSpacing * 0.55f);
    const BuildingPieceRecord* frontWall = m_buildingManager.FindWallInFront(
        playerPosition,
        forward,
        m_buildMaxDistance,
        lateralRange);
    if (!frontWall) {
        return false;
    }

    const BuildingPieceRecord* topWall = m_buildingManager.FindHighestWallAtColumn(
        frontWall->placement.gridCoord.x,
        frontWall->placement.gridCoord.z,
        frontWall->placement.yawQuarterTurns);
    if (!topWall) {
        return false;
    }

    placement = topWall->placement;
    placement.gridCoord.y = topWall->placement.gridCoord.y + 1;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    placement.size = m_wallSize;
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    return true;
}

bool GameScene::TryCreateAttachedWallPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPlacementResolverContext context;
    context.buildingManager = &m_buildingManager;
    context.playerPosition = m_playerObject->GetTransform().GetPosition();
    context.playerForward = CalculatePlayerFacingForward();
    context.cameraForward = CalculateCameraForward();
    // 照準は肩越しオフセットを除いたカメラ位置から(画面中央=クロスヘアを通す)。
    context.aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    context.aimDirection = CalculateCursorAimDirection();
    context.gridSize = std::max(1.0f, m_buildGridSpacing);
    context.buildMaxDistance = m_buildMaxDistance;
    context.cursorVerticalLayerOffset = CalculateCursorVerticalLayerOffset();
    context.createWallPlacement = [this](const BuildingGridCoord& gridCoord, int yawQuarterTurns)
    {
        return CreateWallPlacementAtGrid(gridCoord, yawQuarterTurns);
    };
    context.isPlacementAllowed = [this](const BuildingPiecePlacement& candidate)
    {
        return IsWallPlacementAllowed(candidate);
    };

    BuildingPlacementResolver resolver;
    return resolver.TryCreateAttachedWallPlacement(context, placement);
}

bool GameScene::TryCreateAttachedFloorPlacement(BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return false;
    }

    BuildingPlacementResolverContext context;
    context.buildingManager = &m_buildingManager;
    context.playerPosition = m_playerObject->GetTransform().GetPosition();
    context.playerForward = CalculatePlayerFacingForward();
    context.cameraForward = CalculateCameraForward();
    // 照準は肩越しオフセットを除いたカメラ位置から(画面中央=クロスヘアを通す)。
    context.aimOrigin = m_tpsCamera ? m_tpsCamera->GetAimOrigin() : CameraManager::GetActiveCameraPosition();
    context.aimDirection = CalculateCursorAimDirection();
    context.gridSize = std::max(1.0f, m_buildGridSpacing);
    context.buildMaxDistance = m_buildMaxDistance;
    context.cursorVerticalLayerOffset = CalculateCursorVerticalLayerOffset();
    context.createFloorOrStairsPlacement = [this](BuildingType type, const BuildingGridCoord& gridCoord, int yawQuarterTurns)
    {
        return CreateFloorOrStairsPlacementAtGrid(type, gridCoord, yawQuarterTurns);
    };
    context.isPlacementAllowed = [this](const BuildingPiecePlacement& candidate)
    {
        return IsWallPlacementAllowed(candidate);
    };

    BuildingPlacementResolver resolver;
    return resolver.TryCreateAttachedFloorPlacement(context, placement);
}

BuildingPiecePlacement GameScene::CreateWallPlacementAtGrid(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    BuildingPiecePlacement placement;
    placement.type = BuildingType::Wall;
    placement.size = m_wallSize;
    placement.gridSize = m_buildGridSpacing;
    placement.wallThickness = m_wallThickness;
    placement.gridCoord = gridCoord;
    placement.yawQuarterTurns = (yawQuarterTurns % 4 + 4) % 4;
    placement.position = GridCoordToWallWorldPosition(placement.gridCoord, placement.yawQuarterTurns);
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableWall);
    placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainWall);
    return placement;
}

BuildingPiecePlacement GameScene::CreateFloorOrStairsPlacementAtGrid(BuildingType type, const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const float thickness = (type == BuildingType::Stairs) ? m_stairsThickness : m_floorThickness;

    BuildingPiecePlacement placement;
    placement.type = type;
    placement.gridCoord = gridCoord;
    placement.gridSize = gridSize;
    placement.size = Vector3(gridSize, thickness, gridSize);
    placement.wallThickness = thickness;
    placement.yawQuarterTurns = (yawQuarterTurns % 4 + 4) % 4;
    placement.isEditable = (m_buildPieceMode == BuildPieceMode::EditableFloor);
    placement.isFixedGeometry = (m_buildPieceMode == BuildPieceMode::PlainFloor || m_buildPieceMode == BuildPieceMode::PlainStairs);

    const float worldX = (static_cast<float>(gridCoord.x) + 0.5f) * gridSize;
    const float worldZ = (static_cast<float>(gridCoord.z) + 0.5f) * gridSize;
    if (type == BuildingType::Stairs) {
        placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * gridSize + gridSize * 0.5f, worldZ);
    }
    else {
        placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * gridSize - thickness * 0.5f, worldZ);
    }

    return placement;
}

bool GameScene::IsPlacementInPlayerForwardBuildArea(const BuildingPiecePlacement& placement) const
{
    if (m_isCreateStageMode) {
        return true;
    }

    if (!m_playerObject) {
        return false;
    }

    const float gridSize = std::max(1.0f, placement.gridSize);
    const Vector3 forward = CalculatePlayerFacingForward();
    const Vector3 right = RightFromForward(forward);

    Vector3 toPlacement = placement.position - m_playerObject->GetTransform().GetPosition();
    toPlacement.y = 0.0f;
    if (toPlacement.LengthSquared() <= 0.000001f) {
        return true;
    }

    const float forwardDistance = toPlacement.Dot(forward);
    if (forwardDistance < -gridSize * kPlacementRearRejectGridScale) {
        return false;
    }

    const float lateralDistance = std::abs(toPlacement.Dot(right));
    if (lateralDistance > gridSize * kPlacementWideSideGridScale
        && forwardDistance < gridSize * kPlacementWideSideForwardGridScale) {
        return false;
    }

    return true;
}

Vector3 GameScene::CalculateCameraForward() const
{
    Vector3 forward = CameraManager::GetActiveCameraLookat() - CameraManager::GetActiveCameraPosition();
    forward.y = 0.0f;

    if (forward.LengthSquared() <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 1.0f);
    }

    forward.Normalize();
    return forward;
}

Vector3 GameScene::CalculatePlayerFacingForward() const
{
    if (!m_playerObject) {
        return CalculateCameraForward();
    }

    const float yaw = m_playerObject->GetTransform().GetRotation().y - PI;
    Vector3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
    if (forward.LengthSquared() <= 0.000001f) {
        return CalculateCameraForward();
    }

    forward.Normalize();
    return forward;
}

// -----------------------------
//  画面中央カーソル(=カメラの向き)を、ピッチ込みの3Dベクトルで返す。
//  水平方向だけのCalculateCameraForward()と違い、見上げ/見下ろしの度合いを
//  含んだまま返す(縦グリッド層の候補を選ぶために使う)。
// -----------------------------
Vector3 GameScene::CalculateCursorAimDirection() const
{
    Vector3 direction = CameraManager::GetActiveCameraLookat() - CameraManager::GetActiveCameraPosition();
    if (direction.LengthSquared() <= 0.000001f) {
        return Vector3(0.0f, 0.0f, 1.0f);
    }

    direction.Normalize();
    return direction;
}

// -----------------------------
//  カーソルの縦方向の傾きから、狙っているグリッド層のオフセットを求める。
//  水平に近い間はPlayerが今いる層(オフセット0)のままにし、しきい値を超えて
//  見上げた場合だけ1段上(頭上の床/壁)を建築候補にする
//  (動画の「カーソルを上へ向けると頭上の床候補に切り替わる」挙動に対応)。
//  TPSCameraのPitch可動域(約-8.6度〜+65.9度)は見下ろしがほぼ効かないため、
//  見下ろし側のオフセットは扱わない。
// -----------------------------
int GameScene::CalculateCursorVerticalLayerOffset() const
{
    constexpr float kUpwardThresholdDegrees = 30.0f;

    const Vector3 aimDirection = CalculateCursorAimDirection();
    const float pitchDegrees = RadiansToDegrees(std::asin(std::clamp(aimDirection.y, -1.0f, 1.0f)));

    return (pitchDegrees > kUpwardThresholdDegrees) ? 1 : 0;
}

// -----------------------------
//  現在選択中の建築ピースを、カーソルが指す配置候補へ今すぐ置いた場合に
//  成功するかを返す(カーソルUIの色に使う。Build ModeのON/OFFに関わらず、
//  常に最終的な建築可能判定を評価する)。
// -----------------------------
bool GameScene::IsCurrentCursorPlacementValid() const
{
    if (m_gameState != GameState::Playing || m_isWallEditMode) {
        return false;
    }

    BuildingPiecePlacement placement;
    return TryCreatePreviewPlacement(placement) && IsWallPlacementAllowed(placement);
}

// -----------------------------
//  水平方向を4方向の壁向きへ丸める。
// -----------------------------
int GameScene::CalculateYawQuarterTurnsFromForward(const Vector3& forward) const
{
    const float yaw = std::atan2(forward.x, forward.z);
    const int quarterTurns = static_cast<int>(std::round(yaw / (PI * 0.5f)));
    return (quarterTurns % 4 + 4) % 4;
}

// -----------------------------
//  現在のプレビュー位置へ壁を配置する。
// -----------------------------
bool GameScene::TryPlacePreviewWall()
{
    if (!m_isBuildingMode || m_isWallEditMode) {
        return false;
    }

    m_wallYawQuarterTurns = CalculateYawQuarterTurnsFromForward(CalculateCameraForward());
    m_wallPreviewHasTarget = TryCreatePreviewPlacement(m_wallPreviewPlacement);
    m_isWallPreviewPlaceable = m_wallPreviewHasTarget && IsWallPlacementAllowed(m_wallPreviewPlacement);
    if (!m_isWallPreviewPlaceable) {
        RefreshWallPreview();
        return false;
    }

    GameObject* wallObject = CreateGameObject(m_buildingManager.CreateObjectName(m_wallPreviewPlacement.type));
    if (!wallObject) {
        return false;
    }

    auto* wallComponent = wallObject->AddComponent<BuildingPieceComponent>();
    if (!wallComponent) {
        wallObject->Destroy();
        return false;
    }

    Color pieceColor = kWallPlacedColor;
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableFloor:
        pieceColor = kFloorPlacedColor;
        break;
    case BuildPieceMode::PlainWall:
        pieceColor = kPlainWallColor;
        break;
    case BuildPieceMode::PlainFloor:
        pieceColor = kPlainFloorColor;
        break;
    case BuildPieceMode::PlainStairs:
        pieceColor = kPlainStairsColor;
        break;
    case BuildPieceMode::EditableWall:
    default:
        pieceColor = kWallPlacedColor;
        break;
    }

    wallComponent->SetPreview(false);
    wallComponent->SetPlacement(m_wallPreviewPlacement);
    wallComponent->ResetWallCells();
    wallComponent->ResetFloorCells();
    wallComponent->SetColor(pieceColor);
    // 通常プレイで Player が置いたピースは、Plain Floor/Stairs(isEditable=false)も
    // 建築素材のテクスチャにする。CreateStage Mode で置く分はステージ素材のまま。
    wallComponent->SetMaterialKind(m_isCreateStageMode
        ? BuildingMaterialKind::Stage
        : BuildingMaterialKind::Build);

    m_wallPreviewPlacement.wallCells = wallComponent->GetWallCells();
    m_wallPreviewPlacement.floorCells = wallComponent->GetFloorCells();
    m_buildingManager.RegisterPlacedPiece(wallObject, wallComponent, m_wallPreviewPlacement);
    // CreateStage Mode で置いた分はステージのピースとして扱う(やり直しで消さない・保存する)。
    wallComponent->SetPlayerPlaced(!m_isCreateStageMode);
    m_playerPlacedHistory.push_back({ wallComponent, m_wallPreviewPlacement.type, m_wallPreviewPlacement.gridCoord });

    // 建築バー: この種類を1度でも置いたら、そのスロットを明るく出す。
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
        m_hasPlacedBuildPiece[0] = true;
        break;
    case BuildPieceMode::EditableFloor:
        m_hasPlacedBuildPiece[1] = true;
        break;
    case BuildPieceMode::PlainStairs:
        m_hasPlacedBuildPiece[2] = true;
        break;
    default:
        break;
    }

    RefreshWallPreview();
    SoundManager::PlaySE(SeId::Build);
    return true;
}

// -----------------------------
//  配置済みの最後の壁を削除する。
// -----------------------------
bool GameScene::DeleteLastWall()
{
    // 「ひとつ戻す」はプレイヤーが自分で置いたピースだけを新しい順に消す。
    // 全体の記録の末尾を消すと、置いた物を戻し切った後にステージのピース
    // (最後に生成されるゾーンDの編集壁など)まで消えてしまうため、置いた履歴から戻す。
    while (!m_playerPlacedHistory.empty()) {
        const PlayerPlacedPiece last = m_playerPlacedHistory.back();
        m_playerPlacedHistory.pop_back();

        // 破壊キー・崩壊・やり直し等で既に無くなったピースは飛ばす。
        bool alive = false;
        for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
            if (record.component == last.component && record.gameObject && !record.gameObject->IsDestroyRequested()
                && record.placement.type == last.type
                && record.placement.gridCoord.x == last.gridCoord.x
                && record.placement.gridCoord.y == last.gridCoord.y
                && record.placement.gridCoord.z == last.gridCoord.z) {
                alive = true;
                break;
            }
        }
        if (!alive) {
            continue;
        }

        if (m_isWallEditMode && m_editTargetWallComponent == last.component) {
            CancelWallEdit();
        }
        m_buildingManager.RemovePiece(last.component);
        // 消したピースに支えられていた建築は、従来どおりまとめて崩壊させる。
        m_buildingManager.CollapseUnsupportedPieces();
        RefreshWallPreview();
        return true;
    }
    return false;
}

// -----------------------------
//  CキーとCreateStageウィンドウのチェックボックスから共通で呼ぶ、
//  ステージ作成モードの切り替え処理。
// -----------------------------
void GameScene::SetCreateStageMode(bool enable)
{
    m_isCreateStageMode = enable;
    m_isBuildingMode = enable;

    if (enable) {
        // 通常のBuild ModeとCreateStage Modeを同時に有効化しない。
        if (m_isWallEditMode) {
            CancelWallEdit();
        }
        m_buildPieceMode = BuildPieceMode::PlainWall;
    }
    else {
        // CreateStage Modeで選択していたPiece種別(Floor/Stairs等)が
        // 通常のBuild Modeへそのまま漏れないようにリセットする。
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }

    RefreshWallPreview();
}

// -----------------------------
//  Bキー・「Build Mode (B)」チェックボックスなど、通常Build Modeへの遷移操作から
//  共通で呼ぶ。CreateStage Mode中だった場合のみ抜けて、選択中のPiece種別
//  (Floor/Stairs等)が通常Build Modeへ漏れないようEditableWallへ戻す。
// -----------------------------
void GameScene::ResetToEditableWallIfLeavingCreateStageMode()
{
    if (m_isCreateStageMode) {
        m_isCreateStageMode = false;
        m_buildPieceMode = BuildPieceMode::EditableWall;
    }
}

// -----------------------------
//  CreateStage Mode中の1/2/3キー、およびCreateStageウィンドウのボタンから
//  共通で呼ぶ、指定した種類のPlainピースをその場へ即座に配置する処理。
// -----------------------------
bool GameScene::QuickPlaceStagePiece(BuildPieceMode mode)
{
    if (!m_isCreateStageMode) {
        return false;
    }

    m_buildPieceMode = mode;
    RefreshWallPreview();
    return TryPlacePreviewWall();
}

// -----------------------------
//  壁配置がゲーム用ルールを満たしているか確認する。
// -----------------------------
bool GameScene::IsWallPlacementAllowed(const BuildingPiecePlacement& placement) const
{
    if (!m_playerObject) {
        return false;
    }

    // 安い距離判定を先に行う(下の個数上限・スロット重複・根本判定はどれも全ピースを走査する)。
    Vector3 distance = placement.position - m_playerObject->GetTransform().GetPosition();
    distance.y = 0.0f;
    if (distance.LengthSquared() > m_buildMaxDistance * m_buildMaxDistance) {
        return false;
    }

    if (!placement.isFixedGeometry && m_buildingManager.GetPlayerPlacedCount() >= kMaxWallCount) {
        return false;
    }

    if (!IsPlacementInPlayerForwardBuildArea(placement)) {
        return false;
    }

    if (!m_buildingManager.CanPlace(placement)) {
        return false;
    }

    // 迫る壁の板と重なる位置・建築禁止の範囲には置けない(ステージ作成モードは対象外)。
    if (!m_isCreateStageMode && IsPlacementBlockedByStageObjects(placement)) {
        return false;
    }

    // 根本(Root/Support)判定: 空中への単独建築を禁止する。Create Stage Mode中
    // (レベルデザイン用にステージ固定ジオメトリを手動配置している間)だけこの
    // 判定を免除する。Plain Wall/Floor/Stairs(isFixedGeometry)であっても、
    // 通常プレイ中に置く場合は他のピースと同様に根本判定の対象にする
    // (isFixedGeometryだけで免除すると、通常プレイ中でもStairs/Floorが
    // 常に空中配置できてしまっていたため)。
    if (!m_isCreateStageMode && !m_buildingManager.IsGroundOrSupportReachable(placement)) {
        return false;
    }

    return true;
}

BuildingGridCoord GameScene::WorldPositionToGridCoord(const Vector3& worldPosition, int gridY, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    BuildingGridCoord coord;
    coord.y = gridY;

    const bool wallRunsAlongZ = (std::abs(yawQuarterTurns) % 2) != 0;
    if (wallRunsAlongZ) {
        coord.x = static_cast<int>(std::round(worldPosition.x / gridSize));
        coord.z = static_cast<int>(std::floor(worldPosition.z / gridSize));
    }
    else {
        coord.x = static_cast<int>(std::floor(worldPosition.x / gridSize));
        coord.z = static_cast<int>(std::round(worldPosition.z / gridSize));
    }

    return coord;
}

Vector3 GameScene::GridCoordToWallWorldPosition(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const
{
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    const bool wallRunsAlongZ = (std::abs(yawQuarterTurns) % 2) != 0;
    const float worldX = wallRunsAlongZ
        ? static_cast<float>(gridCoord.x) * gridSize
        : (static_cast<float>(gridCoord.x) + 0.5f) * gridSize;
    const float worldZ = wallRunsAlongZ
        ? (static_cast<float>(gridCoord.z) + 0.5f) * gridSize
        : static_cast<float>(gridCoord.z) * gridSize;

    return Vector3(
        worldX,
        kBuildingGroundY + (static_cast<float>(gridCoord.y) + 0.5f) * gridSize,
        worldZ);
}

void GameScene::NormalizeBuildingGridSettings()
{
    m_buildGridSpacing = SnapGridSizeToMultipleOfThree(m_buildGridSpacing);
    m_wallThickness = std::clamp(m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    m_floorThickness = std::clamp(m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    m_stairsThickness = std::clamp(m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    m_wallSize = Vector3(m_buildGridSpacing, m_buildGridSpacing, m_wallThickness);
    m_buildDistance = std::clamp(m_buildDistance, 1.0f, 900.0f);
    m_buildMaxDistance = std::clamp(std::max(m_buildMaxDistance, m_buildDistance), 1.0f, 1200.0f);
    m_editDistance = std::clamp(m_editDistance, 1.0f, 900.0f);
}

void GameScene::RefreshPlacedWallsForGridSettings()
{
    for (BuildingPieceRecord& record : m_buildingManager.GetMutablePieces()) {
        if (record.placement.type != BuildingType::Wall || !record.component) {
            continue;
        }

        if (record.placement.isFixedGeometry) {
            // ステージ側で固定配置した障害物は、建築ツールのライブ設定変更で
            // サイズや位置がズレないようにここで除外する。
            continue;
        }

        // この関数は ApplyDebugSettings 経由で毎フレーム呼ばれる。値が変わっていない時まで
        // 根元判定のキャッシュを捨てると、全ピース総当たりの作り直しが毎フレーム走り、
        // ピース数が多いステージで大きく重くなる(9/18 新チュートリアルで 1 フレーム 250ms)。
        const Vector3 newPosition = GridCoordToWallWorldPosition(record.placement.gridCoord, record.placement.yawQuarterTurns);
        if (record.placement.size == m_wallSize
            && record.placement.gridSize == m_buildGridSpacing
            && record.placement.wallThickness == m_wallThickness
            && record.placement.position == newPosition) {
            continue;
        }
        record.placement.size = m_wallSize;
        record.placement.gridSize = m_buildGridSpacing;
        record.placement.wallThickness = m_wallThickness;
        record.placement.position = newPosition;
        record.component->SetPlacement(record.placement);
        m_buildingManager.InvalidateRootCache();
    }
}

void GameScene::ApplyPlayerDebugParameters()
{
    m_playerMoveSpeed = std::clamp(m_playerMoveSpeed, 1.0f, 600.0f);
    m_playerSprintSpeed = std::clamp(std::max(m_playerSprintSpeed, m_playerMoveSpeed), 1.0f, 900.0f);
    m_playerJumpPower = std::clamp(m_playerJumpPower, 0.0f, 1200.0f);
    m_playerGravity = std::clamp(m_playerGravity, 0.0f, 2400.0f);
    m_playerCollisionRadius = std::clamp(m_playerCollisionRadius, 1.0f, 120.0f);
    m_playerCollisionHeight = std::clamp(m_playerCollisionHeight, 1.0f, 300.0f);
    m_playerFootSupportMargin = std::clamp(m_playerFootSupportMargin, 0.0f, 120.0f);
    m_playerStairsStepUpHeight = std::clamp(m_playerStairsStepUpHeight, 0.0f, 90.0f);
    m_tpsMouseSensitivity = std::clamp(m_tpsMouseSensitivity, 0.0001f, 0.02f);

    m_buildingManager.SetStairsStepUpHeight(m_playerStairsStepUpHeight);

    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetMoveSpeed(m_playerMoveSpeed);
        m_playerControllerComponent->SetDashSpeedMultiplier(m_playerSprintSpeed / std::max(1.0f, m_playerMoveSpeed));
        m_playerControllerComponent->SetJumpVelocity(m_playerJumpPower);
        m_playerControllerComponent->SetYawFollowDeadzoneDegrees(m_playerYawFollowDeadzoneDegrees);
        m_playerControllerComponent->SetYawFollowTurnSpeedDegrees(m_playerYawFollowTurnSpeedDegrees);
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->SetGravity(m_playerGravity);
        m_playerGroundCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
        m_playerGroundCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
        m_playerGroundCollisionComponent->SetFootSupportMargin(m_playerFootSupportMargin);
    }
    if (m_playerBuildingCollisionComponent) {
        m_playerBuildingCollisionComponent->SetPlayerRadius(m_playerCollisionRadius);
        m_playerBuildingCollisionComponent->SetPlayerHeight(m_playerCollisionHeight);
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetTargetOffset(Vector3(0.0f, m_tpsCameraTargetHeight, 0.0f));
        m_tpsCamera->SetMouseSensitivity(m_tpsMouseSensitivity);
    }

    UpdateCameraDistanceAndCollision();
}

// -----------------------------
//  建築物を貫通させないためのCamera Collisionと、Groundに潜り込ませないための
//  制限を計算し、TPSCameraへ反映する。Build/ステージ作成モード中の距離
//  ズームアウトは不要のため廃止し、Camera距離は常にm_tpsCameraDistanceを使う。
// -----------------------------
void GameScene::UpdateCameraDistanceAndCollision()
{
    if (!m_tpsCamera || !m_playerObject) {
        return;
    }

    m_tpsCamera->SetDistance(m_tpsCameraDistance);
    // 肩越しの横オフセット L = 最大距離 × 0.157(docs/カメラ_仕様書.md §2.1)。
    // 距離を変えても画面上の寄り具合が変わらないよう、距離に比例させる。
    m_tpsCamera->SetLateralOffset(m_tpsCameraDistance * kCameraLateralOffsetRatio);

    Vector3 targetOffset(0.0f, m_tpsCameraTargetHeight, 0.0f);
    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    float ceilingBottomY = 0.0f;
    if (m_buildingManager.TryGetNearestCeilingBottomY(playerPosition, m_playerCollisionRadius, playerPosition.y, ceilingBottomY)) {
        constexpr float kPivotCeilingClearance = 40.0f;
        constexpr float kMinimumTargetHeight = 6.0f;
        const float maxTargetHeightUnderCeiling = ceilingBottomY - playerPosition.y - kPivotCeilingClearance;
        targetOffset.y = std::clamp(maxTargetHeightUnderCeiling, kMinimumTargetHeight, m_tpsCameraTargetHeight);
    }
    m_tpsCamera->SetTargetOffset(targetOffset);

    // --- 遮蔽プローブはこの1本だけ(docs/カメラ_仕様書.md §3) ---
    //  pivot(Player 真上) から「遮蔽が無い時にカメラが座る点」へ球スイープする。
    //  現在のカメラ位置も現在のアーム長も入力に使わないため、出力が入力へ戻る
    //  フィードバック経路が存在しない = 距離の往復(グワングワン)が構造的に起きない。
    //  縮む側を即時・伸びる側だけ補間する非対称処理は TPSCamera 側が持つ。
    const Vector3 pivot = m_tpsCamera->GetPivotPosition();
    const Vector3 desiredCameraPos = m_tpsCamera->GetDesiredCameraPosition();
    const Vector3 toDesired = desiredCameraPos - pivot;
    const float segmentLength =
        std::sqrt(toDesired.x * toDesired.x + toDesired.y * toDesired.y + toDesired.z * toDesired.z);
    if (segmentLength < 1.0f) {
        m_tpsCamera->SetArmClearFraction(1.0f);
        return;
    }
    const Vector3 direction = toDesired * (1.0f / segmentLength);

    // [修正4] 球スイープ半径。半径 r で掃査するとカメラ中心は必ず全ての面から
    //  r 以上離れることが幾何的に保証されるため、「面に触れる前に先回りして避ける」が
    //  制御を増やさずに手に入る(依頼者提案の狙いを1本のプローブで実現)。
    //  ニアクリップ面(1.0)の対角半径は約 1.5 なので、貫通防止にはこれで十分。
    //  ※ 一度 12 を試したが、Player 身長 40 に対して大きすぎて階段の帯が実質 28 厚に
    //     なり、開けた場所でも不要に寄ってしまった。参考実装(UE)も身長比 6% 程度。
    constexpr float kCameraProbeRadius = 6.0f;
    constexpr float kCollisionMargin = 2.0f;     // 面からさらに離す余裕

    // 最小アーム(下限クランプ)は設けない。カメラは掃査の当たり位置より奥へは絶対に置かない。
    //  一度「最小 0.55」を入れたが、背後のせり上がる斜面に 0.2 で当たっているのに 0.55 まで
    //  押し出し、斜面を突き抜けて階段の裏側にカメラを置いていた(依頼者ログ: 217 フレーム中
    //  216 がこの下限で押し出し)。下限を入れた目的(注視点が足元へ沈んで貼り付く)は
    //  TPSCamera::UpdatePivotFollow の下側クランプで解決済み。仕様書 §2 のとおり下限なし。

    float clearFraction = 1.0f;
    float hitDistance = segmentLength;
    // [一時診断] 掃査の内訳を毎フレーム記録する(原因確定後に撤去)。
    BuildingManager::CameraProbeDebugInfo probeDebug;
    const bool hit = m_buildingManager.FindNearestPieceHitDistance(
        pivot, direction, segmentLength, hitDistance,
        kCameraProbeRadius, /*forCamera=*/true, &probeDebug);
    if (hit) {
        clearFraction = std::clamp((hitDistance - kCollisionMargin) / segmentLength, 0.0f, 1.0f);
    }
    m_tpsCamera->SetArmClearFraction(clearFraction);

    // [一時診断] 直近フレームのカメラ掃査状態。StageEditorController が標本化する。
    m_cameraProbeDebug = probeDebug;
    m_cameraProbeDebugHit = hit;
    m_cameraProbeDebugClearFraction = clearFraction;
    m_cameraProbeDebugPivot = pivot;
    m_cameraProbeDebugSegmentLength = segmentLength;
    m_cameraProbeDebugPlayerY = playerPosition.y;
}

void GameScene::ResetPlayerPosition()
{
    if (!m_playerObject) {
        return;
    }

    // StageEditer の Play では、エディタで置いた PlayerSpawn マーカー位置へ出す。
    // マーカーが無ければ従来のハードコード値へフォールバックする。
    const Vector3 spawnPosition =
        m_hasEditorSpawnOverride ? m_editorSpawnOverride : m_stageSpawnPosition;
    m_playerObject->GetTransform().SetPosition(spawnPosition);
    // 位置だけでなく向きも初期化する。Stop / Clear・GameOver リトライで、
    // プレイ終了時のプレイヤー / カメラの向きが残らないようにする。
    m_playerObject->GetTransform().SetRotation(Vector3(
        DegreesToRadians(kPlayerInitialRotationDegrees.x),
        DegreesToRadians(kPlayerInitialRotationDegrees.y),
        DegreesToRadians(kPlayerInitialRotationDegrees.z)));
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(spawnPosition.y);
    }
    if (m_tpsCamera) {
        m_tpsCamera->SetYaw(m_initialTpsCameraYaw);
        m_tpsCamera->SetPitch(m_initialTpsCameraPitch);
        m_tpsCamera->SnapToTarget();   // スポーン位置へ即座に合わせる(縦追従の残差を消す)
    }
}

void GameScene::TeleportPlayerToDebugPosition()
{
    if (!m_playerObject) {
        return;
    }

    m_playerObject->GetTransform().SetPosition(m_playerTeleportPosition);
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(m_playerTeleportPosition.y);
    }
}

// -----------------------------
//  Clear/GameOverの入力待ちと、ゴール到達/落下判定を行う。
// -----------------------------
void GameScene::UpdateGameStateSystem(uint64_t deltatime)
{
    auto& input = CDirectInput::GetInstance();
    const bool confirmPressed = input.CheckKeyBufferTrigger(DIK_RETURN) || input.CheckKeyBufferTrigger(DIK_SPACE);

    switch (m_gameState) {
    case GameState::Playing: {
        // やられた後の待ち時間中は、ゴール・落下・タイマーを止める(待ち時間の後に復活かゲームオーバー)。
        const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
        // 迫る壁はやられて復活を待つ間も動かし続ける。テキストUIも同じ。
        UpdateCrushers(deltaSeconds);
        UpdateTextUi(deltaSeconds);
        if (UpdateDeathSequence(deltaSeconds)) {
            break;
        }
        m_respawnInvincibleRemaining = std::max(0.0f, m_respawnInvincibleRemaining - deltaSeconds);
        UpdateTutorialGuide();
        UpdateStageGuide();
        if (!m_isDying) {
            UpdateRespawnZones();
        }
        ResolvePlayerVsCrushers();
        UpdateSpikeFields();
        if (m_isDying) {
            break;   // 溝のとげにやられた
        }
        if (IsPlayerNearGoal()) {
            // Goalとタイマーの競合防止: Goal到達を落下判定・タイマー更新より先に
            // 判定し、必ず先にタイマーを止めてからClearへ入る。これにより、
            // 同じフレームでタイマーが0になっていてもGameOverへは飛ばない。
            m_isStageTimerRunning = false;
            EnterGameState(GameState::Clear);
        }
        else if (HasPlayerFallen()) {
            // 落下もライフを1つ失ってスタート位置からやり直す(ライフが尽きたらゲームオーバー)。
            KillPlayer(DeathCause::Fall, GetStageSpawnPosition());
        }
        else {
            UpdateStageTimer(deltatime);
        }
        break;
    }
    case GameState::Clear:
    case GameState::GameOver:
        if (confirmPressed) {
            SoundManager::PlaySE(SeId::UiSelect);
            RestartFromResultScreen();
        }
        break;
    }
}

// -----------------------------
//  Clear/GameOver 画面から Enter/Space でやり直す。
// -----------------------------
void GameScene::RestartFromResultScreen()
{
    // プレイヤーが建てたピース(階段・床など編集できない種類も含む)を消してから始める。
    RemovePlayerPlacedPieces();
    // StageEditer の Play テスト中は、Play 中に開けた壁の穴・建てた壁を
    // Play 開始時点へ戻してから再スタートする(authored 形状ピースは触らない)。
    if (m_isStageEditorEditor && m_editor) {
        m_editor->RestartEditableToPlayStart();
    }
    RestartStage();
}

// -----------------------------
//  プレイヤーが置いたピースを全部消す(CreateStage Mode で置いたステージのピースは残す)。
// -----------------------------
void GameScene::RemovePlayerPlacedPieces()
{
    std::vector<BuildingPieceComponent*> toRemove;
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (record.component && record.component->IsPlayerPlaced()
            && record.gameObject && !record.gameObject->IsDestroyRequested()) {
            toRemove.push_back(record.component);
        }
    }
    for (BuildingPieceComponent* component : toRemove) {
        if (m_editTargetWallComponent == component) {
            CancelWallEdit();
        }
        m_buildingManager.RemovePiece(component);
    }
    m_playerPlacedHistory.clear();
}

// -----------------------------
//  制限時間タイマーを更新する。0秒に達したら1回だけGameOverScene遷移を発行する。
// -----------------------------
void GameScene::UpdateStageTimer(uint64_t deltatime)
{
    if (!m_isStageTimerRunning) {
        return;
    }

    // Loading完了直後は、Playerが実際にWASDで動き出すまでタイマーを15.0のまま
    // 止めておく(ロード時間の揺れや、操作に慣れる間の待ち時間が制限時間を
    // 圧迫しないようにするため)。一度動き出したら、以降はGoal/GameOverまで
    // ずっと減少を続ける(立ち止まっても時間を止め直したりはしない)。
    if (!m_hasPlayerStartedMoving) {
        if (!IsPlayerProvidingMovementInput()) {
            return;
        }
        m_hasPlayerStartedMoving = true;
    }

    const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
    // クリアタイムはタイマーの ON/OFF に関わらず数える。OFF の時は残り時間を減らさない(ライフ制のみ)。
    m_stageElapsedSeconds += deltaSeconds;
    if (!DoesCurrentStageUseTimeLimit()) {
        return;
    }
    m_stageTimeRemaining -= deltaSeconds;

    if (m_stageTimeRemaining <= 0.0f) {
        m_stageTimeRemaining = 0.0f;
        m_isStageTimerRunning = false;
        EnterGameState(GameState::GameOver);
    }
}

// -----------------------------
//  WASDのいずれかが押されているか(タイマー開始トリガー用)。
// -----------------------------
bool GameScene::IsPlayerProvidingMovementInput() const
{
    auto& settings = GameSettings::GetInstance();
    return settings.IsActionPressed(InputAction::MoveForward)
        || settings.IsActionPressed(InputAction::MoveBackward)
        || settings.IsActionPressed(InputAction::MoveLeft)
        || settings.IsActionPressed(InputAction::MoveRight);
}

void GameScene::UpdatePauseUiInput()
{
    auto& input = CDirectInput::GetInstance();
    auto& settings = GameSettings::GetInstance();

    if (m_waitingForInputAction != InputAction::Count) {
        if (input.CheckKeyBufferTrigger(DIK_ESCAPE)) {
            m_waitingForInputAction = InputAction::Count;
            m_waitingForBindingMouseRelease = false;
            m_ignoreNextMouseLeftBinding = false;
            m_keyConfigMessage = kUiKeyChangeCanceled;
            return;
        }

        if (m_waitingForBindingMouseRelease) {
            bool anyMouseButtonPressed = false;
            for (int button = 0; button < 8; ++button) {
                anyMouseButtonPressed = anyMouseButtonPressed || input.GetMouseButtonCheck(button);
            }
            if (anyMouseButtonPressed) {
                return;
            }

            m_waitingForBindingMouseRelease = false;
            return;
        }

        const auto binding = settings.PollTriggeredBinding(false);
        if (!binding) {
            return;
        }

        if (m_ignoreNextMouseLeftBinding
            && binding->device == InputBindingDevice::MouseButton
            && binding->code == 0) {
            m_ignoreNextMouseLeftBinding = false;
            return;
        }
        m_ignoreNextMouseLeftBinding = false;

        m_pendingBindingAction = m_waitingForInputAction;
        m_pendingBinding = *binding;
        m_waitingForInputAction = InputAction::Count;

        for (std::size_t i = 0; i < m_editingSettings.bindings.size(); ++i) {
            const auto action = static_cast<InputAction>(i);
            if (action == m_pendingBindingAction) {
                continue;
            }
            if (m_editingSettings.bindings[i] == *binding) {
                m_conflictingBindingAction = action;
                m_confirmDialog = PauseConfirmDialog::ReplaceBinding;
                return;
            }
        }

        CommitPendingBinding(false);
        return;
    }

    if (m_confirmDialog != PauseConfirmDialog::None) {
        return;
    }

    if (m_pauseUiState == PauseUiState::Gameplay) {
        if (m_gameState == GameState::Playing && settings.IsActionTriggered(InputAction::Pause)) {
            OpenPauseMenu();
        }
        return;
    }

    if (input.CheckKeyBufferTrigger(DIK_ESCAPE) || settings.IsActionTriggered(InputAction::Pause)) {
        StepBackPauseUi();
    }
}

void GameScene::OpenPauseMenu()
{
    m_pauseUiState = PauseUiState::PauseMenu;
    m_confirmDialog = PauseConfirmDialog::None;
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    if (m_isWallEditMode) {
        CancelWallEdit();
    }
}

void GameScene::ResumeGameplay()
{
    m_pauseUiState = PauseUiState::Gameplay;
    m_confirmDialog = PauseConfirmDialog::None;
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    m_hasEditingSettings = false;
}

void GameScene::OpenSettings()
{
    m_editingSettings = GameSettings::GetInstance().CreateSnapshot();
    m_hasEditingSettings = true;
    m_settingsTab = SettingsTab::Mouse;
    m_pauseUiState = PauseUiState::Settings;
    m_keyConfigMessage.clear();
}

void GameScene::StepBackPauseUi()
{
    if (m_pauseUiState == PauseUiState::Settings) {
        CancelEditedSettings();
        m_pauseUiState = PauseUiState::PauseMenu;
        return;
    }

    if (m_pauseUiState == PauseUiState::PauseMenu) {
        ResumeGameplay();
    }
}

void GameScene::ApplyEditedSettings()
{
    if (!m_hasEditingSettings) {
        return;
    }
    GameSettings::GetInstance().ApplySnapshot(m_editingSettings);
    GameSettings::GetInstance().Save();
    ApplyDebugSettings();
    m_keyConfigMessage = kUiSettingsApplied;
}

void GameScene::CancelEditedSettings()
{
    m_waitingForInputAction = InputAction::Count;
    m_waitingForBindingMouseRelease = false;
    m_ignoreNextMouseLeftBinding = false;
    m_confirmDialog = PauseConfirmDialog::None;
    m_pendingBindingAction = InputAction::Count;
    m_conflictingBindingAction = InputAction::Count;
    m_keyConfigMessage.clear();
}

void GameScene::BeginBindingWait(InputAction action)
{
    m_waitingForInputAction = action;
    m_waitingForBindingMouseRelease = true;
    m_ignoreNextMouseLeftBinding = true;
    m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(action)) + kUiPressKeyForBinding;
}

void GameScene::CommitPendingBinding(bool replaceExisting)
{
    if (m_pendingBindingAction == InputAction::Count) {
        return;
    }

    const std::size_t targetIndex = static_cast<std::size_t>(m_pendingBindingAction);
    if (targetIndex >= m_editingSettings.bindings.size()) {
        return;
    }

    bool hasConflict = false;
    for (std::size_t i = 0; i < m_editingSettings.bindings.size(); ++i) {
        const auto action = static_cast<InputAction>(i);
        if (action == m_pendingBindingAction) {
            continue;
        }
        if (m_editingSettings.bindings[i] == m_pendingBinding) {
            hasConflict = true;
            if (replaceExisting) {
                m_editingSettings.bindings[i] = InputBinding{};
            }
        }
    }

    if (!hasConflict || replaceExisting) {
        m_editingSettings.bindings[targetIndex] = m_pendingBinding;
        m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(m_pendingBindingAction))
            + " = " + GameSettings::GetBindingDisplayName(m_pendingBinding);
    }
    else {
        m_keyConfigMessage = kUiKeyAlreadyAssigned;
    }

    m_pendingBindingAction = InputAction::Count;
    m_conflictingBindingAction = InputAction::Count;
    m_confirmDialog = PauseConfirmDialog::None;
}

void GameScene::ActivateBuildPieceMode(BuildPieceMode mode)
{
    if (m_isWallEditMode) {
        CancelWallEdit();
    }

    m_isCreateStageMode = false;
    m_isBuildingMode = true;
    m_buildPieceMode = mode;
    RefreshWallPreview();
}

// -----------------------------
//  ゲーム進行状態を切り替え、Player操作の有効/無効を合わせる。
// -----------------------------
void GameScene::EnterGameState(GameState newState)
{
    m_gameState = newState;

    // Playing以外はPlayerの移動・重力更新を止め、その場に固定する。
    const bool playerControlEnabled = (newState == GameState::Playing);
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(playerControlEnabled);
    }
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->SetEnabled(playerControlEnabled);
    }

    // StageEditer エディタの Play 中は Scene 遷移せず、その場に Clear/GameOver の
    // オーバーレイを出すだけにする(Enter/Space で RestartStage、Stop で編集へ戻る)。
    // これをしないと 15 秒でエディタごと GameOverScene へ抜けてしまい編集を試せない。
    if (m_isStageEditorEditor) {
        return;
    }

    if (newState == GameState::GameOver && !m_gameOverSceneRequested) {
        // 0秒到達/落下によるGame Over。GameOverScene は重い読み込みが無いため、
        // ロード画面を挟まず直接遷移する。多重遷移禁止のため印を立てて1回だけ発行する。
        m_gameOverSceneRequested = true;
        SceneManager::RequestSceneChange("GameOverScene");
    }
    else if (newState == GameState::Clear && !m_gameClearSceneRequested) {
        // Goal到達によるステージクリア。クリアタイム(WASD入力開始からの経過秒数=
        // タイマーが実際に減っていた秒数)をStageClearSceneへ引き継いでから遷移する。
        m_gameClearSceneRequested = true;
        StageClearScene::SetClearTimeSeconds(m_stageElapsedSeconds);
        // クリア画面は重い読み込みが無いため、ロード画面を挟まず直接遷移する。
        SceneManager::RequestSceneChange("StageClearScene");
    }
}

// -----------------------------
//  Playerをスタート位置へ戻し、Playing状態(タイマー15秒)を開始する。
// -----------------------------
void GameScene::RestartStage()
{
    // カメラ演出は再生中なら止め、やり直し後にもう一度1回だけ再生できるようにする。
    StopTutorialCameraCue();
    m_cameraCuePlayed = false;
    ResetStageObjectState();
    ResetPlayerPosition();
    CancelWallEdit();
    m_isBuildingMode = false;
    m_guideWaypointIndex = 0;
    if (m_wallPreviewObject) {
        m_wallPreviewObject->SetActive(false);
    }

    // タイマーは表示上15.0(m_stageTimeLimitSeconds)にリセットするが、
    // 実際に減り始めるのはPlayerが最初にWASDで動き出した瞬間から
    // (UpdateStageTimer側でIsPlayerProvidingMovementInput()を見て制御する)。
    m_stageTimeRemaining = m_stageTimeLimitSeconds;
    // タイマーを使わない時もクリアタイムを数えるため、ゴールのあるステージでは常に動かす
    // (残り時間を減らすかどうかは UpdateStageTimer が DoesCurrentStageUseTimeLimit で決める)。
    m_isStageTimerRunning = DoesCurrentStageUseGoal();
    m_stageElapsedSeconds = 0.0f;
    m_hasPlayerStartedMoving = false;
    m_gameOverSceneRequested = false;
    m_gameClearSceneRequested = false;

    // ライフを満タンに戻し、やられた後の待ち時間・死因の表示を消す。
    m_livesRemaining = m_lifeStock;
    m_isDying = false;
    m_deathElapsed = 0.0f;
    m_deathMessageRemaining = 0.0f;
    // チェックポイントも消す(やり直しは最初から)。
    m_hasCheckpoint = false;
    m_respawnInvincibleRemaining = 0.0f;

    EnterGameState(GameState::Playing);
}

// -----------------------------
//  PlayerがゴールのXZ範囲内に入っているか確認する。
// -----------------------------
bool GameScene::IsPlayerNearGoal() const
{
    if (!DoesCurrentStageUseGoal() || !m_playerObject) {
        return false;
    }

    Vector3 distance = m_playerObject->GetTransform().GetPosition() - m_goalPosition;
    // 高台の上のゴールに、真下の地面から XZ だけ重なっても到達にしない。
    if (std::abs(distance.y) > std::max(1.0f, m_buildGridSpacing)) {
        return false;
    }
    distance.y = 0.0f;
    return distance.LengthSquared() <= m_goalReachRadius * m_goalReachRadius;
}

// -----------------------------
//  Playerが落下死判定ラインを下回ったか確認する。
// -----------------------------
bool GameScene::HasPlayerFallen() const
{
    if (!m_playerObject) {
        return false;
    }

    return m_playerObject->GetTransform().GetPosition().y <= m_stageFallDeathY;
}

// -----------------------------
//  やられた時の共通処理。ライフを1つ減らし、死因を表示する間だけ操作を止めてから
//  respawnPosition へ戻す(UpdateDeathSequence)。ライフが尽きたら待ち時間の後にゲームオーバー。
// -----------------------------
void GameScene::KillPlayer(DeathCause cause, const Vector3& respawnPosition)
{
    if (m_isDying || m_gameState != GameState::Playing || !m_playerObject) {
        return;
    }
    // 復活直後の無敵中は、とげではやられない(落下は無敵でも防げないので対象外)。
    if (cause == DeathCause::Spike && IsRespawnInvincible()) {
        return;
    }

    m_lastDeathCause = cause;
    m_hasDiedSinceRestart = true;
    StopStageCamCue();
    // チェックポイント(リスポーンゾーン)を通過済みなら、死因ごとの既定の戻り先よりそちらを優先する。
    m_pendingRespawnPosition = m_hasCheckpoint ? m_checkpointRespawnPosition : respawnPosition;
    if (UsesLives()) {
        m_livesRemaining = std::max(0, m_livesRemaining - 1);
    }
    StopTutorialCameraCue();
    CancelWallEdit();

    const bool outOfLives = UsesLives() && m_livesRemaining <= 0;
    if (!m_deathFeedbackEnabled && !outOfLives) {
        // Before 撮影用: 従来どおり、表示も待ち時間も無くその場で戻す。
        RespawnPlayer();
        return;
    }

    m_isDying = true;
    m_deathElapsed = 0.0f;
    m_deathMessageRemaining = m_deathFeedbackEnabled ? kDeathMessageSeconds : 0.0f;
    // 待ち時間中は動けない(建築・編集は UpdateBuildingSystem 側で止める)。
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(false);
    }
}

bool GameScene::UpdateDeathSequence(float deltaSeconds)
{
    m_deathMessageRemaining = std::max(0.0f, m_deathMessageRemaining - deltaSeconds);
    if (!m_isDying) {
        return false;
    }

    m_deathElapsed += std::max(0.0f, deltaSeconds);
    if (m_deathElapsed < kDeathRespawnDelaySeconds) {
        return true;
    }

    if (UsesLives() && m_livesRemaining <= 0) {
        m_isDying = false;
        m_isStageTimerRunning = false;
        EnterGameState(GameState::GameOver);
        return true;
    }

    RespawnPlayer();
    return true;
}

void GameScene::RespawnPlayer()
{
    m_isDying = false;
    m_deathElapsed = 0.0f;
    if (!m_playerObject) {
        return;
    }

    m_playerObject->GetTransform().SetPosition(m_pendingRespawnPosition);
    if (m_playerGroundCollisionComponent) {
        m_playerGroundCollisionComponent->ResetVerticalVelocity();
        m_playerGroundCollisionComponent->SetLastGroundedY(m_pendingRespawnPosition.y);
    }
    if (m_playerControllerComponent) {
        m_playerControllerComponent->SetEnabled(true);
    }
    if (m_tpsCamera) {
        // 本番ステージの復活地点(スタート / Cの溝の手前)はどちらも進行方向がスタート時の向きと同じ。
        m_tpsCamera->SetYaw(m_initialTpsCameraYaw);
        m_tpsCamera->SnapToTarget();
        if (m_deathFeedbackEnabled) {
            // キャラへ寄った状態から始め、約1秒で元の距離へ引く(ここから再開、と分かるように)。
            m_tpsCamera->StartArmFocus(kRespawnFocusArmFraction);
        }
    }
    // 無敵・点滅も B3 の After のみ。Before(Death Feedback OFF)は従来どおり何も無し。
    m_respawnInvincibleRemaining = m_deathFeedbackEnabled ? kRespawnInvincibleSeconds : 0.0f;
}

Vector3 GameScene::GetStageSpawnPosition() const
{
    return m_hasEditorSpawnOverride ? m_editorSpawnOverride : m_stageSpawnPosition;
}

bool GameScene::UsesLives() const
{
    return DoesCurrentStageUseGoal();
}

bool GameScene::IsFreeBuildStage() const
{
    return m_currentStageId == StageId::FreeBuild;
}

bool GameScene::DoesCurrentStageUseGoal() const
{
    return !IsFreeBuildStage();
}

// -----------------------------
//  行動誘導の矢印が指す「次の目的地」を進める。角の中継地点を順に通過したら次へ、
//  全て通過したらゴールを指す。Cの溝に落ちたら溝の手前へ戻す(すぐやり直せる)。
// -----------------------------
void GameScene::UpdateTutorialGuide()
{
    if (m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesPrototypeScript || !m_playerObject) {
        return;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    const float gridSize = std::max(1.0f, m_buildGridSpacing);
    // 中継地点は幅3マスの通路の中央にあるため、1.5マス = 角のマスの半分の幅。
    const float reach = gridSize * 1.5f;
    // 先の中継地点へ直接着いた場合も、そこまでまとめて進める。
    for (std::size_t index = m_guideWaypointIndex; index < std::size(kPrototypeGuideWaypoints); ++index) {
        const Vector3& waypoint = kPrototypeGuideWaypoints[index];
        Vector3 offset = playerPosition - waypoint;
        const float offsetY = offset.y;
        offset.y = 0.0f;
        if (std::abs(offsetY) > gridSize) {
            continue;   // 高台の下など、別の高さにいる間は通過扱いにしない
        }

        // 手前の区間の進行方向。角の内側を斜めに曲がると中継地点の円に入らないため、
        // 「進行方向で角のマスの手前の縁を越えた」ことでも通過とみなす。
        const Vector3& previous = (index == 0) ? kPrototypeSpawnPosition : kPrototypeGuideWaypoints[index - 1];
        Vector3 incoming = waypoint - previous;
        incoming.y = 0.0f;
        const float incomingLength = incoming.Length();
        const float along = (incomingLength > 0.0001f) ? offset.Dot(incoming) / incomingLength : -reach * 2.0f;

        if (offset.LengthSquared() <= reach * reach || along >= -reach) {
            m_guideWaypointIndex = index + 1;
        }
    }

    const bool insideTrench =
        playerPosition.x > kPrototypeTrenchMin.x && playerPosition.x < kPrototypeTrenchMax.x
        && playerPosition.z > kPrototypeTrenchMin.z && playerPosition.z < kPrototypeTrenchMax.z;
    if (insideTrench && playerPosition.y < kPrototypePlatformTopY - gridSize) {
        // 溝の底(とげ)まで落ちたら、とげにやられた扱いにして溝の手前から復活させる。
        KillPlayer(DeathCause::Spike, kPrototypeTrenchRetryPosition);
    }
}

// -----------------------------
//  リスポーンゾーン(isRespawnZoneなピース)= チェックポイント。Playerの位置がいずれかの範囲
//  (position±size/2)に入っていたら、その respawnPoint を以後の復活地点として登録する。
//  範囲に入っても死なない(9/14 依頼者と合意。以前は範囲=即死ゾーンだった)。
//  ゾーンを追加するだけで済むよう、ここにゾーン固有のコードは書かない。
// -----------------------------
void GameScene::UpdateRespawnZones()
{
    // UpdateTutorialGuide と違い、ここにチュートリアル固有のハードコード値は無い
    // (isRespawnZone なピースがあるかどうかだけを見る)ため、m_useLegacyTestStage
    // (EditorScript/DebugScript が既定で使う旧レイアウト)でも動く必要がある。
    if (IsFreeBuildStage() || !m_playerObject || m_isDying) {
        return;
    }

    const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        if (!record.placement.isRespawnZone) {
            continue;
        }
        const Vector3& c = record.placement.position;
        Vector3 half = record.placement.size * 0.5f;
        // Yaw が 90°/270° の時は横幅と奥行きが入れ替わる(エディタの赤い選択枠 PieceHalfExtent と同じ扱い)。
        if ((std::abs(record.placement.yawQuarterTurns) % 2) != 0) {
            std::swap(half.x, half.z);
        }
        if (playerPosition.x < c.x - half.x || playerPosition.x > c.x + half.x) continue;
        if (playerPosition.y < c.y - half.y || playerPosition.y > c.y + half.y) continue;
        if (playerPosition.z < c.z - half.z || playerPosition.z > c.z + half.z) continue;

        // 重なったゾーンは先に見つかった方を使う(毎フレーム上書きするので、今いる範囲が常に反映される)。
        m_hasCheckpoint = true;
        m_checkpointRespawnPosition = record.placement.respawnPoint;
        return;
    }
}

bool GameScene::TryGetFloorTopBelow(const Vector3& point, float& outTopY) const
{
    constexpr float kEpsilon = 1.0f;   // ちょうど床の上面にある点も「真下」に含める
    bool found = false;
    float bestTopY = 0.0f;
    const auto consider = [&](float topY) {
        if (topY > point.y + kEpsilon) {
            return;   // 点より上にある床は対象外
        }
        if (!found || topY > bestTopY) {
            bestTopY = topY;
            found = true;
        }
    };

    for (const BuildingPieceRecord& record : m_buildingManager.GetPieces()) {
        const BuildingPiecePlacement& p = record.placement;
        if (!record.component || p.isMarker) {
            continue;
        }
        if (p.type != BuildingType::Floor && p.type != BuildingType::Stairs) {
            continue;
        }
        Vector3 half = p.size * 0.5f;
        if ((std::abs(p.yawQuarterTurns) % 2) != 0) {
            std::swap(half.x, half.z);
        }
        if (p.type == BuildingType::Stairs) {
            // 階段は斜面だが、ここでは 1 マス分の外接箱の上端で近似する(真下に置く用途では十分)。
            half.y = std::max({ half.x, half.z, p.gridSize * 0.5f });
        }
        if (point.x < p.position.x - half.x || point.x > p.position.x + half.x
            || point.z < p.position.z - half.z || point.z > p.position.z + half.z) {
            continue;
        }
        consider(p.position.y + half.y);
    }

    // 地面(ステージ全体を覆う装飾用の板)も候補にする。
    if (m_groundObject && m_groundRenderComponent) {
        const Vector3 groundPosition = m_groundObject->GetTransform().GetPosition();
        const Vector3& groundSize = m_groundRenderComponent->GetSize();
        if (std::abs(point.x - groundPosition.x) <= groundSize.x * 0.5f
            && std::abs(point.z - groundPosition.z) <= groundSize.z * 0.5f) {
            consider(groundPosition.y + groundSize.y * 0.5f);
        }
    }

    if (found) {
        outTopY = bestTopY;
    }
    return found;
}

// -----------------------------
//  とげゾーン(ゾーンC)に来た時に1回だけ、カメラを溝のとげへ向けて元へ戻す演出。
//  「向ける → 止める → 戻す」の3段階。トリガー範囲・向ける先・時間は DebugUI で調整できる。
// -----------------------------
void GameScene::UpdateTutorialCameraCue(float deltaSeconds)
{
    if (!m_tpsCamera || !m_playerObject) {
        return;
    }

    if (!m_cameraCueActive) {
        if (!m_cameraCueEnabled || m_cameraCuePlayed || m_useLegacyTestStage || !GetStageProfile(m_currentStageId).usesPrototypeScript
            || m_gameState != GameState::Playing) {
            return;
        }
        const Vector3 p = m_playerObject->GetTransform().GetPosition();
        const Vector3& lo = m_cameraCueTriggerMin;
        const Vector3& hi = m_cameraCueTriggerMax;
        if (p.x < lo.x || p.x > hi.x || p.y < lo.y || p.y > hi.y || p.z < lo.z || p.z > hi.z) {
            return;
        }
        StartTutorialCameraCue();
    }

    m_cameraCueElapsed += std::max(0.0f, deltaSeconds);
    const float turnSeconds = std::max(0.01f, m_cameraCueTurnSeconds);
    const float holdSeconds = std::max(0.0f, m_cameraCueHoldSeconds);
    const float returnSeconds = std::max(0.01f, m_cameraCueReturnSeconds);
    const float t = m_cameraCueElapsed;
    if (t >= turnSeconds + holdSeconds + returnSeconds) {
        StopTutorialCameraCue();   // 元の向きへ戻して終了
        return;
    }

    const auto smoothStep = [](float x) {
        x = std::clamp(x, 0.0f, 1.0f);
        return x * x * (3.0f - 2.0f * x);
    };
    float blend = 1.0f;   // 0 = 元の向き / 1 = とげの方向
    if (t < turnSeconds) {
        blend = smoothStep(t / turnSeconds);
    }
    else if (t >= turnSeconds + holdSeconds) {
        blend = 1.0f - smoothStep((t - turnSeconds - holdSeconds) / returnSeconds);
    }

    // ヨーの差は -π〜π に丸め、近い回り方向で補間する。
    const float yawDelta = std::atan2(
        std::sin(m_cameraCueTargetYaw - m_cameraCueStartYaw),
        std::cos(m_cameraCueTargetYaw - m_cameraCueStartYaw));
    m_tpsCamera->SetYaw(m_cameraCueStartYaw + yawDelta * blend);
    m_tpsCamera->SetPitch(m_cameraCueStartPitch + (m_cameraCueTargetPitch - m_cameraCueStartPitch) * blend);
    m_tpsCamera->SetMouseLookEnabled(false);
    if (m_cameraCueLockInput) {
        GameSettings::GetInstance().SetInputSuppressed(true);
        m_cameraCueSuppressingInput = true;
    }
}

void GameScene::StartTutorialCameraCue()
{
    if (!m_tpsCamera) {
        return;
    }

    m_cameraCuePlayed = true;
    m_cameraCueActive = true;
    m_cameraCueElapsed = 0.0f;
    m_cameraCueStartYaw = m_tpsCamera->GetYaw();
    m_cameraCueStartPitch = m_tpsCamera->GetPitch();

    // 注視点から向ける先への方向を、TPSCamera のヨー/ピッチ(前方 = (sinY·cosP, sinP, cosY·cosP))へ直す。
    const Vector3 toTarget = m_cameraCueLookTarget - m_tpsCamera->GetPivotPosition();
    const float horizontal = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);
    m_cameraCueTargetYaw = (horizontal > 0.001f) ? std::atan2(toTarget.x, toTarget.z) : m_cameraCueStartYaw;
    // TPSCamera のピッチ上限(約±80°)より内側に収める。
    m_cameraCueTargetPitch = std::clamp(std::atan2(toTarget.y, std::max(horizontal, 0.001f)), -1.3f, 1.3f);
}

void GameScene::StopTutorialCameraCue()
{
    if (m_cameraCueActive && m_tpsCamera) {
        m_tpsCamera->SetYaw(m_cameraCueStartYaw);
        m_tpsCamera->SetPitch(m_cameraCueStartPitch);
    }
    m_cameraCueActive = false;
    m_cameraCueElapsed = 0.0f;
    if (m_cameraCueSuppressingInput) {
        GameSettings::GetInstance().SetInputSuppressed(false);
        m_cameraCueSuppressingInput = false;
    }
}

Vector3 GameScene::GetGuideTargetPosition() const
{
    if (!m_useLegacyTestStage && GetStageProfile(m_currentStageId).usesPrototypeScript
        && m_guideWaypointIndex < std::size(kPrototypeGuideWaypoints)) {
        return kPrototypeGuideWaypoints[m_guideWaypointIndex];
    }
    if (m_stageObjectsActive && m_guideWaypointIndex < m_stageObjects.guides.size()) {
        return m_stageObjects.guides[m_guideWaypointIndex].pos;
    }
    return m_goalPosition;
}

bool GameScene::DoesCurrentStageUseTimeLimit() const
{
    return m_stageTimerEnabled && !IsFreeBuildStage();
}

const char* GameScene::GetCurrentStageDebugName() const
{
    switch (m_currentStageId) {
    case StageId::FreeBuild:
        return "FreeBuild";
    case StageId::Prototype:
        return "Prototype";
    case StageId::Tutorial:
    default:
        return "Tutorial";
    }
}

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
        if (placement.isEditable && !placement.isRespawnZone) {
            file << " EDITABLE";
        }
        if (placement.isRespawnZone) {
            file << " RESPAWNZONE " << placement.respawnPoint.x << ' '
                << placement.respawnPoint.y << ' ' << placement.respawnPoint.z;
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

        // 任意の追記(EDITABLE / RESPAWNZONE rx ry rz。順不同)。同じ行の中だけを
        // 見るので、次の行の読み取りには一切影響しない。
        bool editable = false;
        std::string extraTag;
        while (lineStream >> extraTag) {
            if (extraTag == "EDITABLE") {
                editable = true;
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

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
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
//    ASSERT_RAY_HIT ox oy oz dx dy dz expected  レイ判定の有無を検証する
//    ASSERT_STAGE Tutorial|FreeBuild      現在のステージ種別を検証する
//    ASSERT_TIME_LIMIT on|off             制限時間の有効/無効を検証する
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
constexpr const char* kDebugScriptFileName = "DebugScript.txt";
constexpr const char* kDebugStageOverrideFileName = "DebugStage.txt";
constexpr const char* kDebugScreenshotDirectory = "debug_output";
// DebugScript.txtが存在するだけで実行されないよう、環境変数による明示的な
// 有効化を必須にする(通常のダブルクリック/Visual StudioのF5起動では絶対に
// 有効にならない)。AIが自動検証でexeを起動する時だけこの環境変数を立てて
// 使う。DebugScript.txtの中身を消し忘れても、依頼者の通常起動には一切影響しない。
constexpr const char* kDebugScriptEnableEnvVar = "TPS_ENABLE_DEBUG_SCRIPT";
// F13: エディタ自動検証。DebugScript とは別ゲート・別ファイル・別結果ファイル。
constexpr const char* kEditorScriptFileName = "EditorScript.txt";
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
    if (!IsDebugScriptEnabledByEnvironment()) {
        return;
    }

    std::ifstream file(kDebugStageOverrideFileName);
    std::string stageName;
    if (!file || !(file >> stageName)) {
        return;
    }

    if (stageName == "Tutorial") {
        m_currentStageId = StageId::Tutorial;
    }
    else if (stageName == "Prototype") {
        m_currentStageId = StageId::Prototype;
    }
    else if (stageName == "FreeBuild") {
        m_currentStageId = StageId::FreeBuild;
    }
    else {
        m_debugScriptStatus = "DebugStage: unknown stage " + stageName;
    }
}

void GameScene::LoadDebugScriptIfPresent()
{
    if (!IsDebugScriptEnabledByEnvironment()) {
        return;
    }

    // 本番ステージの自走確認など、回帰用以外のスクリプトを流す時だけファイルを差し替える。
    const std::string overrideFile = GetEnvironmentString("TPS_DEBUG_SCRIPT_FILE");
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

    const std::string overrideFile = GetEnvironmentString("TPS_EDITOR_SCRIPT_FILE");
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
    else if (command == "FOOT_SUPPORT_MARGIN" || command == "STAIRS_STEP_UP_HEIGHT") {
        // 自走検証用: Inspectorで調整できる判定値を実行中だけ上書きする(設定ファイルへは保存しない)。
        float value = 0.0f;
        if (!(stream >> value)) {
            m_debugScriptStatus = command + ": bad args";
            m_debugScriptActive = false;
        }
        else {
            if (command == "FOOT_SUPPORT_MARGIN") {
                m_playerFootSupportMargin = value;
            }
            else {
                m_playerStairsStepUpHeight = value;
            }
            ApplyPlayerDebugParameters();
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
        std::string causeName;
        stream >> causeName;
        bool found = false;
        for (std::size_t i = 0; i < std::size(kDeathCauseInfos); ++i) {
            if (causeName == kDeathCauseInfos[i].scriptName) {
                KillPlayer(static_cast<DeathCause>(i), GetStageSpawnPosition());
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
    else if (command == "ASSERT_RAY_HIT") {
        ExecuteDebugScriptAssertRayHit(stream);
    }
    else if (command == "ASSERT_STAGE") {
        ExecuteDebugScriptAssertStage(stream);
    }
    else if (command == "ASSERT_TIME_LIMIT") {
        ExecuteDebugScriptAssertTimeLimit(stream);
    }
    else if (command == "ASSERT_PREVIEW") {
        ExecuteDebugScriptAssertPreview(stream);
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
        || command == "ASSERT_GOAL_NEAR"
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
            placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * gridSize + gridSize * 0.5f, worldZ);
        }
        else {
            placement.position = Vector3(worldX, static_cast<float>(gridCoord.y) * gridSize - thickness * 0.5f, worldZ);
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
    ResetEditSelection();
    RefreshEditOverlay();
    m_debugScriptStatus = "BEGIN_EDIT_AT: OK";
}

void GameScene::ExecuteDebugScriptJump()
{
    if (!m_playerGroundCollisionComponent || !m_playerGroundCollisionComponent->RequestJump(m_playerJumpPower)) {
        m_debugScriptStatus = "JUMP: failed (not grounded)";
    }
}

// -----------------------------
//  自走検証用: 指定した向き(dx,dz)へ、指定秒数だけ歩かせる(通常の移動処理をそのまま通す)。
//  静止した位置での判定だけでは見つからない「歩いている最中の当たり判定」を検証するために追加した。
//  4つ目の引数を 1 にするとダッシュ相当の速度になる(速度によるすり抜けの検証用)。
// -----------------------------
void GameScene::ExecuteDebugScriptWalk(std::istringstream& args)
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

    m_playerControllerComponent->SetDebugMoveOverride(Vector3(dirX, 0.0f, dirZ), seconds, dash != 0);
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
            && m_buildingManager.IsBodyInsidePiece(p, m_playerCollisionRadius, m_playerCollisionHeight)) {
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

    const bool actual = m_buildingManager.IsBodyInsidePiece(position, m_playerCollisionRadius, m_playerCollisionHeight);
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

    if (!m_buildingManager.DestroyPieceAtGrid(type, gridCoord)) {
        m_debugScriptStatus = "DESTROY_AT: not found";
        return;
    }

    RefreshWallPreview();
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
        m_playerCollisionRadius,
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
    const bool actual = m_buildingManager.FindNearestPieceHitDistance(origin, direction, m_buildMaxDistance, hitDistance);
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

#pragma endregion
#endif

// -----------------------------
//  本編用Sceneの描画入口。
// -----------------------------
// -----------------------------
//  ShadowMapの影パスを1回実行する。カメラの行列を送る前(OnDrawの先頭)に呼ぶこと。
//  StageEditer(SceneView/GameView)も同じフレームでこのシャドウマップを共用する。
// -----------------------------
void GameScene::RenderShadowPass()
{
    if (!m_playerObject) {
        return;
    }

    const auto& shadow = ShadowMap::GetSettings();
    Vector3 focus = m_playerObject->GetTransform().GetPosition();
    const Vector3 forward = CalculateCameraForward();
    focus += forward * (shadow.halfExtent * 0.4f);

    if (!ShadowMap::BeginPass(focus)) {
        return;
    }
    DrawShadowCasters(0);
    ShadowMap::EndPass();
}

void GameScene::OnDraw(uint64_t deltatime)
{
    // 影のパスはカメラの行列を送る前に呼ぶ(以降のCameraManager::Draw/RenderWorldIntoが
    // 通常のView/Projectionを送り直すため、戻す処理は不要)。
    RenderShadowPass();

    // StageEditer(SceneView/GameView 同時表示エディタ)モードでは、通常のフルスクリーン
    // world 描画・ゲームUIは行わず、m_editor が2つのRenderTargetへ描き分けて ImGui パネルへ出す。
    if (m_isStageEditorEditor && m_editor) {
        m_editor->Draw(deltatime);
#if GAME_ENABLE_GAME_UI
        // Play 中は GameView パネル上に本編の HUD(タイマー/照準/操作案内/Clear・GameOver)を重ねる。
        // 描画基準は StageEditorController::DrawGameViewPanel が SetGameUiViewport 済み。
        if (m_editor->IsPlaying()) {
            DrawGameUI();
        }
#endif
        return;
    }

    // Active CameraのView/ProjectionをRendererへ反映する。
    CameraManager::Draw();
    // 空は世界より先に描く(深度を書かないので、この後に描く物が必ず手前に出る)。
    SkyRenderer::Draw(CameraManager::GetViewMatrix(), CameraManager::GetProjectionMatrix());
    DrawPlayerCollisionGizmos();
    (void)deltatime;

#if GAME_ENABLE_GAME_UI
    DrawGameUI();
#endif
}

// -----------------------------
//  当たり判定の可視化。StageEditer は OnDraw を早期 return するため、
//  ここを SceneView / GameView の描画からも呼ぶ(9/18 依頼者指摘: エディタで
//  Collision の Visible にチェックを入れても何も出なかった)。
// -----------------------------
void GameScene::DrawPlayerCollisionGizmos() const
{
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        if (m_showPlayerCollision) {
            Capsule capsule(m_playerCollisionRadius, m_playerCollisionHeight);
            capsule.Draw(Matrix4x4::CreateTranslation(playerPosition), Color(1.0f, 0.9f, 0.1f, 0.35f));
        }
        // 足場判定の円: 床/階段の上面を掴む判定が、足元からどこまで外に効くか(緑の薄い円盤)。
        if (m_showPlayerSupportCircle) {
            constexpr float kSupportDiscThickness = 2.0f;
            Cylinder disc(std::max(0.5f, m_playerFootSupportMargin), kSupportDiscThickness);
            disc.Draw(Matrix4x4::CreateTranslation(playerPosition), Color(0.2f, 1.0f, 0.5f, 0.45f));
        }
        // 頭の円: 床の板に頭を当てる判定だけに使う小さい球(半径10・足元から55)。
        if (m_showPlayerHeadCircle) {
            Sphere head(BuildingManager::kPlayerHeadRadius);
            const Vector3 headCenter(
                playerPosition.x,
                playerPosition.y + BuildingManager::kPlayerHeadTopHeight - BuildingManager::kPlayerHeadRadius,
                playerPosition.z);
            head.Draw(Matrix4x4::CreateTranslation(headCenter), Color(0.2f, 0.8f, 1.0f, 0.45f));
        }

        // 高さの基準線は薄い円盤で描く(足元からの高さが横から見て分かるようにする)。
        constexpr float kMarkerLineThickness = 1.5f;
        const auto drawHeightLine = [&](float worldY, float radius, const Color& color) {
            Cylinder line(std::max(0.5f, radius), kMarkerLineThickness);
            const Vector3 center(playerPosition.x, worldY - kMarkerLineThickness * 0.5f, playerPosition.z);
            line.Draw(Matrix4x4::CreateTranslation(center), color);
        };

        // 見た目の身長(足元から55)と、当たり判定の上端(足元から40)の差を見せる。
        if (m_showPlayerVisualHeightLine) {
            const float lineRadius = m_playerCollisionRadius * 1.5f;
            drawHeightLine(playerPosition.y + BuildingManager::kPlayerHeadTopHeight, lineRadius,
                Color(1.0f, 0.5f, 0.15f, 0.55f));    // 見た目の身長
            drawHeightLine(playerPosition.y + m_playerCollisionHeight, lineRadius,
                Color(1.0f, 0.78f, 0.45f, 0.45f));   // 当たり判定の上端
        }

        // 直近の接地面と、階段を歩いて登れる段差の上限(接地面+30)。
        // 階段の斜面と交わる所が「ここまでは歩いて乗れる」の境目になるよう、
        // 隣のマスへ届く大きさで描く。
        if (m_showPlayerStepLine && m_playerGroundCollisionComponent) {
            const float lastGroundedY = m_playerGroundCollisionComponent->GetLastGroundedY();
            const float lineRadius = std::max(1.0f, m_buildGridSpacing) * 0.5f;
            drawHeightLine(lastGroundedY, lineRadius,
                Color(0.75f, 0.35f, 0.95f, 0.40f));   // 直近の接地面
            drawHeightLine(lastGroundedY + m_playerStairsStepUpHeight, lineRadius,
                Color(0.95f, 0.25f, 0.65f, 0.45f));   // 歩いて乗れる段差の上限
        }
    }
}

#if GAME_ENABLE_GAME_UI
// -----------------------------
//  本編用ゲームUI(Title/HUD/Clear/GameOver)を描画する。
// -----------------------------
#pragma region GameUI

void GameScene::GetGameUiViewport(float& x, float& y, float& w, float& h) const
{
    if (m_gameUiViewportW > 1.0f && m_gameUiViewportH > 1.0f) {
        x = m_gameUiViewportX;
        y = m_gameUiViewportY;
        w = m_gameUiViewportW;
        h = m_gameUiViewportH;
        return;
    }
    x = 0.0f;
    y = 0.0f;
    w = static_cast<float>(Application::GetWidth());
    h = static_cast<float>(Application::GetHeight());
}

void GameScene::GetPickViewport(float& originX, float& originY, float& width, float& height,
                                Matrix4x4& view, Matrix4x4& projection) const
{
    if (m_gameUiViewportW > 1.0f && m_gameUiViewportH > 1.0f) {
        originX = m_gameUiViewportX;
        originY = m_gameUiViewportY;
        width = m_gameUiViewportW;
        height = m_gameUiViewportH;
        view = m_gameViewPickView;
        projection = m_gameViewPickProjection;
        return;
    }
    originX = 0.0f;
    originY = 0.0f;
    width = std::max(1.0f, static_cast<float>(Application::GetWidth()));
    height = std::max(1.0f, static_cast<float>(Application::GetHeight()));
    view = CameraManager::GetViewMatrix();
    projection = CameraManager::GetProjectionMatrix();
}

// -----------------------------
//  操作UI(HUD)の共通描画。文字は ImGuiSystem が「表示するピクセルサイズそのまま」で焼いた
//  HUDフォントで描き、18pxのフォントを拡大した時のにじみを出さない。寸法はDPI倍率を掛けて整数へ丸める。
// -----------------------------
namespace
{
using HudFont = ImGuiSystem::HudFont;

// HUDの文言(UTF-8)。漢字を足した時は ImGuiSystem.cpp の kHudKanjiUtf8 にも足す。
constexpr const char* kHudTextPlace = "\xE7\xBD\xAE\xE3\x81\x8F";                                                     // 置く
constexpr const char* kHudTextQuit = "\xE3\x82\x84\xE3\x82\x81\xE3\x82\x8B";                                            // やめる
constexpr const char* kHudTextUndo = "\xE3\x81\xB2\xE3\x81\xA8\xE3\x81\xA4\xE6\x88\xBB\xE3\x81\x99";                    // ひとつ戻す
constexpr const char* kHudTextSelectCells = "\xE3\x81\xAA\xE3\x81\x9E\xE3\x81\xA3\xE3\x81\xA6\xE9\x81\xB8\xE3\x81\xB6"; // なぞって選ぶ
constexpr const char* kHudTextResetEdit = "\xE5\x85\x83\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x99";                          // 元に戻す
constexpr const char* kHudTextEdit = "\xE7\xB7\xA8\xE9\x9B\x86";                                                       // 編集
constexpr const char* kHudTextDestroy = "\xE3\x81\x93\xE3\x82\x8F\xE3\x81\x99";                                         // こわす
constexpr const char* kHudTextJump = "\xE3\x82\xB8\xE3\x83\xA3\xE3\x83\xB3\xE3\x83\x97";                                // ジャンプ
constexpr const char* kHudTextDash = "\xE3\x83\x80\xE3\x83\x83\xE3\x82\xB7\xE3\x83\xA5";                                // ダッシュ
constexpr const char* kHudTextWall = "\xE5\xA3\x81";                                                                   // 壁
constexpr const char* kHudTextFloor = "\xE5\xBA\x8A";                                                                  // 床
constexpr const char* kHudTextStairs = "\xE9\x9A\x8E\xE6\xAE\xB5";                                                     // 階段
constexpr const char* kHudTextMouseLeft = "\xE5\xB7\xA6\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF";               // 左クリック
constexpr const char* kHudTextMouseRight = "\xE5\x8F\xB3\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF";              // 右クリック
constexpr const char* kHudTextMouseWheel = "\xE3\x83\x9B\xE3\x82\xA4\xE3\x83\xBC\xE3\x83\xAB";                          // ホイール
constexpr const char* kHudTextMouse = "\xE3\x83\x9E\xE3\x82\xA6\xE3\x82\xB9";                                           // マウス
constexpr const char* kHudTextFreeBuild = "\xE3\x83\x95\xE3\x83\xAA\xE3\x83\xBC\xE3\x83\x93\xE3\x83\xAB\xE3\x83\x89";   // フリービルド

// HUDの寸法(96dpi時のピクセル)。
constexpr float kHudMargin = 22.0f;      // 画面端からの余白
constexpr float kHudChipHeight = 36.0f;  // キー+動詞の札の高さ
constexpr float kHudChipGap = 10.0f;     // 札どうしの間隔
constexpr float kHudSlotSize = 64.0f;    // 建築バーのスロット1個の大きさ
constexpr float kHudSlotGap = 12.0f;     // スロットどうしの間隔

// DPI倍率を掛けて整数ピクセルへ丸める(線や文字を半端な位置に置かず、にじませない)。
float HudPx(float basePixels)
{
    return std::round(basePixels * ImGuiSystem::GetHudScale());
}

ImFont* GetHudFontOrDefault(HudFont font)
{
    ImFont* hudFont = ImGuiSystem::GetHudFont(font);
    return hudFont ? hudFont : ImGui::GetFont();
}

ImVec2 CalcHudTextSize(HudFont font, const char* text)
{
    ImFont* hudFont = GetHudFontOrDefault(font);
    return hudFont->CalcTextSizeA(hudFont->FontSize, 10000.0f, 0.0f, text);
}

// HUDの文字を焼いたサイズのまま描く。3D背景に直接置く文字は、読みやすいよう右下へ影を落とす。
void DrawHudText(ImDrawList* drawList, HudFont font, const ImVec2& pos, ImU32 color, const char* text, bool withShadow)
{
    ImFont* hudFont = GetHudFontOrDefault(font);
    const ImVec2 snapped(std::floor(pos.x), std::floor(pos.y));
    if (withShadow) {
        const float offset = std::max(1.0f, HudPx(1.0f));
        const ImU32 alpha = (color >> IM_COL32_A_SHIFT) & 0xFF;
        drawList->AddText(hudFont, hudFont->FontSize, ImVec2(snapped.x + offset, snapped.y + offset),
            IM_COL32(0, 0, 0, alpha * 2 / 3), text);
    }
    drawList->AddText(hudFont, hudFont->FontSize, snapped, color, text);
}

// キー設定の表示名(設定画面向けの長い英大文字)を、キーキャップに収まる短い表記にする。
std::string GetHudKeyLabel(const InputBinding& binding)
{
    if (binding.device == InputBindingDevice::MouseButton) {
        switch (binding.code) {
        case 0: return kHudTextMouseLeft;
        case 1: return kHudTextMouseRight;
        case 2: return kHudTextMouseWheel;
        default: return std::string(kHudTextMouse) + std::to_string(binding.code + 1);
        }
    }

    struct KeyAlias
    {
        const char* settingName;
        const char* hudName;
    };
    static constexpr KeyAlias kAliases[] = {
        { "LEFT SHIFT", "Shift" }, { "RIGHT SHIFT", "Shift" },
        { "LEFT CTRL", "Ctrl" }, { "RIGHT CTRL", "Ctrl" },
        { "LEFT ALT", "Alt" }, { "RIGHT ALT", "Alt" },
        { "SPACE", "Space" }, { "BACKSPACE", "BackSpace" }, { "ENTER", "Enter" },
        { "ESC", "Esc" }, { "TAB", "Tab" }, { "CAPS LOCK", "Caps" },
        { "DELETE", "Del" }, { "INSERT", "Ins" }, { "HOME", "Home" }, { "END", "End" },
        { "PAGE UP", "PgUp" }, { "PAGE DOWN", "PgDn" },
        { "UP", "Up" }, { "DOWN", "Down" }, { "LEFT", "Left" }, { "RIGHT", "Right" },
    };
    const std::string name = GameSettings::GetBindingDisplayName(binding);
    for (const KeyAlias& alias : kAliases) {
        if (name == alias.settingName) {
            return alias.hudName;
        }
    }
    return name;
}

// 「キーキャップ(白地に黒文字) + 動詞」の札1枚。
struct HudKeyChip
{
    std::string key;
    const char* label = "";
    ImU32 labelColor = IM_COL32(255, 255, 255, 255);
};

float CalcHudKeyCapWidth(const std::string& key)
{
    return std::max(HudPx(26.0f), std::ceil(CalcHudTextSize(HudFont::Small, key.c_str()).x) + HudPx(14.0f));
}

float CalcHudKeyChipWidth(const HudKeyChip& chip)
{
    return HudPx(6.0f) + CalcHudKeyCapWidth(chip.key) + HudPx(8.0f)
        + std::ceil(CalcHudTextSize(HudFont::Body, chip.label).x) + HudPx(10.0f);
}

float CalcHudKeyChipRowWidth(const std::vector<HudKeyChip>& chips)
{
    float width = 0.0f;
    for (const HudKeyChip& chip : chips) {
        width += CalcHudKeyChipWidth(chip);
    }
    if (!chips.empty()) {
        width += HudPx(kHudChipGap) * static_cast<float>(chips.size() - 1);
    }
    return width;
}

// キーキャップを描く(操作ガイドの札と、建築バーのスロット角で共通)。
void DrawHudKeyCap(ImDrawList* drawList, const ImVec2& topLeft, float height, const std::string& key)
{
    const float width = CalcHudKeyCapWidth(key);
    const ImVec2 p0(std::floor(topLeft.x), std::floor(topLeft.y));
    const ImVec2 p1(p0.x + width, p0.y + height);
    drawList->AddRectFilled(p0, p1, IM_COL32(242, 244, 248, 255), HudPx(5.0f));
    const ImVec2 textSize = CalcHudTextSize(HudFont::Small, key.c_str());
    DrawHudText(drawList, HudFont::Small,
        ImVec2(p0.x + (width - textSize.x) * 0.5f, p0.y + (height - textSize.y) * 0.5f),
        IM_COL32(20, 22, 28, 255), key.c_str(), false);
}

// 札を1枚描き、その幅を返す。
float DrawHudKeyChip(ImDrawList* drawList, const ImVec2& topLeft, const HudKeyChip& chip)
{
    const float width = CalcHudKeyChipWidth(chip);
    const float height = HudPx(kHudChipHeight);
    const ImVec2 p0(std::floor(topLeft.x), std::floor(topLeft.y));
    drawList->AddRectFilled(p0, ImVec2(p0.x + width, p0.y + height), IM_COL32(10, 12, 18, 180), HudPx(8.0f));

    const float capHeight = HudPx(26.0f);
    const ImVec2 capPos(p0.x + HudPx(6.0f), p0.y + std::floor((height - capHeight) * 0.5f));
    DrawHudKeyCap(drawList, capPos, capHeight, chip.key);

    const ImVec2 labelSize = CalcHudTextSize(HudFont::Body, chip.label);
    DrawHudText(drawList, HudFont::Body,
        ImVec2(capPos.x + CalcHudKeyCapWidth(chip.key) + HudPx(8.0f), p0.y + (height - labelSize.y) * 0.5f),
        chip.labelColor, chip.label, false);
    return width;
}
}

void GameScene::DrawGameUI()
{
    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    if (m_gameState == GameState::Playing) {
        if (m_pauseUiState != PauseUiState::Gameplay) {
            DrawPauseAndSettingsUI();
            return;
        }

        // 左上はライフ表示用に空けておき、フリービルドの時だけモード名を出す。
        // 操作の案内は常時の文章ではなく、下中央のガイド・右下の建築バー・照準の近くの札で状況に応じて出す。
        if (IsFreeBuildStage()) {
            DrawHudText(ImGui::GetForegroundDrawList(), HudFont::Body,
                ImVec2(vpX + HudPx(kHudMargin), vpY + HudPx(18.0f)), IM_COL32(255, 255, 255, 235), kHudTextFreeBuild, true);
        }

        if (DoesCurrentStageUseTimeLimit()) {
            DrawTimerUI();
        }
        DrawLifeUI();
        DrawDeathMessageUI();
        DrawBuildCursor();
        DrawEditPrompt();
        DrawDestroyPrompt();
        DrawControlGuide(DrawBuildBar());
        DrawGoalArrow();
        DrawStageTextUi();
        if (m_isStageEditerRuntime) {
            DrawStageEditerRuntimeUI();
        }
        return;
    }

    const char* headline = nullptr;
    const char* subline = nullptr;
    switch (m_gameState) {
    case GameState::Clear:
        headline = "STAGE CLEAR!";
        subline = "Press ENTER or SPACE to Retry";
        break;
    case GameState::GameOver:
        headline = "GAME OVER";
        subline = "Press ENTER or SPACE to Retry";
        break;
    default:
        return;
    }

    ImGui::SetNextWindowPos(
        ImVec2(vpX + screenWidth * 0.5f, vpY + screenHeight * 0.4f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("##StateOverlay", nullptr, kOverlayFlags);
    // 拡大(SetWindowFontScale)ではなく、そのサイズで焼いたHUDフォントで描いてにじませない。
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Title));
    ImGui::Text("%s", headline);
    ImGui::PopFont();
    ImGui::PushFont(GetHudFontOrDefault(HudFont::Body));
    ImGui::Text("%s", subline);
    ImGui::PopFont();
    ImGui::End();
}

void GameScene::DrawStageEditerRuntimeUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    ImGui::SetNextWindowPos(ImVec2(screenWidth * 0.5f - 195.0f, 64.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(390.0f, 210.0f), ImGuiCond_Always);
    ImGui::Begin("StageEditer Runtime", nullptr, ImGuiWindowFlags_NoCollapse);

    ImGui::Text("Runtime Scene: %s", GetCurrentStageDebugName());
    ImGui::TextWrapped("Edit StageLayout is protected. Save/Load targets the Runtime copy until Apply is confirmed.");
    ImGui::Text("Runtime File: %s", GetActiveStageLayoutFileName().c_str());

    if (ImGui::Button("Apply To Stage", ImVec2(150.0f, 0.0f))) {
        m_applyToStageConfirmOpen = true;
        m_applyStageLayoutSelected = true;
        ImGui::OpenPopup("Apply To Stage - Confirm");
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop", ImVec2(100.0f, 0.0f))) {
        StopStageEditerRuntime();
    }

    if (!m_stageEditerRuntimeMessage.empty()) {
        ImGui::TextWrapped("%s", m_stageEditerRuntimeMessage.c_str());
    }

    if (m_applyToStageConfirmOpen) {
        ImGui::OpenPopup("Apply To Stage - Confirm");
    }

    if (ImGui::BeginPopupModal("Apply To Stage - Confirm", &m_applyToStageConfirmOpen, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Apply selected Runtime changes to the Edit Scene.");
        ImGui::Separator();
        ImGui::Text("Target Edit Scene : %s", GetCurrentStageDebugName());
        ImGui::Text("Runtime Scene     : %s_Runtime", GetCurrentStageDebugName());
        ImGui::Text("Change Count      : 1");
        ImGui::Separator();
        ImGui::Checkbox("Apply this change", &m_applyStageLayoutSelected);
        ImGui::Text("[Modified] StageLayout.txt");
        ImGui::BulletText("Before : %s", kStageLayoutFileName);
        ImGui::BulletText("After  : %s", GetActiveStageLayoutFileName().c_str());
        ImGui::BulletText("Delta  : Runtime StageLayout file content");
        ImGui::BulletText("Source : StageEditer Runtime");
        ImGui::BulletText("Reason : Apply To Stage was explicitly confirmed");
        ImGui::Separator();

        if (ImGui::Button("Apply To Stage", ImVec2(160.0f, 0.0f))) {
            if (m_applyStageLayoutSelected) {
                std::error_code ec;
                std::filesystem::copy_file(
                    GetActiveStageLayoutFileName(),
                    kStageLayoutFileName,
                    std::filesystem::copy_options::overwrite_existing,
                    ec);
                m_stageEditerRuntimeMessage = ec
                    ? "Apply failed: StageLayout.txt was not changed."
                    : "Apply completed: selected change was written to StageLayout.txt.";
            }
            else {
                m_stageEditerRuntimeMessage = "Apply completed: no changes were selected.";
            }
            m_applyToStageConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel", ImVec2(100.0f, 0.0f))) {
            m_stageEditerRuntimeMessage = "Apply canceled: Edit Scene was not changed.";
            m_applyToStageConfirmOpen = false;
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }

    ImGui::End();
}

void GameScene::StopStageEditerRuntime()
{
    if (!m_isStageEditerRuntime) {
        return;
    }

    std::error_code ec;
    std::filesystem::remove(GetActiveStageLayoutFileName(), ec);
    StageSelection::ClearStageEditerRuntime();
    LoadingScene::RequestSceneChangeWithLoading("StageEditerScene");
}

// -----------------------------
//  StageEditer エディタモードの Play / Stop。
//  Play: GameObject 更新の凍結を解除し、Player を spawn へ戻してゲーム進行を開始する。
//  Stop: Player を spawn へスナップして再凍結する。ピース編集(BuildingManager)は保持される。
// -----------------------------
void GameScene::EnterEditorPlay()
{
    SetGameObjectUpdateEnabled(true);
    m_pauseUiState = PauseUiState::Gameplay;
    RestartStage();
}

void GameScene::SetEditorPlayOverrides(bool hasSpawn, const Vector3& spawnPos,
                                       bool hasGoal, const Vector3& goalPos)
{
    m_hasEditorSpawnOverride = hasSpawn;
    m_editorSpawnOverride = spawnPos;

    if (hasGoal) {
        m_goalPosition = goalPos;
        // マーカー(半セル幅)に「乗れば」クリアになるよう到達半径を少し広げる。
        m_goalReachRadius = std::max(m_defaultGoalReachRadius, m_buildGridSpacing * 0.25f);
    }
    else {
        m_goalPosition = m_stageGoalPosition;
        m_goalReachRadius = m_defaultGoalReachRadius;
    }

    // 目印 GameObject もマーカー位置へ合わせておく(GameView の見た目用)。
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(m_goalPosition.x, m_goalPosition.y + kStageMarkerHeight * 0.5f, m_goalPosition.z));
    }
    if (m_startMarkerObject) {
        const Vector3 s = hasSpawn ? spawnPos : m_stageSpawnPosition;
        m_startMarkerObject->GetTransform().SetPosition(
            Vector3(s.x, s.y + kStageMarkerHeight * 0.5f, s.z));
    }
}

void GameScene::MoveGoalFlagTo(const Vector3& goalPos)
{
    // 到達判定の位置も旗と同じ所にする(見た目と判定をずらさない)。
    m_goalPosition = goalPos;
    if (m_goalMarkerObject) {
        m_goalMarkerObject->GetTransform().SetPosition(
            Vector3(goalPos.x, goalPos.y + kStageMarkerHeight * 0.5f, goalPos.z));
    }
}

void GameScene::ExitEditorPlay()
{
    RestartStage();
    SetGameObjectUpdateEnabled(false);
}

void GameScene::DrawPauseAndSettingsUI()
{
    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());

    constexpr ImGuiWindowFlags shellFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(screenWidth, screenHeight), ImGuiCond_Always);
    ImGui::Begin("##PauseSettingsShell", nullptr, shellFlags);

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 max(min.x + screenWidth, min.y + screenHeight);
    drawList->AddRectFilledMultiColor(
        min,
        max,
        IM_COL32(9, 42, 62, 244),
        IM_COL32(10, 12, 31, 244),
        IM_COL32(13, 62, 110, 244),
        IM_COL32(9, 9, 24, 244));

    if (m_pauseUiState == PauseUiState::PauseMenu) {
        DrawPauseMenuUI();
    }
    else {
        DrawSettingsUI();
    }

    DrawConfirmDialogUI();
    ImGui::End();
}

void GameScene::DrawPauseMenuUI()
{
    ImGui::SetCursorPos(ImVec2(96.0f, 92.0f));
    ImGui::SetWindowFontScale(2.2f);
    ImGui::Text("PAUSE");
    ImGui::SetWindowFontScale(1.0f);

    ImGui::SetCursorPos(ImVec2(96.0f, 170.0f));
    ImGui::BeginGroup();
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24.0f, 14.0f));

    if (ImGui::Button("CONTINUE", ImVec2(330.0f, 52.0f))) {
        ResumeGameplay();
    }
    if (ImGui::Button("SETTINGS", ImVec2(330.0f, 52.0f))) {
        OpenSettings();
    }
    if (ImGui::Button("RESTART", ImVec2(330.0f, 52.0f))) {
        m_confirmDialog = PauseConfirmDialog::Restart;
    }
    if (ImGui::Button("RETURN TO TITLE", ImVec2(330.0f, 52.0f))) {
        m_confirmDialog = PauseConfirmDialog::ReturnToTitle;
    }

    ImGui::PopStyleVar(2);
    ImGui::EndGroup();
}

void GameScene::DrawSettingsUI()
{
    if (!m_hasEditingSettings) {
        OpenSettings();
    }

    ImGui::SetCursorPos(ImVec2(72.0f, 28.0f));
    ImGui::BeginGroup();
    const struct TabDef {
        SettingsTab tab;
        const char* label;
    } tabs[] = {
        { SettingsTab::Game, "GAME" },
        { SettingsTab::Audio, "AUDIO" },
        { SettingsTab::Mouse, "MOUSE" },
        { SettingsTab::KeyboardControls, "KEYBOARD CONTROLS" },
    };

    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    for (const TabDef& tab : tabs) {
        if (tab.tab != SettingsTab::Game) {
            ImGui::SameLine();
        }
        const bool selected = (m_settingsTab == tab.tab);
        if (selected) {
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.78f, 0.80f, 0.94f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.04f, 0.05f, 0.10f, 1.0f));
        }
        if (ImGui::Button(tab.label, ImVec2(tab.tab == SettingsTab::KeyboardControls ? 230.0f : 110.0f, 42.0f))) {
            m_settingsTab = tab.tab;
        }
        if (selected) {
            ImGui::PopStyleColor(2);
        }
    }
    ImGui::PopStyleVar();
    ImGui::EndGroup();

    ImGui::SetCursorPos(ImVec2(96.0f, 105.0f));
    ImGui::SetWindowFontScale(1.45f);
    ImGui::Text("%s", m_settingsTab == SettingsTab::KeyboardControls ? "KEYBOARD CONTROLS" :
        (m_settingsTab == SettingsTab::Mouse ? "MOUSE" : (m_settingsTab == SettingsTab::Audio ? "AUDIO" : "GAME")));
    ImGui::SetWindowFontScale(1.0f);

    if (m_settingsTab == SettingsTab::Mouse) {
        DrawMouseSettingsUI();
    }
    else if (m_settingsTab == SettingsTab::KeyboardControls) {
        DrawKeyboardControlsUI();
    }
    else {
        ImGui::SetCursorPos(ImVec2(120.0f, 180.0f));
        ImGui::TextDisabled("%s", kUiNoSettingsInTab);
    }

    const float screenWidth = static_cast<float>(Application::GetWidth());
    const float screenHeight = static_cast<float>(Application::GetHeight());
    ImGui::SetCursorPos(ImVec2(screenWidth - 470.0f, screenHeight - 72.0f));
    if (ImGui::Button("APPLY", ImVec2(130.0f, 44.0f))) {
        ApplyEditedSettings();
    }
    ImGui::SameLine();
    if (ImGui::Button("CANCEL", ImVec2(130.0f, 44.0f))) {
        CancelEditedSettings();
        m_pauseUiState = PauseUiState::PauseMenu;
    }
    ImGui::SameLine();
    if (ImGui::Button("BACK", ImVec2(130.0f, 44.0f))) {
        StepBackPauseUi();
    }
}

void GameScene::DrawMouseSettingsUI()
{
    ImGui::SetCursorPos(ImVec2(120.0f, 178.0f));
    ImGui::BeginChild("##MouseSettingsList", ImVec2(640.0f, 380.0f), false);

    int sensitivityX = m_editingSettings.mouseSensitivityXPercent;
    int sensitivityY = m_editingSettings.mouseSensitivityYPercent;

    ImGui::Text("Camera Sensitivity X");
    ImGui::PushItemWidth(420.0f);
    if (ImGui::SliderInt("##CameraSensitivityX", &sensitivityX, 0, 100, "%d%%")) {
        m_editingSettings.mouseSensitivityXPercent = std::clamp(sensitivityX, 0, 100);
    }
    if (ImGui::IsItemActive() || ImGui::IsItemFocused() || ImGui::IsItemHovered()) {
        m_selectedMouseSensitivityAxis = MouseSensitivityAxis::X;
    }

    ImGui::Spacing();
    ImGui::Text("Camera Sensitivity Y");
    if (ImGui::SliderInt("##CameraSensitivityY", &sensitivityY, 0, 100, "%d%%")) {
        m_editingSettings.mouseSensitivityYPercent = std::clamp(sensitivityY, 0, 100);
    }
    if (ImGui::IsItemActive() || ImGui::IsItemFocused() || ImGui::IsItemHovered()) {
        m_selectedMouseSensitivityAxis = MouseSensitivityAxis::Y;
    }

    const int sensitivityStep =
        (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true) ? 1 : 0)
        - (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true) ? 1 : 0);
    if (sensitivityStep != 0) {
        int& selectedSensitivity = (m_selectedMouseSensitivityAxis == MouseSensitivityAxis::X)
            ? m_editingSettings.mouseSensitivityXPercent
            : m_editingSettings.mouseSensitivityYPercent;
        selectedSensitivity = std::clamp(selectedSensitivity + sensitivityStep, 0, 100);
    }

    ImGui::PopItemWidth();
    ImGui::EndChild();

    ImGui::SetCursorPos(ImVec2(850.0f, 178.0f));
    ImGui::BeginChild("##MouseSettingsHelp", ImVec2(420.0f, 260.0f), false);
    ImGui::TextWrapped("%s", kUiMouseSensitivityHelp);
    ImGui::EndChild();
}

void GameScene::DrawKeyboardControlsUI()
{
    ImGui::SetCursorPos(ImVec2(110.0f, 152.0f));
    ImGui::BeginChild("##KeyboardBindings", ImVec2(760.0f, 520.0f), false);

    const InputAction actions[] = {
        InputAction::MoveForward,
        InputAction::MoveBackward,
        InputAction::MoveLeft,
        InputAction::MoveRight,
        InputAction::Jump,
        InputAction::Sprint,
        InputAction::Crouch,
        InputAction::Climb,
        InputAction::BuildWall,
        InputAction::BuildFloor,
        InputAction::BuildStair,
        InputAction::Edit,
        InputAction::ConfirmEdit,
        InputAction::ResetEdit,
        InputAction::Destroy,
        InputAction::UndoBuild,
        InputAction::Pause,
    };

    const char* lastCategory = "";
    for (InputAction action : actions) {
        const char* category = GameSettings::GetActionCategoryName(action);
        if (std::string(lastCategory) != category) {
            ImGui::Spacing();
            ImGui::SetWindowFontScale(1.35f);
            ImGui::Text("%s", category);
            ImGui::SetWindowFontScale(1.0f);
            lastCategory = category;
        }
        DrawKeyboardBindingRow(action);
    }

    ImGui::Spacing();
    if (ImGui::Button("RESET TO DEFAULT", ImVec2(220.0f, 42.0f))) {
        m_confirmDialog = PauseConfirmDialog::ResetBindings;
    }
    ImGui::EndChild();

    ImGui::SetCursorPos(ImVec2(930.0f, 180.0f));
    ImGui::BeginChild("##KeyboardHelp", ImVec2(420.0f, 300.0f), false);
    if (m_waitingForInputAction != InputAction::Count) {
        ImGui::SetWindowFontScale(1.3f);
        ImGui::Text("%s", kUiWaitingForKeyEllipsis);
        ImGui::SetWindowFontScale(1.0f);
        ImGui::TextWrapped("%s", kUiEscCancelsKeyChange);
    }
    else {
        ImGui::TextWrapped("%s", kUiKeyboardHelp);
    }
    if (!m_keyConfigMessage.empty()) {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", m_keyConfigMessage.c_str());
    }
    ImGui::EndChild();
}

void GameScene::DrawKeyboardBindingRow(InputAction action)
{
    const std::size_t index = static_cast<std::size_t>(action);
    if (index >= m_editingSettings.bindings.size()) {
        return;
    }

    ImGui::PushID(static_cast<int>(index));
    ImGui::Text("%s", GameSettings::GetActionDisplayName(action));
    ImGui::SameLine(300.0f);

    const char* label = (m_waitingForInputAction == action)
        ? kUiWaitingForKey
        : GameSettings::GetBindingDisplayName(m_editingSettings.bindings[index]);
    if (ImGui::Button(label, ImVec2(210.0f, 36.0f))) {
        BeginBindingWait(action);
    }
    ImGui::SameLine();
    if (ImGui::Button("X", ImVec2(44.0f, 36.0f))) {
        m_editingSettings.bindings[index] = InputBinding{};
        m_keyConfigMessage = std::string(GameSettings::GetActionDisplayName(action)) + kUiBindingCleared;
    }
    ImGui::PopID();
}

void GameScene::DrawConfirmDialogUI()
{
    if (m_confirmDialog == PauseConfirmDialog::None) {
        return;
    }

    ImGui::OpenPopup("CONFIRM");
    if (!ImGui::BeginPopupModal("CONFIRM", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }

    if (m_confirmDialog == PauseConfirmDialog::Restart) {
        ImGui::Text("%s", kUiRestartConfirm);
        if (ImGui::Button("YES", ImVec2(120.0f, 38.0f))) {
            m_confirmDialog = PauseConfirmDialog::None;
            ResumeGameplay();
            RestartStage();
        }
        ImGui::SameLine();
        if (ImGui::Button("NO", ImVec2(120.0f, 38.0f))) {
            m_confirmDialog = PauseConfirmDialog::None;
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ReturnToTitle) {
        ImGui::Text("%s", kUiReturnToTitleConfirm);
        if (ImGui::Button("YES", ImVec2(120.0f, 38.0f))) {
            m_confirmDialog = PauseConfirmDialog::None;
            // タイトルは重い読み込みが無いため、ロード画面を挟まず直接切り替える。
            SceneManager::RequestSceneChange("TitleScene");
        }
        ImGui::SameLine();
        if (ImGui::Button("NO", ImVec2(120.0f, 38.0f))) {
            m_confirmDialog = PauseConfirmDialog::None;
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ResetBindings) {
        ImGui::Text("%s", kUiResetBindingsConfirm);
        if (ImGui::Button("YES", ImVec2(120.0f, 38.0f))) {
            m_editingSettings = GameSettings::CreateDefaultSnapshot();
            m_keyConfigMessage = kUiBindingsReset;
            m_confirmDialog = PauseConfirmDialog::None;
        }
        ImGui::SameLine();
        if (ImGui::Button("NO", ImVec2(120.0f, 38.0f))) {
            m_confirmDialog = PauseConfirmDialog::None;
        }
    }
    else if (m_confirmDialog == PauseConfirmDialog::ReplaceBinding) {
        ImGui::Text("%s", kUiBindingConflictTitle);
        ImGui::Text(kUiBindingConflictFormat,
            GameSettings::GetBindingDisplayName(m_pendingBinding),
            GameSettings::GetActionDisplayName(m_conflictingBindingAction));
        if (ImGui::Button("REPLACE", ImVec2(120.0f, 38.0f))) {
            CommitPendingBinding(true);
        }
        ImGui::SameLine();
        if (ImGui::Button("CANCEL", ImVec2(120.0f, 38.0f))) {
            m_pendingBindingAction = InputAction::Count;
            m_conflictingBindingAction = InputAction::Count;
            m_confirmDialog = PauseConfirmDialog::None;
            m_keyConfigMessage = kUiKeyChangeCanceled;
        }
    }

    ImGui::EndPopup();
}

// -----------------------------
//  残り時間タイマーUI(画面上部中央、横約50%・縦約13%)を描画する。ゲーム本編の
//  正式UIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
// -----------------------------
// ハートの形(円2つ+下向きの三角)。size はハートの幅。
static void DrawHudHeart(ImDrawList* drawList, const ImVec2& center, float size, ImU32 color)
{
    const float radius = size * 0.28f;
    drawList->AddCircleFilled(ImVec2(center.x - size * 0.22f, center.y - size * 0.12f), radius, color);
    drawList->AddCircleFilled(ImVec2(center.x + size * 0.22f, center.y - size * 0.12f), radius, color);
    drawList->AddTriangleFilled(
        ImVec2(center.x - size * 0.5f, center.y - size * 0.02f),
        ImVec2(center.x + size * 0.5f, center.y - size * 0.02f),
        ImVec2(center.x, center.y + size * 0.45f), color);
}

// -----------------------------
//  左上のライフ表示(ハート)。残りは赤、失った分は暗く出す。
//  死因を表示している間は、いま失ったハートを点滅させて「1つ減った」ことを伝える。
// -----------------------------
void GameScene::DrawLifeUI()
{
    if (!UsesLives()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    const float heartSize = HudPx(30.0f);
    const float gap = HudPx(8.0f);
    const float pad = HudPx(8.0f);
    const float left = vpX + HudPx(kHudMargin);
    const float top = vpY + HudPx(18.0f);
    const int total = std::max(m_lifeStock, m_livesRemaining);
    const float width = total * heartSize + (total - 1) * gap;

    // 3D背景の上でも形が読めるよう、後ろに暗い帯を敷く。
    drawList->AddRectFilled(ImVec2(left - pad, top - pad), ImVec2(left + width + pad, top + heartSize + pad),
        IM_COL32(0, 0, 0, 90), HudPx(10.0f));

    const bool blinkLostHeart = m_deathFeedbackEnabled && m_deathMessageRemaining > 0.0f
        && std::fmod(ImGui::GetTime(), 0.3) < 0.15;
    for (int i = 0; i < total; ++i) {
        const ImVec2 center(left + i * (heartSize + gap) + heartSize * 0.5f, top + heartSize * 0.5f);
        ImU32 color = (i < m_livesRemaining) ? IM_COL32(235, 60, 70, 255) : IM_COL32(70, 70, 80, 200);
        if (i == m_livesRemaining && blinkLostHeart) {
            color = IM_COL32(255, 235, 235, 255);
        }
        DrawHudHeart(drawList, center, heartSize, color);
    }
}

// -----------------------------
//  やられた時の死因表示(「串刺しになって死んだ」など)。文字だけだと見落とすため、
//  画面の中央上寄りに赤い帯を敷いて大きく出し、出始めは上から少し落として目を引く。
// -----------------------------
void GameScene::DrawDeathMessageUI()
{
    if (!m_deathFeedbackEnabled || m_deathMessageRemaining <= 0.0f) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const char* text = GetDeathCauseInfo(m_lastDeathCause).message;
    const ImVec2 textSize = CalcHudTextSize(HudFont::Large, text);
    const float shownSeconds = kDeathMessageSeconds - m_deathMessageRemaining;
    const float fadeIn = std::clamp(shownSeconds / 0.12f, 0.0f, 1.0f);
    const float fadeOut = std::clamp(m_deathMessageRemaining / 0.5f, 0.0f, 1.0f);
    const float alpha = std::min(fadeIn, fadeOut);

    const float centerX = vpX + screenWidth * 0.5f;
    const float centerY = vpY + screenHeight * 0.30f - (1.0f - fadeIn) * HudPx(12.0f);
    const float padX = HudPx(28.0f);
    const float padY = HudPx(10.0f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddRectFilled(
        ImVec2(centerX - textSize.x * 0.5f - padX, centerY - textSize.y * 0.5f - padY),
        ImVec2(centerX + textSize.x * 0.5f + padX, centerY + textSize.y * 0.5f + padY),
        IM_COL32(120, 10, 20, static_cast<int>(170.0f * alpha)), HudPx(8.0f));
    DrawHudText(drawList, HudFont::Large,
        ImVec2(centerX - textSize.x * 0.5f, centerY - textSize.y * 0.5f),
        IM_COL32(255, 255, 255, static_cast<int>(255.0f * alpha)), text, true);
}

void GameScene::DrawTimerUI()
{
    if (!DoesCurrentStageUseTimeLimit()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    constexpr ImGuiWindowFlags kOverlayFlags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove
        | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing
        | ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoBackground;

    ImGui::SetNextWindowPos(
        ImVec2(vpX + screenWidth * 0.5f, vpY + screenHeight * 0.13f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    ImGui::Begin("##StageTimer", nullptr, kOverlayFlags);

    // 文字は拡大せず、そのサイズで焼いたHUDフォントで描く(にじみ防止)。
    const char* label = "TIME";
    const ImVec2 labelSize = CalcHudTextSize(HudFont::Small, label);

    char valueText[16]{};
    std::snprintf(valueText, sizeof(valueText), "%.1f", m_stageTimeRemaining);
    const ImVec2 valueSize = CalcHudTextSize(HudFont::Large, valueText);

    const float blockWidth = std::max(labelSize.x, valueSize.x);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    // 残り5秒以下は赤みを強くし、一目で残り時間が少ないと分かるようにする。
    const bool isUrgent = m_stageTimeRemaining <= 5.0f;
    const ImU32 valueColor = isUrgent ? IM_COL32(255, 90, 90, 255) : IM_COL32(255, 255, 255, 255);

    DrawHudText(drawList, HudFont::Small,
        ImVec2(origin.x + (blockWidth - labelSize.x) * 0.5f, origin.y),
        IM_COL32(200, 205, 220, 255), label, true);
    DrawHudText(drawList, HudFont::Large,
        ImVec2(origin.x + (blockWidth - valueSize.x) * 0.5f, origin.y + labelSize.y + 2.0f),
        valueColor, valueText, true);

    ImGui::Dummy(ImVec2(blockWidth, labelSize.y + valueSize.y + 4.0f));
    ImGui::End();
}

// -----------------------------
//  画面中央固定の建築カーソル(照準)を描画する。デバッグ表示ではなく正式な
//  ゲームUIのため、Debug/Releaseの両方で(GAME_ENABLE_GAME_UIが立っていれば)呼び出す。
//  cursor_01.pngは横に白(左半分)/赤(右半分)を並べたテクスチャで、UVだけを
//  切り替えて表示する(建築可能=白、不可能=赤)。色の判定は最終的な
//  IsWallPlacementAllowed()の結果をそのまま使う(Rayが何かに当たっただけでは
//  白にしない)。
// -----------------------------
void GameScene::DrawBuildCursor()
{
    if (!m_cursorTextureReady) {
        return;
    }

    const bool placeable = IsCurrentCursorPlacementValid();

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);
    const ImVec2 center(vpX + screenWidth * 0.5f, vpY + screenHeight * 0.5f);

    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(center.x - kCursorHalfSize, center.y - kCursorHalfSize);
    const ImVec2 bottomRight(center.x + kCursorHalfSize, center.y + kCursorHalfSize);

    // 左半分(U:0.0-0.5)が建築可能(白)、右半分(U:0.5-1.0)が建築不可(赤)。
    const ImVec2 uvMin = placeable ? ImVec2(0.0f, 0.0f) : ImVec2(0.5f, 0.0f);
    const ImVec2 uvMax = placeable ? ImVec2(0.5f, 1.0f) : ImVec2(1.0f, 1.0f);

    ImGui::GetForegroundDrawList()->AddImage(
        static_cast<ImTextureID>(m_cursorTexture.GetSRV()),
        topLeft,
        bottomRight,
        uvMin,
        uvMax);
}

// -----------------------------
//  カーソルが編集可能なピースを指している間、編集キーの札(キーキャップ+「編集」)を
//  照準の上に表示する。キーはキー設定の現在の割り当てを出す。
//  デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
//  対象の探索はTryBeginWallEditと同じFindEditablePieceUnderCursor()を使うため、
//  この案内が出ている時は必ず編集キーで実際に編集を開始できる。
// -----------------------------
void GameScene::DrawEditPrompt()
{
    if (m_isWallEditMode) {
        // 編集中は編集オーバーレイ自体が表示されるため、開始案内は出さない。
        return;
    }

    if (!FindEditablePieceUnderCursor()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const HudKeyChip chip{ GetHudKeyLabel(GameSettings::GetInstance().GetBinding(InputAction::Edit)), kHudTextEdit };
    const float width = CalcHudKeyChipWidth(chip);
    // カーソル本体(半径18px)と重ならないよう、照準の上へ表示する。
    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(
        vpX + (screenWidth - width) * 0.5f,
        vpY + screenHeight * 0.5f - kCursorHalfSize - HudPx(8.0f) - HudPx(kHudChipHeight));
    DrawHudKeyChip(ImGui::GetForegroundDrawList(), topLeft, chip);
}

// -----------------------------
//  カーソルが破壊可能なピースを指している間、破壊キーの札(キーキャップ+「こわす」)を
//  照準の下に表示する。キーはキー設定の現在の割り当てを出す。
//  デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
//  対象の探索はTryDestroyPieceUnderCursorと同じFindDestructiblePieceUnderCursor()を
//  使うため、この案内が出ている時は必ず破壊キーで実際に破壊できる。
// -----------------------------
void GameScene::DrawDestroyPrompt()
{
    if (m_isWallEditMode) {
        // 編集中は破壊キーを受け付けないため、案内も出さない。
        return;
    }

    if (!FindDestructiblePieceUnderCursor()) {
        return;
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const HudKeyChip chip{
        GetHudKeyLabel(GameSettings::GetInstance().GetBinding(InputAction::Destroy)),
        kHudTextDestroy,
        IM_COL32(255, 150, 150, 255) };
    const float width = CalcHudKeyChipWidth(chip);
    // 編集の札(照準の上)と重ならないよう、照準の下へ表示する。
    constexpr float kCursorHalfSize = 18.0f;
    const ImVec2 topLeft(
        vpX + (screenWidth - width) * 0.5f,
        vpY + screenHeight * 0.5f + kCursorHalfSize + HudPx(8.0f));
    DrawHudKeyChip(ImGui::GetForegroundDrawList(), topLeft, chip);
}

// -----------------------------
//  画面下中央の操作ガイド。通常/建築中/編集中で「今押すと意味のあるキー」だけを出す。
//  キー名はキー設定の現在の割り当て(GameSettings)から作るため、キーを変えればガイドも変わる。
// -----------------------------
void GameScene::DrawControlGuide(float buildBarLeft)
{
    auto& settings = GameSettings::GetInstance();
    const auto keyOf = [&settings](InputAction action) {
        return GetHudKeyLabel(settings.GetBinding(action));
    };

    std::vector<HudKeyChip> chips;
    if (m_isWallEditMode) {
        // 編集中: 押したままマスをなぞって選び、離すと確定する(UpdateWallEditSystem)。
        chips.push_back({ keyOf(InputAction::ConfirmEdit), kHudTextSelectCells });
        chips.push_back({ keyOf(InputAction::ResetEdit), kHudTextResetEdit });
        chips.push_back({ keyOf(InputAction::Edit), kHudTextQuit });
    }
    else if (m_isBuildingMode) {
        chips.push_back({ keyOf(InputAction::ConfirmEdit), kHudTextPlace });
        if (!m_isCreateStageMode) {
            // 建築中と同じ種類の建築キーをもう一度押すと建築をやめる(UpdateBuildingSystem の toggleBuildPiece)。
            InputAction pieceAction = InputAction::BuildWall;
            if (m_buildPieceMode == BuildPieceMode::EditableFloor) {
                pieceAction = InputAction::BuildFloor;
            }
            else if (m_buildPieceMode == BuildPieceMode::PlainStairs) {
                pieceAction = InputAction::BuildStair;
            }
            chips.push_back({ keyOf(pieceAction), kHudTextQuit });
        }
        chips.push_back({ keyOf(InputAction::UndoBuild), kHudTextUndo });
    }
    else {
        chips.push_back({ keyOf(InputAction::Jump), kHudTextJump });
        chips.push_back({ keyOf(InputAction::Sprint), kHudTextDash });
    }

    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    const float rowWidth = CalcHudKeyChipRowWidth(chips);
    const float margin = HudPx(kHudMargin);
    float left = vpX + (screenWidth - rowWidth) * 0.5f;
    // エディタの小さいGameView等で右下の建築バーと重なる時は、バーの左側へ寄せる。
    left = std::min(left, buildBarLeft - HudPx(16.0f) - rowWidth);
    left = std::max(left, vpX + margin);
    const float top = vpY + screenHeight - margin - HudPx(kHudChipHeight);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    float x = left;
    for (const HudKeyChip& chip : chips) {
        x += DrawHudKeyChip(drawList, ImVec2(x, top), chip) + HudPx(kHudChipGap);
    }
    drawList->PopClipRect();
}

// -----------------------------
//  画面右下の建築バー(壁/床/階段)。建築中の種類を青く強調し、まだ1度も置いていない種類は
//  暗く出す(キーキャップは押せることが分かるよう常に明るく出す)。戻り値はバーの左端X。
// -----------------------------
float GameScene::DrawBuildBar()
{
    float vpX, vpY, screenWidth, screenHeight;
    GetGameUiViewport(vpX, vpY, screenWidth, screenHeight);

    struct BuildSlot
    {
        InputAction action;
        BuildPieceMode mode;
        const char* name;
    };
    // 並びは m_hasPlacedBuildPiece の添字(0=壁/1=床/2=階段)と一致させる。
    const BuildSlot slots[] = {
        { InputAction::BuildWall, BuildPieceMode::EditableWall, kHudTextWall },
        { InputAction::BuildFloor, BuildPieceMode::EditableFloor, kHudTextFloor },
        { InputAction::BuildStair, BuildPieceMode::PlainStairs, kHudTextStairs },
    };

    const float slotSize = HudPx(kHudSlotSize);
    const float slotGap = HudPx(kHudSlotGap);
    const float margin = HudPx(kHudMargin);
    const float barWidth = slotSize * 3.0f + slotGap * 2.0f;
    const float left = std::floor(vpX + screenWidth - margin - barWidth);
    const float top = std::floor(vpY + screenHeight - margin - slotSize);
    const float scale = ImGuiSystem::GetHudScale();
    const float lineThickness = std::max(1.5f, std::round(2.0f * scale));

    auto& settings = GameSettings::GetInstance();
    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->PushClipRect(ImVec2(vpX, vpY), ImVec2(vpX + screenWidth, vpY + screenHeight), true);
    for (int i = 0; i < 3; ++i) {
        const BuildSlot& slot = slots[i];
        const ImVec2 p0(left + static_cast<float>(i) * (slotSize + slotGap), top);
        const ImVec2 p1(p0.x + slotSize, p0.y + slotSize);
        const bool selected = m_isBuildingMode && !m_isWallEditMode && m_buildPieceMode == slot.mode;
        const bool bright = selected || m_hasPlacedBuildPiece[static_cast<std::size_t>(i)];
        const ImU32 contentColor = IM_COL32(255, 255, 255, bright ? 255 : 110);

        drawList->AddRectFilled(p0, p1, selected ? IM_COL32(28, 104, 210, 215) : IM_COL32(10, 12, 18, 175), HudPx(8.0f));
        if (selected) {
            drawList->AddRect(p0, p1, IM_COL32(150, 205, 255, 255), HudPx(8.0f), 0, HudPx(3.0f));
        }
        else {
            drawList->AddRect(p0, p1, IM_COL32(255, 255, 255, bright ? 90 : 45), HudPx(8.0f), 0, std::max(1.0f, HudPx(1.5f)));
        }

        // 種類のアイコン(線画)。スロットの上側40%の高さを中心にする。
        const ImVec2 c(std::floor(p0.x + slotSize * 0.5f), std::floor(p0.y + slotSize * 0.40f));
        if (slot.mode == BuildPieceMode::EditableWall) {
            // 壁: 3x3の編集マスを表す格子
            const float halfW = std::round(11.0f * scale);
            const float halfH = std::round(13.0f * scale);
            drawList->AddRect(ImVec2(c.x - halfW, c.y - halfH), ImVec2(c.x + halfW, c.y + halfH), contentColor, 0.0f, 0, lineThickness);
            for (int k = 1; k <= 2; ++k) {
                const float gx = std::round(c.x - halfW + 2.0f * halfW * static_cast<float>(k) / 3.0f);
                const float gy = std::round(c.y - halfH + 2.0f * halfH * static_cast<float>(k) / 3.0f);
                drawList->AddLine(ImVec2(gx, c.y - halfH), ImVec2(gx, c.y + halfH), contentColor, 1.0f);
                drawList->AddLine(ImVec2(c.x - halfW, gy), ImVec2(c.x + halfW, gy), contentColor, 1.0f);
            }
        }
        else if (slot.mode == BuildPieceMode::EditableFloor) {
            // 床: 斜め上から見た板
            drawList->AddQuad(
                ImVec2(c.x - 15.0f * scale, c.y + 7.0f * scale), ImVec2(c.x - 6.0f * scale, c.y - 7.0f * scale),
                ImVec2(c.x + 15.0f * scale, c.y - 7.0f * scale), ImVec2(c.x + 6.0f * scale, c.y + 7.0f * scale),
                contentColor, lineThickness);
        }
        else {
            // 階段: 3段の段差
            const ImVec2 points[] = {
                ImVec2(c.x - 14.0f * scale, c.y + 12.0f * scale), ImVec2(c.x - 14.0f * scale, c.y + 4.0f * scale),
                ImVec2(c.x - 5.0f * scale, c.y + 4.0f * scale), ImVec2(c.x - 5.0f * scale, c.y - 4.0f * scale),
                ImVec2(c.x + 4.0f * scale, c.y - 4.0f * scale), ImVec2(c.x + 4.0f * scale, c.y - 12.0f * scale),
                ImVec2(c.x + 14.0f * scale, c.y - 12.0f * scale), ImVec2(c.x + 14.0f * scale, c.y + 12.0f * scale),
            };
            drawList->AddPolyline(points, static_cast<int>(std::size(points)), contentColor, ImDrawFlags_Closed, lineThickness);
        }

        // 種類名(スロットの下側)
        const ImVec2 nameSize = CalcHudTextSize(HudFont::Small, slot.name);
        DrawHudText(drawList, HudFont::Small,
            ImVec2(p0.x + (slotSize - nameSize.x) * 0.5f, p1.y - HudPx(4.0f) - nameSize.y),
            contentColor, slot.name, false);

        // キーキャップ(左上の角に重ねる)
        DrawHudKeyCap(drawList, ImVec2(p0.x - HudPx(6.0f), p0.y - HudPx(9.0f)), HudPx(22.0f),
            GetHudKeyLabel(settings.GetBinding(slot.action)));
    }
    drawList->PopClipRect();
    return left - HudPx(6.0f);
}

// -----------------------------
//  行動誘導ピラー用: 次の目的地(角の中継地点 → 最後はゴール)が画面内に見えている間は
//  何も描かず、見えていない間だけ画面端にその方向の矢印を出す(常時表示にすると
//  資料の「配置から行動を想像させる」意図から外れるため最小限にする)。
//  ビュー空間(アフィン変換のみ)のXY符号を使うため、カメラの背後でも
//  射影のw反転に振り回されず安定して矢印の向きを求められる。
// -----------------------------
void GameScene::DrawGoalArrow() const
{
    if (!DoesCurrentStageUseGoal()) {
        return;
    }
#if GAME_ENABLE_DEBUG_UI
    if (m_debugHideGuideArrow) {
        return;
    }
#endif

    float vpX, vpY, vpW, vpH;
    Matrix4x4 view, projection;
    GetPickViewport(vpX, vpY, vpW, vpH, view, projection);
    if (vpW <= 1.0f || vpH <= 1.0f) {
        return;
    }

    const Vector3 target = GetGuideTargetPosition();
    // 目的地のすぐそば(足元に見えている)なら矢印は出さない。
    if (m_playerObject) {
        Vector3 toTarget = target - m_playerObject->GetTransform().GetPosition();
        toTarget.y = 0.0f;
        const float nearDistance = std::max(1.0f, m_buildGridSpacing) * 1.5f;
        if (toTarget.LengthSquared() <= nearDistance * nearDistance) {
            return;
        }
    }
    const Vector3 goalTop(target.x, target.y + kStageMarkerHeight * 0.5f, target.z);
    const Vector3 viewPos = Vector3::Transform(goalTop, view);

    const DirectX::XMVECTOR projected = DirectX::XMVector3Project(
        DirectX::XMVectorSet(goalTop.x, goalTop.y, goalTop.z, 1.0f),
        0.0f, 0.0f, vpW, vpH, 0.0f, 1.0f, projection, view, DirectX::XMMatrixIdentity());
    Vector3 screenPos{};
    DirectX::XMStoreFloat3(&screenPos, projected);

    // 画面内に少しでも映っていれば出さない(端ぎりぎりで目印と矢印が同時に出ないように)。
    constexpr float kOnScreenMargin = 0.0f;
    if (viewPos.z > 0.0f
        && screenPos.x >= kOnScreenMargin && screenPos.x <= vpW - kOnScreenMargin
        && screenPos.y >= kOnScreenMargin && screenPos.y <= vpH - kOnScreenMargin) {
        // ゴール目印自体が画面内に見えている。矢印は不要。
        return;
    }

    // ビュー空間のXYを、射影行列のスケールとビューポートサイズで画面上の方向へ直す。
    // (x_px ∝ viewPos.x * P11 * vpW / y_px ∝ -viewPos.y * P22 * vpH。Yは画面が下向きなので反転)
    // 通常はアスペクトが打ち消し合って viewPos.xy とほぼ同じ向きになるが、
    // GameViewのパネル比と射影のアスペクトがずれても正しく向くよう明示的に掛ける。
    //
    // カメラ背後(viewPos.z < 0)でも左右反転してはいけない。
    // 反転が要るのは透視除算(w<0で像が原点対称に反転する)を経た射影座標であって、
    // 除算前のビュー空間座標ではない。ビュー空間では「右後ろにある目的地」は
    // viewPos.x > 0 のままで、右へ回れば正対する = 矢印も右を指すのが正しい。
    // 以前はここで反転していたため、目的地が背後にある間だけ矢印が真逆を指していた。
    float dx = viewPos.x * projection._11 * vpW;
    float dy = -viewPos.y * projection._22 * vpH;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0.0001f) {
        dx = 0.0f;
        dy = -1.0f;
        len = 1.0f;
    }
    dx /= len;
    dy /= len;

    // 表示中は3秒に1回、「消える→出る」を3回繰り返して点滅させる(目に留まりやすくする)。
    // 周期の最後の kBlinkCount × kBlinkStepSeconds 秒が点滅区間で、各ステップの前半だけ消す。
    // 一度隠れてから再び出た時は、出た瞬間から数え直す(出た直後に点滅しないように)。
    // 「隠れていたか」は、最後に描いてから 0.5 秒以上空いたかで判定する。
    // (フレーム番号や 0.1 秒で判定すると、FPS が落ちた時やスクリーンショットを撮った
    //  フレームで「隠れた」と誤判定して周期が毎回リセットされ、点滅しなかった)
    constexpr double kBlinkPeriodSeconds = 3.0;
    constexpr int kBlinkCount = 3;
    constexpr double kBlinkStepSeconds = 0.3;   // 1回の点滅(消える0.15秒 + 出る0.15秒)
    constexpr double kBlinkOffSeconds = 0.15;
    constexpr double kHiddenResetSeconds = 0.5;
    const double now = ImGui::GetTime();
    if (m_guideArrowLastDrawAt < 0.0 || now - m_guideArrowLastDrawAt > kHiddenResetSeconds) {
        m_guideArrowShownAt = now;
    }
    m_guideArrowLastDrawAt = now;
    const double phase = std::fmod(now - m_guideArrowShownAt, kBlinkPeriodSeconds);
    const double blinkStart = kBlinkPeriodSeconds - kBlinkStepSeconds * kBlinkCount;
    if (phase >= blinkStart && std::fmod(phase - blinkStart, kBlinkStepSeconds) < kBlinkOffSeconds) {
        return;
    }

    const ImVec2 center(vpX + vpW * 0.5f, vpY + vpH * 0.5f);
    constexpr float kEdgeMargin = 76.0f;
    const float halfW = std::max(1.0f, vpW * 0.5f - kEdgeMargin);
    const float halfH = std::max(1.0f, vpH * 0.5f - kEdgeMargin);
    constexpr float kHuge = 1.0e6f;
    const float scale = std::min(
        (std::abs(dx) > 0.0001f) ? halfW / std::abs(dx) : kHuge,
        (std::abs(dy) > 0.0001f) ? halfH / std::abs(dy) : kHuge);
    const ImVec2 arrowPos(center.x + dx * scale, center.y + dy * scale);

    constexpr float kArrowHalfLen = 27.0f;
    constexpr float kArrowHalfWide = 17.0f;
    const ImVec2 tip(arrowPos.x + dx * kArrowHalfLen, arrowPos.y + dy * kArrowHalfLen);
    const ImVec2 baseCenter(arrowPos.x - dx * kArrowHalfLen, arrowPos.y - dy * kArrowHalfLen);
    const ImVec2 perp(-dy * kArrowHalfWide, dx * kArrowHalfWide);
    const ImVec2 baseL(baseCenter.x + perp.x, baseCenter.y + perp.y);
    const ImVec2 baseR(baseCenter.x - perp.x, baseCenter.y - perp.y);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();
    drawList->AddTriangleFilled(tip, baseL, baseR, IM_COL32(242, 204, 38, 235));
    drawList->AddTriangle(tip, baseL, baseR, IM_COL32(40, 30, 0, 200), 2.5f);
}

#pragma endregion
#endif

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  Draw処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Draw

// -----------------------------
//  GameScene用DebugUIを描画する。
// -----------------------------
void GameScene::DrawDebugWindow()
{
    // GameSceneの最小状態を確認するためのDebugUI。
    ImGui::Begin("\xE3\x82\xB2\xE3\x83\xBC\xE3\x83\xA0\xE3\x82\xB7\xE3\x83\xBC\xE3\x83\xB3");
    ImGui::Text("GameObject\xE6\x95\xB0: %d", static_cast<int>(GetGameObjectCount()));
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC: %s", m_playerObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2: %s", m_groundObject ? "OK" : "NG");
    ImGui::Text("\xE5\x9C\xB0\xE9\x9D\xA2\xE6\x8E\xA5\xE5\x9C\xB0: %s",
        (m_playerGroundCollisionComponent && m_playerGroundCollisionComponent->IsGrounded()) ? "ON" : "OFF");
    if (m_playerObject) {
        const Vector3 playerPosition = m_playerObject->GetTransform().GetPosition();
        ImGui::Text("Player Pos: %.1f, %.1f, %.1f",
            playerPosition.x,
            playerPosition.y,
            playerPosition.z);
    }
    ImGui::Text("Building Collision: %s",
        (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
    const char* gameStateNames[] = { "Title", "Playing", "Clear", "GameOver" };
    ImGui::Text("Stage: %s", GetCurrentStageDebugName());
    ImGui::Text("Goal: %s / Time Limit: %s",
        DoesCurrentStageUseGoal() ? "ON" : "OFF",
        DoesCurrentStageUseTimeLimit() ? "ON" : "OFF");
    ImGui::Text("Game State: %s", gameStateNames[static_cast<int>(m_gameState)]);
    ImGui::Text("Live Grid Size: %.1f / Wall Thickness: %.1f", m_buildGridSpacing, m_wallThickness);
    ImGui::Text("Player Collision Height: %.1f / Doorway(Live): %.1f",
        m_playerCollisionHeight,
        m_buildGridSpacing * 7.0f / 12.0f);
    if (ImGui::Checkbox("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE8\xA1\xA8\xE7\xA4\xBA", &m_isBuildGridVisible)) {
        if (m_buildGridRenderComponent) {
            m_buildGridRenderComponent->SetVisible(m_isBuildGridVisible);
        }
    }
    ImGui::Text("Animation State: %s",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetCurrentStateName() : "None");
    ImGui::Text("Animation Ready: %s",
        (m_playerAnimationComponent && m_playerAnimationComponent->IsAnimationReady()) ? "ON" : "OFF");
    ImGui::Text("Animation Clips: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetLoadedClipCount() : 0);
    ImGui::Text("Skin Vertices: %d",
        m_playerAnimationComponent ? m_playerAnimationComponent->GetSkinnedVertexCount() : 0);
    ImGui::Text("\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD" "Camera: %s", CameraManager::GetActiveCameraName().c_str());
    if (ImGui::Button("Save Debug Values")) {
        SaveDebugSettings();
    }
    ImGui::SameLine();
    if (ImGui::Button("Load Debug Values")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
        }
    }
#if GAME_ENABLE_DEBUG_CAMERA
    ImGui::Text("DebugFreeCamera\xE4\xBD\xBF\xE7\x94\xA8\xE4\xB8\xAD: %s", m_isDebugFreeCameraActive ? "ON" : "OFF");
#endif
    if (ImGui::Button("Test Loading -> GameScene")) {
        // LoadingSceneを経由したGameScene再生成を検証する。
        LoadingScene::RequestSceneChangeWithLoading("GameScene");
    }

    if (ImGui::CollapsingHeader("Shadow")) {
        ShadowMap::Settings& shadow = ShadowMap::GetSettings();
        ImGui::Checkbox("Enabled##Shadow", &shadow.enabled);

        int mapSizeIndex = (shadow.mapSize >= 4096) ? 2 : (shadow.mapSize >= 2048) ? 1 : 0;
        const char* mapSizeLabels[] = { "1024", "2048", "4096" };
        if (ImGui::Combo("Map Size##Shadow", &mapSizeIndex, mapSizeLabels, 3)) {
            shadow.mapSize = (mapSizeIndex == 2) ? 4096 : (mapSizeIndex == 1) ? 2048 : 1024;
        }

        ImGui::SliderFloat("Half Extent##Shadow", &shadow.halfExtent, 100.0f, 3000.0f);
        ImGui::SliderFloat("Depth Bias##Shadow", &shadow.depthBias, 0.0f, 0.01f, "%.5f");
        ImGui::SliderFloat("Slope Bias##Shadow", &shadow.slopeBias, 0.0f, 10.0f);
        ImGui::SliderFloat("Normal Offset##Shadow", &shadow.normalOffset, 0.0f, 10.0f);
        ImGui::SliderFloat("Strength##Shadow", &shadow.strength, 0.0f, 1.0f);
        ImGui::SliderFloat("Edge Fade##Shadow", &shadow.edgeFade, 0.0f, 1.0f);

        if (ShadowMap::GetSRV()) {
            ImGui::Text("Shadow Map Preview:");
            ImGui::Image(reinterpret_cast<ImTextureID>(ShadowMap::GetSRV()), ImVec2(200.0f, 200.0f));
        }

        if (ImGui::Button("Save##Shadow")) {
            SaveDebugSettings();
        }
    }

    ImGui::End();
}

void GameScene::DrawPlayerInformationWindow()
{
    ImGui::Begin("Player Information");
    DrawPlayerParametersEditor();
    ImGui::End();
}
#endif // GAME_ENABLE_DEBUG_UI (Player Information ウィンドウは Debug/Develop 限定)

// -----------------------------
//  プレイヤーのデバッグ調整 UI 本体。Begin/End は呼び出し側で行う。
//  Player Information ウィンドウ(Debug 限定)と StageEditer の Inspector
//  (全構成でコンパイル)で共用するため、この関数はガード外に置く。
// -----------------------------
namespace
{
// ImGui のラベルは英語のままにして、説明だけ日本語のツールチップで出す
// (9/18 依頼者指定「英語で何が書いてあるか分からない」)。
// ソースは UTF-8 BOM 付きなので u8"" を char* として渡す。
inline const char* U8(const char8_t* s) { return reinterpret_cast<const char*>(s); }

// 直前に描いた項目にマウスを載せている間、日本語の説明を出す。
void ItemTooltipJa(const char8_t* text)
{
    if (!ImGui::IsItemHovered()) {
        return;
    }
    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 26.0f);
    ImGui::TextUnformatted(U8(text));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

// 見出し + スライダー + 直接入力の3つに同じ説明を付ける時に使う。
void LabelWithTooltipJa(const char* label, const char8_t* text)
{
    ImGui::TextUnformatted(label);
    ItemTooltipJa(text);
}
}

void GameScene::DrawPlayerParametersEditor()
{
    if (!m_playerObject) {
        ImGui::Text("Player: None");
        return;
    }

    TransformComponent& transform = m_playerObject->GetTransform();

    // ツールチップに気づいてもらえないと意味がないので、入口に一行だけ出しておく。
    ImGui::TextDisabled(U8(u8"? 項目にマウスを載せると日本語の説明が出ます"));

    if (ImGui::CollapsingHeader("PRS", ImGuiTreeNodeFlags_DefaultOpen)) {
        Vector3 position = transform.GetPosition();
        Vector3 rotation = transform.GetRotation();
        Vector3 scale = transform.GetScale();

        float positionValues[3] = { position.x, position.y, position.z };
        float rotationValues[3] = {
            RadiansToDegrees(rotation.x),
            RadiansToDegrees(rotation.y),
            RadiansToDegrees(rotation.z)
        };
        float scaleValues[3] = { scale.x, scale.y, scale.z };

        if (ImGui::DragFloat3("Position", positionValues, 1.0f, -1000.0f, 1000.0f)) {
            transform.SetPosition(Vector3(positionValues[0], positionValues[1], positionValues[2]));
        }
        ItemTooltipJa(u8"キャラの座標(X / Y / Z)。Y は足元の高さ。");
        if (ImGui::DragFloat3("Rotation", rotationValues, 1.0f, -360.0f, 360.0f)) {
            transform.SetRotation(Vector3(
                DegreesToRadians(rotationValues[0]),
                DegreesToRadians(rotationValues[1]),
                DegreesToRadians(rotationValues[2])));
        }
        if (ImGui::DragFloat3("Scale", scaleValues, 0.1f, 0.01f, 100.0f)) {
            transform.SetScale(Vector3(scaleValues[0], scaleValues[1], scaleValues[2]));
        }
        ItemTooltipJa(u8"モデルの表示倍率。当たり判定の大きさは Collision 欄で別に決まる。");

        if (ImGui::Button("Save PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->SaveCurrentTransformToFile();
        }
        ItemTooltipJa(u8"今の 位置 / 回転 / 大きさ を PlayerPRSSettings.txt に保存する。");
        ImGui::SameLine();
        if (ImGui::Button("Load PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->LoadTransformFromFileIfExists();
        }
        ItemTooltipJa(u8"保存してある 位置 / 回転 / 大きさ を読み込む。");
        ImGui::SameLine();
        if (ImGui::Button("Reset PRS") && m_playerTransformDebugComponent) {
            m_playerTransformDebugComponent->ResetTransformToInitialValue();
        }
        ItemTooltipJa(u8"位置 / 回転 / 大きさ を初期値へ戻す。");
    }

    if (ImGui::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Move Speed", &m_playerMoveSpeed, 1.0f, 600.0f);
        ItemTooltipJa(u8"歩く速さ(1 秒あたりの移動量)。");
        changed |= ImGui::SliderFloat("Sprint Speed", &m_playerSprintSpeed, 1.0f, 900.0f);
        ItemTooltipJa(u8"ダッシュ(Shift)中の速さ。歩く速さより遅くはできない。");
        changed |= ImGui::SliderFloat("Yaw Follow Deadzone", &m_playerYawFollowDeadzoneDegrees, 0.0f, 180.0f, "%.1f deg");
        ItemTooltipJa(
            u8"カメラの向きと移動方向の角度差がこの範囲の間は、キャラの向きを変えない「遊び」。"
            u8"大きくするほど、細かい方向転換でキャラが向き直らなくなる。");
        changed |= ImGui::SliderFloat("Yaw Follow Turn Speed", &m_playerYawFollowTurnSpeedDegrees, 30.0f, 1440.0f, "%.1f deg/s");
        ItemTooltipJa(u8"遊びを超えた時に、キャラが目標の向きへ回る速さ(1 秒あたりの角度)。");
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Mouse Sensitivity", &m_tpsMouseSensitivity, 0.0001f, 0.02f, "%.4f");
        ItemTooltipJa(u8"マウスを動かした時のカメラの回りやすさ。");
        changed |= ImGui::SliderFloat("Camera Distance", &m_tpsCameraDistance, 60.0f, 500.0f);
        ItemTooltipJa(
            u8"カメラをキャラからどれだけ離すか(最大距離)。"
            u8"建築や壁に当たると自動で縮む。建築の照準はカメラ位置から撃つので、この値で狙いも変わる。");
        changed |= ImGui::SliderFloat("Camera Height", &m_tpsCameraTargetHeight, 10.0f, 160.0f);
        ItemTooltipJa(u8"カメラが見る注視点の高さ(足元からの高さ)。");

        // マウスを動かさずにCamera Yawだけを直接操作できるデバッグ用スライダー。
        // 値は保存しない(その場でCameraへ書き込むだけの、いじり用のライブ値)。
        // Yaw Follow(Movement欄)の遊び/追従の検証に、WASD入力と組み合わせて使う想定。
        if (m_tpsCamera) {
            float cameraYawDegrees = RadiansToDegrees(m_tpsCamera->GetYaw());
            if (ImGui::SliderFloat("Camera Yaw (Debug)", &cameraYawDegrees, -180.0f, 180.0f, "%.1f deg")) {
                m_tpsCamera->SetYaw(DegreesToRadians(cameraYawDegrees));
            }
            ItemTooltipJa(
                u8"マウスを動かさずにカメラの向きだけを変える検証用。この値は保存しない。");
        }

        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Jump", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        changed |= ImGui::SliderFloat("Jump Power", &m_playerJumpPower, 0.0f, 1200.0f);
        ItemTooltipJa(
            u8"ジャンプした瞬間の上向きの速さ。跳べる高さは この値 と Gravity で決まる"
            u8"(今の設定で頂点は約 90 = 1 マス分)。");
        changed |= ImGui::SliderFloat("Gravity", &m_playerGravity, 0.0f, 2400.0f);
        ItemTooltipJa(u8"1 秒あたりに加わる下向きの速さ。大きいほど早く落ちる。");
        if (changed) {
            ApplyPlayerDebugParameters();
        }
    }

    if (ImGui::CollapsingHeader("Collision", ImGuiTreeNodeFlags_DefaultOpen)) {
        bool changed = false;
        constexpr const char8_t* kRadiusTip =
            u8"体の当たり判定の半径。壁や建築にぶつかる体の太さ。既定は 18。";
        constexpr const char8_t* kHeightTip =
            u8"体の当たり判定の高さ(足元から)。既定は 40。"
            u8"見た目の身長は約 55 なので、頭の 15 ぶんは体の判定に入っていない。"
            u8"その差は Visual Height Line Visible で見える。";
        constexpr const char8_t* kMarginTip =
            u8"足場判定の余裕。床や階段の縁から、これだけ外へはみ出しても立っていられる。"
            u8"小さくするほど縁で落ちやすくなる。既定は 18。"
            u8"編集で開けた 1 マスの穴(45)で落ちる範囲は「45 - この値 x 2」。"
            u8"Foot Support Circle Visible で足元に緑の円として見える。";
        constexpr const char8_t* kStepUpTip =
            u8"階段を歩いて登れる段差の上限。直近で接地していた面から見て、"
            u8"これより高い踏み面へは歩いて入れない(地面からジャンプしただけでは"
            u8"階段の上に乗れない)。既定は 30。"
            u8"Ground / Step Line Visible のピンクの線がこの高さ。";

        changed |= ImGui::SliderFloat("Collision Radius", &m_playerCollisionRadius, 1.0f, 120.0f);
        ItemTooltipJa(kRadiusTip);
        changed |= ImGui::SliderFloat("Collision Height", &m_playerCollisionHeight, 1.0f, 300.0f);
        ItemTooltipJa(kHeightTip);

        // 調整用の値は「スライダー」と「直接入力」の2段で出す(9/17 依頼者指定)。
        ImGui::Separator();
        LabelWithTooltipJa("Foot Support Margin", kMarginTip);
        changed |= ImGui::SliderFloat("##FootSupportMarginSlider", &m_playerFootSupportMargin, 0.0f, 45.0f, "%.1f");
        ItemTooltipJa(kMarginTip);
        changed |= ImGui::InputFloat("##FootSupportMarginInput", &m_playerFootSupportMargin, 1.0f, 5.0f, "%.1f");
        ItemTooltipJa(kMarginTip);
        LabelWithTooltipJa("Stairs Step Up Height", kStepUpTip);
        changed |= ImGui::SliderFloat("##StairsStepUpSlider", &m_playerStairsStepUpHeight, 0.0f, 90.0f, "%.1f");
        ItemTooltipJa(kStepUpTip);
        changed |= ImGui::InputFloat("##StairsStepUpInput", &m_playerStairsStepUpHeight, 1.0f, 5.0f, "%.1f");
        ItemTooltipJa(kStepUpTip);

        ImGui::Separator();
        changed |= ImGui::Checkbox("Collision Visible", &m_showPlayerCollision);
        ItemTooltipJa(u8"体の当たり判定(半径 x 高さ)を黄色い半透明のカプセルで表示する。");
        changed |= ImGui::Checkbox("Foot Support Circle Visible", &m_showPlayerSupportCircle);
        ItemTooltipJa(
            u8"足場判定の円を、足元に緑の円盤で表示する。半径は上の Foot Support Margin。"
            u8"床や階段の縁からどれだけはみ出して立てるかが目で見える。");
        changed |= ImGui::Checkbox("Head Circle Visible", &m_showPlayerHeadCircle);
        ItemTooltipJa(
            u8"頭の円を水色の球で表示する(半径 10・足元から 55)。"
            u8"床の板に頭をぶつける判定だけに使う専用の円で、体の当たり判定とは別。");
        changed |= ImGui::Checkbox("Visual Height Line Visible", &m_showPlayerVisualHeightLine);
        ItemTooltipJa(
            u8"高さの基準線を 2 本出す。オレンジ = 見た目の身長 55、"
            u8"うすいオレンジ = 体の当たり判定の上端 40。"
            u8"この 2 本の差が「見た目では当たっているのに通り抜ける」原因。");
        changed |= ImGui::Checkbox("Ground / Step Line Visible", &m_showPlayerStepLine);
        ItemTooltipJa(
            u8"高さの基準線を 2 本出す。紫 = 直近で接地していた面、"
            u8"ピンク = 歩いて登れる段差の上限(接地面 + Stairs Step Up Height)。"
            u8"ピンクの線が階段の斜面と交わる所が「ここまでは歩いて乗れる」の境目。"
            u8"線は隣のマスまで届く 1 マス分の大きさで描く。");
        if (changed) {
            ApplyPlayerDebugParameters();
        }
        ImGui::Text("Building Collision: %s",
            (m_playerBuildingCollisionComponent && m_playerBuildingCollisionComponent->WasResolvedLastFrame()) ? "ON" : "OFF");
        ItemTooltipJa(u8"このフレームで建築に当たって押し戻されたかどうか。");

        // 比較用: すでに詰め終わっていて、コードに直書きしている値をここに全部出す
        // (9/17 依頼者指定「調整済みの数値は Inspector で絶対に見えるようにする」)。
        ImGui::Separator();
        ImGui::TextUnformatted("Tuned values (read only)");
        ItemTooltipJa(
            u8"すでに詰め終わっている数値の一覧。上の調整値と見比べる用で、ここからは変更できない。");
        ImGui::Text("Body radius x height : %.1f x %.1f", m_playerCollisionRadius, m_playerCollisionHeight);
        ItemTooltipJa(u8"体の当たり判定の 半径 x 高さ。");
        ImGui::Text("Head circle radius   : %.1f", BuildingManager::kPlayerHeadRadius);
        ItemTooltipJa(u8"床の板に頭をぶつける判定だけに使う、頭の円の半径。");
        ImGui::Text("Head top height      : %.1f (visual height)", BuildingManager::kPlayerHeadTopHeight);
        ItemTooltipJa(u8"足元から頭の上まで = 見た目の身長。体の当たり判定の高さ(40)とは別。");
        ImGui::Text("Foot support margin  : %.1f (default %.1f)", m_playerFootSupportMargin, 18.0f);
        ItemTooltipJa(u8"いま効いている足場判定の余裕と、その既定値。");
        ImGui::Text("Stairs step up       : %.1f (default %.1f)",
            m_playerStairsStepUpHeight, BuildingManager::kStairsStepUpHeight);
        ItemTooltipJa(u8"いま効いている「階段を歩いて登れる段差の上限」と、その既定値。");
        ImGui::Text("Grid size            : %.1f", m_buildGridSpacing);
        ItemTooltipJa(u8"建築 1 マスの大きさ。1 マス = 壁 1 枚 = 編集 3x3 セル。");
        ImGui::Text("Edit cell (grid / 3) : %.1f", m_buildGridSpacing / 3.0f);
        ItemTooltipJa(u8"編集で抜ける 1 セルの大きさ(グリッドの 1/3)。床の穴の大きさの基準。");
        ImGui::Text("Wall thickness       : %.1f", m_wallThickness);
        ItemTooltipJa(u8"壁の厚み。");
        ImGui::Text("Floor thickness      : %.1f", m_floorThickness);
        ItemTooltipJa(u8"床の板の厚み。頭がぶつかる板の下面の高さに効く。");
        ImGui::Text("Stairs thickness     : %.1f", m_stairsThickness);
        ItemTooltipJa(u8"階段の板の厚み。");
        ImGui::Text("Jump power / gravity : %.1f / %.1f", m_playerJumpPower, m_playerGravity);
        ItemTooltipJa(u8"ジャンプの初速と重力。跳べる高さはこの 2 つで決まる。");
        ImGui::Text("Move / sprint speed  : %.1f / %.1f", m_playerMoveSpeed, m_playerSprintSpeed);
        ItemTooltipJa(u8"歩く速さと、ダッシュ(Shift)の速さ。");
        if (m_playerGroundCollisionComponent) {
            ImGui::Text("Last grounded Y      : %.1f", m_playerGroundCollisionComponent->GetLastGroundedY());
            ItemTooltipJa(
                u8"直近で接地していた面の高さ。階段の段差判定(Stairs Step Up Height)の基準になる値で、"
                u8"歩いて登っている間は毎フレーム更新される。");
        }
    }

    if (ImGui::CollapsingHeader("Debug", ImGuiTreeNodeFlags_DefaultOpen)) {
        if (ImGui::Button("Reset Position")) {
            ResetPlayerPosition();
        }
        ItemTooltipJa(u8"キャラをステージのスタート地点へ戻す。");
        ImGui::InputFloat3("Teleport", &m_playerTeleportPosition.x);
        ItemTooltipJa(u8"飛ばしたい座標(X / Y / Z)。入力しただけでは動かず、右のボタンで実行する。");
        ImGui::SameLine();
        if (ImGui::Button("Apply Teleport")) {
            TeleportPlayerToDebugPosition();
        }
        ItemTooltipJa(u8"左に入力した座標へキャラを瞬間移動させる。");
    }

    ImGui::Separator();
    // このウィンドウで調整した値は自動保存しない。誤操作で戻せなくなるのを防ぐため、
    // 明示的にボタンを押した時だけファイル(GameSceneDebugSettings.txt)へ反映する。
    if (ImGui::Button("Save Player Settings")) {
        SaveDebugSettings();
    }
    ItemTooltipJa(
        u8"このウィンドウで調整した値を GameSceneDebugSettings.txt へ保存する。"
        u8"押すまでは保存されないので、いじって気に入らなければ押さずに戻せる。");
    ImGui::SameLine();
    if (ImGui::Button("Load Player Settings")) {
        if (LoadDebugSettings()) {
            ApplyDebugSettings();
        }
    }
    ItemTooltipJa(u8"保存してある値を読み込んで、今の調整を上書きする。");
}

#if GAME_ENABLE_DEBUG_UI

// -----------------------------
//  建築システム用DebugUIを描画する。
// -----------------------------
void GameScene::DrawBuildingDebugWindow()
{
    ImGui::Begin("\xE5\xBB\xBA\xE7\xAF\x89");

    if (ImGui::Checkbox("\xE5\xBB\xBA\xE7\xAF\x89\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89 (B)", &m_isBuildingMode)) {
        ResetToEditableWallIfLeavingCreateStageMode();
        RefreshWallPreview();
    }

    ImGui::Text("\xE9\x85\x8D\xE7\xBD\xAE:");
    int pieceModeValue = static_cast<int>(m_buildPieceMode);
    bool pieceModeChanged = false;
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE7\xB7\xA8\xE9\x9B\x86\xE5\xA3\x81", &pieceModeValue, static_cast<int>(BuildPieceMode::EditableWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE7\xB7\xA8\xE9\x9B\x86\xE5\xBA\x8A", &pieceModeValue, static_cast<int>(BuildPieceMode::EditableFloor));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\xA3\x81", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainWall));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\xBA\x8A", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainFloor));
    ImGui::SameLine();
    pieceModeChanged |= ImGui::RadioButton("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE9\x9A\x8E\xE6\xAE\xB5", &pieceModeValue, static_cast<int>(BuildPieceMode::PlainStairs));
    if (pieceModeChanged) {
        m_buildPieceMode = static_cast<BuildPieceMode>(pieceModeValue);
        RefreshWallPreview();
    }

    ImGui::Checkbox("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE8\xA1\xA8\xE7\xA4\xBA", &m_isBuildGridVisible);

    bool settingsChanged = false;
    bool settingsCommitted = false;
    int gridSizeValue = static_cast<int>(m_buildGridSpacing);
    ImGui::PushItemWidth(220.0f);
    ImGui::Text("\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89\xE3\x82\xB5\xE3\x82\xA4\xE3\x82\xBA");
    ImGui::SameLine(160.0f);
    if (ImGui::SliderInt("##BuildGridSize", &gridSizeValue, static_cast<int>(kMinimumGridSize), static_cast<int>(kMaximumGridSize))) {
        m_buildGridSpacing = static_cast<float>(gridSizeValue);
        settingsChanged = true;
    }
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xA3\x81\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##WallThickness", &m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xBA\x8A\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##FloorThickness", &m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##StairsThickness", &m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE5\xBB\xBA\xE7\xAF\x89\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##BuildDistance", &m_buildDistance, 40.0f, 900.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE6\x9C\x80\xE5\xA4\xA7\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##BuildMaxDistance", &m_buildMaxDistance, 80.0f, 1200.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE8\xB7\x9D\xE9\x9B\xA2");
    ImGui::SameLine(160.0f);
    settingsChanged |= ImGui::SliderFloat("##EditDistance", &m_editDistance, 1.0f, 900.0f);
    settingsCommitted |= ImGui::IsItemDeactivatedAfterEdit();
    ImGui::PopItemWidth();

    if (settingsChanged) {
        ApplyDebugSettings();
    }
    if (settingsCommitted) {
        SaveDebugSettings();
    }

    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x82\xA4\xE3\x83\xA4\xE3\x83\xBC\xE5\xBB\xBA\xE7\xAF\x89: %d / %d",
        static_cast<int>(m_buildingManager.GetPlayerPlacedCount()),
        static_cast<int>(kMaxWallCount));
    ImGui::Text("\xE7\xB7\x8F\xE5\xBB\xBA\xE7\xAF\x89\xE6\x95\xB0: %d", static_cast<int>(m_buildingManager.GetPlacedCount()));
    ImGui::Text("\xE9\x85\x8D\xE7\xBD\xAE\xE5\x8F\xAF\xE8\x83\xBD: %s", m_isWallPreviewPlaceable ? "OK" : "NG");
    ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89: %s", m_isWallEditMode ? "\xE3\x82\xAA\xE3\x83\xB3" : "\xE3\x82\xAA\xE3\x83\x95");
    ImGui::Text("\xE3\x82\xAB\xE3\x83\xBC\xE3\x82\xBD\xE3\x83\xAB\xE9\xAB\x98\xE3\x81\x95\xE8\xA3\x9C\xE6\xAD\xA3: %d", CalculateCursorVerticalLayerOffset());
    ImGui::Text("\xE3\x82\xAB\xE3\x83\xBC\xE3\x82\xBD\xE3\x83\xAB\xE9\x85\x8D\xE7\xBD\xAE\xE5\x88\xA4\xE5\xAE\x9A\x28\x55\x49\xE8\x89\xB2\x29: %s", IsCurrentCursorPlacementValid() ? "\xE7\x99\xBD\x28\x4F\x4B\x29" : "\xE8\xB5\xA4\x28\x4E\x47\x29");
    const auto& placedPieces = m_buildingManager.GetPieces();
    if (!placedPieces.empty()) {
        const auto& cells = placedPieces.back().placement.wallCells;
        ImGui::Text("\xE6\x9C\x80\xE5\xBE\x8C\xE3\x81\xAE\xE5\xA3\x81\xE3\x81\xAE\xE5\x88\xA4\xE5\xAE\x9A\xE3\x82\xBB\xE3\x83\xAB");
        ImGui::Text("\xE4\xB8\x8A\xE6\xAE\xB5: %s/%s/%s", cells[0] ? "ON" : "OFF", cells[1] ? "ON" : "OFF", cells[2] ? "ON" : "OFF");
        ImGui::Text("\xE4\xB8\xAD\xE6\xAE\xB5: %s/%s/%s", cells[3] ? "ON" : "OFF", cells[4] ? "ON" : "OFF", cells[5] ? "ON" : "OFF");
        ImGui::Text("\xE4\xB8\x8B\xE6\xAE\xB5: %s/%s/%s", cells[6] ? "ON" : "OFF", cells[7] ? "ON" : "OFF", cells[8] ? "ON" : "OFF");
    }
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC\xE5\xBA\xA7\xE6\xA8\x99: %.1f, %.1f, %.1f",
        m_wallPreviewPlacement.position.x,
        m_wallPreviewPlacement.position.y,
        m_wallPreviewPlacement.position.z);
    ImGui::Text("\xE3\x83\x97\xE3\x83\xAC\xE3\x83\x93\xE3\x83\xA5\xE3\x83\xBC\xE3\x82\xB0\xE3\x83\xAA\xE3\x83\x83\xE3\x83\x89: %d, %d, %d",
        m_wallPreviewPlacement.gridCoord.x,
        m_wallPreviewPlacement.gridCoord.y,
        m_wallPreviewPlacement.gridCoord.z);
    ImGui::Text("\xE5\x90\x91\xE3\x81\x8D: %d", m_wallYawQuarterTurns);

    if (ImGui::Button("\xE9\x85\x8D\xE7\xBD\xAE")) {
        TryPlacePreviewWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\x85\x83\xE3\x81\xAB\xE6\x88\xBB\xE3\x81\x99")) {
        DeleteLastWall();
    }

    if (ImGui::Button("\xE5\x85\xA8\xE5\xBB\xBA\xE7\xAF\x89\xE3\x82\x92\xE5\x89\x8A\xE9\x99\xA4")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE5\x86\x8D\xE8\xAA\xAD\xE8\xBE\xBC")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
    }

    if (!m_lastEditMessage.empty()) {
        ImGui::Text("\xE7\xB7\xA8\xE9\x9B\x86\xE3\x83\xA1\xE3\x83\x83\xE3\x82\xBB\xE3\x83\xBC\xE3\x82\xB8: %s", m_lastEditMessage.c_str());
    }
    ImGui::Text("\xE6\x93\x8D\xE4\xBD\x9C: B / \xE5\xB7\xA6\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x83\xE3\x82\xAF\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\xAF\x45\x6E\x74\x65\x72\xE3\x81\xA7\xE9\x85\x8D\xE7\xBD\xAE / F / Backspace");
    ImGui::Text("\xE6\x93\x8D\xE4\xBD\x9C: C / 1:\xE5\xA3\x81 / 2:\xE5\xBA\x8A / 3:\xE9\x9A\x8E\xE6\xAE\xB5");

    ImGui::Separator();
    ImGui::Text("\x41\x49\xE3\x83\x87\xE3\x83\x90\xE3\x83\x83\xE3\x82\xB0\xE3\x82\xB9\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x97\xE3\x83\x88: %s", m_debugScriptActive ? "\xE5\xAE\x9F\xE8\xA1\x8C\xE4\xB8\xAD" : "\xE5\xBE\x85\xE6\xA9\x9F\xE4\xB8\xAD");
    ImGui::Text("\xE3\x82\xB9\xE3\x82\xAF\xE3\x83\xAA\xE3\x83\x97\xE3\x83\x88\xE8\xA1\x8C: %d / %d",
        static_cast<int>(m_debugScriptIndex),
        static_cast<int>(m_debugScriptLines.size()));
    if (!m_debugScriptStatus.empty()) {
        ImGui::Text("\xE7\x8A\xB6\xE6\x85\x8B: %s", m_debugScriptStatus.c_str());
    }
    if (ImGui::Button("\x44\x65\x62\x75\x67\x53\x63\x72\x69\x70\x74\x2E\x74\x78\x74\xE3\x82\x92\xE5\x86\x8D\xE8\xAA\xAD\xE8\xBE\xBC")) {
        LoadDebugScriptIfPresent();
    }

    ImGui::End();
}

// -----------------------------
//  ステージ作成(Plain Wall/Floor/Stairs)専用DebugUIを描画する。
//  建築ウィンドウから独立させ、Cキー+1/2/3キーでのステージ組み立てに
//  必要な操作をこのウィンドウ1つにまとめる。
// -----------------------------
void GameScene::DrawCreateStageDebugWindow()
{
    ImGui::Begin("CreateStage");

    bool createStageModeValue = m_isCreateStageMode;
    if (ImGui::Checkbox(
        "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE4\xBD\x9C\xE6\x88\x90\xE3\x83\xA2\xE3\x83\xBC\xE3\x83\x89" " (C)",
        &createStageModeValue)) {
        SetCreateStageMode(createStageModeValue);
    }

    ImGui::Text(
        "\xE9\x85\x8D\xE7\xBD\xAE\xE3\x82\xAD\xE3\x83\xBC" ": 1=" "\xE5\xA3\x81" " / 2=" "\xE5\xBA\x8A" " / 3=" "\xE9\x9A\x8E\xE6\xAE\xB5");

    ImGui::BeginDisabled(!m_isCreateStageMode);
    if (ImGui::Button("\xE5\xA3\x81\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (1)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainWall);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\xBA\x8A\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (2)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainFloor);
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x82\x92\xE8\xA8\xAD\xE7\xBD\xAE" " (3)")) {
        QuickPlaceStagePiece(BuildPieceMode::PlainStairs);
    }
    ImGui::EndDisabled();

    ImGui::Separator();

    // 制限時間の調整。+/-ボタンで1秒単位、ReStartボタンで即座に反映して
    // Playing状態を最初から(タイマー含め)やり直す。OFF の間はタイマーを表示も計算もしない(ライフ制のみ)。
    ImGui::Checkbox("Use Timer##TimerEnabled", &m_stageTimerEnabled);
    ImGui::Text("Time Limit: %.0f s", m_stageTimeLimitSeconds);
    if (ImGui::Button("-##TimeLimit")) {
        m_stageTimeLimitSeconds = std::max(1.0f, m_stageTimeLimitSeconds - 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##TimeLimit")) {
        m_stageTimeLimitSeconds = std::min(300.0f, m_stageTimeLimitSeconds + 1.0f);
    }
    ImGui::SameLine();
    if (ImGui::Button("ReStart")) {
        RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save##TimeLimit")) {
        // GameSceneDebugSettings.txtのTimeLimitキーへ保存し、再起動後も
        // -/+で調整した秒数を引き継げるようにする。
        SaveDebugSettings();
    }

    // ライフの数(既定3)。ReStart で反映し、Save で GameSceneDebugSettings.txt の LifeStock キーへ保存する。
    ImGui::Text("Life Stock: %d  (Now: %d)", m_lifeStock, m_livesRemaining);
    if (ImGui::Button("-##LifeStock")) {
        m_lifeStock = std::max(1, m_lifeStock - 1);
    }
    ImGui::SameLine();
    if (ImGui::Button("+##LifeStock")) {
        m_lifeStock = std::min(kMaxLifeStock, m_lifeStock + 1);
    }
    ImGui::SameLine();
    if (ImGui::Button("ReStart##LifeStock")) {
        RestartStage();
    }
    ImGui::SameLine();
    if (ImGui::Button("Save##LifeStock")) {
        SaveDebugSettings();
    }

    ImGui::Separator();

    // 資料の Before/After 撮影用。行動誘導の矢印を一時的に消す(保存はしない)。
    ImGui::Checkbox("Hide Guide Arrow (Screenshot)##GuideArrow", &m_debugHideGuideArrow);
    // 資料の Before/After 撮影用。OFF でやられた時の死因表示と待ち時間を無くす(従来の見た目。保存はしない)。
    ImGui::Checkbox("Death Feedback (Before/After)##DeathFeedback", &m_deathFeedbackEnabled);

    // とげゾーンに来た時のカメラ演出。Test で今の位置から再生、Save で GameSceneDebugSettings.txt へ保存する。
    // Enabled は新チュートリアルのカメラ演出(CAMCUE)の ON/OFF も兼ねる。
    if (ImGui::TreeNode("Camera Cue (Spike Zone)##CameraCue")) {
        ImGui::Checkbox("Enabled##CameraCue", &m_cameraCueEnabled);
        ImGui::SameLine();
        ImGui::Checkbox("Lock Input##CameraCue", &m_cameraCueLockInput);
        ImGui::DragFloat3("Trigger Min##CameraCue", &m_cameraCueTriggerMin.x, 5.0f);
        ImGui::DragFloat3("Trigger Max##CameraCue", &m_cameraCueTriggerMax.x, 5.0f);
        ImGui::DragFloat3("Look Target##CameraCue", &m_cameraCueLookTarget.x, 5.0f);
        ImGui::SliderFloat("Turn (s)##CameraCue", &m_cameraCueTurnSeconds, 0.05f, 3.0f);
        ImGui::SliderFloat("Hold (s)##CameraCue", &m_cameraCueHoldSeconds, 0.0f, 5.0f);
        ImGui::SliderFloat("Return (s)##CameraCue", &m_cameraCueReturnSeconds, 0.05f, 3.0f);
        ImGui::Text("Played: %s / Active: %s", m_cameraCuePlayed ? "yes" : "no", m_cameraCueActive ? "yes" : "no");
        if (ImGui::Button("Test##CameraCue")) {
            StartTutorialCameraCue();
        }
        ImGui::SameLine();
        if (ImGui::Button("Reset Played##CameraCue")) {
            m_cameraCuePlayed = false;
        }
        ImGui::SameLine();
        if (ImGui::Button("Save##CameraCue")) {
            SaveDebugSettings();
        }
        ImGui::TreePop();
    }

    ImGui::Separator();

    // 厚み調整: 建築ウィンドウと同じ値をここからも触れるようにする。
    bool thicknessChanged = false;
    bool thicknessCommitted = false;

    thicknessChanged |= ImGui::SliderFloat("\xE5\xA3\x81\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_wallThickness, kMinimumPieceThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    thicknessChanged |= ImGui::SliderFloat("\xE5\xBA\x8A\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_floorThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    thicknessChanged |= ImGui::SliderFloat("\xE9\x9A\x8E\xE6\xAE\xB5\xE3\x81\xAE\xE5\x8E\x9A\xE3\x81\x95", &m_stairsThickness, kMinimumFloorThickness, kMaximumPieceThickness);
    thicknessCommitted |= ImGui::IsItemDeactivatedAfterEdit();

    if (thicknessChanged) {
        NormalizeBuildingGridSettings();
    }
    if (thicknessCommitted) {
        // スライダー操作が終わった時点(ドラッグ終了/Enter確定)でファイルへ保存し、
        // 建築ウィンドウの他の値まで含めて再起動後も同じ厚みで再開できるようにする。
        SaveDebugSettings();
    }

    ImGui::Text("Player Pieces: %d / %d",
        static_cast<int>(m_buildingManager.GetPlayerPlacedCount()),
        static_cast<int>(kMaxWallCount));
    ImGui::Text("Total Pieces: %d", static_cast<int>(m_buildingManager.GetPlacedCount()));

    const char* currentModeName = "PlainWall";
    switch (m_buildPieceMode) {
    case BuildPieceMode::EditableWall:
        currentModeName = "EditableWall";
        break;
    case BuildPieceMode::EditableFloor:
        currentModeName = "EditableFloor";
        break;
    case BuildPieceMode::PlainFloor:
        currentModeName = "PlainFloor";
        break;
    case BuildPieceMode::PlainStairs:
        currentModeName = "PlainStairs";
        break;
    case BuildPieceMode::PlainWall:
    default:
        currentModeName = "PlainWall";
        break;
    }
    ImGui::Text("Selected: %s", currentModeName);

    ImGui::Separator();

    if (ImGui::Button("\xE7\x9B\xB4\xE5\x89\x8D\xE3\x81\xAE\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE3\x82\x92\xE5\x89\x8A\xE9\x99\xA4")) {
        DeleteLastWall();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE5\x85\xA8\xE3\x83\x94\xE3\x83\xBC\xE3\x82\xB9\xE5\x89\x8A\xE9\x99\xA4")) {
        m_buildingManager.DestroyAllPlacedPieces();
        RefreshWallPreview();
    }

    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE4\xBF\x9D\xE5\xAD\x98")) {
        SaveStageLayout();
    }
    ImGui::SameLine();
    if (ImGui::Button("\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x82\x92\xE8\xAA\xAD\xE8\xBE\xBC")) {
        m_buildingManager.DestroyAllPlacedPieces();
        LoadStageLayout();
        RefreshWallPreview();
    }

    ImGui::End();
}

void GameScene::DrawWallEditDebugWindow()
{
    if (!m_isWallEditMode) {
        return;
    }

    ImGui::Begin("Building Edit Debug");
    ImGui::Text("Edit Mode: ON");
    const char* targetTypeName = "None";
    if (m_editTargetWallComponent) {
        const BuildingType targetType = m_editTargetWallComponent->GetPlacement().type;
        targetTypeName = (targetType == BuildingType::Floor) ? "Floor" : "Wall";
    }
    ImGui::Text("Target Type: %s", targetTypeName);
    ImGui::Text("Edit Distance: %.1f", m_editDistance);
    ImGui::Text("Mouse: %.1f, %.1f", m_debugEditMouseX, m_debugEditMouseY);
    ImGui::Text("Hit: %s / Inside: %s", m_debugEditPlaneHit ? "ON" : "OFF", m_debugEditInsideWall ? "ON" : "OFF");
    ImGui::Text("Local: %.1f, %.1f", m_debugEditLocalX, m_debugEditLocalY);
    ImGui::Text("Hovered Cell: %d", m_hoveredEditCell >= 0 ? m_hoveredEditCell + 1 : 0);
    const std::string selectedCellsText = BuildSelectedCellsText();
    ImGui::Text("Selected Cells: %s", selectedCellsText.c_str());
    if (m_editTargetWallComponent) {
        if (m_editTargetWallComponent->GetPlacement().type == BuildingType::Floor) {
            const std::array<bool, 4>& floorCells = m_editTargetWallComponent->GetFloorCells();
            std::string floorCellsText;
            for (bool cell : floorCells) {
                floorCellsText += cell ? '1' : '0';
            }
            ImGui::Text("Floor Cells: %s", floorCellsText.c_str());
        }
        else {
            const std::array<bool, 9>& wallCells = m_editTargetWallComponent->GetWallCells();
            std::string wallCellsText;
            for (bool cell : wallCells) {
                wallCellsText += cell ? '1' : '0';
            }
            ImGui::Text("Wall Cells: %s", wallCellsText.c_str());
        }
        ImGui::Text("IsSelecting: %s", m_isSelectingEditCells ? "true" : "false");
    }
    if (!m_lastEditMessage.empty()) {
        ImGui::Text("%s", m_lastEditMessage.c_str());
    }
    if (ImGui::Button("Cancel Edit (F)")) {
        CancelWallEdit();
    }
    ImGui::End();
}

// -----------------------------
//  Sound(BGM/SE)の動作確認用DebugUI。Debug/Develop限定(Releaseでは
//  GAME_ENABLE_DEBUG_UIごとコンパイル対象から外れる)。
// -----------------------------
void GameScene::DrawSoundDebugWindow()
{
    ImGui::Begin("Sound Debug");

    ImGui::Text("Initialized: %s", SoundManager::IsInitialized() ? "OK" : "NG");
    ImGui::Text("Current BGM: %s", SoundManager::HasCurrentBgm()
        ? SoundManager::GetBgmDisplayName(SoundManager::GetCurrentBgmId())
        : "None");
    ImGui::Text("BGM State: %s", !SoundManager::HasCurrentBgm() ? "Stopped"
        : (SoundManager::IsBgmPaused() ? "Paused" : "Playing"));

    float masterVolume = SoundManager::GetMasterVolume();
    if (ImGui::SliderFloat("Master Volume", &masterVolume, 0.0f, 1.0f)) {
        SoundManager::SetMasterVolume(masterVolume);
    }

    float bgmVolume = SoundManager::GetBGMVolume();
    if (ImGui::SliderFloat("BGM Volume", &bgmVolume, 0.0f, 1.0f)) {
        SoundManager::SetBGMVolume(bgmVolume);
    }

    float seVolume = SoundManager::GetSEVolume();
    if (ImGui::SliderFloat("SE Volume", &seVolume, 0.0f, 1.0f)) {
        SoundManager::SetSEVolume(seVolume);
    }

    if (ImGui::Button("Play BGM")) {
        SoundManager::PlayBGM(BgmId::Game, true);
    }
    ImGui::SameLine();
    if (ImGui::Button("Stop BGM")) {
        SoundManager::StopBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Pause BGM")) {
        SoundManager::PauseBGM();
    }
    ImGui::SameLine();
    if (ImGui::Button("Resume BGM")) {
        SoundManager::ResumeBGM();
    }

    if (ImGui::Button("Play SE")) {
        SoundManager::PlaySE(SeId::UiSelect);
    }

    ImGui::End();
}

#pragma endregion
#endif

// -----------------------------
//  本編用Sceneの終了入口。
// -----------------------------
void GameScene::OnDispose()
{
    // 影を使わない他のSceneへ影響しないよう、GameSceneを抜ける時は必ず無効化する。
    ShadowMap::DisableSampling();
    // カメラ演出のズーム中に抜けても、次の Scene の視野角を元に戻す。
    CameraFov::Reset();

    // Scene破棄後にカーソル非表示/固定が残らないよう、Playing中に離脱しても解放する。
    CDirectInput::GetInstance().ReleaseCursorCaptureForFocusLoss();

#if GAME_ENABLE_DEBUG_UI
    // Scene破棄後にDebugUIが古いthisを呼ばないよう、登録したコールバックを解除する。
    if (m_debugCallbackId != 0) {
        DebugUI::RemoveDebugFunction(m_debugCallbackId);
        m_debugCallbackId = 0;
    }
#endif

#if GAME_ENABLE_DEBUG_CAMERA
    CameraManager::RemoveCamera("GameDebugFreeCamera");
#endif

    m_buildingManager.DestroyAllPlacedPieces();

    // Sceneで登録したCameraを解除し、次のSceneへ参照を残さない。
    CameraManager::RemoveCamera("TPSCamera");
    m_tpsCamera = nullptr;

#if GAME_ENABLE_DEBUG_TOOLS
    // GameScene を出たら遠隔コマンドを受け付けない(サーバ自体は起動したまま残す)。
    RemoteControlServer::GetInstance().SetSceneReady(false);
    CDirectInput::GetInstance().ClearRemoteInput();
#endif

    // GameObjectの所有権はSceneBaseにあるため、ここでは非所有ポインタを無効化する。
    m_groundObject = nullptr;
    m_playerObject = nullptr;
    m_buildGridObject = nullptr;
    m_wallPreviewObject = nullptr;
    m_startMarkerObject = nullptr;
    m_goalMarkerObject = nullptr;
    m_buildGridRenderComponent = nullptr;
    m_wallPreviewComponent = nullptr;
    m_groundRenderComponent = nullptr;
    m_playerAnimationComponent = nullptr;
    m_playerBuildingCollisionComponent = nullptr;
    m_playerControllerComponent = nullptr;
    m_playerGroundCollisionComponent = nullptr;
    m_playerTransformDebugComponent = nullptr;
}

