// -----------------------------
//  GameScene を複数の .cpp に分けたときに共通で使う、インクルードとファイル内定数・補助関数。
//  ここは GameScene の実装ファイル(scene/GameScene*.cpp)からだけ読み込む。他から使わない。
//  分け方は docs/GameScene_ファイル分け.md を参照。
// -----------------------------
#pragma once

#pragma region 共通インクルード

#include "GameScene.h"
#include "system/DebugOutputPath.h"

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
#include "Component/Renderer/StageBoundaryRenderComponent.h"
#include "Component/Renderer/GoalFlagRenderComponent.h"
#include "Component/Transform/TransformComponent.h"
#include "GameObject/Building/BuildingPlacementResolver.h"
#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Core/GameObject.h"
#include "GameObject/Player/PlayerFactory.h"
#include "system/Camera/CameraFov.h"
#include "system/Camera/TPSCamera.h"
#include "system/Camera/CueCamera.h"
#include "system/CameraManager.h"
#include "Component/Renderer/StageMarkerRenderComponent.h"
#include "Component/Renderer/GuideGroundArrowRenderComponent.h"
#include "GameObject/Building/EditPatterns.h"
#include "system/CDirectInput.h"
#include "system/GameSettings.h"
#include "system/GamepadInput.h"
#include "system/Scene/SceneManager.h"
#include "system/PresentationMode.h"
#include "system/ShadowMap.h"
#include "system/SkyRenderer.h"
#include "system/Sound/SoundManager.h"
#include "system/utility.h"
#include "scene/LoadingScene.h"
#include "scene/StageEditor/StageEditorController.h"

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
#include "system/SceneBackground.h"
#include "system/imgui/imgui.h"
#endif

#pragma endregion

// -----------------------------
//  GameScene の実装ファイルだけで使う定数・補助関数。
// -----------------------------
// クリア画面の文言。クリアの瞬間にフォントを焼き直して動きが止まらないよう、ステージに入る時に焼く。
inline const char* const kClearTextNextOpen = reinterpret_cast<const char*>(u8"次のステージへ（");
inline const char* const kClearTextNextClose = reinterpret_cast<const char*>(u8"）");
inline const char* const kClearTextRetry = reinterpret_cast<const char*>(u8"もう一度");
inline const char* const kClearTextStageSelect = reinterpret_cast<const char*>(u8"ステージセレクトへ");
inline const char* const kClearTextTitle = reinterpret_cast<const char*>(u8"タイトルへ");
inline const char* const kClearTextLife = reinterpret_cast<const char*>(u8"残りハート");
inline const char* const kClearTextHint = reinterpret_cast<const char*>(u8"W/S: 選択      Enter / Space: 決定");
inline const char* const kClearTextUnapplied = reinterpret_cast<const char*>(u8"※ Apply To Stage していない編集は、次のステージへ進むと消えます");

// 設定画面のコントローラーのタブで、ボタンを割り当てられる操作(この順に並べる。docs/コントローラー対応_仕様書.md §8)。
inline constexpr InputAction kPadSettingsBindActions[] = {
    InputAction::Jump, InputAction::Sprint,
    // 2026-12-10(案X): 「置く / 編集で決める」(RT)は見出しが「編集」なので編集の行の先頭に置く。
    InputAction::CycleBuild, InputAction::CycleBuildPrev, InputAction::CancelBuild,
    InputAction::Destroy, InputAction::UndoBuild,
    InputAction::BuildWall, InputAction::BuildFloor, InputAction::BuildStair,
    InputAction::ConfirmEdit, InputAction::Edit, InputAction::ResetEdit,
    InputAction::Pause,
};
// コントローラーのボタンの画面に出す名前(日本語)。
const char* GetPadButtonDisplayNameJp(PadButton button);
// 設定画面で HUD のフォントを使う字を、先に焼くよう頼む(ステージに入る時)。
void RequestSettingsScreenGlyphs();
// ステージ内の練習の文(STEP)。コントローラーを使っている時の文(padtext、無ければ内蔵の対応表)と、{操作名} をキー/ボタンの名前に置き換える処理。
std::string GetStepPadTemplate(const StepDef& step);
std::string ExpandInputTokens(const std::string& text, bool pad);
std::string GetStepDisplayText(const StepDef& step);
namespace GameSceneInternal
{

// Y=-5(上面-3)は、Plain Floor(y=-1、厚み2→上面0/下面-2)の下面より低く保ち、
// 装飾用地面とPlain Floorの上面が同じ高さになって起きていたZファイティング
// (カメラを動かすと地面がチカチカする不具合)を避けるための値。
const Vector3 kGroundInitialPosition(0.0f, -5.0f, 0.0f);
const Vector3 kGroundInitialSize(1200.0f, 4.0f, 1200.0f);
// フリービルドの地面は、カメラの見える遠さ(10000。camera.cpp)より広くする。3600 四方では地面の端(角)が遠くに斜めの線で見え、
// 空との境目が階段状にギザギザに見えていた(2026-11-19 依頼者指摘)。端が見えなければ、境目は見える遠さの限界の線(真横)になる。
const Vector3 kFreeBuildGroundSize(40000.0f, 4.0f, 40000.0f);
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
    // 撃たれて死んだ
    { "\xE6\x92\x83\xE3\x81\x9F\xE3\x82\x8C\xE3\x81\xA6\xE6\xAD\xBB\xE3\x82\x93\xE3\x81\xA0", "shot" },
};
static_assert(std::size(kDeathCauseInfos) == static_cast<std::size_t>(GameScene::DeathCause::Count),
    "kDeathCauseInfos must have one entry per GameScene::DeathCause");
// やられた時の共通の演出(2026-11-06 依頼者確定。どの死因でも同じ流れ。秒)。
//  ① 止まる: 迫る壁などの動きとキャラを止める(キャラはやられた時の向きのまま。11/09 からカメラの方へは振り向かない)
//  ② その場で点滅(11/09 依頼者決定。m_deathHopStyle = 1)してから消す。0 = 跳ねて落ちる・2 = 低く短く跳ねる も残す(落下でやられた時は飛ばす)
//  ③ 丸く閉じる: キャラに向かって黒い丸が閉じる → 真っ黒の間に復活地点へ → ④ 丸く開く
//  ハートが尽きた時は ② の後に、丸を閉じずにゲームオーバー画面を出す。
constexpr float kDeathFreezeSeconds = 0.25f;
constexpr float kDeathHopSeconds = 0.75f;
constexpr float kDeathHopHeight = 70.0f;          // 跳ねる高さ(頂点は ② の 1/3 の所)
// ② の見比べ用の形(D2。GameScene::m_deathHopStyle)。1 = 跳ねずにその場で点滅、2 = 低く短く跳ねる。
constexpr float kDeathBlinkSeconds = 0.6f;
constexpr float kDeathBlinkPeriodSeconds = 0.12f;
constexpr float kDeathShortHopSeconds = 0.45f;
constexpr float kDeathShortHopHeight = 30.0f;
constexpr float kDeathIrisCloseSeconds = 0.35f;
constexpr float kDeathIrisHoldSeconds = 0.1f;     // 真っ黒のまま待つ間(復活地点へ移った直後)
constexpr float kDeathIrisOpenSeconds = 0.4f;
constexpr float kDeathIrisCenterHeight = 40.0f;   // 丸の中心にする、足元からの高さ(体の真ん中あたり)
// 建築カーソル(照準)の半分の大きさ(ピクセル。HUD の倍率を掛ける)。絵だった時と同じ大きさ。
constexpr float kBuildCursorHalfSize = 18.0f;
// コントローラーで編集する時の仮のカーソル: 一番奥まで倒すと、1秒で画面の高さの何倍動くか(感度 100% の時)。
constexpr float kPadEditCursorScreensPerSecond = 1.1f;
// やられた時のカメラ(D1 案A): やられた所の真上へ上がり、今のカメラの方へ水平に引いて見下ろす。
constexpr float kDeathCameraFocusHeight = 30.0f;  // 見る所(足元からの高さ)
constexpr float kDeathCameraRise = 200.0f;        // 真上へ上がる高さ(天井があればその手前まで)
constexpr float kDeathCameraBack = 150.0f;        // 水平に引く距離(壁があればその手前まで)
constexpr float kDeathCameraMoveSeconds = 0.4f;   // 動き終わるまでの秒数
// 建築・編集の時に重ねる自作アニメーション(assets/animation/custom/*.clip.txt。tools/anim_retarget/build_poses.py で作成)
constexpr const char* kBuildPlaceClipName = "BuildPlace";     // 置いた時（正面・足元）
constexpr const char* kBuildPlaceUpClipName = "BuildPlaceUp"; // 置いた時（頭より上）
constexpr const char* kEditTapClipName = "EditTap";           // 編集でマスを選んだ時・リセットした時
constexpr float kDeathMessageSeconds = 2.4f;       // 死因の表示時間(復活後も少し残す)
// ステージの範囲(見えない壁・範囲外の建築)の警告。
// 警告文の表示時間は文の長さで決める(2026-11-13 依頼者確定。1.6 秒固定では長い文を読み切れなかった)。
// 基本 + 1文字ごと、最大まで。ぶつかり続けている間は出し続ける。
constexpr float kStageWarningBaseSeconds = 2.0f;
constexpr float kStageWarningSecondsPerChar = 0.08f;
constexpr float kStageWarningMaxSeconds = 5.0f;
constexpr float kStageBoundarySeInterval = 1.0f;   // 見えない壁に押し付けている間、SE を鳴らし直す間隔
constexpr const char* kStageWarningOutsideMove = "\xE3\x81\x93\xE3\x82\x8C\xE3\x82\x88\xE3\x82\x8A\xE5\x85\x88\xE3\x81\xAF\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x81\xAE\xE5\xA4\x96\xE3\x81\xA7\xE3\x81\x99";   // これより先はステージの外です
constexpr const char* kStageWarningOutsideBuild = "\xE3\x82\xB9\xE3\x83\x86\xE3\x83\xBC\xE3\x82\xB8\xE3\x81\xAE\xE5\xA4\x96\xE3\x81\xAB\xE3\x81\xAF\xE5\xBB\xBA\xE7\xAF\x89\xE3\x81\xA7\xE3\x81\x8D\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93";   // ステージの外には建築できません
// 編集の見直し(docs/編集の見直し_仕様書.md §3.3・§4.1)。
inline const char* const kEditWarningPatternDenied = reinterpret_cast<const char*>(u8"この形は使えない");
inline const char* const kEditWarningNotPassable = reinterpret_cast<const char*>(u8"通れない形にはできない（縦2マス以上の穴にしよう）");
inline const char* const kEditWarningFloating = reinterpret_cast<const char*>(u8"宙に浮く形にはできない");
// 周りの壁・床が浮く時は「右の壁が宙に浮くので、この形にはできない」のように、編集している壁から見た向きで知らせる
// (2026-11-11 依頼者指摘: 編集している壁だけを見ると浮かないので、上の文だと誤解する)。
inline const char* const kEditWarningNeighborFloatingFormat = reinterpret_cast<const char*>(u8"%sが宙に浮くので、この形にはできない");
// 上の文に入る言葉(向き・つなぎ・物)。字を前もって HUD に焼くための一覧も兼ねる。
inline const char* const kEditWarningDirUp = reinterpret_cast<const char*>(u8"上");
inline const char* const kEditWarningDirDown = reinterpret_cast<const char*>(u8"下");
inline const char* const kEditWarningDirLeft = reinterpret_cast<const char*>(u8"左");
inline const char* const kEditWarningDirRight = reinterpret_cast<const char*>(u8"右");
inline const char* const kEditWarningDirNear = reinterpret_cast<const char*>(u8"手前");
inline const char* const kEditWarningDirFar = reinterpret_cast<const char*>(u8"奥");
inline const char* const kEditWarningAnd = reinterpret_cast<const char*>(u8"と");
inline const char* const kEditWarningOfWall = reinterpret_cast<const char*>(u8"の壁");
inline const char* const kEditWarningOfFloor = reinterpret_cast<const char*>(u8"の床");
inline const char* const kEditWarningOfStairs = reinterpret_cast<const char*>(u8"の階段");   // 周りの階段が浮く時(2026-11-22。前は「壁」と言っていた)
// できない理由(docs/できない理由とゴール矢印_仕様書.md §1・§2)。
inline const char* const kPlaceDenyTooFar = reinterpret_cast<const char*>(u8"遠すぎて置けない");
// 「これ以上は建てられない（○個まで）」。○は今のステージの上限(フリービルド 300・ほか 64。2026-11-21)。
inline const char* const kPlaceDenyLimitFormat = reinterpret_cast<const char*>(u8"これ以上は建てられない（%d個まで）");
inline const char* const kPlaceDenyLimitGlyphs = reinterpret_cast<const char*>(u8"これ以上は建てられない（個まで）0123456789");
// ステージの建築の上限(objects の BUILD_LIMIT。2026-11-11 依頼者確定)。
inline const char* const kPlaceDenyStageLimit = reinterpret_cast<const char*>(u8"このステージで建てられる数を使い切った（壊すと戻る）");
inline const char* const kHudTextBuildRemainingFormat = reinterpret_cast<const char*>(u8"あと %d 個");
inline const char* const kHudTextBuildRemainingGlyphs = reinterpret_cast<const char*>(u8"あと 個0123456789建てられる数で壊すと戻る/+");
// 建築バーの上の札(2026-11-12 依頼者確定・案B)。
inline const char* const kHudTextBuildLimitTitle = reinterpret_cast<const char*>(u8"建てられる数");
inline const char* const kHudTextBuildLimitRecover = reinterpret_cast<const char*>(u8"で壊すと戻る");
constexpr float kBuildLimitPopSeconds = 0.25f;    // 置いた時に数字が跳ねる時間
constexpr float kBuildLimitPlusSeconds = 0.8f;    // 壊して戻った時の「+1」を出す時間
inline const char* const kPlaceDenyOutOfArea = reinterpret_cast<const char*>(u8"ここには置けない");
inline const char* const kPlaceDenyOccupied = reinterpret_cast<const char*>(u8"もう置いてある");
inline const char* const kPlaceDenyCrusher = reinterpret_cast<const char*>(u8"動く壁と重なる所には置けない");
inline const char* const kPlaceDenyCrusherTop = reinterpret_cast<const char*>(u8"動く壁の上には置けない");
inline const char* const kPlaceDenyNoSupport = reinterpret_cast<const char*>(u8"支えが無いと置けない");
inline const char* const kEditBeginDenyWall = reinterpret_cast<const char*>(u8"この壁は編集できない");
inline const char* const kEditBeginDenyFloor = reinterpret_cast<const char*>(u8"この床は編集できない");
inline const char* const kEditBeginDenyStairs = reinterpret_cast<const char*>(u8"階段は編集できない");
inline const char* const kDestroyDenyStageEditable = reinterpret_cast<const char*>(u8"ステージの壁はこわせない。F で編集しよう");
inline const char* const kDestroyDenyStage = reinterpret_cast<const char*>(u8"ステージの物はこわせない");
// 自分の物を壊して、上に載っていた自分の物も崩れた時(docs/応用ステージ_仕様書.md §3)。
inline const char* const kDestroyCollapseWarning = reinterpret_cast<const char*>(u8"支えを壊したので、上に載っていた物も崩れた");
constexpr float kGuideSoundInterval = 5.0f;   // 端の矢印が出た時の音を鳴らし直せるまでの秒数(§3.3)
constexpr float kGuideGroundArrowSideCells = 0.4f;   // 足元の矢印の列を、キャラに隠れないようカメラの右へずらす量(マス)
// ゴールの方向の目印(§3.1)。
inline const char* const kGuideLabelGoal = "GOAL";
inline const char* const kGuideLabelWaypoint = reinterpret_cast<const char*>(u8"ここへ");
inline const char* const kGuideDistanceFormat = reinterpret_cast<const char*>(u8"あと%dマス");
constexpr const char* kEditPatternsFileName = "EditPatterns.txt";
// 編集リストの表示・操作の札(HUD の字は RequestHudGlyphs で焼く)。
inline const char* const kHudTextEditListWall = reinterpret_cast<const char*>(u8"形のお手本（壁）");
inline const char* const kHudTextEditListFloor = reinterpret_cast<const char*>(u8"形のお手本（床）");
inline const char* const kHudTextPassable = reinterpret_cast<const char*>(u8"通れる");
inline const char* const kHudTextNotPassable = reinterpret_cast<const char*>(u8"通れない");
inline const char* const kHudTextFallthrough = reinterpret_cast<const char*>(u8"落ちられる");
inline const char* const kHudTextEditListEmpty = reinterpret_cast<const char*>(u8"使える形がありません");
// 編集のやり方(docs/練習場と編集の直し_仕様書.md §2.7)。
inline const char* const kHudTextEditDrag = reinterpret_cast<const char*>(u8"なぞる（離すと決定）");
// お手本を選んでいる間に、なぞろうとした時(2026-11-12 依頼者指定)。
inline const char* const kEditWarningPatternNoDrag = reinterpret_cast<const char*>(u8"お手本を選んでいる間は、マスを選べない（なぞるなら「お手本なし」にしよう）");
inline const char* const kHudTextEditPattern = reinterpret_cast<const char*>(u8"お手本");
inline const char* const kHudTextEditConfirmExit = reinterpret_cast<const char*>(u8"決定・やめる");
// 2026-12-10 依頼者(案X): 編集中の F / B は取り消して出る・決めるのは左クリック / RT / Enter。
inline const char* const kHudTextEditCancel = reinterpret_cast<const char*>(u8"取り消す");
inline const char* const kHudTextEditDecide = reinterpret_cast<const char*>(u8"決める");
inline const char* const kHudTextEditPatternNone = reinterpret_cast<const char*>(u8"（お手本なし）");
inline const char* const kHudTextLeftDrag = reinterpret_cast<const char*>(u8"左ドラッグ");
inline const char* const kEditWarningAllCells = reinterpret_cast<const char*>(u8"全部は開けられない。通る所だけ選ぼう（壊すなら X）");
// 建築バーの上の案内(docs/宙に浮く編集とホイール切り替え_仕様書.md §2.1-6)。
inline const char* const kHudTextWheelSwitch = reinterpret_cast<const char*>(u8"ホイール: 切り替え");
inline const char* const kHudTextCycleBuild = reinterpret_cast<const char*>(u8"切り替え");
// 練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3.2)。
inline const char* const kHudTextLessonHeading = reinterpret_cast<const char*>(u8"やること");
inline const char* const kHudTextLessonOk = reinterpret_cast<const char*>(u8"OK！");
constexpr const char* kStageWarningNoBuild ="\xE3\x81\x93\xE3\x81\x93\xE3\x81\xAF\xE5\xBB\xBA\xE7\xAF\x89\xE7\xA6\x81\xE6\xAD\xA2\xE3\x82\xA8\xE3\x83\xAA\xE3\x82\xA2\xE3\x81\xA7\xE3\x81\x99";   // ここは建築禁止エリアです
// リスポーン演出(B3 の After = Death Feedback ON の時だけ)。
constexpr float kRespawnInvincibleSeconds = 2.0f;  // 復活してから、とげで死なない時間(落下は対象外)
constexpr float kRespawnBlinkPeriodSeconds = 0.16f; // 無敵中の点滅の周期(半分の間だけ消える)
constexpr float kRespawnFocusArmFraction = 0.2f;   // 復活直後のカメラの寄り(アームの長さの割合)。約1秒で元へ引く(9/15 もっと寄る指定で 0.35→0.2)
constexpr int kMaxLifeStock = 9;

inline const DeathCauseInfo& GetDeathCauseInfo(GameScene::DeathCause cause)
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
// フリービルドだけは多く建てられる(2026-11-21 依頼者確定。300 個置いても1フレームの計算は約 4ms。docs/第3回審査会/FPSの計測.md)。
// 自走検証の古いテスト用ステージは 64 のまま。GameScene::GetPlayerPieceLimit で選ぶ。
constexpr std::size_t kFreeBuildMaxPlayerPieces = 300;
constexpr const char* kDebugSettingsFileName = "GameSceneDebugSettings.txt";
constexpr const char* kPlayerPrsSettingsFileName = "PlayerPRSSettings.txt";
constexpr const char* kStageEditerAutoStopEnvVar = "TPS_STAGE_EDITER_AUTO_STOP";
constexpr const char* kStageEditerAutoApplyDialogEnvVar = "TPS_STAGE_EDITER_AUTO_OPEN_APPLY";

constexpr const char* kUiDifficultyLabel = "\xe3\x82\xb2\xe3\x83\xbc\xe3\x83\xa0\xe3\x83\xa2\xe3\x83\xbc\xe3\x83\x89\xef\xbc\x88\xe9\x9b\xa3\xe6\x98\x93\xe5\xba\xa6\xef\xbc\x89";
constexpr const char* kUiDifficultyHelp = "\xe3\x83\x92\xe3\x83\xb3\xe3\x83\x88\xe3\x81\xae\xe9\x87\x8f\xe3\x81\xa0\xe3\x81\x91\xe3\x81\x8c\xe5\xa4\x89\xe3\x82\x8f\xe3\x82\x8a\xe3\x81\xbe\xe3\x81\x99\xe3\x80\x82\xe3\x82\xb9\xe3\x83\x86\xe3\x83\xbc\xe3\x82\xb8\xe3\x81\xae\xe9\x9b\xa3\xe3\x81\x97\xe3\x81\x95\xe3\x81\xaf\xe5\xa4\x89\xe3\x82\x8f\xe3\x82\x8a\xe3\x81\xbe\xe3\x81\x9b\xe3\x82\x93\xe3\x80\x82";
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
constexpr const char* kStage1LayoutFileName = "Stage1Layout.txt";
// 通しのチュートリアルを移動・建築・編集の3つに分けたもの(docs/チュートリアル3分割_仕様書.md)。
constexpr const char* kTutorial1LayoutFileName = "Tutorial1Layout.txt";
constexpr const char* kTutorial2LayoutFileName = "Tutorial2Layout.txt";
constexpr const char* kTutorial3LayoutFileName = "Tutorial3Layout.txt";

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

inline const StageProfile& GetStageProfile(StageId id)
{
    static const StageProfile kTutorial{ kTutorialStageLayoutFileName, true, true, false };
    static const StageProfile kPrototype{ kStageLayoutFileName, false, false, true };
    static const StageProfile kFreeBuild{ kStageLayoutFileName, false, false, false };
    // 応用ステージは新チュートリアルと同じ仕組み(objects ファイル)で動かす。読むファイルだけが違う。
    static const StageProfile kStage1{ kStage1LayoutFileName, true, true, false };
    // 3つに分けたチュートリアルも同じ仕組み。読むファイルだけが違う。
    static const StageProfile kTutorial1{ kTutorial1LayoutFileName, true, true, false };
    static const StageProfile kTutorial2{ kTutorial2LayoutFileName, true, true, false };
    static const StageProfile kTutorial3{ kTutorial3LayoutFileName, true, true, false };
    switch (id) {
    case StageId::Prototype: return kPrototype;
    case StageId::FreeBuild: return kFreeBuild;
    case StageId::Stage1:    return kStage1;
    case StageId::Tutorial1: return kTutorial1;
    case StageId::Tutorial2: return kTutorial2;
    case StageId::Tutorial3: return kTutorial3;
    case StageId::Tutorial:
    default:                 return kTutorial;
    }
}

#if GAME_ENABLE_DEBUG_UI
// 自動テスト専用の旧レイアウト。本番の StageLayout.txt を作り替えてもテストが壊れないよう分離する。
// テスト中の Apply で原本を書き換えないよう、debug_output へ複製したものを読む。
constexpr const char* kTestStageLayoutFileName = "TestStageLayout.txt";
inline const std::string kTestStageLayoutRuntimeFileName = DebugOutput::Path("TestStageLayout.runtime.txt");
inline const std::string kTestStageHierarchyRuntimeFileName = DebugOutput::Path("TestStageLayout.runtime.hierarchy.txt");
// 立てると、自動テスト中でも本番の StageLayout.txt を読む(本番ステージの自走確認用)。
constexpr const char* kScriptUseStageLayoutEnvVar = "TPS_SCRIPT_USE_STAGE_LAYOUT";
#endif

inline float SnapGridSizeToMultipleOfThree(float value)
{
    const float clamped = std::clamp(value, kMinimumGridSize, kMaximumGridSize);
    return std::max(3.0f, std::round(clamped / 3.0f) * 3.0f);
}

inline Vector3 DirectionFromYawQuarterTurns(int yawQuarterTurns)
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

inline Vector3 RightFromForward(const Vector3& forward)
{
    return Vector3(forward.z, 0.0f, -forward.x);
}

inline bool IsAltCursorReleaseHeld()
{
    auto& input = CDirectInput::GetInstance();
    return input.CheckKeyBuffer(DIK_LMENU)
        || input.CheckKeyBuffer(DIK_RMENU)
        || (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
}

inline bool IsEnvironmentFlagEnabled(const char* name)
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, name);
    const bool enabled = (err == 0 && value != nullptr && std::string(value) == "1");
    std::free(value);
    return enabled;
}

#if GAME_ENABLE_DEBUG_UI
inline std::string GetEnvironmentString(const char* name)
{
    char* value = nullptr;
    std::size_t valueLength = 0;
    const errno_t err = _dupenv_s(&value, &valueLength, name);
    std::string result = (err == 0 && value != nullptr) ? std::string(value) : std::string();
    std::free(value);
    return result;
}

inline std::string PrepareTestStageLayoutFile()
{
    // 1プロセスで1回だけ複製する(テスト中の Apply → シーン再読込で書いた内容を保つため)。
    static bool prepared = false;
    if (!prepared) {
        std::error_code ec;
        std::filesystem::create_directories(DebugOutput::Dir(), ec);
        std::filesystem::copy_file(kTestStageLayoutFileName, kTestStageLayoutRuntimeFileName,
            std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(kTestStageHierarchyRuntimeFileName, ec);
        prepared = true;
    }
    return kTestStageLayoutRuntimeFileName;
}
#endif

inline float DegreesToRadians(float degrees)
{
    return degrees * PI / 180.0f;
}

inline float RadiansToDegrees(float radians)
{
    return radians * 180.0f / PI;
}


}
