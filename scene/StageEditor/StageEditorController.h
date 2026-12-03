#pragma once

// -----------------------------
//  StageEditer(SceneView / GameView 同時表示エディタ)本体。
//
//  GameScene のサブモードとして動作する。実行中の Scene は常に本物の GameScene で、
//  この Controller はエディタ用の追加レイヤー(2つの RenderTarget と ImGui パネル群)を
//  受け持つ。SceneView と GameView は同じ GameObject / BuildingManager を別カメラで
//  描いているだけなので、ピースを動かすと両方へ即反映される。
//
//  - SceneView : 編集用オービットカメラ。ピースの選択・移動・回転・拡縮・追加・削除。
//  - GameView  : ゲーム用カメラ(TPSCamera)。Play 中は実際にプレイできる。
//  - Play/Stop : GameScene の GameObject 更新凍結/解除で切り替える。
//  - Apply To Stage: Object 単位の差分確認後、チェックした変更だけ StageLayout.txt へ保存。
// -----------------------------

#include <cstdint>
#include <sstream>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <d3d11.h>

#include "scene/StageSelection.h"
#include "system/CommonTypes.h"
#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Stage/StageScale.h"
#include "GameObject/Stage/StageObjects.h"

struct ImVec2;

class GameScene;
class BuildingPieceComponent;

class StageEditorController final
{
public:
    explicit StageEditorController(GameScene& owner);
    ~StageEditorController();

    StageEditorController(const StageEditorController&) = delete;
    StageEditorController& operator=(const StageEditorController&) = delete;

    void Update(uint64_t deltatime);
    void Draw(uint64_t deltatime);

    bool IsPlaying() const { return m_playing; }
    // Play でチュートリアル1〜3 をクリアした時の「次のステージへ」。次のステージをエディタで開き直してすぐ Play する。
    void RequestPlayNextStage(StageId stageId);
    // Play のポーズ・クリア画面の「タイトルへ」「ステージセレクトへ」(2026-12-01 依頼者「エディタにも全部の機能を」)。
    // エディタを閉じて移る。Apply していない変更があれば、上のバーの Title と同じ確かめの窓を出す。
    void RequestLeaveToTitle() { RequestLeave(LeaveAction::Title); }
    void RequestLeaveToStageSelect(StageId current) { RequestLeave(LeaveAction::StageSelect, current); }
    // Play を始めた時に、Apply To Stage していない編集があったか(次のステージへ進むと消える)。
    bool HadUnappliedChangesAtPlay() const { return m_unappliedAtPlay; }
    bool IsGameInputSuppressed() const { return m_suppressGameInput; }
    bool IsGameViewFocused() const { return m_gameViewFocused; }

    // Clear/GameOver からのリトライ時に GameScene::RestartStage から呼ぶ。
    // Play 中に開けた壁の穴・建てた壁を Play 開始時点の状態へ戻す(authored 形状ピースは触らない)。
    void RestartEditableToPlayStart();
    // 砲台の弾でステージのピースが壊れる時(docs/砲台_仕様書.md)。番号を外して返す。
    int ForgetPieceForBreak(BuildingPieceComponent* piece);
    // 壊れたピースを作り直した時に、元の番号を付け直す(同じ番号のピースがもうあれば、作り直した方を消す)。
    void AdoptRestoredPiece(BuildingPieceComponent* piece, int id);

    // -----------------------------
    //  スクリプト駆動フック(EditorScript.txt / TPS_ENABLE_EDITOR_SCRIPT=1 の時のみ使用)。
    //  command は "EDITOR_*"(操作) または対応する "ASSERT_*"(検証)。
    //  成功 / PASS は空文字列を、失敗は理由文字列を返す(呼び出し側がスクリプトを停止する)。
    //  UI から呼ぶ既存 private ロジックを薄くラップするだけで、AI 検証用の別実装は持たない。
    // -----------------------------
    std::string ExecuteScriptCommand(const std::string& command, std::istringstream& args);
    // EditorScript ロード直後に呼ぶ。ASSERT_LAYOUT_UNCHANGED 等の基準を取る。
    void ScriptCaptureBaseline();

    // Undo / Redo(F4)。ツールバー / ショートカット / スクリプトから共用。
    void Undo();
    void Redo();
    bool CanUndo() const { return !m_undoStack.empty(); }
    bool CanRedo() const { return !m_redoStack.empty(); }
    int UndoDepth() const { return static_cast<int>(m_undoStack.size()); }
    int RedoDepth() const { return static_cast<int>(m_redoStack.size()); }

private:
    // オフスクリーン描画先(color + depth)。
    struct RenderTarget
    {
        ComPtr<ID3D11Texture2D> texture;
        ComPtr<ID3D11RenderTargetView> rtv;
        ComPtr<ID3D11ShaderResourceView> srv;
        ComPtr<ID3D11Texture2D> depthTexture;
        ComPtr<ID3D11DepthStencilView> dsv;
        int width = 0;
        int height = 0;
    };

    struct OrbitCamera
    {
        Vector3 target = Vector3(0.0f, 0.0f, 0.0f);
        float yaw = 0.7f;
        float pitch = 0.62f;
        float distance = 1400.0f;
    };

    enum class GizmoMode { Translate, Rotate, Scale };
    enum class MaxPanel { None, SceneView, GameView };
    enum class MarkerKind { None, PlayerSpawn, Goal, RespawnZone };

    // グループ(空の親オブジェクト)。描画されないピボット。子ピース(id)を持ち、
    // 親を W 移動 / E 回転すると子も同じ変換で追従する(伝播方式: 子は今まで通り
    // ワールド絶対値。親編集時に同じ変換を子へ適用する)。v1 はフラット(入れ子なし)。
    struct SceneGroup
    {
        int id = 0;
        Vector3 pivot;                 // 回転中心 = グループ位置。グリッド整合を保つ
        int yawQuarterTurns = 0;       // グループの累積回転
        std::vector<int> childIds;     // このグループに属するピース id
    };

    // Undo/Redo 用のシーン全体スナップショット(現存ピース + 削除済み + 選択 + グループ)。
    struct EditorSnapshot
    {
        std::vector<std::pair<int, BuildingPiecePlacement>> pieces;   // id -> placement(現存)
        std::vector<std::pair<int, BuildingPiecePlacement>> deleted;  // id -> baseline placement(削除済み)
        // Play 中にプレイヤーが F で編集する壁(isEditable=true)の placement。
        // wallCells/floorCells(穴)まで含む。ID を持たないので位置(gridCoord+yaw)で照合する。
        std::vector<BuildingPiecePlacement> editablePieces;
        int selectedId = 0;
        std::vector<SceneGroup> groups;
        std::vector<std::pair<int, std::string>> pieceNames;   // カスタム名(リネーム Undo 用)
        // ステージオブジェクト(迫る壁・とげ・テキストUI など)の設定値。
        StageObjectSet objects;
    };

    // ステージチェック(F11)の 1 件。code は英数字固定(ASSERT はこれで判定)。
    struct StageIssue
    {
        enum class Level { Info, Warning, Error };
        Level level = Level::Warning;
        std::string code;
        std::string message;
        int pieceId = 0;
        Vector3 focus;
        std::string suggestedFix;
    };

    // ギズモのドラッグ状態。startPlacement / startMouse を基点に絶対値で計算する(累積しない)。
    struct GizmoDrag
    {
        bool active = false;
        // Move: 0-2=軸(X/Y/Z) 3-5=プレーン(XY/XZ/YZ) 6=スクリーン / Rotate: 0 / Scale: 0-2=軸
        int axis = -1;
        float startMouseX = 0.0f;
        float startMouseY = 0.0f;
        BuildingPiecePlacement startPlacement;
        Vector3 startHit;            // プレーン/スクリーンドラッグ: 掴んだ瞬間のレイ交点
        // 回転リング: 開始 yaw と、掴んでからの累積マウス角。
        int startYaw = 0;
        float prevAngle = 0.0f;
        float accumAngle = 0.0f;
        bool rotateEngaged = false;   // 中心付近のデッドゾーンを抜けて角度追従を開始したか
    };

    // Apply 差分の 1 行。
    enum class ChangeType { Modified, Added, Deleted };
    struct ApplyRow
    {
        int id = 0;
        ChangeType type = ChangeType::Modified;
        std::string label;
        BuildingPiecePlacement before;   // Modified/Deleted: baseline。Added: 未使用。
        BuildingPiecePlacement after;    // Modified/Added: 現在値。Deleted: 未使用。
        bool posChanged = false;
        bool yawChanged = false;
        bool sizeChanged = false;
        std::string source;
        std::string reason;
        bool checked = true;
    };

    void DrawSceneGrid() const;
    void ResetToBaseline();

    void DrawToolbar();
    void DrawSceneViewPanel();
    void DrawGameViewPanel();
    void DrawHierarchyPanel();
    void DrawInspectorPanel();
    void DrawStageManagerInspector();   // Hierarchy "StageManager" 選択時のステージ設定
    void DrawPalettePanel();
    void DrawConsolePanel();
    void DrawDebugInfoPanel();
    void DrawApplyModal();
    void DrawPauseToEditModal();       // Play 中(未 Pause)に編集しようとした時の案内

    // 未保存の確認(2026-11-04 依頼者指定)。ステージの配置と設定値の両方を見る。
    enum class LeaveAction { None, Title, Stage, Quit, StageSelect };
    bool HasUnsavedStageEdits() const;
    bool HasUnsavedChanges() const;
    std::string BuildHierarchySignature() const;
    std::string GetUnsavedSummary() const;
    void RequestLeave(LeaveAction action, StageId stage = StageId::Tutorial1);   // 未保存があれば確認の窓を出す
    void PerformLeave(LeaveAction action);
    void SaveAllChanges();             // 確認の窓の「保存して移る」: 全部の変更を Apply To Stage と同じく保存
    void DrawLeaveConfirmModal();
    static bool CloseGuard(void* context);

    // 編集操作が今できるか。Play 中は Pause している間だけ許可する。
    bool CanEditNow() const { return !m_playing || m_editorPaused; }
    // 編集操作の入口で呼ぶ。編集可なら true。Play 中(未 Pause)なら
    //  - 自動 Pause 設定 ON: その場で Pause してトーストを出し true を返す
    //  - OFF: 案内モーダルを開き false を返す(呼び出し側は処理を中止する)
    bool GuardEditDuringPlay();
    void ShowToast(const std::string& text, float seconds = 2.6f);

    // レイアウト(比率ベースの固定グリッド + スプリッター)。
    void ComputeLayout();
    void DrawBackdrop();
    void DrawSplitters();

    bool EnsureTarget(RenderTarget& target, int width, int height);
    void RenderWorldInto(RenderTarget& target, const Matrix4x4& view, const Matrix4x4& projection, uint64_t deltatime);
    void DrawSelectionOutline(const BuildingPieceComponent* piece) const;
    void DrawPlacementOutline(const BuildingPiecePlacement& placement, const Color& color, float width) const;

    Matrix4x4 BuildSceneViewMatrix() const;
    Matrix4x4 BuildProjectionLH(float aspect, float fovRadians) const;
    void FrameCameraToStage();
    void FocusCameraOn(const Vector3& worldPos);
    void FocusCameraOnApplyRows();
    // F: SceneView で選択中の Object / Player へオービットカメラを滑らかに寄せる
    // (見る角度 yaw/pitch は保ち、注視点と距離だけを時間補間する)。
    void FocusOrbitCameraOnSelection();

    // world 座標を SceneView パネルの画面座標へ。戻り値 false ならカメラ後方等で無効。
    bool WorldToPanel(
        const Vector3& world,
        const Matrix4x4& view, const Matrix4x4& projection,
        float imageW, float imageH, const ImVec2& imageMin,
        ImVec2& out) const;

    // SceneView 上のギズモ描画 + 当たり判定 + ドラッグ処理。
    void DrawAndHandleGizmo(
        const Matrix4x4& view, const Matrix4x4& projection,
        const ImVec2& imageMin, float imageW, float imageH,
        float localMouseX, float localMouseY, bool panelHovered);
    // RespawnZone 選択中、復活地点(respawnPoint)にもう1つ出す移動ギズモ(範囲のギズモと同時表示)。
    void DrawAndHandleRespawnPointGizmo(
        const Matrix4x4& view, const Matrix4x4& projection,
        const ImVec2& imageMin, float imageW, float imageH,
        float localMouseX, float localMouseY, bool panelHovered);
    // 選択中の RespawnZone の復活地点を、真下の床/地面の上面へ下ろす。床が無い・対象外なら false。
    bool DropSelectedRespawnPointToFloor();

    void PickPieceAt(float localX, float localY, float imageW, float imageH,
        const Matrix4x4& view, const Matrix4x4& projection);
    // SceneView クリックの本体(レイで選ぶ)。自走検証の EDITOR_PICK_RAY からも呼ぶ。
    void PickPieceAlongRay(const Vector3& nearP, const Vector3& dir, float len);
    // レイ(origin + t*dir, t>=0)と軸並行ボックスの交差。交差時 tHit に最初のヒット距離。
    static bool RayIntersectsAabb(const Vector3& origin, const Vector3& dir,
        const Vector3& boxMin, const Vector3& boxMax, float& tHit);
    bool RayToGroundPlane(float localX, float localY, float imageW, float imageH,
        const Matrix4x4& view, const Matrix4x4& projection, float planeY, Vector3& outHit) const;
    bool RayToPlane(float localX, float localY, float imageW, float imageH,
        const Matrix4x4& view, const Matrix4x4& projection,
        const Vector3& planePoint, const Vector3& planeNormal, Vector3& outHit) const;

    // 足場(グリッド Y=0)より下へピースが行かないよう placement を丸める。
    void ClampPlacementToPlatform(BuildingPiecePlacement& placement) const;

    // p と同じスロット(壁: 同じグリッド辺+軸、床/階段: 同じセル)に既存ピースがあるか。
    // 位置ベースで判定(gridCoord のずれに影響されない)。
    bool SlotAlreadyOccupied(const BuildingPiecePlacement& p) const;

    // Floor / Stairs を、同じグリッドセルの別の Floor / Stairs と「同じ高さ」に
    // 重ねない(地面がチカチカする Z-fight の原因)。ぶつかる場合は 1 グリッド上へ
    // 逃がす。self は判定から除外(移動中の自分自身)。持ち上げたら true。
    bool ResolveFloorStack(BuildingPiecePlacement& placement,
        const BuildingPieceComponent* self) const;

    // ピース編集(全て BuildingManager::UpdatePiecePlacement 経由 → 両ビュー即反映)。
    void ApplyPlacement(BuildingPieceComponent* piece, BuildingPiecePlacement placement,
        const char* source, bool moveSnap, bool floorSnap);
    void MoveSelectedBodyTo(const Vector3& worldXZ);
    void RotateSelected(int quarterTurnDelta);
    void NudgeSelectedGrid(int dx, int dz);

    float MoveSnapStep() const;
    Vector3 ApplyMoveSnap(const Vector3& p) const;
    // 戻り値: 1=吸着した / 0=変化なし(既に接地/無効) / -1=直下に床が無い(呼び出し側で警告)
    int TrySnapToFloor(BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const;

    // 追加 / 削除 / 複製。
    // editable=true で「Play 中に F 編集できる」壁/床(isEditable=true)を置く。
    void PaletteAdd(BuildingType type, bool editable = false);
    void DeleteSelected();
    void DuplicateSelected();
    void CopySelected();
    void PasteClipboard();

    // Dirty モデル。
    void EnsurePieceIdsAndBaseline();
    int PieceId(BuildingPieceComponent* piece) const;
    // id の自動名を(未割り当てなら)確定する。type / editable ごとの連番。
    void EnsurePieceAutoName(int id, BuildingType type, bool editable, bool isMarkerPiece);
    // Hierarchy / Inspector に出す表示名。カスタム名 > マーカー名 > 自動名。
    std::string PieceDisplayName(int id) const;
    BuildingPieceComponent* PieceById(int id) const;

    // --- グループ(空の親オブジェクト) ---
    SceneGroup* FindGroup(int groupId);
    const SceneGroup* FindGroup(int groupId) const;
    int GroupIdOfPiece(int pieceId) const;         // 0 = どのグループにも属さない
    void GroupMarkedPieces();                       // 印集合 → 新規グループ(Undo あり)
    void UngroupGroup(int groupId);                 // グループ解除(子は root へ。Undo あり)
    void RemovePieceFromGroup(int pieceId);         // 1 ピースをグループから外す(Undo あり)
    void MoveGroupBy(SceneGroup& g, const Vector3& delta);
    void RotateGroupQuarters(SceneGroup& g, int deltaQuarters);
    void RecomputeGroupPivot(SceneGroup& g);        // 子の中心へピボットを置き直す(グリッド吸着)
    // 印選択(Ctrl/Shift クリック)。グループ化の候補。
    void ToggleMark(int pieceId);
    bool IsMarked(int pieceId) const;
    void ClearMarks();
    void PruneDeadGroupRefs();                      // 消えたピース id をグループ/印から掃除

    // サイドカー StageHierarchy.txt(グループ + カスタム名)。StageLayout.txt には触れない。
    // ピース識別は StageLayout の行順インデックス(= Plain ピースを GetPieces() 順に並べた位置)。
    void LoadStageHierarchyFile(const std::string& path = std::string());   // 起動時に 1 回
    void WriteStageHierarchyFile(const std::vector<int>& rowToId, const std::string& path = std::string()) const;
    void MarkChanged(BuildingPieceComponent* piece, const char* source, const std::string& reason);
    void BuildApplyRows();
    void ConfirmApply();

    void RequestPlay();
    void RequestStop();
    void RequestReloadStage(StageId stageId);
    void AddLog(const std::string& line);
    void AddLog(StageIssue::Level level, const std::string& line, int pieceId = 0, const Vector3& focus = Vector3(0.0f, 0.0f, 0.0f));
    void HandleShortcuts(bool sceneViewHovered);
    void RunAutoHooks();

    // ---- F4: Undo / Redo ----
    EditorSnapshot CaptureSnapshot() const;
    // includeEditablePieces=true で編集壁(穴)も snapshot の状態へ戻す(Revert / Reset 用)。
    void RestoreSnapshot(const EditorSnapshot& snapshot, bool includeEditablePieces = false);
    void PushUndo();                 // 操作の直前に呼ぶ(redo スタックはクリア)

    // ---- F3: Play 操作 ----
    void SetEditorPaused(bool paused);
    void RequestStep(int frames);
    void ToggleMaximize(MaxPanel panel);
    void RevertRuntimeEdit();
public:
    // GameScene の更新ループが参照する(Pause 中はゲーム更新を止める)。
    bool IsEditorFrozenByPause() const;
    void ConsumeStepFrameIfAny();
    bool IsMaximized() const { return m_maxPanel != MaxPanel::None; }
    // ステージの倍率が変わった時(グリッド・壁の高さを変えた時)、未保存の比べる元(控え)・グループの中心も同じ比で掛ける(2026-11-22)。
    void OnStageScaled(const StageScale::Factor& previous, const StageScale::Factor& next);
private:

    // ---- F9: Edge Snap ----
    // 選択ピースを他の Stage ピース面へ寄せる。寄せたら reason に追記して true。
    bool TryEdgeSnap(BuildingPiecePlacement& placement, const BuildingPieceComponent* self, std::string& reason) const;

    // ---- F10: カメラ可視化 ----
    void DrawCameraGizmo() const;
    bool GetGameCameraPose(Vector3& eye, Vector3& forward, float& fovY, float& aspect) const;

    // ---- F11: ステージチェック ----
    std::vector<StageIssue> RunStageCheck() const;
    void ExecuteStageCheck();
    void ApplyStageCheckFix(int issueIndex);
    void SelectAndFocusIssue(int issueIndex);

    // ---- 根元判定(structural rooting) ----
    // 編集可能ピースの移動 / 追加 / 削除で立てる。ドラッグ確定後に一度だけ
    // MaybeRunRootCollapse() が未接地ピースを撤去する。
    bool m_rootCheckDirty = false;
    void MaybeRunRootCollapse();
    // 崩壊で m_pieces から消えたコンポーネントを m_pieceIds / m_pieceMarkers / m_selected から掃除。
    void PruneDeadPieceTracking();

    // ---- Palette: マーカー ----
    void PaletteAddMarker(MarkerKind kind);
    static const char* MarkerName(MarkerKind kind);
    // Play 開始時に、置いてある PlayerSpawn / Goal マーカーの world 位置を
    // GameScene へ渡してスポーン/ゴールを上書きさせる(無ければ上書きしない)。
    void PushMarkerOverridesToGame() const;
    // Goal の足場(マーカーのピース)を探す。無ければ nullptr。
    BuildingPieceComponent* FindGoalMarkerPiece() const;
    // ゴールの旗を Goal の足場の上へ合わせる(毎フレーム。足場を動かすと旗も付いて来る)。
    void SyncGoalFlagToMarker() const;

    // ---- スクリプト補助 ----
    void ScriptBuildPieceList(std::vector<BuildingPieceComponent*>& out) const; // 非 editable を順に
    BuildingPieceComponent* ScriptResolvePiece(const std::string& token) const; // "0" / "id:N" / "name:S"
    std::string ScriptPieceName(int id) const;

    static bool PlacementDiffers(const BuildingPiecePlacement& a, const BuildingPiecePlacement& b,
        bool& pos, bool& yaw, bool& size);

    GameScene& m_owner;

    RenderTarget m_sceneTarget;
    RenderTarget m_gameTarget;
    OrbitCamera m_camera;
    bool m_cameraFramed = false;

    // F フォーカスの滑らかな寄せ。target / distance を smoothstep で時間補間する。
    // 手動のカメラ操作(ホイール/オービット/パン/Alt+WASD)が入ったら中断する。
    bool    m_camFocusActive = false;
    float   m_camFocusElapsed = 0.0f;
    Vector3 m_camFocusFromTarget;
    Vector3 m_camFocusToTarget;
    float   m_camFocusFromDistance = 0.0f;
    float   m_camFocusToDistance = 0.0f;

    // SceneView グリッド表示
    bool m_showSceneGrid = true;
    bool m_showFullGrid = false;   // true: 全域グリッド / false: 設置ピース周辺のみ(既定)
    float m_gridPlaneY = 0.0f;     // FrameCameraToStage でステージ最下部へ合わせる
    bool m_resetConfirmOpen = false;
    // 未保存の確認の窓の状態。
    bool m_leaveConfirmOpen = false;
    LeaveAction m_pendingLeave = LeaveAction::None;
    StageId m_pendingLeaveStage = StageId::Tutorial1;
    // Apply To Stage でキャラ・カメラなどの設定値(GameSceneDebugSettings.txt)も保存するか。
    bool m_applyIncludeSettings = true;
    // 保存した時のグループ / 名前(未保存の判定の基準)。
    std::string m_savedHierarchySignature;

    void DrawFullSceneGrid() const;
    void DrawRelevantSceneGrid() const;

    bool m_playing = false;
    bool m_suppressGameInput = true;
    bool m_gameViewFocused = false;
    bool m_focusGameViewRequested = false;   // Play を始めた時に GameView を選ぶ(次に描く時)
    static bool IsGamepadTouchedThisFrame();  // コントローラーのボタン・スティック・トリガーを触ったか
    // 画面上のパネル矩形(ComputeLayout が毎フレーム更新)。
    struct PanelRect { float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f; };
    struct EditorLayout {
        PanelRect sceneView, gameView, palette, hierarchy, console, inspector, debugInfo;
    };
    EditorLayout m_layout;
    // スプリッターで動かせる分割比(1回目の launch は既定値 = 画像1相当)。
    float m_colFrac0 = 0.49f;        // SceneView/GameView 列
    float m_colFrac1 = 0.13f;        // Palette 列
    float m_colFrac2 = 0.16f;        // Hierarchy/Console 列 (Inspector 列 = 残り)
    float m_splitSceneGame = 0.55f;  // SceneView : GameView
    float m_splitHierConsole = 0.5f; // Hierarchy : Console
    // F11 最大化中の列幅比(SceneView / Palette / Hierarchy / Inspector)。スプリッターで可変。
    // ComputeLayout で 4 つの合計で正規化するので絶対値は問わない。
    float m_maxFracScene = 0.56f;
    float m_maxFracPalette = 0.11f;
    float m_maxFracHierarchy = 0.14f;
    float m_maxFracInspector = 0.19f;

    BuildingPieceComponent* m_selected = nullptr;
    // != 0 のとき、ギズモ対象はグループ(m_selected == nullptr)。W 移動 / E 回転のみ。
    int m_selectedGroupId = 0;
    // 印選択(Ctrl/Shift クリック)。グループ化 / グループへの追加でだけ使う。
    std::vector<int> m_markedIds;
    // グループ(空の親)一覧と自動名カウンタ。
    std::vector<SceneGroup> m_groups;
    int m_groupNameCounter = 0;
    bool m_hierarchyLoaded = false;   // StageHierarchy.txt を読んだか(起動時 1 回)
    // グループ / カスタム名が最後の Apply 以降に変わったか。Apply ダイアログで表示し、
    // ConfirmApply でサイドカーを書いてクリアする(placement の変更数とは別カウント)。
    bool m_hierarchyDirty = false;
    // SceneView クリック / スクリプト等、Hierarchy 外で選択が変わった時に立てる。
    // 次の DrawHierarchyPanel で対応する行までスクロールして下ろす(1 回だけ消費)。
    bool m_hierarchyScrollToSelection = false;
    bool m_hierarchyActive = false;   // Hierarchy にマウスが乗っている or フォーカスがある(F フォーカス用)
    // Play 中に SceneView でプレイヤー本体をクリックで選択した状態。
    // Inspector にプレイヤーパラメータ(GameScene::DrawPlayerParametersEditor)を出す。
    bool m_playerSelected = false;
    // Hierarchy の "StageManager" 行を選択した状態。Inspector にステージ設定
    // (制限時間 / Spawn・Goal の状態)を出す。
    bool m_stageManagerSelected = false;
    // Hierarchy の "建築" 行を選択した状態。Inspector に建築の調整(根元判定・置き方・見せる物・置いた建築)を出す
    // (2026-12-03 依頼者「Hierarchy は幅が狭くて調整しにくい。Player のように選んで Inspector で」)。
    // ほかの物を選ぶと Inspector を描く時に外す(選ぶ所が多いので、そこで1か所にまとめて外す)。
    bool m_buildingSelected = false;
    bool m_buildingInspectorShown = false;   // 前のフレームの Inspector に建築を出したか(台本で確かめる)
    void SelectBuildingInspector();

    // Play 中(未 Pause)に編集操作をした時の案内モーダル / トースト。
    bool m_pauseToEditModalOpen = false;
    std::string m_toastText;
    float m_toastTimer = 0.0f;
    bool m_lastGuardEditAllowed = false;   // EDITOR_TRY_EDIT の結果(自走検証用)
    GizmoMode m_gizmoMode = GizmoMode::Translate;
    GizmoDrag m_gizmoDrag;
    int m_gizmoHoverHandle = -1;      // ホバー中のハンドル(描画ハイライト用)
    // 復活地点ギズモのドラッグ状態(範囲のギズモ m_gizmoDrag とは別に持つ)。
    struct RespawnPointDrag
    {
        bool active = false;
        int axis = -1;               // 0-2=X/Y/Z 軸 / 3=XZ 平面 / 4=スクリーン(中心)
        float startMouseX = 0.0f;
        float startMouseY = 0.0f;
        Vector3 startPoint;
        Vector3 startHit;
    };
    RespawnPointDrag m_respawnDrag;
    int m_respawnGizmoHoverHandle = -1;
    bool m_bodyDragging = false;
    bool m_bodyDragUndoPushed = false;
    bool m_handToolActive = false;    // Q: View/Hand ツール(LMB ドラッグでパン、ギズモ非表示)

    bool m_moveSnapEnabled = true;
    float m_moveSnap = 10.0f;
    bool m_floorSnapEnabled = false;
    bool m_gridSnapEnabled = false;   // ピース(グリッド)単位スナップ(ハード)
    bool m_softGridSnap = true;        // グリッド線への弱い吸着(近づくと少し止まる)
    bool m_edgeSnapEnabled = true;     // F9: Object 同士の端吸着
    float m_edgeSnapDist = 24.0f;      // F9: この距離以内で面を揃える
    bool m_showCameraGizmo = true;     // F10: GameView カメラの錐台を SceneView に表示
    bool m_showViewHelp = false;       // ツールバー「?」: SceneView に操作早見表とカメラ情報を重ねる

    BuildingPiecePlacement m_clipboard;
    bool m_hasClipboard = false;

    // Dirty モデル
    std::unordered_map<const BuildingPieceComponent*, int> m_pieceIds;
    std::unordered_map<int, BuildingPiecePlacement> m_baseline;
    std::unordered_map<int, std::pair<std::string, std::string>> m_changeMeta; // id -> (source, reason)
    std::vector<std::pair<int, BuildingPiecePlacement>> m_deletedPieces;
    // エディタ突入時(無編集)の編集壁(isEditable=true)状態。Reset ボタンの復元先。
    std::vector<BuildingPiecePlacement> m_baselineEditablePieces;
    int m_nextPieceId = 1;
    bool m_baselineCaptured = false;

    bool m_applyModalOpen = false;
    bool m_applyRowsBuilt = false;
    std::vector<ApplyRow> m_applyRows;

    // ---- F4: Undo / Redo ----
    std::vector<EditorSnapshot> m_undoStack;
    std::vector<EditorSnapshot> m_redoStack;
    static constexpr int kUndoLimit = 64;
    bool m_restoringSnapshot = false;   // Restore 中の再 push を防ぐ

    // ---- F3: Play 操作 ----
    bool m_editorPaused = false;
    int m_stepFrames = 0;
    MaxPanel m_maxPanel = MaxPanel::None;
    EditorSnapshot m_playStartSnapshot;
    bool m_hasPlayStartSnapshot = false;

    // ---- F11: ステージチェック ----
    std::vector<StageIssue> m_lastIssues;
    bool m_stageCheckRun = false;

    // ---- Console(Level 付き) ----
    struct ConsoleLine { StageIssue::Level level = StageIssue::Level::Info; std::string text; int pieceId = 0; Vector3 focus; };
    std::vector<ConsoleLine> m_console;

    // ---- スクリプト基準値 ----
    std::string m_scriptLayoutBaseline;   // ASSERT_LAYOUT_UNCHANGED 用
    Vector3 m_scriptCamSample = Vector3(0.0f, 0.0f, 0.0f);
    bool m_hasCamSample = false;
    std::unordered_map<int, std::string> m_pieceNames;      // id -> ユーザーが付けたカスタム名(空 = 自動名を使う)
    std::unordered_map<int, MarkerKind> m_pieceMarkers;     // id -> マーカー種別

    // Hierarchy 表示名。自動名は「種類 + 種類ごとの連番」で、生成時に確定して動かさない
    // (他を消しても番号がズレない)。編集ピースは "編集" プレフィックスで Plain と区別。
    std::unordered_map<int, std::string> m_pieceAutoNames;  // id -> 自動名(例 "壁 1" / "編集床 2")
    std::unordered_map<int, int> m_autoNameCounters;        // (type*2 + editable) -> 次の連番
    // Hierarchy 行のダブルクリックでインライン リネーム中の対象。0 = 非編集。
    int  m_renamingPieceId = 0;
    bool m_renameFocusPending = false;   // 開始フレームだけ InputText へフォーカスを移す
    char m_renameBuffer[64] = {};

    // 自走検証フック
    int m_frameCounter = 0;
    // カメラ距離グワングワン検出
    bool m_camDistWatching = false;
    int m_camDistWatchReversals = 0;
    int m_camDistWatchSamples = 0;
    float m_camDistWatchLast = 0.0f;
    int m_camDistWatchLastDir = 0;

    // [一時診断] カメラ遮蔽掃査の毎フレーム記録。原因確定後に撤去する。
    bool m_camProbeLogging = false;
    std::vector<std::string> m_camProbeLogLines;
    bool m_screenshotRequested = false;
    bool m_autoMoveDone = false;
    bool m_autoRotateDone = false;
    bool m_autoScaleDone = false;
    bool m_autoAddDone = false;
    bool m_autoDeleteDone = false;
    bool m_autoPlayDone = false;
    bool m_autoStopDone = false;
    bool m_autoApplyDone = false;

    // =============================================================
    //  ステージオブジェクト(迫る壁・とげ・建築禁止・矢印・カメラ演出・テキストUI)の編集。
    //  実装は scene/StageEditorObjects.cpp。仕様: docs/チュートリアルステージ_実装仕様書.md §5
    // =============================================================
    // Lesson / Step / Ghost = 練習のやることリスト・その行・目印(docs/練習場と編集の直し_仕様書.md §3.6)。
    enum class ObjKind { None, Crusher, CrusherTrap, Spikes, NoBuild, Guide, CamCue, Text, Marker, Lesson, Step, Ghost, RisingSpikes, Turret };
    ObjKind m_objKind = ObjKind::None;   // 選択中の種類(CrusherTrap / RisingSpikes はパレット用。選択は Crusher / Spikes)
    int m_objIndex = -1;
    // Pause 中に Inspector / GameView で変えた値を、Stop で戻さずに残すか(既定 ON)。
    bool m_keepObjectChangesOnStop = true;
    // Inspector の値を触り始める直前の値(Undo に積む元)。
    StageObjectSet m_objectsBeforeEdit;
    // 最後に読み込んだ / Apply した objects の内容(Apply ダイアログの「変更あり」判定)。
    StageObjectSet m_objectsBaseline;
    bool m_objectsBaselineCaptured = false;
    // 前のステージのクリアから「次のステージへ」で開いた時、読み終えたら Play を始める。
    bool m_chainPlayPending = false;
    bool m_unappliedAtPlay = false;
    bool m_applyIncludeObjects = true;
    bool m_applyIncludeEditable = true;
    // 他の選択(ピース / Player / StageManager / グループ)に切り替わったら、オブジェクト選択を外すための控え。
    const BuildingPieceComponent* m_prevSelectedPiece = nullptr;
    bool m_prevPlayerSelected = false;
    bool m_prevStageManagerSelected = false;
    int m_prevSelectedGroupId = 0;
    // SceneView でのオブジェクトの移動ドラッグ。
    bool m_objDragActive = false;
    Vector3 m_objDragStartHit;
    Vector3 m_objDragStartAnchor;
    // GameView のテキストUIギズモのドラッグ。handle: 1=本体(移動) 2=四隅(拡大縮小) 3=回転
    struct TextGizmoDrag
    {
        bool active = false;
        int handle = 0;
        float startX = 0.0f;
        float startY = 0.0f;
        TextUiDef startDef;
    };
    TextGizmoDrag m_textDrag;
    // SceneView の範囲の箱(テキストUIの表示範囲・建築禁止・カメラ演出のきっかけ)の面ハンドル。
    // face: 0=-X 1=+X 2=-Y(下) 3=+Y(上) 4=-Z 5=+Z。掴んだ面だけをその軸の向きへ動かす。
    struct BoxFaceDrag
    {
        bool active = false;
        int face = -1;
        float startMouseX = 0.0f;
        float startMouseY = 0.0f;
        float axisPixelsX = 0.0f;   // 軸の向きへ 100 動かした時の画面上の移動量
        float axisPixelsY = 0.0f;
        float startValue = 0.0f;
    };
    BoxFaceDrag m_boxDrag;
    // 直近の SceneView の行列と画像の位置(スクリプトから面ハンドルを動かす時に使う)。
    Matrix4x4 m_lastSceneView;
    Matrix4x4 m_lastSceneProjection;
    float m_lastSceneImageMinX = 0.0f;
    float m_lastSceneImageMinY = 0.0f;
    float m_lastSceneImageW = 0.0f;
    float m_lastSceneImageH = 0.0f;
    bool m_lastSceneValid = false;
    // 面ハンドルで動かせる箱を持つ種類か。持つなら lo/hi を返す。
    bool GetObjectBox(ObjKind kind, int index, Vector3& lo, Vector3& hi) const;
    void SetObjectBoxFace(ObjKind kind, int index, int face, float value);
    // 面の中心と軸の画面上の向きを求める(マウスとスクリプトで共用)。
    bool GetBoxFaceScreen(ObjKind kind, int index, int face, ImVec2& center, ImVec2& axisPixels) const;
    // 面ハンドルのドラッグ量(画面の px)を値へ反映する。snap=true で半マス(45)単位。
    void ApplyBoxFaceDrag(int face, float dxPixels, float dyPixels, bool snap);
    // 名前の変更(Hierarchy の右クリック → 名前を変える)。
    bool m_objRenameOpen = false;
    char m_objRenameBuffer[64] = {};

    bool IsObjectSelected() const { return m_objKind != ObjKind::None && m_objIndex >= 0; }
    void SelectObject(ObjKind kind, int index);
    void ClearObjectSelection();
    // 他の選択へ切り替わったらオブジェクト選択を外す(毎フレーム Draw の先頭で呼ぶ)。
    void SyncObjectSelection();
    void PaletteAddObject(ObjKind kind);
    void DeleteSelectedObject();
    void DuplicateSelectedObject();
    std::string ObjectDisplayName(ObjKind kind, int index) const;
    // 移動の基準点(迫る壁=レーン中心 / 範囲=箱の底面中心 / テキスト=表示範囲の底面中心 …)。
    bool GetObjectAnchor(ObjKind kind, int index, Vector3& out) const;
    bool GetObjectFocusBounds(ObjKind kind, int index, Vector3& center, float& radius) const;
    void MoveObjectAnchorTo(ObjKind kind, int index, const Vector3& anchor);
    // 値を変えた後に呼ぶ(ゲーム側の動く物・描く物を作り直す)。
    void OnObjectsEdited();
    // Inspector で値を触り始めた瞬間に Undo を積む(ImGui の IsItemActivated と組み合わせる)。
    void PushObjectEditUndo();
    void DrawObjectHierarchy();
    void DrawObjectInspector();
    void DrawObjectPalette();
    void DrawSceneViewObjects() const;
    // SceneView のオブジェクト操作(選択中の移動ハンドル)。ハンドルに触れている/掴んでいる間は true。
    bool HandleSceneViewObjectInput(const Matrix4x4& view, const Matrix4x4& projection,
        const ImVec2& imageMin, float imageW, float imageH, float localX, float localY, bool hovered);
    // GameView(Pause 中)のテキストUIギズモ。
    void HandleTextUiGizmo(const ImVec2& imageMin, const ImVec2& imageSize);
    // ギズモのドラッグ量をテキストの値へ反映する(マウスとスクリプトで共用)。
    void ApplyTextUiGizmoDrag(int index, int handle, float startX, float startY, float nowX, float nowY,
        bool snap, const TextUiDef& startDef, float vpX, float vpY, float vpW, float vpH);
    // 読み込み時: SPAWN / GOAL から PlayerSpawn / Goal マーカーを作る(ステージオブジェクトを使うステージのみ)。
    void EnsureObjectMarkersCreated();
    bool m_objectMarkersCreated = false;
    // Apply: 編集できるピースと objects ファイルを書く。
    void AppendEditablePiecesForApply(std::vector<BuildingPiecePlacement>& list) const;
    void WriteObjectsForApply();
    bool IsObjectsDirty() const;
    // Apply の窓に出す、ステージオブジェクトの変わった所(建築の上限・動く壁の値など)。
    std::vector<std::string> GetUnsavedObjectLines() const;
    int CountPersistableEditablePieces() const;
    // スクリプト(EDITOR_OBJ_* / EDITOR_TEXTUI_* など)。処理したら true。
    bool ExecuteObjectScriptCommand(const std::string& command, std::istringstream& args, std::string& error);
    // ステージチェックに足す項目。
    void AppendObjectStageIssues(std::vector<StageIssue>& issues) const;
};
