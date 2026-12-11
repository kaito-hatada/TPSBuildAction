// -----------------------------
//  遊ぶ画面(GameScene)のクラスの定義。
//  処理は役割ごとに GameScene*.cpp に分けてある(建築 = Build、編集 = Edit、遊び = Play など。docs/GameScene_ファイル分け.md)。
// -----------------------------

#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>
#include <cstdint>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "GameObject/Building/BuildingManager.h"
#include "GameObject/Stage/StageObjects.h"
#include "GameObject/Stage/StageScale.h"
#include "GameObject/Stage/StageBounds.h"
#include "system/BuildConfig.h"
#include "system/CTexture.h"
#include "system/RemoteControlServer.h"
#include "system/GameSettings.h"
#include "system/VideoPreview.h"
#include "system/Scene/SceneBase.h"
#include "system/Scene/SceneClassFactory.h"
#include "scene/StageSelection.h"

#if GAME_ENABLE_DEBUG_UI
#include "system/DebugUI.h"
#endif

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class GameObject;
class BuildingGridRenderComponent;
class BuildingPieceComponent;
class GroundRenderComponent;
class PlayerAnimationComponent;
class PlayerBuildingCollisionComponent;
class PlayerControllerComponent;
class PlayerGroundCollisionComponent;
class TPSCamera;
class CueCamera;
class TransformDebugControlComponent;
class StageEditorController;
class StageBoundaryRenderComponent;
class StageMarkerRenderComponent;
class GuideGroundArrowRenderComponent;
class SpikeFieldRenderComponent;
class TurretRenderComponent;

#pragma endregion

class GameScene final : public SceneBase
{
    // StageEditer(SceneView/GameView 同時表示エディタ)は GameScene のサブモードとして
    // 動作し、BuildingManager やステージ保存など内部状態へ直接触れる必要があるため friend にする。
    friend class StageEditorController;

public:

    // 今のゴールの位置(エディタで、ゴールに付いていく目印の位置を出す時に使う)。
    Vector3 GetEditorGoalPosition() const { return m_goalPosition; }

// -----------------------------
//  ゲーム全体の進行状態をまとめる。
// -----------------------------
#pragma region ゲーム状態

    enum class GameState
    {
        Playing,
        Clear,
        GameOver
    };

    // やられた原因。死ぬ条件を増やす時は、ここと GameScene.cpp の kDeathCauseInfos(表示する文言)に足す。
    enum class DeathCause
    {
        Spike,  // とげ
        Fall,   // 落下
        Crush,  // 迫る壁に押しつぶされた
        Shot,   // 砲台の弾に撃たれた(docs/砲台_仕様書.md)
        Count
    };

    // -----------------------------
    //  Bキー配置で作るピースの種類。
    // -----------------------------
    enum class BuildPieceMode
    {
        EditableWall,
        EditableFloor,
        PlainWall,
        PlainFloor,
        PlainStairs
    };


    // -----------------------------
    //  ゲームモード(難易度)で出し分けるヒントの種類。
    //  どのモードで何を出すかは GameScene::IsHintEnabled の表にまとめる。
    //  仕様: docs/ゲームモード_仕様.md
    // -----------------------------
    enum class HintKind
    {
        GuideArrow,   // 行動誘導の矢印(次に行く先を指す)
        ControlGuide, // 操作の札(Space ジャンプ / Shift ダッシュ / F 編集 など)
        StageText,    // ステージのテキスト演出(「ゴールを目指せ！！」など)
        CameraCue,    // ギミックへのフォーカスカメラ演出
        Count
    };

    bool IsHintEnabled(HintKind kind) const;

    enum class PauseUiState
    {
        Gameplay,
        PauseMenu,
        Settings
    };

    enum class SettingsTab
    {
        Game,
        Audio,
        Mouse,
        KeyboardControls,
        Controller   // コントローラー(docs/コントローラー対応_仕様書.md §3・§5)
    };

    enum class MouseSensitivityAxis
    {
        X,
        Y
    };

    enum class PauseConfirmDialog
    {
        None,
        Restart,
        ReturnToTitle,
        ReturnToStageSelect,   // ポーズの「ステージセレクトへ」(2026-11-24)
        ResetBindings,
        ReplaceBinding,
        // 設定画面(11/09 依頼者指摘: 保存・キャンセル・戻る。保存する時は確かめる)。
        SaveSettings,        // 保存しますか？
        DiscardEdits,        // キャンセル: 変更を取り消しますか？
        LeaveUnsaved,        // 戻る: 保存していない変更がある時
        ResetPadSettings,    // コントローラーの設定を初めに戻しますか？
        PadBindConflict      // そのボタンは別の操作にも割り当ててある
    };

#pragma endregion

// -----------------------------
//  コンストラクタ宣言をまとめる。
// -----------------------------
#pragma region コンストラクタ

    GameScene() = default;

#pragma endregion

// -----------------------------
//  StageEditer(エディタモード)から使う公開ヘルパ。
// -----------------------------
#pragma region StageEditer連携

    // SceneBaseの一括描画を止めているエディタモードで、指定のRenderTarget/カメラ設定の
    // まま所有GameObjectをまとめて描くための入口(protectedなDrawGameObjectsの薄い委譲)。
    void DrawGameObjectsForEditor(uint64_t deltatime) { DrawGameObjects(deltatime); }

    // 当たり判定の可視化(体のカプセル・足場判定の円・頭の円・高さの基準線)。
    // 通常のフルスクリーン描画と、StageEditer の SceneView / GameView の両方から呼ぶ
    // (エディタは OnDraw を早期 return するため、ここを呼ばないとチェックが効かない)。
    void DrawPlayerCollisionGizmos() const;
    // 建築ごとの当たり判定をワイヤフレームで描く(判定のコードが使っている箱・斜面そのまま)。
    void DrawBuildingCollisionWire() const;
    // 審査会で見せる当たり判定(m_showCollisionView)。3D の形と、画面の色の説明。
    void DrawCollisionView3D() const;
    void DrawCollisionViewLabels();
    bool IsCollisionViewOn() const { return m_showCollisionView || PresentationMode::IsCollisionViewOn(); }

    // -----------------------------
    //  根元判定の見える化(つながりを見せる)と、判定の切り替え。GameSceneRootView.cpp。
    //  docs/第3回審査会/根元判定_設計.md §6・§7
    // -----------------------------
    // ステージに合わせて判定を選ぶ(フリービルドだけ新しい判定。Hierarchy で今の判定に戻せる)。
    void ApplySupportRuleForStage();
    // 毎フレーム: 判定の選び直し・崩れる途中の物を消す・コマ送り・崩れる物の予告。
    void UpdateRootView(float deltaSeconds);
    // 3D の点・線・形(GameView・SceneView・ふつうの画面)。
    void DrawRootView3D() const;
    // 落下地点の丸い影(課題「落ち影」用の一時的な物。課題を出したら消す。GameSceneDropShadow.cpp)。
    void DrawDropShadow() const;
    bool ComputeDropShadow(Vector3& outCenter, float& outRadius, float& outAlpha) const;
    // 画面の数字(何歩目か・隅の数字・色の意味)。
    void DrawRootViewOverlay();
    // エディタの Hierarchy の「建築」の欄(建築関連の表示と一覧をここにまとめる)。
    void DrawBuildingInspector();   // エディタの Hierarchy「建築」を選んだ時の Inspector(根元判定・置き方・見せる物・置いた建築)
    // 審査会パネル(F2)の「つながりを見せる」の行。
    void DrawRootViewPresentationRows();
    bool ExecuteDebugScriptRootCommand(const std::string& command, std::istringstream& args);
    bool IsRootViewOn() const;

    // -----------------------------
    //  審査会モード(GameScenePresentation.cpp。docs/審査会モード_仕様書.md)。
    //  パネルのボタンと台本の PRESENTATION の両方から呼ぶ。
    // -----------------------------
    struct PresentationWarpPoint
    {
        std::string label;
        Vector3 position;
    };
    std::vector<PresentationWarpPoint> GetPresentationWarpPoints() const;
    // パネルを出している間、マウスがパネルの上にあるか(建築のクリックを止める)。
    bool IsPresentationPanelCapturingMouse() const;
    // F2 でパネルを出し入れ。審査会モードのゲーム中だけ。
    void UpdatePresentationInput();
    bool IsPresentationFrozen() const;
    bool IsPresentationToolsUsable() const;
    void DrawPresentationPanel();
    void PresentationSetPaused(bool paused);
    bool PresentationReplayCue(int index);
    bool PresentationReplayStartCue();
    bool PresentationReplayText(int index);
    bool PresentationWarpTo(int index);
    void PresentationRestartStage();
    void PresentationGoToStage(StageId stageId);
    void PresentationGoToTitle();
    void PresentationShowResult(bool gameOver);
    void PresentationOpenEditor();
    // 観察カメラ(F4)。キャラのカメラとは別のカメラで、操作はステージエディタのカメラと同じ。
    void PresentationSetObserving(bool on);
    void UpdatePresentationObserveCamera();
    bool IsPresentationObserving() const { return m_presentationObserving && !m_isStageEditorEditor; }

    // エディタの Play / Stop。GameObject更新の凍結解除・再凍結と、Playerのspawn復帰。
    void EnterEditorPlay();
    void ExitEditorPlay();

    // StageEditer: Play 開始時に、エディタで置いた PlayerSpawn / Goal マーカーの
    // world 位置でスポーン地点とゴール地点を上書きする。hasSpawn / hasGoal が false の
    // 項目は従来のハードコード値(kPlayerInitialPosition / 既定の m_goalPosition)を使う。
    void SetEditorPlayOverrides(bool hasSpawn, const Vector3& spawnPos,
                                bool hasGoal, const Vector3& goalPos);
    // ゴールの旗(台座・竿・布)を、エディタの Goal の足場の上へ付いて来させる。goalPos = 足場の上面。
    void MoveGoalFlagTo(const Vector3& goalPos);

    // StageEditer: 現在の編集壁(isEditable=true)の placement 一覧(wallCells/floorCells 込み)。
    std::vector<BuildingPiecePlacement> CaptureEditablePieces() const;
    // StageEditer: 編集壁を snapshot の状態へ戻す。snapshot に無いものは削除、
    // snapshot にあり現存しないものは再生成する。authored 形状ピースは対象外。
    void RestoreEditablePiecesTo(const std::vector<BuildingPiecePlacement>& snapshot);
    // ステージを読み込んだ時の、編集できるピースの形(もう一度遊ぶ時に戻す)。
    std::vector<BuildingPiecePlacement> m_stageStartEditablePieces;

    // StageEditer: Play 中のゲームHUD(タイマー/照準/操作案内/Clear・GameOver表示)を
    // GameView パネルの矩形へ重ねて描くための基準。DrawGameViewPanel が毎フレーム設定する。
    void SetGameUiViewport(float x, float y, float w, float h) {
        m_gameUiViewportX = x; m_gameUiViewportY = y;
        m_gameUiViewportW = w; m_gameUiViewportH = h;
    }

    // StageEditer: GameView パネルのカメラ行列。編集セルのマウス投影/逆投影に使う。
    // パネルはサブ矩形かつアスペクトが実画面と異なるため、実画面基準では当たらない。
    void SetGameViewPickCamera(const Matrix4x4& view, const Matrix4x4& projection) {
        m_gameViewPickView = view;
        m_gameViewPickProjection = projection;
    }

#if GAME_ENABLE_DEBUG_UI
    // 自走検証用: 次フレームのRenderer::Begin()前にバックバッファ(ImGui込み)を保存する。
    void RequestEditorScreenshot(const std::string& name) { m_pendingScreenshotName = name; }
#endif

#pragma endregion

// -----------------------------
//  デストラクタ宣言をまとめる。
// -----------------------------
#pragma region デストラクタ

    // m_editor(unique_ptr<StageEditorController>)が前方宣言のため、
    // デストラクタ本体は .cpp 側(完全型が見える場所)で定義する。
    ~GameScene() override;

#pragma endregion

protected:

// -----------------------------
//  SceneBaseからオーバーライドする関数をまとめる。
// -----------------------------
#pragma region オーバーライド

    // -----------------------------
    //  本編用Sceneの初期化入口。
    // -----------------------------
    void OnInit() override;

    // -----------------------------
    //  本編用Sceneの更新入口。
    // -----------------------------
    void OnUpdate(uint64_t deltatime) override;

    // -----------------------------
    //  本編用Sceneの描画入口。
    // -----------------------------
    void OnDraw(uint64_t deltatime) override;
    void OnDrawAfterGameObjects(uint64_t deltatime) override;

    // -----------------------------
    //  本編用Sceneの終了入口。
    // -----------------------------
    void OnDispose() override;

#pragma endregion

private:

// -----------------------------
//  Init処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Init

    // -----------------------------
    //  地面用GameObjectを作成する。
    // -----------------------------
    void CreateGroundObject();

    // -----------------------------
    //  Player用GameObjectを作成する。
    // -----------------------------
    void CreatePlayerObject();

    // -----------------------------
    //  TPSCameraを作成する。
    // -----------------------------
    void CreateTPSCamera();

    // -----------------------------
    //  建築システム用GameObjectを作成する。
    // -----------------------------
    void CreateBuildingObjects();

    // -----------------------------
    //  スタート/ゴールの目印を作成し、保存済みステージ配置を読み込む。
    // -----------------------------
    void CreateStageObjects();
    // ステージの大きさの倍率(2026-11-22。docs/第3回審査会/ステージの倍率.md)。ステージのファイルはグリッド 90・1段 90 の数で書き、
    // 読み込む時に 今のグリッド ÷ 90(横)・今の1段の高さ ÷ 90(縦)を掛ける。objects を使うステージ(チュートリアル・ステージ1)だけ。
    StageScale::Factor ComputeStageScale() const;
    // グリッド・壁の高さが変わって倍率が変わった時、ステージ(ピース・ステージオブジェクト)を新しい倍率で読み直す。
    // キャラは同じマスの所へ移す。自分の建築は今までどおり作り直される(RefreshPlacedWallsForGridSettings)。
    void RebuildStageForScale();
    // 全部のステージのピースが、今のグリッドの線と段に乗っているか(ずれている数を返す。台本の ASSERT_STAGE_ALIGNED)。
    int CountMisalignedStagePieces(std::string* firstMisaligned = nullptr) const;
    // ステージのピースの gridSize・1段の高さ・マスの番号を、位置と大きさから決める(読み込み・倍率の変更・エディタで置いた時)。
    void FinalizeStagePlacement(BuildingPiecePlacement& placement) const;
    // 置いてあるステージのピース・ステージオブジェクトが、ファイルの数に今の倍率を掛けた物と同じか(合わない数。台本の ASSERT_STAGE_MATCHES_FILE)。
    int CountStagePiecesMismatchingFile(std::string* firstMismatch = nullptr) const;
    int CountStageObjectsMismatchingFile(std::string* firstMismatch = nullptr) const;
    // 1段の高さの倍率(今の1段の高さ ÷ 90)。ジャンプの高さと登れる段差はこれに合わせる(段が高くなっても届く段は同じ。2026-11-22)。
    float GetLevelHeightScale() const;
    float GetScaledJumpPower() const;            // ジャンプの初めの速さ(倍率を掛ける)
    // 建築・編集の届く距離(設定の値 × 今のグリッド ÷ 90)。「1マス以内」がどのグリッドでも届くように(2026-11-22 依頼者確定)。
    float GetScaledBuildMaxDistance() const;
    float GetScaledEditDistance() const;
    float GetScaledGravity() const;              // 重力(倍率を掛ける。速さと重力を同じ倍率にすると、跳ぶ高さは倍率倍・空にいる時間は同じ)
    float GetScaledStairsStepUpHeight() const;   // 歩いて登れる段差(倍率を掛ける)

    // -----------------------------
    //  仕様書指定の4枚の編集壁(直線通路2枚+曲がり角2枚)を固定ジオメトリとして
    //  配置する。Plain Wall/Floorと違いisEditable=trueのため、StageLayout.txt
    //  (isEditableなピースは保存/読込対象外)ではなくここで直接組み立てる。
    // -----------------------------
    void CreateDesignedEditableWalls();
    void PlaceDesignedEditableWall(int gridX, int gridZ, int yawQuarterTurns, int gridY = 0);
    // ゾーンD(段階的理解)の編集壁。編集可能ピースは StageLayout.txt に保存されないためコードで置く。
    void CreatePrototypeEditableWalls();
    // ゾーンCの溝の縁に引く注意色の線(見た目だけ)。
    void CreatePrototypeEdgeStripes();
    // ゾーンCの溝の底に敷くとげのトラップ(見た目だけ)。落ちてはいけない場所だと伝える。
    void CreatePrototypeTrenchSpikes();
    // 指定 placement(isEditable=true 想定、wallCells/floorCells 込み)の編集ピースを1つ生成する。
    void SpawnEditablePiece(const BuildingPiecePlacement& placement);

#pragma endregion

// -----------------------------
//  Debug調整値の保存・読込処理をまとめる。
// -----------------------------
#pragma region DebugSettings

    // -----------------------------
    //  ImGuiで調整した値をファイルから読み込む。
    // -----------------------------
    bool LoadDebugSettings();

    // -----------------------------
    //  ImGuiで調整した値をファイルへ保存する。
    // -----------------------------
    bool SaveDebugSettings() const;
    // 未保存の判定: 保存した(読み込んだ)時の値と今の値を比べる。
    std::string BuildDebugSettingsText() const;
    void CaptureSavedDebugSettings() const;
    bool HasUnsavedDebugSettings() const;
    std::vector<std::string> GetUnsavedDebugSettingLines() const;
    void ApplyDebugSettings();

    // Fortnite 寄せ(試し)。依頼者が Fortnite と比べるための切り替え(2026-11-16。docs/第3回審査会/Fortnite寄せの試し.md)。
    // 起動の間だけ覚える(ファイルに書かない)。初めは全部オフ = 今までと同じ動き。
    struct FortniteTrial
    {
        bool sizeAndSpeed = false;      // フリービルド・チュートリアル・ステージ1: グリッドを大きく・速さを Fortnite のマス/秒に
        bool floorAhead = false;        // 前を水平に見ていても、床を1マス先に出す
        bool padPlaceOnSwitch = false;  // コントローラー: 建築中に別の種類のボタンを押したら、すぐ置く
        float gridSize = 114.0f;        // 壁の高さ ÷ 見た目の身長 ≒ 2.1(Fortnite と同じ)。通れる形(下から縦2マス)を保つため 120 未満
        float walkCellsPerSecond = 1.07f;   // Fortnite の走り 548/秒 ÷ マス 512
        float dashCellsPerSecond = 1.26f;   // Fortnite のダッシュ 647/秒 ÷ マス 512
        float wallHeightRatio = 0.75f;      // 壁の高さ ÷ 幅(大きさと速さの試しがオンの時だけ効く。Fortnite は 384 ÷ 512 = 0.75。2026-11-21)
    };
    static FortniteTrial& GetFortniteTrial();
    // 大きさと速さの試しを、今のステージに当てる/外す(フリービルド・チュートリアル・ステージ1 で当てる)。
    void ApplyFortniteTrial(bool applySettings = true);
    // 試しの値と歩き・走りのアニメの見た目を設定ファイルに読み書きする(Apply To Stage で保存。2026-11-18)。
    // 自走検証の起動では読まない(依頼者が保存した試しでテストの動きが変わらないように)。
    bool LoadFortniteTrialSetting(const std::string& key, float value);
    void AppendFortniteTrialSettingsText(std::ostream& out) const;
    bool IsFortniteFloorAheadActive() const;
    bool IsFortnitePadPlaceOnSwitchActive() const;

#pragma endregion

// -----------------------------
//  Update処理で使用する補助関数をまとめる。
// -----------------------------
#pragma region Update

    // -----------------------------
    //  壁建築の入力・プレビュー・配置を更新する。
    // -----------------------------
    void UpdateBuildingSystem();
    // injectedWheel = 自走検証の WHEEL の量(形のお手本を選ぶのに使う)。
    void UpdateWallEditSystem(int injectedWheel);

    // -----------------------------
    //  プレイ中はマウスカーソルを非表示+ウィンドウ内固定にし、
    //  Altキーを押している間や壁編集中だけ解放する。
    // -----------------------------
    void UpdateCursorCaptureState();

    // -----------------------------
    //  壁プレビューの位置と配置可否を更新する。
    // -----------------------------
    void RefreshWallPreview();

    // -----------------------------
    //  建築を構えている間、カーソルの先にある「同じ種類」のピースを赤く見せる。
    //  置けない時だけ出す(置ける時は水色のプレビューだけ)。壁を持っている時は壁、
    //  床を持っている時は床/地面、階段を持っている時は階段が対象。
    //  赤くしている間はプレビューを出さない(何があるかを見せるため)。
    // -----------------------------
    void UpdateAimedPieceHighlight();
    void ClearAimedPieceHighlight();
    // 地面は1枚の大きな板なので、狙っているマス1つ分だけを赤く見せる。
    bool TryShowGroundAimHighlight(const Vector3& origin, const Vector3& direction, float maxDistance);

    // -----------------------------
    //  現在の入力状態からプレビュー配置情報を作る。
    // -----------------------------
    BuildingPiecePlacement CreatePreviewPlacement() const;
    // 置く場所が決まれば true。床はカーソルの先に置ける場所が無い(1マスより遠い・何にも当たらない)と false。
    bool TryCreatePreviewPlacement(BuildingPiecePlacement& outPlacement) const;
    // 床: カーソルが指すマス(キャラの周り1マスまで)。壁越しは不可。壁を狙った時は壁の手前の上側/下側。
    bool TryCreateCursorFloorPlacement(BuildingPiecePlacement& outPlacement) const;
    // 壁: カーソル(照準)の先の、キャラの前の辺に置く(9/16 依頼者指定)。ジャンプ中だけ前の壁の上に積む。
    bool TryCreateCursorWallPlacement(BuildingPiecePlacement& outPlacement) const;
    // 候補の壁の位置との間に別の壁が挟まっているか(壁越し禁止。階段は遮蔽物にしない)。
    bool IsWallBlockedFromPlayer(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const;
    // 床・階段の端に立って、端を越えたすぐ先の下を見下ろしているか(2026-11-21 依頼者確定。Fortnite の「端から下を見ると1段下」)。
    // true なら、端の向こうのマス(outBeyondX/Z)・足元の段・端の向き(見ている向きの yaw)を返す。地面の段・空中では false。
    bool TryGetEdgeLookDown(int& outBeyondX, int& outBeyondZ, int& outStandingLayer, int& outYaw) const;
    // ---- 建築の設置の新しい置き方(2026-11-24 依頼者。docs/第3回審査会/建築の設置_設計.md §3。今はフリービルドだけ) ----
    //  ① 足場 → ② 狙う点 P(画面の照準・1マスで止める) → ③ マス M → 当たった物と種類の表 → ⑤ 今いるマスの階段 → 置けるか(今のまま)。
    struct PlacementFooting
    {
        int layer = 0;                                  // 足場の段
        float surfaceY = 0.0f;                          // 足元の高さ(落ち始めは直前に立っていた高さ)
        int cellX = 0;                                  // 今いるマス
        int cellZ = 0;
        const BuildingPieceRecord* stairs = nullptr;    // 階段に立っている時はその階段
    };
    enum class PlacementHitKind { FootPlane, UpperPlane, Wall, Stairs, Reach };
    struct PlacementAim
    {
        PlacementHitKind kind = PlacementHitKind::Reach;
        Vector3 point = Vector3(0.0f, 0.0f, 0.0f);     // P
        const BuildingPieceRecord* piece = nullptr;     // 当たった壁・階段
        bool upperHalf = false;                         // 壁の上半分に当たった
        bool wallTopBand = false;                       // 壁の上端あたりに当たった(指摘4)
        bool overWallTop = false;                       // 壁の上を越えた(壁の上端から1段の高さまでの空。指摘4)
        float slopeT = 0.0f;                            // 階段の斜面のどこか(登る向きで 0 = 低い端、1 = 高い端)
        int cellX = 0;                                  // M(今いるマスか周りの8マス)
        int cellZ = 0;
    };
    bool IsNewPlacementActive() const;
    void SetNewPlacementInFreeBuild(bool on);
    bool GetNewPlacementInFreeBuild() const;
    bool UsesStagePlacementRule() const;
    // 「上端あたり」の幅(斜面・壁の高さに対する割合。初め 1/6。Hierarchy の「建築」の欄で変えられる)。
    static float GetPlacementTopBand();
    static void SetPlacementTopBand(float band);
    PlacementFooting ComputePlacementFooting() const;
    // 階段の斜面の上で、その点が登る向きのどこか(0 = 低い端、1 = 高い端)。
    float GetStairsSlopeT(const BuildingPiecePlacement& stairs, const Vector3& point) const;
    // includeStairs: 階段の斜面に当てる(床・階段。壁は斜面を素通り)。useUpperPlane: 頭上の段の面にも当てる(床だけ)。
    PlacementAim ComputePlacementAim(const PlacementFooting& footing, bool includeStairs, bool useUpperPlane) const;
    // 足場の、マス (cellX, cellZ) に面した辺の段(階段の登る先の辺だけ +1)。
    int GetFootingEdgeLayer(const PlacementFooting& footing, int cellX, int cellZ) const;
    bool TryCreateNewPlacement(BuildingType type, BuildingPiecePlacement& outPlacement) const;
    // ---- 置き方「照準で選ぶ」(2026-12-01 依頼者。設計 §5.8。指摘6) ----
    //  置ける枠(周りの 3×3 マス × 足場の段の上下1段 × 種類の向き)を全部並べ、照準の線と枠の真ん中の角度が一番小さい物にする。
    //  選べない時は新しい置き方の表に任せる。置き方の番号は 0 新しい置き方 / 1 今の置き方 / 2 照準で選ぶ。
    int GetPlacementRule() const;
    void SetPlacementRule(int rule);
    bool IsAimPlacementActive() const;
    bool TryCreateAimPlacement(BuildingType type, BuildingPiecePlacement& outPlacement) const;
    // カーソルで決める置き方の、決めた理由(表示用。DrawAimDebug3D・DrawAimDebugOverlay)。
    enum class AimHeightReason { Standing, StairsContinue, CursorAbove, CursorHeight, CursorHeightNoSupport, Ceiling };
    struct AimDebug
    {
        bool valid = false;
        Vector3 origin = Vector3(0.0f, 0.0f, 0.0f);      // カーソルの線の始まり(カメラ)
        Vector3 direction = Vector3(0.0f, 0.0f, 1.0f);   // カーソルの線の向き
        Vector3 cursorPoint = Vector3(0.0f, 0.0f, 0.0f); // カーソルの点(画面ではカーソルの真後ろ)
        int cellX = 0;                                    // 置くマス
        int cellZ = 0;
        float cellY = 0.0f;                               // 置くマスの高さ(その段の床の高さ)
        bool isWall = false;
        bool blocked = false;                             // 壁越しだったので今いるマスにした
        AimHeightReason heightReason = AimHeightReason::Standing;
        int cameraYaw = 0;
        BuildingPiecePlacement chosen;
    };
    mutable AimDebug m_aimDebug;
    void DrawAimDebug3D(bool sceneView = false) const;
    void DrawAimDebugOverlay();
    static bool IsAimDebugVisible();
    static void SetAimDebugVisible(bool on);
    mutable bool m_aimLastValid = false;                 // 前のフレームに選んだ枠(選び直しのゆとり)
    mutable BuildingPiecePlacement m_aimLastPlacement;
    mutable float m_aimLastAngle = -1.0f;                // 選んだ枠と照準の角度(度。LOG_PREVIEW 用。-1 = 表に任せた)
    mutable int m_aimLastCandidates = 0;                 // 置ける枠の数(LOG_PREVIEW 用)
    // 指摘5 案2 境目にゆとり: 前のフレームに選んだマス M(種類・立っていたマスが同じ間だけ使う)。プレビューを作る関数が const なので mutable。
    // 乗っている階段の横・斜め前に、照準の向きの階段を出した時は、支えが無くても赤で見せる(2026-12-01 依頼者)。
    mutable bool m_placementShowUnsupported = false;
    mutable bool m_placementHasLastCell = false;
    mutable BuildingType m_placementLastType = BuildingType::Wall;
    mutable int m_placementLastCellX = 0;
    mutable int m_placementLastCellZ = 0;
    mutable int m_placementLastFootX = 0;
    mutable int m_placementLastFootZ = 0;
    // ⑤ 今いるマスに階段を置いた時: 真ん中より手前(低い側)なら上に乗せ、奥なら下に残す(頭が当たる所は奥へ押す)。
    void ApplyOwnCellStairsToPlayer(const BuildingPiecePlacement& stairs);
    bool ExecuteDebugScriptPlacementCommand(const std::string& command, std::istringstream& args);
    BuildingPiecePlacement CreateWallPreviewPlacement() const;
    BuildingPiecePlacement CreateGroundWallPlacement() const;
    bool TryCreateStackedWallPlacement(BuildingPiecePlacement& placement) const;
    bool TryCreateAttachedWallPlacement(BuildingPiecePlacement& placement) const;
    BuildingPiecePlacement CreateFloorOrStairsPlacement(BuildingType type) const;
    bool TryCreateAttachedFloorPlacement(BuildingPiecePlacement& placement) const;
    BuildingPiecePlacement CreateWallPlacementAtGrid(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const;
    BuildingPiecePlacement CreateFloorOrStairsPlacementAtGrid(BuildingType type, const BuildingGridCoord& gridCoord, int yawQuarterTurns) const;
    bool IsPlacementInPlayerForwardBuildArea(const BuildingPiecePlacement& placement) const;

    // -----------------------------
    //  ShadowMapの影パスを1回実行する(OnDrawの先頭、カメラ行列を送る前に呼ぶ)。
    // -----------------------------
    void RenderShadowPass();

    // -----------------------------
    //  Active Cameraから水平な建築方向を作る。
    // -----------------------------
    Vector3 CalculateCameraForward() const;
    Vector3 CalculatePlayerFacingForward() const;

    // -----------------------------
    //  画面中央カーソル(=カメラの向き)を基準に配置候補グリッドを決める。
    //  ピッチ込みの3D方向と、それを元にした縦グリッド層のオフセットを返す。
    // -----------------------------
    Vector3 CalculateCursorAimDirection() const;
    int CalculateCursorVerticalLayerOffset() const;

    // -----------------------------
    //  現在選択中の建築ピースを、カーソルが指す配置候補へ今すぐ置いた場合に
    //  成功するかどうかを返す(カーソルUIの色切り替えに使う。Build Mode等の
    //  状態には依存せず、常に最終的な建築可能判定を評価する)。
    // -----------------------------
    bool IsCurrentCursorPlacementValid() const;

    // -----------------------------
    //  水平方向を4方向の壁向きへ丸める。
    // -----------------------------
    int CalculateYawQuarterTurnsFromForward(const Vector3& forward) const;

    // -----------------------------
    //  現在のプレビュー位置へ壁を配置する。
    // -----------------------------
    // silentIfDenied = 置けない時に音と警告を出さない(長押しで続けて置く時)。
    bool TryPlacePreviewWall(bool silentIfDenied = false);

    // -----------------------------
    //  配置済みの最後の壁を削除する。
    // -----------------------------
    bool DeleteLastWall();

    // -----------------------------
    //  Cキーで切り替えるステージ作成モード。ONの間はPlain Wall/Floor/Stairsの
    //  クイック配置(1/2/3キー)が使えるよう、Build Modeも合わせて有効化する。
    // -----------------------------
    void SetCreateStageMode(bool enable);
    bool QuickPlaceStagePiece(BuildPieceMode mode);
    void ResetToEditableWallIfLeavingCreateStageMode();

    // -----------------------------
    //  壁配置がゲーム用ルールを満たしているか確認する。
    // -----------------------------
    bool IsWallPlacementAllowed(const BuildingPiecePlacement& placement) const;
    // 置けない理由(判定の順番で最初に引っかかった物)。None なら置ける。
    // 仕様: docs/できない理由とゴール矢印_仕様書.md §1
    enum class PlaceDenyReason { None, TooFar, Limit, StageLimit, OutOfArea, Occupied, OutsideStage, NoBuildZone, Crusher, CrusherTop, NoSupport };
    // このステージで建てられる残りの数(上限が無いステージは -1)。
    int GetStageBuildRemaining() const;
    PlaceDenyReason GetPlacementDenyReason(const BuildingPiecePlacement& placement) const;
    static const char* GetPlaceDenyText(PlaceDenyReason reason);
    static const char* GetPlaceDenyName(PlaceDenyReason reason);
    // X・F で照準の先のピースをこわせない・編集できない時に、理由を知らせる(何も無い所なら何もしない)。
    void NotifyDestroyDenied();
    void NotifyEditBeginDenied();
    BuildingGridCoord WorldPositionToGridCoord(const Vector3& worldPosition, int gridY, int yawQuarterTurns) const;
    Vector3 GridCoordToWallWorldPosition(const BuildingGridCoord& gridCoord, int yawQuarterTurns) const;
    void NormalizeBuildingGridSettings();
    // 体の当たり判定の形(脚・胴・頭)を今の調整値から作る。
    PlayerBodyShape MakePlayerBodyShape() const;
    // 体のいちばん太い段の半径(高さを分けない判定に使う)。
    float GetPlayerBodyRadius() const { return MakePlayerBodyShape().BodyRadius(); }
    // 3段の値を正しい範囲へ丸める(脚の上端 ≦ 胴の上端 ≦ 頭の上 など)。
    void NormalizePlayerBodyShape();
    void RefreshPlacedWallsForGridSettings();
    void ApplyPlayerDebugParameters();

    // -----------------------------
    //  Camera の最大距離 / 横オフセットを反映し、遮蔽プローブを1本だけ撃って
    //  「アームが通れる割合」を TPSCamera へ渡す(docs/カメラ_仕様書.md §3)。
    // -----------------------------
    void UpdateCameraDistanceAndCollision();
    void ResetPlayerPosition();
    void TeleportPlayerToDebugPosition();

    // -----------------------------
    //  タイトル/クリア/ゲームオーバーを含む進行状態を更新する。
    // -----------------------------
    void UpdateGameStateSystem(uint64_t deltatime);
    void EnterGameState(GameState newState);
    void RestartStage();
    void RestartFromResultScreen();
    // エディタの Play でクリアした時に「次のステージへ」進めるか(チュートリアル1〜3)。
    bool TryGetEditorChainNextStage(StageId& outNext) const;
    // Clear/GameOver で Enter/Space を押した時の処理(クリアは選んでいるメニュー、ゲームオーバーはやり直し)。
    void ConfirmResultScreen();

    // クリア画面: 画面を切り替えず、ゲーム画面の上に上から帯を降ろしてメニューを出す
    // (docs/クリア画面とフェード_仕様書.md)。
    enum class ClearMenuItem { NextStage, Retry, StageSelect, Title };
    // gameOver = true でゲームオーバー画面(同じ作り。赤い帯・「次のステージへ」無し)。
    void BeginClearScreen(bool gameOver = false);
    void RequestClearScreenGlyphs();
    void UpdateClearScreen(float deltaSeconds);
    // 決めた項目を、画面を暗くしてから行う(エディタの Play ではすぐ行う)。
    void ConfirmClearMenuItem(ClearMenuItem item);
    void RunClearMenuItem(ClearMenuItem item);
    // 画面の黒いフェード(ステージに入った時のフェードイン・クリア画面で決めた後のフェードアウト)。
    void UpdateScreenFade(float deltaSeconds);

    // クリア画面の出方(秒)。暗くなる → 帯が降りて止まる → メニューが出る。
    static constexpr float kClearDimSeconds = 0.35f;
    static constexpr float kClearBannerStartSeconds = 0.15f;
    static constexpr float kClearBannerSeconds = 0.45f;
    static constexpr float kClearMenuStartSeconds = 0.65f;
    static constexpr float kClearMenuSeconds = 0.3f;
    static constexpr float kScreenFadeInSeconds = 0.6f;
    static constexpr float kScreenFadeOutSeconds = 0.35f;
    void RemovePlayerPlacedPieces();

    bool IsPlayerNearGoal() const;
    bool HasPlayerFallen() const;
    bool IsFreeBuildStage() const;
    // 自分の建築を全部でいくつまで建てられるか(フリービルド 300・ほか 64。2026-11-21)。
    std::size_t GetPlayerPieceLimit() const;
    // これから置く建築の levelHeight(1段の高さ。ふだんは 0 = グリッドと同じ。2026-11-21)。
    float GetPlacementLevelHeight() const;
    bool DoesCurrentStageUseGoal() const;
    // やられた時の共通処理。ライフを1つ減らし、死因を表示してから respawnPosition へ戻す
    // (ライフが尽きたらゲームオーバー)。とげ・落下など、死ぬ条件はすべてここを通す。
    void KillPlayer(DeathCause cause, const Vector3& respawnPosition);
    // やられた後の待ち時間を進める。待ち時間中は true を返す(ゴール・落下・タイマーの判定を止める)。
    bool UpdateDeathSequence(float deltaSeconds);
    void RespawnPlayer();
    // エディタの PlayerSpawn マーカー(あれば)またはステージ既定のスタート位置。
    Vector3 GetStageSpawnPosition() const;
    // ライフ制を使うステージか(フリービルドは使わない)。
    bool UsesLives() const;
    // 復活直後の無敵中か。B3 の Before(Death Feedback OFF)へ切り替えた時は、残り時間があっても無敵にしない。
    bool IsRespawnInvincible() const { return m_deathFeedbackEnabled && m_respawnInvincibleRemaining > 0.0f; }
    // 行動誘導の矢印が指す中継地点を進め、Cの溝に落ちたら、とげにやられた扱いにする。
    void UpdateTutorialGuide();
    // リスポーンゾーン(isRespawnZoneなピース)= チェックポイント。Playerの位置がいずれかの
    // 範囲(position±size/2)に入ったら、その respawnPoint を以後の復活地点として登録する(範囲では死なない)。
    // ステージにゾーンを追加するだけで済むよう、ゾーンごとの個別コードは書かない設計。
    void UpdateRespawnZones();
    // point の真下(point.y 以下)で一番高い床/階段(マーカー以外)または地面の上面の高さ。
    // StageEditer の「真下の床に下ろす」で使う。見つからなければ false。
    bool TryGetFloorTopBelow(const Vector3& point, float& outTopY) const;
    // とげゾーンに来た時のカメラ演出(1回だけ、とげの方向へ向けて戻す)を更新する。
    void UpdateTutorialCameraCue(float deltaSeconds);
    // カメラ演出を今の位置から再生し始める(トリガー到達時と DebugUI の Test から呼ぶ)。
    void StartTutorialCameraCue();
    // カメラ演出を止め、止めていた入力を戻す。
    void StopTutorialCameraCue();
    // 矢印が今指している目的地(未通過の中継地点、無ければゴール)。
    Vector3 GetGuideTargetPosition() const;
    // 目的地がゴールか(中継地点を全部通り過ぎた)。
    bool IsGuideTargetGoal() const;
    enum class GuideIndicator { None, Edge, OnScreen };
    // 目的地を画面のどこに知らせるか(端の矢印 / 画面の中の目印 / 出さない)。
    // outScreen は目的地の上の点の画面座標(ビューポート基準)、outView はビュー空間の座標。
    GuideIndicator ComputeGuideIndicator(Vector3& outTarget, Vector3& outScreen, Vector3& outView) const;
    // 端の矢印が出た時の音・足元の矢印を毎フレーム決める(§3.2・§3.3)。
    void UpdateGuideIndicators(float deltaSeconds);
    bool DoesCurrentStageUseTimeLimit() const;
    const char* GetCurrentStageDebugName() const;

    // -----------------------------
    //  制限時間タイマー(15秒)の更新。ロード中は進めず、Playerが操作可能に
    //  なった瞬間(RestartStage)から減少を開始する。0秒でGameOverSceneへの
    //  遷移を1回だけ要求する。
    // -----------------------------
    void UpdateStageTimer(uint64_t deltatime);
    // WASDのいずれかが押されているか(タイマー開始トリガー用)。
    bool IsPlayerProvidingMovementInput() const;
    void UpdatePauseUiInput();
    void OpenPauseMenu();
    void ResumeGameplay();
    void OpenSettings();
    void StepBackPauseUi();
    void ApplyEditedSettings();
    // ---- 設定のテストとプレビュー(2026-11-21 依頼者確定。docs/第3回審査会/設定のテストとプレビュー.md) ----
    // テスト: 設定画面で選んだ行の値だけを今のゲームに入れて遊んでみる。クイックホイールで 設定に戻る・切り替え・決める・キャンセル。
    enum class SettingTestId { None, DashToggle, DashBob, BuildHoldPlace, EditView, MouseSensX, MouseSensY,
        PadSensX, PadSensY, PadEditSensX, PadEditSensY, PadInvertY, PadDeadLeft, PadDeadRight, DashFov };
    SettingTestId GetSelectedSettingTestId() const;   // 設定画面で今選んでいる行(テストできない行は None)
    static const char* GetSettingTestName(SettingTestId id);
    static bool IsSettingTestOnOff(SettingTestId id);   // 2つから選ぶ行か(数値の行でないか)
    static int ReadSettingTestValue(const GameSettingsSnapshot& s, SettingTestId id);
    static void WriteSettingTestValue(GameSettingsSnapshot& s, SettingTestId id, int value);
    static std::string FormatSettingTestValue(SettingTestId id, int value);
    bool BeginSettingTest();          // 設定画面のテストのボタン
    void ApplySettingTestValue(int value);
    void ReturnToTestedSetting();     // ホイールの「設定に戻る」・テスト中の Esc / Menu
    void ToggleSettingTest();         // ホイールの「切り替え」
    void ConfirmSettingTest();        // ホイールの「この設定に決める」(その行だけ保存)
    void CancelSettingTest();         // ホイールの「キャンセル」(テストの前の値に戻す)
    void ExecuteSettingWheelItem(int index);
    void UpdateSettingTestInput();    // テスト中の入力(ゲーム中)
    void DrawSettingTestOverlay();    // テスト中の札とクイックホイール
    // プレビュー: 選んでいる行の映像(assets/preview/<名前>.mp4)を右の説明欄に流す。対象の行だけ名前を返す(ほかは nullptr)。
    const char* GetSelectedPreviewName() const;
    void TogglePreview();
    void ClosePreview();
    void DrawPreviewVideo(float paneX, float paneY, float paneWidth, float paneBottom);
    bool ExecuteDebugScriptSettingTestCommand(const std::string& command, std::istringstream& args);
    void CancelEditedSettings();
    void BeginBindingWait(InputAction action);
    void CommitPendingBinding(bool replaceExisting);
    void ActivateBuildPieceMode(BuildPieceMode mode);
    // ダッシュ中は素手にし、ダッシュをやめたら持っていた建築に戻す(編集中は編集のまま。2026-11-17)。
    void UpdateDashBareHands();
    // ダッシュ中のカメラの揺れ(見た目だけ。足が着いたコマで一番上を向く。2026-11-17)。
    void UpdateDashCameraBob(float deltaSeconds);
    void UpdateDashFov(float deltaSeconds);   // ダッシュ中に視野を広げる(2026-12-04)
    BuildingPieceRecord* FindEditableWallUnderCursor();
    // 今持っている建築の種類(建築中だけ)。編集・こわすの相手は、この種類なら開けた穴も含めて当てる(2026-11-25)。
    bool TryGetHeldBuildType(BuildingType& outType) const;
    BuildingPieceRecord* FindEditablePieceUnderCursor();

    // -----------------------------
    //  画面中央カーソル(ピッチ込みの3D方向)が指している破壊可能なピースを
    //  探す。Wall/Floor/Stairsを問わず、isFixedGeometryなステージ固定ピースは
    //  対象外(Xキーの任意ピース破壊、破壊案内UIの両方から使う)。
    // -----------------------------
    const BuildingPieceRecord* FindDestructiblePieceUnderCursor() const;

    // -----------------------------
    //  カーソルが指す破壊可能ピースを1つ破壊する(根本判定による連鎖崩壊込み)。
    // -----------------------------
    bool TryDestroyPieceUnderCursor();
    // 指定したピースを壊す(X と台本の DESTROY_AT の共通)。支えが無くなって一緒に崩れた物があれば知らせる。
    bool DestroyPieceWithFeedback(BuildingType type, const BuildingGridCoord& gridCoord);
    bool TryBeginWallEdit();
    // 編集開始時、実際のマウスカーソルを対象壁の中心の画面座標へ移動させ、
    // どの壁を編集する場合も初期カーソル位置が必ず3x3マスの真ん中になるようにする。
    void CenterMouseCursorOnWall(const BuildingPiecePlacement& placement) const;
    void CancelWallEdit();
    // プレイヤーの操作で編集を終える(決めた・やめた・元に戻した)。建築中に始めた編集なら建築中へ戻す。
    void FinishWallEditByPlayer();
    // 編集を始めた時: 対象の今開いている穴を「選んである」状態にして始める。
    void SetupEditSelectionFromTarget();
    // 選んでいるマスを、編集を始めた時の選び方(今開いている穴)へ戻す。
    void ResetEditSelection();
    // 選んでいるマスを全部外す。
    void ClearEditSelection();
    // 選んでいるマスが、編集を始めた時(今の形)と違うか。
    bool IsEditSelectionChanged() const;
    // F / Enter: 形が変わっていれば決定、変わっていなければやめる(docs/練習場と編集の直し_仕様書.md §2.4)。
    void ConfirmOrExitWallEdit();
    // 編集中に建築のボタン(壁・床・階段・コントローラーの切り替え)を押したら、編集を終えて(形を変えていれば決めて)
    // その建築を持つ(2026-11-21 依頼者確定)。編集の操作と同じキー・ボタンは編集の操作のまま。建築に移ったら true。
    bool TryLeaveEditForBuildButton();
    void RefreshEditOverlay();
    void SelectCurrentEditCell();
    // なぞり: 押し始め(足す/外すを決める)・1マス・離した時(形が変わっていれば決定)。
    void BeginEditDrag(int startCell);
    void ApplyEditDragCell(int cellIndex);
    void FinishEditDrag();
    bool TryGetEditCellFromAim(int& cellIndex) const;
    bool ApplySelectedEditPattern();
    bool ResetCurrentEditTarget();
    bool IsSelectedPattern(const std::array<bool, 9>& pattern) const;
    std::string BuildSelectedCellsText() const;
    // ---- 編集の見直し(docs/編集の見直し_仕様書.md)----
    // 編集の形の決まり(EditPatterns.txt)を読み、通れるかの計算に使う大きさを渡す。
    void LoadEditPatterns();
    void UpdateEditPatternBodyParams();
    // 今の対象が壁(0)か床(1)か。
    int GetEditTargetKindIndex() const;
    // 今選んでいるマス(m_selectedEditCells)を形のビットにする。
    std::uint16_t GetSelectedEditMask() const;
    // 形のお手本: 選んでいるお手本(m_editPatternIndex)を、プレイヤーから見た向きに合わせて対象のマスへ当てはめる。
    // お手本なし(-1)なら、編集を始めた時の選び方へ戻す。
    void ApplyEditListSelection();
    // 形のお手本の欄(HUD)。編集中はいつも出す。
    void DrawEditListUI();
    // 使えない形を選んだ時の知らせ(赤い点滅・警告文・音)。
    void NotifyEditPatternDenied();

    // -----------------------------
    //  ステージ配置(Plain Wall/Floor/Stairs)の保存・読込。
    // -----------------------------
    bool SaveStageLayout() const;
    bool LoadStageLayout();
    const std::string& GetActiveStageLayoutFileName() const;
    // StageLayout と対になるサイドカー(グループ / カスタム名)。StageLayout 本体には触れない。
    std::string GetActiveStageHierarchyFileName() const;

    // StageEditer用: placement からステージ形状ピースを1つ生成して BuildingManager へ登録する。
    // LoadStageLayout の生成手順と共通。既定は isEditable=false/isFixedGeometry=true。
    // editable=true にすると isEditable=true(Play 中に F で 3x3 編集できる壁/床)として生成し、
    // セルは全て solid で初期化する。
    BuildingPieceComponent* CreateStagePiece(const BuildingPiecePlacement& placement,
                                             bool editable = false);
    // StageEditer用: 指定ピースを取り除く。
    bool RemoveStagePiece(BuildingPieceComponent* component);
    // StageEditer用: 明示リストを StageLayout.txt 形式で書き出す(Apply の選択反映で使う)。
    bool WriteStageLayoutPlacements(const std::vector<BuildingPiecePlacement>& placements) const;

    // -----------------------------
    //  ステージオブジェクト(迫る壁・とげ・建築禁止・矢印の中継地点・カメラ演出・テキストUI)。
    //  実装は scene/GameSceneStageObjects.cpp。仕様は docs/チュートリアルステージ_実装仕様書.md §4。
    // -----------------------------
    bool UsesStageObjects() const { return m_stageObjectsActive; }
    bool PersistsEditablePieces() const;
    std::string GetActiveStageObjectsFileName() const;
    void LoadStageObjects();
    bool SaveStageObjectsFile() const;
    // SPAWN / GOAL / FALL_DEATH_Y をゲームへ反映する(読み込み時・エディタで変えた時)。
    void ApplyStageObjectSpawnGoal();
    // 設定値(m_stageObjects)から、動く物・描く物を作り直す。値を変えたら呼ぶ。
    void RebuildStageObjectRuntime();
    void DestroyStageObjectRuntime();
    // やり直し(RestartStage)で、迫る壁・演出・テキストの状態を最初へ戻す。
    void ResetStageObjectState();
    void UpdateCrushers(float deltaSeconds);
    void ResolvePlayerVsCrushers();
    // カメラの遮蔽掃査: 半径 radius の球を origin から direction へ動かした時に、迫る壁の板へ最初に当たる距離。
    bool FindNearestCrusherHitDistance(const Vector3& origin, const Vector3& direction, float maxDistance,
        float radius, float& outDistance) const;
    // 動く壁の板の上面を足場として探す(docs/動く壁に乗る_仕様書.md §2.1)。足元の円(半径 footMargin)が板の上面に
    // 掛かり、前の位置の足元が上面の少し下より上にある時だけ乗れる(下から板の中へ吸い上げない)。
    bool TryGetCrusherSupportTopY(const Vector3& previousPosition, const Vector3& position, float footMargin, float& outTopY) const;
    // その位置(足元)が動く壁の板の上面の範囲(足元の円を含む)にあるか。建築の判定・自走検証用。
    bool IsOnCrusherTop(const Vector3& position, float footMargin, float tolerance) const;
    void UpdateSpikeFields();
    // やられる判定のある迫る壁のレーンの中にいるか(板の動きに関係なく、レーンの範囲で見る)。
    bool IsInsideKillCrusherLane(const Vector3& position) const;
    void UpdateStageGuide();

    // -----------------------------
    //  ステージ進捗バー(スタート→中継地点→ゴールの道のりの、どこまで来たか)。
    //  仕様: docs/ステージ進捗バー_仕様.md
    // -----------------------------
    void UpdateStageProgress(float deltaSeconds);
    bool BuildStageProgressRoute(std::vector<Vector3>& outRoute) const;
    float ComputeStageProgressTarget() const;
    void GetStageProgressTickRatios(std::vector<float>& outRatios) const;
    void UpdateStageCamCues(float deltaSeconds);
    void StartStageCamCue(int index);
    void StopStageCamCue();
    // 演出カメラ(flyover / overhead)のキーの並びを作る(docs/ゴールのアピール演出_仕様書.md §3)。
    void BuildStageCueCameraKeys(const CamCueDef& cue);
    // その名前のカメラ演出が今、注目先で止まっている(③)か。TEXTUI の cue= と目印の強調に使う。
    bool IsStageCueHolding(const std::string& name) const;
    // 演出カメラ(俯瞰。flyover / overhead)へ切り替えている間か。
    bool IsStageCueCameraPlaying() const { return m_stageCueActive >= 0 && m_stageCueUsesCamera; }
    // 演出を飛ばして④(戻る)へ。Space / 左クリック、台本の SKIP_CUE。
    void SkipStageCamCue();
    // 目印(MARKER)の位置・出し入れ・強調。
    void UpdateStageMarkers();
    // ---- 練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3) ----
    // 今の行の条件を見て ✓ を付け、目印(GHOST)の出し入れ・札の点滅を決める。
    void UpdateLessons(float deltaSeconds);
    // やることリストを最初からにする(やり直し・作り直しの時)。
    void ResetLessonState();
    // 目印(GHOST)の見た目を作る/消す。RebuildStageObjectRuntime から呼ぶ。
    void RebuildLessonGhosts();
    // 目印を出す/消す(エディタで止まっている間は全部出す)。
    void UpdateLessonGhostVisibility(bool showAll);
    // 行の条件(build:wall / ghost:名前 / area:箱 / edit:start|pattern|applied。| でどちらか)を満たしているか。
    bool IsLessonConditionMet(const std::string& condition) const;
    // 目印の所に条件どおりの物があるか(置く目印 = プレイヤーが置いた同じ種類 / 開ける目印 = そのマスが全部開いている)。
    bool IsLessonGhostDone(const GhostDef& ghost) const;
    bool IsLessonGhostOpened(const GhostDef& ghost) const;
    // 目印の場所のピースの置き方(形・向き・大きさ)。
    BuildingPiecePlacement MakeLessonGhostPlacement(const GhostDef& ghost) const;
    // 開ける目印の対象(その場所にある同じ種類の壁・床)。無ければ nullptr。
    BuildingPieceComponent* FindLessonGhostTarget(const GhostDef& ghost) const;
    // 今のやることリストの、その札を点滅させるか(wall / floor / stairs / wheel / place / edit / confirm)。
    bool IsLessonKeyFlashing(const char* key) const;
    // 今出しているやることリスト(m_stageObjects.lessons の番号。-1 = なし)と、その行(order の小さい順)。
    int GetActiveLessonIndex() const { return m_activeLessonIndex; }
    std::vector<const StepDef*> GetLessonSteps(int lessonIndex) const;
    // 説明の札(STEP の intro)。出ている間はゲームを止める。決定で閉じ、飛ばすで今のリストを終える(2026-11-26)。
    bool IsLessonCardOpen() const { return m_lessonCardOpen; }
    // 札が出ている間の入力(決定・飛ばす)。OnUpdate から毎フレーム呼ぶ。
    void UpdateLessonCardInput(float deltaSeconds);
    void CloseLessonCard();
    // 建築を持ち替える行の札を、その建築のボタンで閉じて持たせる(閉じたら true)。
    bool TryCloseLessonCardByBuildButton();
    // 今のやることリストを飛ばす(全部終わった扱い)。
    void SkipActiveLesson();
    // 今の行の allow= から、使えない操作を GameSettings に入れる(札が出ていない・練習が無い時は全部使える)。
    void ApplyLessonInputBlock();
    // 今の行(札が出ていなければ nullptr)。
    const StepDef* GetCurrentLessonStep() const;
    // その行を欄に出すか(delay= / start= を待っている今の行は出さない。2026-12-07)。
    bool IsLessonStepShown(int lessonIndex, int stepIndex) const;
    void UpdateLessonTracking();
    void ResetLessonTracking();
    int GetLessonHeldBuildKind() const;
    bool IsLessonScriptBypass() const;
    void AimLessonCameraAt(const Vector3& target);
    void RunLessonStepSetup(const StepDef& step);
    // focus: で向けたピースを、その行の間(壊すまで)光らせ続ける。
    void UpdateLessonFocusFlash(const StepDef* currentStep);
    void UpdateLessonBlocks(float deltaSeconds);
#if GAME_ENABLE_GAME_UI
    // 左上(ハートの下)のやることリストの欄と「OK！」。
    void DrawLessonUI();
    // 画面の真ん中の説明の札と、画面の下寄りの今の行。
    void DrawLessonCardUI();
#endif
    void UpdateTextUi(float deltaSeconds);
    void UpdateCrusherSlabTransforms(std::size_t index);
    // 迫る壁の板と重なる・建築禁止の範囲に入る位置には置けない。
    bool IsPlacementBlockedByStageObjects(const BuildingPiecePlacement& placement) const;
    // ---- ステージの範囲(外へ出られない・外に建築できない) ----
    // 置けない理由(警告文を出し分ける)。
    enum class StagePlacementBlock { None, OutsideStage, NoBuildZone, Crusher, CrusherTop };
    StagePlacementBlock GetStagePlacementBlock(const BuildingPiecePlacement& placement) const;
    // ステージの床・階段・とげ床のマスから範囲を作り直す(ピースが変わった時だけ)。
    void RebuildStageBoundsIfNeeded();
    // 範囲を使うか(objects を使うステージのプレイ中。ステージ作成モードでは使わない)。
    bool IsStageBoundsEnabled() const;
    // 見えない壁にぶつかった時の警告・赤い格子・SE。
    void UpdateStageBoundsFeedback(float deltaSeconds);
    // 画面上部の警告文(ステージの外・建築禁止)。
    void ShowStageWarning(const char* text);
    // 迫る壁の左右の面(軸方向の座標)。A=マイナス側 / B=プラス側。
    void GetCrusherFaces(std::size_t index, float& faceA, float& faceB) const;
    // テキストUIの外接矩形(回転込みの4隅、画面座標)。表示できない時は false。
    bool ComputeTextUiQuad(int index, float vpX, float vpY, float vpW, float vpH,
                           float outCorners[8], float& centerX, float& centerY,
                           float& rotHandleX, float& rotHandleY) const;
    // テキストUIで使う文字をフォントへ焼くよう頼む(新しい字があれば次のフレームで焼き直す)。
    void RequestTextUiGlyphs() const;
#if GAME_ENABLE_GAME_UI
    void DrawStageTextUi();
#endif
#if GAME_ENABLE_DEBUG_UI
    // 追加のスクリプトコマンド(OBJ_ADD / ASSERT_CRUSHER_PHASE など)。処理したら true。
    bool ExecuteStageObjectScriptCommand(const std::string& command, std::istringstream& args);
    // 審査会モードの台本の命令(GameScenePresentation.cpp)。
    bool ExecutePresentationScriptCommand(const std::string& command, std::istringstream& args);
#endif

    // プレイヤーのデバッグ調整 UI 本体(ImGui ウィジェットのみ。Begin/End は呼ばない)。
    // Player Information ウィンドウと、StageEditer の Inspector(プレイヤー選択時)で共用する。
    void DrawPlayerParametersEditor();
    // Fortnite 寄せ(試し)の切り替えの欄(DrawPlayerParametersEditor の一番上に出す)。
    void DrawFortniteTrialSection();

#pragma endregion

#if GAME_ENABLE_DEBUG_UI
// -----------------------------
//  AIが手動操作なしで建築・編集を検証するためのデバッグスクリプト。
//  DebugScript.txtが存在する場合のみ起動時に読み込み、キー/マウス入力を介さず
//  既存のprivate関数を直接呼び出して1行ずつ実行する。Releaseビルドでは
//  GAME_ENABLE_DEBUG_UIごとコンパイルから除外されるため本編には影響しない。
// -----------------------------
#pragma region AIデバッグスクリプト

    void LoadDebugScriptIfPresent();
    // F13: TPS_ENABLE_EDITOR_SCRIPT=1 の時だけ EditorScript.txt を同じ実行系へ読み込む。
    void LoadEditorScriptIfPresent();
    void WriteEditorSelfTest();
    void UpdateDebugScript(uint64_t deltatime);
    void ExecuteDebugScriptLine(const std::string& line);
    void ExecuteDebugScriptTeleport(std::istringstream& args);
    void ExecuteDebugScriptFaceYaw(std::istringstream& args);
    void ExecuteDebugScriptCameraYaw(std::istringstream& args);
    void ExecuteDebugScriptCameraPitch(std::istringstream& args);
    void ExecuteDebugScriptDestroyAt(std::istringstream& args);
    void ExecuteDebugScriptSetBuildMode(std::istringstream& args);
    void ExecuteDebugScriptJump();
    // 指定した向きへ指定秒数だけ歩かせる(歩行中の当たり判定の自走検証用)。
    void ExecuteDebugScriptWalk(std::istringstream& args, bool cameraRelative = false);
    // 歩いている途中の全フレームをまとめて検査する(すり抜け・押し出し・ガタつき)。
    void ExecuteDebugScriptTrackBegin();
    void ExecuteDebugScriptTrackAssert(std::istringstream& args);
    // 指定座標で体がピースの中に入っているかを検証する。
    void ExecuteDebugScriptAssertInsidePiece(std::istringstream& args);
    void ExecuteDebugScriptClimb();
    void ExecuteDebugScriptCreateStageMode(std::istringstream& args);
    void ExecuteDebugScriptQuickPlace(std::istringstream& args);
    void ExecuteDebugScriptPlaceGrid(std::istringstream& args);
    void ExecuteDebugScriptPlaceRespawnZone(std::istringstream& args);
    void ExecuteDebugScriptAssertRespawnAt(std::istringstream& args);
    void ExecuteDebugScriptBeginEditAt(std::istringstream& args);
    void ExecuteDebugScriptSelectPattern(std::istringstream& args);
    void ExecuteDebugScriptAssertPieceCount(std::istringstream& args);
    void ExecuteDebugScriptAssertFloorCells(std::istringstream& args);
    void ExecuteDebugScriptAssertPiecePresence(std::istringstream& args, bool expectedPresent);
    void ExecuteDebugScriptAssertFloorSupport(std::istringstream& args);
    void ExecuteDebugScriptAssertCeiling(std::istringstream& args);
    // 指定座標で体(腰〜頭)が床の板にぶつかって押し戻されるかを検証する。
    void ExecuteDebugScriptAssertBodyBlocked(std::istringstream& args);
    void ExecuteDebugScriptAssertRayHit(std::istringstream& args);
    void ExecuteDebugScriptAssertStage(std::istringstream& args);
    void ExecuteDebugScriptAssertTimeLimit(std::istringstream& args);
    void ExecuteDebugScriptAssertShadowed(std::istringstream& args);
    void ExecuteDebugScriptAssertPreview(std::istringstream& args);
    void ExecuteDebugScriptAssertPlacementAllowed(std::istringstream& args);
    void ApplyDebugStageOverrideIfPresent();
    std::string ExpandStageNameInPath(const std::string& path) const;
    // 編集の見直しの台本コマンド(SELECT_CELLS / EDIT_MODE / LIST_SELECT / CONFIRM_EDIT / ASSERT_EDIT_* /
    // ASSERT_PIECE_CELLS / SELFTEST_EDIT_ALL)。扱ったら true。
    bool ExecuteDebugScriptEditPatternCommand(const std::string& command, std::istringstream& args);
    // FORTNITE_TRIAL / ASSERT_GRID_SIZE / ASSERT_SPRINT_SPEED。扱ったら true。
    bool ExecuteDebugScriptFortniteTrialCommand(const std::string& command, std::istringstream& args);
    // 落下地点の丸い影(課題用・一時的。GameSceneDropShadow.cpp)。DROP_SHADOW / ASSERT_DROP_SHADOW。
    bool ExecuteDebugScriptDropShadowCommand(const std::string& command, std::istringstream& args);
    void ExecuteDebugScriptWait(std::istringstream& args);
    void ExecuteDebugScriptDumpPreview(std::istringstream& args);
    void ExecuteDebugScriptScreenshot(std::istringstream& args);
    void CaptureDebugScreenshotIfPending();

#if GAME_ENABLE_DEBUG_TOOLS
    // -----------------------------
    //  遠隔検証サーバ(TCP)からのコマンド。docs/TCP検証サーバ_実装仕様書.md を参照。
    //  受け取った1行をゲームスレッドで実行し、完了したら1行返す。
    // -----------------------------
    void UpdateRemoteCommands(uint64_t deltatime);
    RemoteControlServer::Result HandleRemoteCommand(const std::string& line, bool firstCall, std::string& reply);
    RemoteControlServer::Result HandleRemoteExec(const std::string& rest, bool firstCall, std::string& reply);
    RemoteControlServer::Result HandleRemoteKey(std::istringstream& args, bool firstCall, std::string& reply);
    RemoteControlServer::Result HandleRemoteClick(std::istringstream& args, bool firstCall, std::string& reply);
    RemoteControlServer::Result HandleRemoteShot(std::istringstream& args, bool firstCall, std::string& reply);
    RemoteControlServer::Result HandleRemoteAnim(std::istringstream& args, std::string& reply);
    bool HandleRemoteGet(std::istringstream& args, std::string& reply);
    void UpdateRemoteAnimationLog();

    // 遠隔コマンドの途中経過。
    float m_remoteDeltaSeconds = 0.0f;         // 今のフレームの秒数
    int m_remoteExecPhase = 0;                 // EXEC: 0=未実行, 1=WAIT/SCREENSHOT待ち
    int m_remoteKeyCode = -1;                  // KEY: 押しているDIKコード
    float m_remoteKeyRemainingSeconds = 0.0f;  // KEY: 残り時間
    int m_remoteClickButton = -1;              // CLICK: 押しているボタン
    int m_remoteSeqRemaining = 0;              // SHOT SEQ: 残り枚数
    int m_remoteSeqIndex = 0;                  // SHOT SEQ: 何枚目か
    float m_remoteSeqIntervalSeconds = 0.0f;   // SHOT SEQ: 撮影間隔
    float m_remoteSeqTimerSeconds = 0.0f;      // SHOT SEQ: 次の撮影までの残り
    std::string m_remoteSeqName;               // SHOT SEQ: 連番の名前
    bool m_remoteAnimLogEnabled = false;       // LOG ANIM: 記録中か
    float m_remoteAnimLogSeconds = 0.0f;       // LOG ANIM: 記録開始からの経過
#endif

    std::vector<std::string> m_debugScriptLines;
    std::size_t m_debugScriptIndex = 0;
    bool m_debugScriptActive = false;
    // 台本で動かしている間、練習の説明の札をすぐ閉じるか(LESSON_CARD_AUTO 0|1。初めは閉じる。
    // 札を確かめる台本だけ 0 にして LESSON_CARD_CONFIRM / LESSON_CARD_SKIP で閉じる)。
    bool m_debugLessonCardAuto = true;
    // TRACK_BEGIN 〜 TRACK_ASSERT: 歩いている途中の全フレームを検査するための記録。
    static constexpr std::size_t kDebugTrackMaxFrames = 4000;
    std::vector<Vector3> m_debugTrackPositions;
    // BODY_SHAPE で上書きする前の体の形(脚R・脚上端・胴R・胴上端・頭R・頭上端)。BODY_SHAPE restore で戻す。
    bool m_debugBodyShapeSaved = false;
    std::array<float, 6> m_debugSavedBodyShape{};
    bool m_debugTrackActive = false;
    uint64_t m_debugScriptWaitRemainingMicroseconds = 0;
    // WAIT_CRUSHER / WAIT_GAME_STATE: 条件を満たすまで、このフレームは止めて次のフレームで同じ行を実行し直す。
    bool m_debugScriptYield = false;
    // FRAME_SLEEP: 毎フレーム待つミリ秒(FPS を下げた時の当たり判定の調査用。0 = 待たない)。
    int m_debugFrameSleepMs = 0;
    bool m_zfightCapturing = false;   // ZFIGHT_CHECK: 箱を記録している1フレームの間 true
    std::string m_debugScriptStatus;
    std::string m_pendingScreenshotName;

    // F13: エディタ自動検証(EditorScript.txt)モード。
    bool m_editorScriptMode = false;
    bool m_selftestWritten = false;
    std::vector<std::pair<std::string, std::string>> m_selftestResults; // (feature名, "PASS"/"FAIL(..)"/"?")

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
    void DrawDebugWindow();
    void DrawPlayerInformationWindow();

    // -----------------------------
    //  建築システム用DebugUIを描画する。
    // -----------------------------
    void DrawBuildingDebugWindow();

    // -----------------------------
    //  ステージ作成(Plain Wall/Floor/Stairs)専用DebugUIを描画する。
    // -----------------------------
    void DrawCreateStageDebugWindow();

    // -----------------------------
    //  壁編集用DebugUIを描画する。
    // -----------------------------
    void DrawWallEditDebugWindow();

    // -----------------------------
    //  Sound(BGM/SE)動作確認用DebugUIを描画する。
    // -----------------------------
    void DrawSoundDebugWindow();

#pragma endregion
#endif

#if GAME_ENABLE_GAME_UI
// -----------------------------
//  本編用ゲームUI(Title/HUD/Clear/GameOver)を描画する。
// -----------------------------
#pragma region GameUI

    void DrawGameUI();
    bool IsEditorPausedForTextUi() const;
    float GetTextUiDrawAlpha(int index) const;
    void DrawClearScreen();
    void DrawScreenFade();

    void DrawGameSettingsUI();
    // ゲームHUDの描画基準矩形(x,y,w,h)。エディタ Play 中は GameView パネル、
    // 通常プレイでは全画面。SetGameUiViewport 未設定(w<=1)なら全画面を返す。
    void GetGameUiViewport(float& x, float& y, float& w, float& h) const;

    // マウス投影に使う実効ビューポート(原点/サイズ/カメラ行列)。
    // エディタ Play 中は GameView パネル、通常は実画面全体。
    void GetPickViewport(float& originX, float& originY, float& width, float& height,
                         Matrix4x4& view, Matrix4x4& projection) const;

    // -----------------------------
    //  残り時間タイマーUI(画面上部中央)を描画する。Debug機能ではなく本編の
    //  正式UIのため、Debug/Releaseの両方で呼び出す。
    // -----------------------------
    void DrawTimerUI();

    // 左上のライフ(ハート)と、中央上寄りの死因表示(「串刺しになって死んだ」など)。
    void DrawLifeUI();
    void DrawStageProgressBar();
    void DrawDeathMessageUI();
    void DrawStageWarningUI();

    // -----------------------------
    //  画面中央固定の建築カーソル(照準)を描画する。デバッグ表示ではなく
    //  正式なゲームUIのため、Debug/Releaseの両方で呼び出す。
    // -----------------------------
    void DrawBuildCursor();

    // -----------------------------
    //  カーソルが編集可能な壁を指している間、Fキー案内(□にF)を画面中央に
    //  表示する。デバッグ表示ではなく正式なゲームUIのため、Debug/Releaseの
    //  両方で呼び出す。
    // -----------------------------
    void DrawEditPrompt();

    // -----------------------------
    //  カーソルが破壊可能なピースを指している間、Xキー案内(□にX)を
    //  画面中央に表示する。デバッグ表示ではなく正式なゲームUIのため、
    //  Debug/Releaseの両方で呼び出す。
    // -----------------------------
    void DrawDestroyPrompt();

    // -----------------------------
    //  画面下中央の操作ガイド。通常/建築中/編集中で「今押すと意味のあるキー」だけを
    //  入れ替えて出す。キー名はキー設定(GameSettings)の現在の割り当てから作る。
    // -----------------------------
    void DrawControlGuide(float buildBarLeft);

    // -----------------------------
    //  画面右下の建築バー(壁/床/階段のスロット)。建築中の種類を強調し、
    //  まだ1度も置いていない種類は暗く出す(キーキャップだけは常に明るく出す)。
    //  戻り値はバーの左端X(操作ガイドがバーと重ならないよう位置をずらすのに使う)。
    // -----------------------------
    float DrawBuildBar();
    // 建築バーの上の札「建てられる数」(数字と残りの割合のバー)。札の上端を返す。2026-11-12
    enum class BuildLimitColor { Plenty, Half, Quarter };
    static BuildLimitColor GetBuildLimitColor(int remaining, int limit);
    float DrawBuildLimitPlate(struct ImDrawList* drawList, float left, float width, float bottom, int remaining, int limit);
    int m_buildLimitShownRemaining = -1;   // 前に描いた時の残りの数(変わった瞬間に動きを始める)
    int m_buildLimitShownLimit = 0;        // 前に描いた時の上限(変わったら動きを出さない)
    float m_buildLimitPopSeconds = 0.0f;    // 数字が跳ねる残り時間
    float m_buildLimitPlusSeconds = 0.0f;   // 「+1」を出す残り時間

    // -----------------------------
    //  行動誘導ピラー用: ゴールが画面内に見えていない間だけ、画面端に
    //  ゴール方向を示す矢印を描画する(ゴール目印自体が見えている間は出さない)。
    // -----------------------------
    void DrawGoalArrow() const;
    void DrawGuideOnScreenMarker(const Vector3& target, const Vector3& screen) const;
    void DrawStageEditerRuntimeUI();
    void StopStageEditerRuntime();
    void DrawPauseAndSettingsUI();
    void DrawPauseMenuUI();
    void DrawSettingsUI();
    void DrawMouseSettingsUI();
    void DrawControllerSettingsUI();
    void DrawSettingsFooterUI();
    void DrawPadBindWaitOverlay();
    void DrawKeyboardControlsUI();
    void DrawConfirmDialogUI();

#pragma endregion
#endif

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    // 本編Sceneで使う地面とPlayer。所有権はSceneBase/GameObject側が持つ。
    GameObject* m_groundObject = nullptr;
    GameObject* m_playerObject = nullptr;
    GameObject* m_buildGridObject = nullptr;
    GameObject* m_wallPreviewObject = nullptr;

    // 生成結果確認や後続機能の接続に使うComponent参照。所有権はGameObject側が持つ。
    BuildingGridRenderComponent* m_buildGridRenderComponent = nullptr;
    BuildingPieceComponent* m_wallPreviewComponent = nullptr;
    // 床を持って地面を狙った時に、そのマス1つ分だけ赤く見せるための板。
    GameObject* m_groundAimHighlightObject = nullptr;
    BuildingPieceComponent* m_groundAimHighlightComponent = nullptr;
    GroundRenderComponent* m_groundRenderComponent = nullptr;
    PlayerAnimationComponent* m_playerAnimationComponent = nullptr;
    PlayerBuildingCollisionComponent* m_playerBuildingCollisionComponent = nullptr;
    PlayerControllerComponent* m_playerControllerComponent = nullptr;
    PlayerGroundCollisionComponent* m_playerGroundCollisionComponent = nullptr;
    TransformDebugControlComponent* m_playerTransformDebugComponent = nullptr;

    // 壁・床へ拡張できるよう、配置済み建築物の管理はSceneから分ける。
    BuildingManager m_buildingManager;

    // StageSelectSceneで選ばれたステージ種別。生成物・Goal・Timerをここから分岐する。
    StageId m_currentStageId = StageId::Tutorial;
    bool m_isStageEditerRuntime = false;
    // SceneView/GameView 同時表示エディタモード。true の間は m_editor がUI・描画を受け持つ。
    bool m_isStageEditorEditor = false;
    // 保存した時の設定値(未保存の判定の基準)。
    mutable std::string m_savedDebugSettingsText;
    mutable bool m_hasSavedDebugSettingsText = false;
    std::unique_ptr<StageEditorController> m_editor;
    std::string m_stageLayoutFileName = "StageLayout.txt";
    bool m_applyToStageConfirmOpen = false;
    bool m_applyStageLayoutSelected = true;
    std::string m_stageEditerRuntimeMessage;
    bool m_pendingStageEditerAutoStopForDebug = false;
    int m_stageEditerAutoStopFrameCount = 0;
    bool m_pendingStageEditerAutoApplyDialogForDebug = false;
    int m_stageEditerAutoApplyDialogFrameCount = 0;

    // ゲームHUDの描画基準矩形。w<=1 の間は全画面基準(通常プレイ)。
    float m_gameUiViewportX = 0.0f;
    float m_gameUiViewportY = 0.0f;
    float m_gameUiViewportW = 0.0f;
    float m_gameUiViewportH = 0.0f;
    // GameView パネル描画時のカメラ行列(マウス投影用)。
    Matrix4x4 m_gameViewPickView = Matrix4x4::Identity;
    Matrix4x4 m_gameViewPickProjection = Matrix4x4::Identity;

    // プレイ/クリア/ゲームオーバーの進行状態。GameSceneはTitleSceneから
    // StageSelectSceneを経由してのみ生成されるため、常にPlayingから始まる。
    GameState m_gameState = GameState::Playing;

    // スタート/ゴールの目印GameObject。所有権はSceneBase側が持つ。
    GameObject* m_startMarkerObject = nullptr;
    GameObject* m_goalMarkerObject = nullptr;

    // ゴール判定に使う位置と半径。XZ距離で判定し、高さは1マス以内だけを許す。
    // 値は OnInit でステージ(本番 / 自動テスト用の旧レイアウト)に合わせて決める。
    Vector3 m_goalPosition = Vector3(0.0f, 0.0f, 0.0f);
    float m_goalReachRadius = 42.0f;

    // StageEditer の Play で使うスポーン/ゴール上書き。SetEditorPlayOverrides で設定し、
    // Goal 無しに戻した時のために既定値を保持しておく。
    bool m_hasEditorSpawnOverride = false;
    Vector3 m_editorSpawnOverride = Vector3(0.0f, 0.0f, 0.0f);
    // マーカーが無い時に使う、ステージ既定のスポーン/ゴール。
    Vector3 m_stageSpawnPosition = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 m_stageGoalPosition = Vector3(0.0f, 0.0f, 0.0f);
    // 自動テストが旧レイアウト(TestStageLayout.txt)で動いているか。
    bool m_useLegacyTestStage = false;
    // 行動誘導の矢印が指している中継地点の番号(全て通過するとゴールを指す)。
    std::size_t m_guideWaypointIndex = 0;
    // ステージ進捗バー: 0=スタート、1=ゴール。m_stageProgress01 は表示用に目標へ寄せた値。
    float m_stageProgress01 = 0.0f;
    float m_stageProgressTarget01 = 0.0f;
    bool m_stageProgressBarEnabled = true;
#if GAME_ENABLE_DEBUG_UI
    // 資料の Before/After 撮影用: 行動誘導の矢印を一時的に消す(Debug/Develop 限定。保存はしない)。
    bool m_debugHideGuideArrow = false;
#endif
    const float m_defaultGoalReachRadius = 42.0f;

    // ---- とげゾーン(ゾーンC)のカメラ演出: 来た時に1回だけ、溝のとげへカメラを向けて戻す ----
    // 値は DebugUI(ゲームシーン窓の Camera Cue)で調整し、GameSceneDebugSettings.txt の CameraCue* キーへ保存する。
    bool m_cameraCueEnabled = true;
    // 足元がこの箱(ワールド座標)に入ったら再生する。既定は溝(z=990〜)の手前1.5マス(高台の上)。
    // これより遠い位置で再生すると、溝の手前の縁に隠れてとげが見えない(自走スクショで確認)。
    Vector3 m_cameraCueTriggerMin{ 810.0f, 150.0f, 860.0f };
    Vector3 m_cameraCueTriggerMax{ 1080.0f, 260.0f, 990.0f };
    // カメラを向ける先。既定は溝の底の手前寄り(見下ろす角度を付けて、とげを画面に入れる)。
    Vector3 m_cameraCueLookTarget{ 945.0f, 0.0f, 1110.0f };
    float m_cameraCueTurnSeconds = 0.6f;     // 向けるまでの時間
    float m_cameraCueHoldSeconds = 1.2f;     // 向けたまま止める時間
    float m_cameraCueReturnSeconds = 0.6f;   // 元の向きへ戻すまでの時間
    bool m_cameraCueLockInput = true;        // 再生中はプレイヤーの移動・視点操作を止める
    // 再生状態。m_cameraCuePlayed はステージをやり直すまで true のまま(1回だけ再生する)。
    bool m_cameraCuePlayed = false;
    bool m_cameraCueActive = false;
    bool m_cameraCueSuppressingInput = false;
    float m_cameraCueElapsed = 0.0f;
    float m_cameraCueStartYaw = 0.0f;
    float m_cameraCueStartPitch = 0.0f;
    float m_cameraCueTargetYaw = 0.0f;
    float m_cameraCueTargetPitch = 0.0f;

    // このY座標以下まで落下したらGameOverにする。
    float m_stageFallDeathY = -400.0f;

    // ---- ライフ制と、やられた時の即時フィードバック ----
    // ライフの数(既定3)。ゲームシーン窓の Time Limit の下で変更し、GameSceneDebugSettings.txt の LifeStock へ保存する。
    int m_lifeStock = 3;
    int m_livesRemaining = 3;
    // やられてから復活(またはゲームオーバー)までの待ち時間中か。中はゴール・落下・タイマー・建築を止める。
    bool m_isDying = false;
    float m_deathElapsed = 0.0f;
    // やられた時の共通の演出(kDeath* の定数。GameScenePlay.cpp の UpdateDeathSequence)。
    //  m_deathHop: ② 跳ねて落ちるか(落下でやられた時は飛ばす)。m_deathPosition: やられた所(丸の中心)。
    //  m_deathFacingYaw: カメラの方を向いた向き。m_playerDownHidden: ② の後、復活するまでキャラを消しておく。
    //  m_respawnIrisElapsed: 復活してからの秒数(④ 丸く開く。開いていない時は -1)。
    bool m_deathHop = false;
    Vector3 m_deathPosition = Vector3(0.0f, 0.0f, 0.0f);
    float m_deathFacingYaw = 0.0f;
    bool m_playerDownHidden = false;
    float m_respawnIrisElapsed = -1.0f;
    // 演出のそれぞれの区切り(やられてからの秒)と、丸の大きさ(0 = 閉じて真っ黒、1 = 開いている)。
    float GetDeathHopEndSeconds() const;
    float GetDeathHopSeconds() const;
    // ② の形(D2 の見比べ用。0 = 跳ねて落ちる、1 = 跳ねずにその場で点滅、2 = 低く短く跳ねる)。台本の DEATH_HOP_STYLE で変える。
    int m_deathHopStyle = 1;   // やられた時の ② の形。11/09 依頼者が「その場で点滅」に決定(GameSceneDebugSettings.txt の DeathHopStyle)
    // 検証用: やられた演出の間に、キャラが当たり判定の位置へそのまま描かれたフレームの数(残像。0 であるべき)。
    int m_debugDeathGhostFrames = 0;
    float GetDeathRespawnSeconds() const;
    float GetDeathIrisOpenness() const;
    // ② の間、キャラの見た目の位置と向きを決める(当たり判定の位置は動かさない)。
    void UpdateDeathPose();
    // やられた時のカメラ(上へ引いて見下ろす。D1 案A)。復活・やり直しで TPS カメラへ戻す。
    void BeginDeathCamera();
    void EndDeathCamera();
    bool m_deathCameraActive = false;
    // やった動く壁(挟まれた時)。復活するまでその場で止める(D1 案B)。-1 = 無し。
    int m_deathCrusherIndex = -1;
    // ③ ④ の黒い丸。
    void DrawDeathIris();
    // 死因の表示(「串刺しになって死んだ」など)の残り秒数。復活した後もしばらく残す。
    float m_deathMessageRemaining = 0.0f;
    DeathCause m_lastDeathCause = DeathCause::Spike;
    Vector3 m_pendingRespawnPosition = Vector3(0.0f, 0.0f, 0.0f);
    // 調査用(開発ビルドのみ): 復活した後、何フレーム位置を debug_output/death_history.txt に残すか。
    int m_debugRespawnTraceFrames = 0;
    // 最後に入ったリスポーンゾーン(チェックポイント)の復活地点。登録済みなら、どの死因でもここから復活する。
    // RestartStage で消す(やり直し・Play し直しは最初から)。
    bool m_hasCheckpoint = false;
    Vector3 m_checkpointRespawnPosition = Vector3(0.0f, 0.0f, 0.0f);
    // 復活直後の無敵の残り秒数(とげのみ無効、落下は対象外)。0 より大きい間はキャラが点滅する。
    // B3 の After(Death Feedback ON)で復活した時だけ付く。
    float m_respawnInvincibleRemaining = 0.0f;
    // 資料の Before/After 撮影用: false なら従来どおり表示も待ち時間も無く、その場で戻す
    // (ゲームシーン窓 / スクリプトの DEATH_FEEDBACK で切り替える。保存はしない)。
    bool m_deathFeedbackEnabled = true;

    // 制限時間(秒)。RestartStageでリセットされるが、実際に減り始めるのは
    // Playerが最初に移動入力(WASD)をした瞬間から(CreateStageウィンドウの
    // +/-ボタンで調整できるよう、コンパイル時定数ではなくメンバー変数にしてある)。
    // Goal到達時は停止する。
    float m_stageTimeLimitSeconds = 15.0f;
    float m_stageTimeRemaining = m_stageTimeLimitSeconds;
    // 制限時間(タイマー)を使うか。ライフ制にしたので既定は OFF(9/15 依頼者指定)。
    // ゲームシーン窓 / StageManager の Inspector で切り替え、GameSceneDebugSettings.txt の TimerEnabled へ保存する。
    bool m_stageTimerEnabled = false;
    // 動き出してからの経過秒数(クリアタイム)。タイマーの ON/OFF に関わらず数える。
    float m_stageElapsedSeconds = 0.0f;
    bool m_isStageTimerRunning = false;

    // StageEditer: Play 中(未 Pause)に編集操作をしたら自動で Pause するか。
    // 案内モーダルのチェックで切り替え、GameSceneDebugSettings.txt に保存する。
    bool m_editorAutoPauseOnEdit = false;
    // Playerが最初に移動入力(WASD)をするまでタイマーを止めておくための印。
    // ロード直後、操作に慣れる間もなくタイマーが減ってしまう問題を防ぐ。
    bool m_hasPlayerStartedMoving = false;
    // 0秒到達によるGameOverScene遷移(SceneManager::RequestSceneChange)を
    // 1回だけ発行するための印(多重遷移禁止)。
    bool m_gameOverSceneRequested = false;
    // クリア画面(ゲーム画面の上に重ねる)。メニューは上から順。
    std::vector<ClearMenuItem> m_clearMenuItems;
    std::vector<std::string> m_clearMenuLabels;
    int m_clearMenuIndex = 0;
    // 今出しているのがゲームオーバー画面か(クリア画面と同じ作りで、色と見出しだけ違う)。
    bool m_resultIsGameOver = false;
    // クリアしてからの秒数(帯・メニューの出方を決める)。
    float m_clearScreenElapsed = 0.0f;
    StageId m_clearNextStageId = StageId::Tutorial;
    // 決めた項目。画面が真っ黒になってから行う。
    bool m_clearActionPending = false;
    ClearMenuItem m_clearPendingItem = ClearMenuItem::Retry;
    // 画面の黒いフェード。0 = 見える、1 = 真っ黒。m_screenFadingOut の間は暗くしていく。
    float m_screenFadeAlpha = 0.0f;
    bool m_screenFadingOut = false;
    PauseUiState m_pauseUiState = PauseUiState::Gameplay;
    SettingsTab m_settingsTab = SettingsTab::Mouse;
    MouseSensitivityAxis m_selectedMouseSensitivityAxis = MouseSensitivityAxis::X;
    PauseConfirmDialog m_confirmDialog = PauseConfirmDialog::None;
    GameSettingsSnapshot m_editingSettings;
    bool m_hasEditingSettings = false;
    InputAction m_waitingForInputAction = InputAction::Count;
    bool m_waitingForBindingMouseRelease = false;
    bool m_ignoreNextMouseLeftBinding = false;
    InputAction m_pendingBindingAction = InputAction::Count;
    InputAction m_conflictingBindingAction = InputAction::Count;
    InputBinding m_pendingBinding;
    std::string m_keyConfigMessage;

    // 8/24用MVPでは壁だけを配置対象にする。
    BuildingPiecePlacement m_wallPreviewPlacement;
    Vector3 m_wallSize = Vector3(300.0f, 300.0f, 20.0f);
    float m_buildGridSpacing = 300.0f;
    // 1段の高さ(壁の高さ・床を積む間隔・階段が登る高さ)。ふだんはグリッドと同じ。フリービルドの試しで「壁の高さの割合」を掛ける(2026-11-21)。
    float m_buildLevelHeight = 300.0f;
    float m_buildLevelRatio = 1.0f;
    // Fortnite 寄せ(試し)を当てている間、元の値を控える(設定ファイルには元の値を書く)。
    bool m_fortniteTrialApplied = false;
    float m_trialBaseGridSize = 0.0f;
    float m_trialBaseMoveSpeed = 0.0f;
    float m_trialBaseSprintSpeed = 0.0f;
    float m_wallThickness = 20.0f;
    float m_buildDistance = 300.0f;
    float m_buildMaxDistance = 600.0f;
    float m_editDistance = 150.0f;
    // カメラの既定値は「描画モデルの見た目の身長 約55」基準(PlayerPRS Scale 30 で実測。当たり判定は 40)。
    //  最大距離 = 55 × 2.3(Fortnite 参照比)、注視点 = 頭頂の少し下。実際の値は GameSceneDebugSettings.txt が優先。
    float m_tpsCameraDistance = 126.0f;
    float m_tpsCameraTargetHeight = 52.0f;
    float m_tpsMouseSensitivity = 0.0035f;
    // TPSカメラ生成直後の yaw/pitch。RestartStage/Stop で初期の視点向きへ戻すのに使う。
    float m_initialTpsCameraYaw = 0.0f;
    float m_initialTpsCameraPitch = 0.25f;
    // 今フレームの秒数(OnUpdate 先頭で更新)。
    float m_cameraFrameSeconds = 1.0f / 60.0f;

    // ===== [一時診断] カメラ遮蔽掃査の毎フレーム状態。原因確定後に撤去する。 =====
    BuildingManager::CameraProbeDebugInfo m_cameraProbeDebug;
    bool m_cameraProbeDebugHit = false;
    // [一時診断] 直近フレームで建築プレビューの更新(RefreshWallPreview)にかかった時間(マイクロ秒)。
    double m_debugPreviewMicros = 0.0;
    // 行動誘導の矢印の点滅用。表示し始めた時刻と最後に描いた時刻(ImGui::GetTime の秒)。
    // DrawGoalArrow は const のため mutable で持つ。
    mutable double m_guideArrowShownAt = -1.0;
    mutable double m_guideArrowLastDrawAt = -1.0;
    // ゴールの方向の知らせ(docs/できない理由とゴール矢印_仕様書.md §3)。毎フレーム UpdateGuideIndicators で決める。
    GuideIndicator m_guideIndicator = GuideIndicator::None;
    float m_guideSoundCooldown = 0.0f;    // 矢印が出た時の音を鳴らし直せるまでの秒数
    int m_guideSoundCount = 0;            // 鳴らした回数(自走検証の確認用)
    GameObject* m_guideGroundArrowObject = nullptr;
    GuideGroundArrowRenderComponent* m_guideGroundArrow = nullptr;
    float m_cameraProbeDebugClearFraction = 1.0f;
    Vector3 m_cameraProbeDebugPivot = Vector3(0.0f, 0.0f, 0.0f);
    float m_cameraProbeDebugSegmentLength = 0.0f;
    float m_cameraProbeDebugPlayerY = 0.0f;
    // 肩越しの横オフセット比率。L = 最大距離 × この値(docs/カメラ_仕様書.md §2.1)。
    static constexpr float kCameraLateralOffsetRatio = 0.157f;
    float m_playerMoveSpeed = 180.0f;
    float m_playerSprintSpeed = 324.0f;
    // 横・後ろへ動く時に、歩きとダッシュの速さへ掛ける倍率(前は 1)。
    float m_playerSideSpeedScale = 0.7f;
    float m_playerBackSpeedScale = 0.6f;
    // 移動キーを離してから止まるまでの秒数。長いと床の端から滑り落ちるので短くする。
    float m_playerWalkStopSeconds = 0.06f;
    float m_playerDashStopSeconds = 0.08f;
    float m_playerDashRampSeconds = 0.35f;   // ダッシュの走り出しで全速になるまでの秒数(2026-12-04。Fortnite 約 0.35 秒)
    // ジャンプ: 最高点 90(=1マス) のまま、滞空時間を参考動画(Fortnite)と同じ約1.1秒にする(9/24 依頼者指定)。
    //  最高点 = v^2 / 2g = 327^2 / 1190 ≒ 90、滞空時間 = 2v / g = 654 / 595 ≒ 1.10 秒。
    float m_playerJumpPower = 327.0f;
    float m_playerGravity = 595.0f;
    // Camera(移動入力)方向との角度差がこの値(度)以下の間はPlayerの向きを維持する。
    float m_playerYawFollowDeadzoneDegrees = 45.0f;
    // 遊びを超えた時に目標方向へ近づく回転速度(度/秒)。
    float m_playerYawFollowTurnSpeedDegrees = 480.0f;
    // 体の当たり判定は高さ3段(10/3 依頼者確定「案B」)。この2つが「胴」の半径と上端。
    float m_playerCollisionRadius = 18.0f;
    float m_playerCollisionHeight = 40.0f;
    // 脚(足元〜m_playerLegHeight)の半径。設定ファイルに無い時は胴と同じにする(負 = 未設定)。
    float m_playerLegRadius = -1.0f;
    float m_playerLegHeight = 24.0f;
    // 頭(床の板・天井・階段の下をくぐる判定だけに使う)。
    float m_playerHeadRadius = BuildingManager::kPlayerHeadRadius;
    float m_playerHeadTopHeight = BuildingManager::kPlayerHeadTopHeight;
    // 足場判定(床/階段の上面を掴む判定)だけに使う足元の円の半径。片足が床に乗っている
    // くらいの広さ(足の幅 + 足裏の半分)を既定値にする。Inspectorで詰められる。
    float m_playerFootSupportMargin = 8.0f;
    // 階段の踏み面まで歩いて乗れる段差の上限(直近の接地面から見た高さ)。
    float m_playerStairsStepUpHeight = 30.0f;
    Vector3 m_playerTeleportPosition = Vector3(750.0f, 0.0f, 750.0f);
    bool m_isBuildingMode = false;
    bool m_isCreateStageMode = false;
    BuildPieceMode m_buildPieceMode = BuildPieceMode::EditableWall;
    // ダッシュで素手にした時に持っていた建築(ダッシュをやめたら戻す)。
    bool m_dashRestoreBuild = false;
    BuildPieceMode m_dashRestorePieceMode = BuildPieceMode::EditableWall;
    // ダッシュ中のカメラの揺れ: 片側の角度(度)・入りと抜けの秒数(Inspector の Player。Apply To Stage で保存)と、今の効き具合。
    float m_dashBobDegrees = 0.15f;
    float m_dashBobBlendSeconds = 0.15f;
    float m_dashBobWeight = 0.0f;
    // ダッシュ中に視野を広げる(2026-12-04 依頼者)。広がり方(tan に掛ける倍率)・広がる秒数・今の効き具合(0〜1)。
    float m_dashFovScale = 1.17f;
    float m_dashFovSeconds = 0.35f;
    float m_dashFovWeight = 0.0f;
    float m_dashBobPhase = 0.0f;
    // 歩き・走りのアニメの見た目(Fortnite 寄せの欄。Apply To Stage で保存。2026-11-18)。ApplyPlayerDebugParameters でアニメへ渡す。
    bool m_animMatchSpeed = true;
    int m_animMoveClipSet = 0;         // 移動のアニメの組(PlayerAnimationComponent::ApplyMoveClipSet。2026-12-11)
    bool m_dropShadowEnabled = true;   // 落下地点の丸い影(課題用・一時的)
    float m_animWalkLean = 4.0f;
    float m_animDashLean = 14.0f;
    float m_animWalkSwing = 0.8f;
    float m_animDashSwing = 1.4f;
    float m_animBackLean = 0.0f;
    float m_animBackSwing = 0.3f;          // 後ろ歩きの肩の振り(2026-11-23)
    float m_animWalkElbowSwing = 0.8f;     // 肘の振り(読む時、無ければ肩と同じ値)
    float m_animDashElbowSwing = 1.4f;
    float m_animBackElbowSwing = 1.0f;
    // Floor/Stairsの厚み(縦方向のサイズ)。建築DebugUIのスライダーで個別調整する。
    float m_floorThickness = 20.0f;
    float m_stairsThickness = 20.0f;
    bool m_isBuildGridVisible = true;
    bool m_showPlayerCollision = false;
    // 足場判定の円(足元・半径=m_playerFootSupportMargin)を可視化する。
    bool m_showPlayerSupportCircle = false;
    // 床の板の頭当たりに使う頭の円(半径10・足元から55)を可視化する。
    bool m_showPlayerHeadCircle = false;
    // 見た目の身長(足元から55)と当たり判定の上端(足元から40)の線を可視化する。
    bool m_showPlayerVisualHeightLine = false;
    // 直近の接地面と、階段を歩いて登れる段差の上限(接地面+30)の線を可視化する。
    bool m_showPlayerStepLine = false;
    // 審査会で見せる当たり判定(体の形＋周りの壁・床のマス。docs/審査会モード_仕様書.md)。
    bool m_showCollisionView = false;
    // 建築ごとの当たり判定のワイヤフレーム(11/09 依頼者依頼。当たり判定の見直し用。設定ファイルには保存しない)。
    bool m_showBuildingCollisionWire = false;
    bool m_buildingCollisionWireXray = false;   // 壁の向こうの線も透かして描く
    int m_buildingCollisionWireRange = 4;       // キャラから何マス以内のピースを描くか(0 = 全部)
    // 審査会モード: パネルの一時停止(ステージを読み直すと解ける)と、「文をもう一度」「開始の演出」で範囲に関係なく出している文の番号。
    bool m_presentationPaused = false;
    std::vector<int> m_forcedTextUiIndices;
    // 審査会パネルの観察カメラ(キャラのカメラとは別。操作はステージエディタのカメラと同じ)。
    bool m_presentationObserving = false;
    CueCamera* m_observeCamera = nullptr;
    Vector3 m_observeTarget = Vector3(0.0f, 0.0f, 0.0f);
    float m_observeYaw = 0.0f;
    float m_observePitch = 0.5f;
    float m_observeDistance = 600.0f;
    // 審査会パネルで選んでいる演出・文・移動先の番号。
    int m_presentationCueIndex = 0;
    int m_presentationTextIndex = 0;
    int m_presentationWarpIndex = 0;
    bool m_isWallPreviewPlaceable = false;
    // プレビューを出す場所があるか(床でカーソルの先に置ける場所が無い時は false で、プレビューを隠す)。
    bool m_wallPreviewHasTarget = true;
    int m_wallYawQuarterTurns = 0;
    bool m_isWallEditMode = false;
    bool m_isSelectingEditCells = false;
    int m_hoveredEditCell = -1;
    BuildingPieceComponent* m_editTargetWallComponent = nullptr;
    mutable float m_debugEditMouseX = 0.0f;
    mutable float m_debugEditMouseY = 0.0f;
    mutable float m_debugEditLocalX = 0.0f;
    mutable float m_debugEditLocalY = 0.0f;
    mutable bool m_debugEditPlaneHit = false;
    mutable bool m_debugEditInsideWall = false;
    std::array<bool, 9> m_selectedEditCells = {
        false, false, false,
        false, false, false,
        false, false, false
    };
    std::string m_lastEditMessage;
    // 編集リストで選んでいる行(壁・床ごとに覚えておく。次の編集もそこから始める)。
    // 形のお手本で選んでいる行(壁・床ごと。-1 = お手本なし)。編集を始めるたびに -1 へ戻す。
    int m_editPatternIndex[2] = { -1, -1 };
    // 編集を始めた時の選び方(= 今開いている穴)。もう一度編集しても前の穴が残るように、ここから始める。
    std::array<bool, 9> m_editStartCells{};
    // 今のなぞりが「外す」なぞりか(選んであるマスから始めた時)。
    bool m_editDragRemoves = false;
    // この挑戦の間に形のお手本を選んだことがあるか(練習のやることリストの条件に使う)。
    bool m_editPatternChosen = false;
    std::vector<std::string> m_editPatternsLog;
    // 直前に編集できなかった理由(知らせ方を分ける)。Floating の時は浮く塊のマスを m_editFloatingCells に持つ。
    enum class EditDenyReason { None, Pattern, NotPassable, Floating, AllCells };
    EditDenyReason m_lastEditDenyReason = EditDenyReason::None;
    std::array<bool, 9> m_editFloatingCells{};
    // 編集のせいで周りのピースが浮く時の、浮くピースとマス(赤く点滅させる)。
    std::vector<BuildingManager::FloatingPiece> m_editFloatingNeighbors;
    // 建築中に編集を始めたか(終わった時に建築中へ戻す)。
    bool m_resumeBuildAfterEdit = false;
    // その時の警告文(ShowStageWarning は文の場所を持ち続けるので、ここに置く)。
    std::string m_editNeighborFloatingText;
    // ホイールで建築を切り替える時の、1目盛りに満たない回し量の残り。
    int m_buildWheelRemainder = 0;
    // 自走検証の WHEEL で入れるホイールの量(本物のホイールの代わり。次の建築の更新で使って0に戻す)。
    int m_debugInjectedWheel = 0;
    // 長押しで続けて置く: 建築中に押し始めた時だけ true。次に置けるまでの残り秒。
    bool m_buildHoldArmed = false;
    float m_buildHoldCooldown = 0.0f;
    // コントローラー(docs/コントローラー対応_仕様書.md)。
    //  m_padBuildHoldAction: 建築ボタン(RT/RB/LT)で置いた時、押し続けている間に続けて置くアクション。
    //  m_padEditCursor*: 編集中に右スティックで動かす仮のカーソル(ウィンドウのクライアント座標)。
    //   マウスが動いたら本物のカーソルへ戻す。
    InputAction m_padBuildHoldAction = InputAction::Count;
    // 建築のボタンの長押しで置く(2026-11-19。設定の「ゲーム」タブでオンの時):
    //  素手・別の種類から押した建築のボタンと、押している秒数・もう置いたか。キーボードとコントローラーのどちらで押したか。
    //  m_buildHoldPlaceSeconds はこれより長く押すと置く秒数(Inspector の Player > Build。Apply To Stage で保存)。
    InputAction m_buildPressAction = InputAction::Count;
    bool m_buildPressIsPad = false;
    float m_buildPressSeconds = 0.0f;
    bool m_buildPressPlaced = false;
    float m_buildHoldPlaceSeconds = 0.15f;
    // 画面の出し方(新しい方式＝フリップモデル＋待ち合わせ。2026-11-20)。起動した時に FramePacing が GameSceneDebugSettings.txt から読む。
    // ここは Inspector の表示と Apply To Stage の保存用(変えても起動し直すまで効かない)。
    bool m_flipPresent = true;
    float m_uiScale = 1.0f;   // ゲームのUIの大きさ(Inspector の Player > Display。2026-11-24)
    // ポーズのメニューでコントローラーが選んでいる項目と、そのフレームの A をメニューで使ったか(確認の窓で続けて使わない)。
    int m_pauseMenuIndex = 0;
    bool m_padConfirmConsumed = false;
    // 実際のマウスカーソルを隠すよう頼んだか(自走検証ではカーソルを動かさないので、頼んだ値を台本で確かめる)。
    bool m_cursorHideRequested = false;
    // 設定画面のコントローラーのタブで選んでいる行(枠で囲う)と列(0 = 値/ボタン、1 = 割り当てを外す ×)。
    int m_controllerSettingsRow = 0;
    // 設定の「ゲーム」タブで選んでいる行(0 難易度 / 1 ダッシュの入力 / 2 ダッシュのカメラの揺れ。2026-11-17)。
    int m_gameSettingsRow = 0;
    int m_controllerSettingsColumn = 0;
    bool m_controllerSettingsScrollToRow = false;   // コントローラーで行を動かした時だけ、その行が見える所までずらす
    // キーボードのタブで選んでいる行と列(0 = キーの欄、1 = 外す ×)。コントローラーのタブと同じ作り(2026-11-11)。
    int m_keyboardSettingsRow = 0;
    int m_keyboardSettingsColumn = 0;
    bool m_keyboardSettingsScrollToRow = false;
    // ボタンの割り当て(Fortnite と同じ流れ: 行を選んで A → 「ボタンを押してください」→ 押したボタン)。
    InputAction m_waitingPadBindAction = InputAction::Count;
    bool m_waitingPadBindReleased = false;          // 始めた時の A を離すまで待つ
    InputAction m_pendingPadBindAction = InputAction::Count;
    PadButton m_pendingPadBindButton = PadButton::None;
    // このフレームのコントローラーの入力を、設定画面の更新(UpdatePauseUiInput)で使ったか(描画の側で二重に使わない)。
    bool m_settingsPadConsumed = false;
    // 設定のテスト(2026-11-21)。
    bool m_settingTestActive = false;
    SettingTestId m_settingTestId = SettingTestId::None;
    int m_settingTestValue = 0;     // 試している値(設定画面で選んだ値)
    int m_settingTestBefore = 0;    // テストの前の値
    int m_settingTestApplied = 0;   // 今ゲームに入っている値(切り替えで変わる)
    SettingsTab m_settingTestTab = SettingsTab::Game;
    int m_settingTestRow = 0;
    GameSettingsSnapshot m_settingTestEditing;   // テストを始めた時の設定画面の中身(戻った時に続きから)
    bool m_settingWheelOpen = false;
    int m_settingWheelIndex = 0;    // 0 設定に戻る / 1 切り替え / 2 この設定に決める / 3 キャンセル
    float m_settingWheelMouseX = 0.0f;   // ホイールをマウスで選ぶ時に動かした量
    float m_settingWheelMouseY = 0.0f;
    // 設定のプレビュー(2026-11-21)。
    std::unique_ptr<VideoPreview> m_preview;
    std::string m_previewName;      // 流している(または見つからなかった)映像の名前
    bool m_previewMissing = false;
    // 前のフレームに出していた確認の窓(出した最初のフレームは、開いた時のボタンで続けて決めない)。
    PauseConfirmDialog m_lastDrawnConfirmDialog = PauseConfirmDialog::None;
    // 設定画面から出てポーズへ戻る(保存していない変更は捨てる)。
    void LeaveSettingsToPauseMenu();
    bool HasUnsavedSettings() const;
    // ボタンの割り当て待ち(UpdatePauseUiInput から)。
    void UpdatePadBindWait();
    void BeginPadBindWait(InputAction action);
    void CommitPadBinding(InputAction action, PadButton button);
    mutable bool m_padEditCursorActive = false;
    mutable float m_padEditCursorX = 0.0f;
    mutable float m_padEditCursorY = 0.0f;
    void UpdatePadEditCursor();
    void DrawPadEditCursor();
    // 自走検証の HOLD_PLACE on/off(本物の左クリックの長押しの代わり)。
    bool m_debugHoldPlace = false;
    bool m_debugHoldPlacePrev = false;

    // TPSCameraはCameraManagerが所有し、Scene側では設定変更用に非所有参照だけ持つ。
    TPSCamera* m_tpsCamera = nullptr;
    // 照準の大きさの倍率(資料の撮影用。台本の CURSOR_SCALE だけが変える。ふだんは 1)。
    float m_debugCursorScale = 1.0f;


    // 建築バー用: 壁/床/階段をそれぞれ1度でも置いたか(置くまではスロットを暗く出す)。
    std::array<bool, 3> m_hasPlacedBuildPiece = { false, false, false };

    // 「ひとつ戻す」(UndoBuild)用: プレイヤーが自分で置いたピースの履歴(新しいものが末尾)。
    // ステージのピース(ゾーンDの編集壁など)を消さないよう、全体の記録の末尾ではなくこの履歴から戻す。
    struct PlayerPlacedPiece
    {
        BuildingPieceComponent* component = nullptr;
        BuildingType type = BuildingType::Wall;
        BuildingGridCoord gridCoord{};
    };
    std::vector<PlayerPlacedPiece> m_playerPlacedHistory;

    // ---- ステージオブジェクト(設定値と、動いている状態) ----
    StageObjectSet m_stageObjects;
    StageScale::Factor m_stageScale;   // 今のステージを置いた時の倍率
    bool m_stageBuilt = false;          // CreateStageObjects が済んだか(倍率が変わった時の読み直しはその後だけ)
    // このステージで objects ファイル(ギミック・UI)を使っているか。
    bool m_stageObjectsActive = false;
    // ステージの範囲(見えない壁)と、ぶつかった時の見た目・警告。
    StageBounds m_stageBounds;
    double m_stageBoundsSignature = -1.0;
    GameObject* m_stageBoundaryObject = nullptr;
    StageBoundaryRenderComponent* m_stageBoundaryRender = nullptr;
    const char* m_stageWarningText = nullptr;
    float m_stageWarningRemaining = 0.0f;
    // 警告文を出す秒数(文の長さで決める)。
    static float GetStageWarningSeconds(const char* text);
    float m_stageWarningShownSeconds = 0.0f;   // 今の警告文を出し始めてからの秒数(フェードイン用)
    // SE を鳴らし続けないための待ち時間(見えない壁に押し付けている間)。
    float m_stageBoundsSeCooldown = 0.0f;
    // 自走検証用: 旧テストレイアウトでも編集できるピースを保存する(STAGE_PERSIST_EDITABLE)。
    bool m_forcePersistEditablePieces = false;
    std::vector<std::string> m_stageObjectsLog;
    enum class CrusherPhase { StartDelay, OpenHold, Closing, ClosedHold, Opening, Armed };
    struct CrusherRuntime
    {
        CrusherPhase phase = CrusherPhase::StartDelay;
        float timer = 0.0f;
        float offA = 0.0f;   // 中心からマイナス側の板の面までの距離(開=lane/2, 閉=0)
        float offB = 0.0f;   // 中心からプラス側の板の面までの距離
        bool stoppedA = false;
        bool stoppedB = false;
        // 板を止めている「受け」のプレイヤーの壁(1枚の壁は1枚の板しか止められない。仕様: docs/迫る壁_止め方_仕様書.md)。
        // ステージのピースで止まった時は記録しない(ステージのピースは壊れず、どの板でも止める)。
        std::vector<const BuildingPieceComponent*> stopperA;
        std::vector<const BuildingPieceComponent*> stopperB;
        GameObject* slabA = nullptr;
        GameObject* slabB = nullptr;
        GameObject* stripeA = nullptr;
        GameObject* stripeB = nullptr;
    };
    std::vector<CrusherRuntime> m_crusherRuntime;
    // 上がるとげ(SPIKES rise=1)の動き。phase: 0=下がって待つ 1=予告 2=上がる 3=上がって待つ 4=下がる。
    //  fraction: とげが床から出ている割合(0=隠れている、1=上がりきった)。caps: 範囲の上にある床・階段(とげを止める)。
    struct SpikeCapRect { float minX, maxX, minZ, maxZ, bottom; };
    struct SpikeRuntime
    {
        SpikeFieldRenderComponent* render = nullptr;
        int phase = 0;
        float fraction = 0.0f;
        std::vector<SpikeCapRect> caps;
    };
    std::vector<SpikeRuntime> m_spikeRuntime;
    float m_spikeTime = 0.0f;   // 上がるとげの時計(やり直しで 0 に戻す)
    void UpdateRisingSpikes(float deltaSeconds);
    // 上がるとげの、今の段階と床から出ている割合を時計から求める。
    static void EvaluateRisingSpike(const SpikeDef& d, float time, int& phase, float& fraction);
    // 上がるとげの、(x, z) でとげの先が届いてよい一番上の高さ(上に床・階段があればその下の面)。
    float GetRisingSpikeTipCap(std::size_t index, float x, float z) const;
    // 砲台(docs/砲台_仕様書.md)。m_turretTime(やり直しで 0)から、決まった間隔で撃つ。
    struct TurretBullet
    {
        Vector3 pos = Vector3(0.0f, 0.0f, 0.0f);
        float traveled = 0.0f;   // 飛んだ距離(range を超えたら消す)
    };
    struct TurretRuntime
    {
        TurretRenderComponent* render = nullptr;
        int shotsFired = 0;      // 撃った数(時計から求めた「撃つはずの数」との差で撃つ)
        std::vector<TurretBullet> bullets;
    };
    std::vector<TurretRuntime> m_turretRuntime;
    float m_turretTime = 0.0f;
    int m_turretShotsTotal = 0;      // 撃った弾の合計(自走検証用。やり直しで 0)
    int m_turretPieceHitsTotal = 0;  // ピースに当たった弾の合計(自走検証用)
    int m_turretPlayerHitsTotal = 0; // キャラに当たった弾の合計(無敵で効かなかった分も。自走検証用)
    void UpdateTurrets(float deltaSeconds);
    // 弾の出る所(筒の先)。
    Vector3 GetTurretMuzzlePosition(const TurretDef& d) const;
    // 弾で壊れたステージのピース(編集できない物)。やり直し・エディタの Stop で作り直す。
    struct BrokenStagePiece
    {
        BuildingPiecePlacement placement;
        int editorId = 0;        // エディタのピースの番号(エディタの時だけ。作り直した物に付け直す)
    };
    std::vector<BrokenStagePiece> m_brokenStagePieces;
    void RestoreBrokenStagePieces();
    // 弾がピースに当たった時。壊せる物(プレイヤーが建てた物・BREAKABLE)なら数え、hits 発で壊す。
    void OnBulletHitPiece(BuildingPieceComponent* piece, int hitsToBreak);
    struct TextUiRuntime
    {
        int state = 0;          // 0=待ち 1=フェードイン 2=表示中 3=フェードアウト 4=済み
        float sinceEnter = 0.0f;
        float alpha = 0.0f;
        bool shown = false;     // once 用: 1度でも出したか
        bool armed = true;      // 範囲を一度出るまで再表示しない
    };
    std::vector<TextUiRuntime> m_textUiRuntime;
    std::vector<GameObject*> m_stageObjectGameObjects;
    // カメラ演出(汎用版)。
    int m_stageCueActive = -1;
    std::vector<bool> m_stageCuePlayed;
    bool m_stageCueSpawnPending = false;
    float m_stageCueElapsed = 0.0f;
    float m_stageCueStartYaw = 0.0f;
    float m_stageCueStartPitch = 0.0f;
    float m_stageCueTargetYaw = 0.0f;
    float m_stageCueTargetPitch = 0.0f;
    bool m_stageCueSuppressingInput = false;
    // 演出カメラ(flyover / overhead)。演出の間だけ CameraManager で切り替える。
    CueCamera* m_cueCamera = nullptr;
    bool m_stageCueUsesCamera = false;
    float m_stageCueHoldStart = 0.0f;   // ③(注目先で止まる)の始まりの秒数
    float m_stageCueHoldEnd = 0.0f;     // ③の終わり = ④(戻る)の始まり
    float m_stageCueDuration = 0.0f;
    // 目印(MARKER)。m_stageObjects.markers と同じ順。
    std::vector<StageMarkerRenderComponent*> m_markerComponents;
    std::vector<GameObject*> m_markerObjects;
    // 「いつも見せる」目印を見せてよいか(この目印を使う演出の③が来たら true。やり直しで戻す)。
    std::vector<bool> m_markerRevealed;
    // ---- 練習のやることリスト ----
    // リストごとの進み(m_stageObjects.lessons と同じ順)。
    struct LessonRuntime
    {
        bool started = false;     // 範囲に入って出し始めた
        bool finished = false;    // 全部終わった(その挑戦の間はもう出さない)
        int doneCount = 0;        // ✓ が付いた行の数
        int introShownFor = -1;   // 説明の札を出し終えた行(doneCount の値)。同じ行で何度も出さない
        int readyFor = -1;        // delay= / start= を満たして出し始めた行(doneCount の値)
        float waitElapsed = 0.0f; // 前の行ができてからの秒数(delay= を数える)
    };
    // move: / camera: の条件(今の行を出してから歩いた距離・カメラを動かした角度。2026-12-07)。
    float m_lessonMoveDistance = 0.0f;
    float m_lessonCameraTurnDegrees = 0.0f;
    bool m_lessonTrackValid = false;
    Vector3 m_lessonTrackPos = Vector3(0.0f, 0.0f, 0.0f);
    float m_lessonTrackYaw = 0.0f;
    float m_lessonTrackPitch = 0.0f;
    // switch: の条件(この行を出してから持った建築の種類。出した時に持っていた種類は数えない)。
    std::set<int> m_lessonSwitchKinds;
    int m_lessonSwitchStartKind = -1;
    // 練習で focus: を向けたピース(その行の間、光らせ続ける)。
    BuildingPieceComponent* m_lessonFocusPiece = nullptr;
    // 進めない所(LESSON の block=)。押し戻す先と、警告文を続けて出さない間。
    Vector3 m_lessonBlockSafePos = Vector3(0.0f, 0.0f, 0.0f);
    bool m_lessonBlockSafeValid = false;
    float m_lessonBlockWarnCooldown = 0.0f;
    // 説明の札(STEP の intro)。出ている間はゲームを止め、決定で閉じる(2026-11-26)。
    bool m_lessonCardOpen = false;
    float m_lessonCardShownSeconds = 0.0f;  // 出してからの秒数(前の行を終えた押しで、すぐ閉じないように)
    std::vector<LessonRuntime> m_lessonRuntime;
    int m_activeLessonIndex = -1;
    float m_lessonOkRemaining = 0.0f;       // 「OK！」を出している残り秒数
    float m_lessonDoneTextRemaining = 0.0f; // 全部終わった時の文を出している残り秒数
    float m_lessonStepCooldown = 0.0f;      // 続けて ✓ が付く時の間(1行ずつ見えるように)
    bool m_lessonEditStarted = false;       // この挑戦の間に編集を始めたか(edit:start)
    bool m_lessonEditApplied = false;       // この挑戦の間に編集を決めたか(edit:applied)
    bool m_lessonDestroyed = false;         // この挑戦の間に X で壊したか(destroy:any。2026-11-26)
    // 目印(GHOST)の見た目(m_stageObjects.ghosts と同じ順。開ける目印は nullptr)。
    std::vector<GameObject*> m_lessonGhostObjects;
    // 開ける目印を付けているピース(消す時に戻す)。
    std::vector<BuildingPieceComponent*> m_lessonHintTargets;
    // 今の行で点滅させる札(空 = 無し)。
    std::string m_lessonFlashKey;
    // 切り替えの行(key=wheel)で、切り替えた先の種類の札も光らせる時の種類(wall / floor / stairs。空 = 無し)。
    std::string m_lessonFlashBuildTarget;    // 直近のやり直し以降にやられたか(ASSERT_DEATH_CAUSE の none 判定)。
    bool m_hasDiedSinceRestart = false;
    // StageEditer: Pause 中の GameView で選んでいるテキストUI(-1=なし)。
    int m_textUiGizmoSelected = -1;

#if GAME_ENABLE_DEBUG_CAMERA
    bool m_isDebugFreeCameraActive = false;
#endif

#if GAME_ENABLE_DEBUG_UI
    DebugUI::DebugCallbackId m_debugCallbackId = 0;
#endif

#pragma endregion
};

REGISTER_CLASS(GameScene)
