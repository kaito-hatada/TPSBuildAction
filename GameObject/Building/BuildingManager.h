// -----------------------------
//  建てた物(壁・床・階段)の一覧を管理するクラスの定義。
//  置けるか(重なり)・支え(根本判定)・崩れる・編集で宙に浮くか・照準の先のピース探し・キャラとの当たり判定を受け持つ。
// -----------------------------

#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <algorithm>
#include <array>
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "GameObject/Building/BuildingTypes.h"
#include "GameObject/Building/BuildingConnectivity.h"

#pragma endregion

// -----------------------------
//  クラスの前方宣言をまとめる。
// -----------------------------
#pragma region 前方宣言

class BuildingPieceComponent;
class GameObject;

#pragma endregion

// -----------------------------
//  キャラの体の当たり判定の形(高さ3段。2026-10-03 依頼者確定「案B」)。
//  脚・胴は壁・迫る壁に、頭は床の板・天井・階段の下をくぐる判定だけに使う
//  (頭を壁に当てると、編集で開けた扉の上の段に頭が当たって通れなくなるため)。
//  高さはすべて足元から。脚 = 0〜legTop、胴 = legTop〜torsoTop、頭の上 = headTop。
// -----------------------------
struct PlayerBodyShape
{
    float legRadius = 18.0f;
    float legTop = 24.0f;
    float torsoRadius = 18.0f;
    float torsoTop = 40.0f;
    float headRadius = 10.0f;
    float headTop = 55.0f;

    // 体(脚・胴)のいちばん太い所の半径。迫る壁の「挟まれた」判定・ステージの範囲など、高さを分けない判定に使う。
    float BodyRadius() const { return std::max(legRadius, torsoRadius); }
    // 足元から [bottom, top] の高さに掛かる段(脚・胴)の半径の大きい方。どちらにも掛からなければ 0。
    float RadiusForSpan(float bottom, float top) const
    {
        float r = 0.0f;
        if (bottom < legTop && top > 0.0f) {
            r = std::max(r, legRadius);
        }
        if (bottom < torsoTop && top > legTop) {
            r = std::max(r, torsoRadius);
        }
        return r;
    }
};

struct BuildingPieceRecord
{
    GameObject* gameObject = nullptr;
    BuildingPieceComponent* component = nullptr;
    BuildingPiecePlacement placement;
};

class BuildingManager final
{
public:

// -----------------------------
//  建築物の登録・削除処理をまとめる。
// -----------------------------
#pragma region 管理

    std::string CreateObjectName(BuildingType type);
    void RegisterPlacedPiece(GameObject* gameObject, BuildingPieceComponent* component, const BuildingPiecePlacement& placement);
    bool DestroyLastPlacedPiece();
    void DestroyAllPlacedPieces();
    // StageEditer用: 指定コンポーネントのピース1つを、GameObject破棄予約 + 記録削除で取り除く。
    // 崩壊処理(CollapseUnsupportedPieces)は呼ばない(ステージ形状ピースは根本判定の対象外)。
    bool RemovePiece(BuildingPieceComponent* component);

#pragma endregion

// -----------------------------
//  建築判定をまとめる。
// -----------------------------
#pragma region 判定

    bool CanPlace(const BuildingPiecePlacement& placement) const;
    // 壁との当たり判定。壁のセルごとに、そのセルの高さに掛かる段(脚・胴)の半径で押し返す。
    bool ResolvePlayerCollision(Vector3& position, const PlayerBodyShape& shape) const;
    bool ResolvePlayerCeilingCollision(Vector3& position, const Vector3& previousPosition, float radius, float height) const;
    // 床の板に頭を当てる時だけ使う値(9/17 依頼者確定)。体の当たり判定(半径18・高さ40)は変えない。
    // 体の半径で見ると編集で開けた穴の下でも隣の板に反応してしまうため、頭は小さい円で見る。
    static constexpr float kPlayerHeadRadius = 10.0f;      // 頭の円の半径の既定値(見た目の頭とほぼ同じ)
    static constexpr float kPlayerHeadTopHeight = 55.0f;   // 足元から頭の上までの既定値(見た目の身長)
    static constexpr float kStairsLandingMargin = 12.0f;   // 踏み面からこの高さ下までは、ジャンプの着地として階段へ乗せる
    // 体の形(頭の半径・高さはここから使う)。Inspector で変えたら GameScene が渡し直す。
    void SetPlayerBodyShape(const PlayerBodyShape& shape) { m_playerShape = shape; }
    const PlayerBodyShape& GetPlayerBodyShape() const { return m_playerShape; }
    // 頭の円が床の板の中に入っているか(階段の上の床をすり抜けない・頭がめり込まないための判定)。
    // 階段の踏み面まで歩いて乗れる段差の上限(直近の接地面から見た高さ)の既定値。
    static constexpr float kStairsStepUpHeight = 30.0f;
    // 上の値は Inspector(キャラの Debug UI)から調整できる(9/17 依頼者指定)。
    void SetStairsStepUpHeight(float height) { m_stairsStepUpHeight = std::max(0.0f, height); }
    float GetStairsStepUpHeight() const { return m_stairsStepUpHeight; }
    // 体が入ってはいけない位置か(床の板に頭が入る / 階段の斜面が体に掛かる)。押し出さず
    // 「入る向きの動きだけ打ち消す」ために、位置の可否だけを返す。
    // fallingFromLedge = ジャンプせずに足場から外れて落ちている途中。床の板の横も体の太さで止める。
    bool IsHeadInsideFloorSlab(const Vector3& position, float lastGroundedY, bool fallingFromLedge = false) const;
    // 体がピースの中へ食い込んでいるか(自走検証用のすり抜け検出。乗っているだけでは true にしない)。
    bool IsBodyInsidePiece(const Vector3& position, float radius, float height) const;
    // ignoreUnassistedStepGateがfalseの間、lastGroundedYから見て一定量を超える
    // 上昇が必要なPlain Floor(平らな床)は候補から除外する(ジャンプだけで
    // 壁1マス分上の床へ届かないようにするための制限。Stairsはこの制限の対象外)。
    // よじ登り(RequestClimb)からはtrueを渡し、制限を無視して候補を探すが、
    // Stairsは下からすり抜けて登れてしまうためよじ登りの対象からは除外する
    // (Stairsは常に斜面を歩いて登る通常の移動だけで到達させる)。
    bool TryGetFloorSupportTopY(
        const Vector3& position,
        float radius,
        float lastGroundedY,
        bool ignoreUnassistedStepGate,
        float& outTopY) const;
    // fellFromLedge: ジャンプせずに足場から外れて落ちている間は、足元より上の床へ引き上げない
    // (ダッシュで1マスの隙間を渡れてしまうのを防ぐ。上から降りてきた着地だけ拾う。階段は対象外)。
    bool TryGetFloorSupportTopYAlongMovement(
        const Vector3& previousPosition,
        const Vector3& position,
        float radius,
        float lastGroundedY,
        bool ignoreUnassistedStepGate,
        bool fellFromLedge,
        float& outTopY) const;
    // 指定 XZ 直下の「歩ける面」(Plain Floor / Stairs 斜面)の上面Yを返す。
    // 段差ゲートを掛けず面の高さだけを返す。カメラの後頭部プローブ(1人称切替判定)用。
    bool TryGetWalkSurfaceYAt(const Vector3& position, float radius, float& outTopY) const;
    // StageEditer 床吸着(F8)用: XZ footprint 直下で maxTopY 以下にある Floor/Stairs 上面のうち
    // 最も高いもの(= 一番近い下の面)を返す。ignore は自己ピース除外。上階を拾わない。
    bool TryGetFloorTopBelow(
        const Vector3& position,
        float radius,
        float maxTopY,
        const BuildingPieceComponent* ignore,
        float& outTopY) const;
    bool TryGetNearestCeilingBottomY(
        const Vector3& position,
        float radius,
        float minBottomY,
        float& outBottomY) const;
    BuildingPieceRecord* FindRecordByComponent(BuildingPieceComponent* component);
    const BuildingPieceRecord* FindWallAtGrid(const BuildingGridCoord& gridCoord) const;
    const BuildingPieceRecord* FindHighestWallAtColumn(int gridX, int gridZ, int yawQuarterTurns) const;
    const BuildingPieceRecord* FindWallInFront(
        const Vector3& origin,
        const Vector3& forward,
        float maxDistance,
        float maxLateralDistance) const;
    BuildingPieceRecord* FindEditableWallInFront(
        const Vector3& origin,
        const Vector3& forward,
        float editDistance,
        float maxLateralDistance);
    // wholeForType が true の時、種類 wholeType のピースは編集で開けた穴も含めた3×3の全体の箱で当てる
    // (その種類の建築を持っている時は、穴を見ても編集の相手にする。2026-11-25 依頼者)。
    BuildingPieceRecord* FindEditablePieceAlongRay(
        const Vector3& origin,
        const Vector3& direction,
        float maxDistance,
        bool wholeForType = false,
        BuildingType wholeType = BuildingType::Wall);

    // StageEditer用: isEditable / isFixedGeometry を問わず、ray に当たる最も手前の
    // ピースを返す(ステージ形状ピースの選択に使う)。破棄予約済みだけ除外する。
    BuildingPieceRecord* FindPieceAlongRay(
        const Vector3& origin,
        const Vector3& direction,
        float maxDistance,
        bool skipMarkers = false,   // true: RespawnZone 等の目印(isMarker)を無視する
        float* outDistance = nullptr);

    // 床建築の照準・壁越し判定用: ray に最初に当たる壁と、その距離を返す。
    // 当たり判定と同じく、編集で開けた穴(無効セル)は素通りする。
    const BuildingPieceRecord* FindWallAlongRay(
        const Vector3& origin,
        const Vector3& direction,
        float maxDistance,
        float& outDistance) const;

    // 任意ピース破壊用: originから3D方向directionへ向けたカーソル基準で、
    // 最も手前の破壊可能ピースを1つ探す。Wall/Floor/Stairsを問わず対象にし、
    // isFixedGeometry(ステージ固定ジオメトリ)は対象外にする。
    // wholeForType は FindEditablePieceAlongRay と同じ(その種類は穴も含めた全体の箱で当てる)。
    const BuildingPieceRecord* FindDestructiblePieceAlongRay(
        const Vector3& origin,
        const Vector3& direction,
        float maxDistance,
        float maxLateralDistance,
        bool wholeForType = false,
        BuildingType wholeType = BuildingType::Wall) const;

    // ===== [一時診断] カメラ遮蔽掃査の内訳。原因確定後に撤去する。 =====
    //  「階段が遮蔽物として無視されたフレームが実在するか」を数えるためだけの構造体。
    struct CameraProbeDebugInfo {
        int stairsConsidered = 0;          // 掃査対象になった階段ピース数
        int stairsInsideOriginSkipped = 0; // 始点がスラブ帯の内側で「無視」された数 ← 本命の容疑
        int stairsHit = 0;                 // 実際に当たった階段数
        int rectHit = 0;                   // 壁/床(AABB)で当たった数
    };

    // origin から direction 方向へ maxDistance までの間で最も近いピースとの交差距離。
    //  inflate  : 各ピースの当たり矩形をこの分だけ膨らませる(球スイープ近似)。
    //  forCamera: 階段を 45 度の薄いスラブとして扱い、origin が既に内側にある矩形は
    //             無視する(登坂中に踏んでいるランプでカメラが 0 距離へ潰れるのを防ぐ)。
    //  outDebug : [一時診断] 非 null なら内訳を書き込む。
    bool FindNearestPieceHitDistance(
        const Vector3& origin,
        const Vector3& direction,
        float maxDistance,
        float& outDistance,
        float inflate = 0.0f,
        bool forCamera = false,
        CameraProbeDebugInfo* outDebug = nullptr) const;

    // 砲台の弾(半径 radius の球)が origin から direction へ maxDistance 進む間に、最初に当たるピース。
    // 壁・床は閉じているマスだけ(編集で開けたマスは通り抜ける)。階段は斜めの板。目印・リスポーンゾーンは除く。
    // docs/砲台_仕様書.md §3
    BuildingPieceComponent* FindBulletHit(const Vector3& origin, const Vector3& direction, float maxDistance,
        float radius, float& outDistance) const;

    bool UpdatePiecePlacement(BuildingPieceComponent* component, const BuildingPiecePlacement& placement);
    const BuildingPieceRecord* FindPieceAtGrid(BuildingType type, const BuildingGridCoord& gridCoord) const;

    // yaw に対応するローカル右 / 前方向(ワールド)。Stairs は前方向へ低→高。
    static Vector3 GetWallRight(int yawQuarterTurns);
    static Vector3 GetWallForward(int yawQuarterTurns);

#pragma endregion

// -----------------------------
//  根本(Root/Support)判定をまとめる。
//  「地面、または地面まで接続済みの既存建築に隣接しているか」で、
//  空中への単独建築を禁止する。isFixedGeometry(CreateStageのステージ用ピース)は
//  常に有効な接続先として扱い、崩壊対象からも除外する(レベルデザイン用の
//  固定ジオメトリはプレイヤーの建築ルールと切り離すため)。
// -----------------------------
#pragma region 根本判定

    // ルート(地面)の定義。ステージによって切り替える。
    enum class RootMode
    {
        // 通常プレイ既定: グリッド層0以下、または isFixedGeometry を地面扱い。
        GroundPlaneAndFixed,
        // StageEditer: 編集不可ピース(ステージ形状)だけを地面扱い。
        // 編集可能ピース(isEditable)は必ず根元判定の対象。
        StageGeometryOnly,
    };
    void SetRootMode(RootMode mode) { m_rootMode = mode; m_rootCacheValid = false; }
    RootMode GetRootMode() const { return m_rootMode; }
    // 高さ0の水平な面が地面(支え)になっているか(照準で選ぶ置き方の狙う点で、地面に当てるかに使う)。
    bool IsGroundPlaneUsed() const { return UsesGroundPlane(); }
    // 新しい判定で、高さ0の水平な線を地面にするか(地面のあるステージだけ true)。
    void SetGroundPlaneEnabled(bool enabled)
    {
        if (enabled != m_groundPlaneEnabled) {
            m_groundPlaneEnabled = enabled;
            m_rootCacheValid = false;
        }
    }

    // placement がルート(地面)そのものか。
    bool IsRootAnchor(const BuildingPiecePlacement& placement) const;

    // GetMutablePieces() で placement を直接書き換えた後に呼ぶ(根本判定キャッシュを捨てる)。
    void InvalidateRootCache() const { m_rootCacheValid = false; }

    // rooted な supporter が supportee を「有効な接続方向」で支えているか(有向)。
    // 幾何隣接 + 「上からぶら下げているだけ」を除外 + 「床は壁を上辺から支えない」。
    static bool PieceSupports(const BuildingPiecePlacement& supporter, const BuildingPiecePlacement& supportee);

    // m_pieces 各要素が地面まで接続できているか(ルートからのフラッドフィル)。
    // 結果はキャッシュされ、ピース変更まで再計算しない。
    std::vector<bool> ComputeRootedFlags() const;

    // まだ配置していない候補が、地面またはすでに配置済みの建築(=不変条件として
    // 全て地面まで接続済み)へ隣接しているかを判定する。
    bool IsGroundOrSupportReachable(const BuildingPiecePlacement& placement) const;

    // 建築が1つ破壊された直後に呼ぶ。地面(またはisFixedGeometryな既存建築)まで
    // 接続をたどれなくなった非固定ピースを検出し、GameObjectごと削除(崩壊)する。
    // 削除した数を返す。
    std::size_t CollapseUnsupportedPieces();

    // Debug/検証用: 指定した種類・グリッド座標のピースを1つ破壊し、
    // CollapseUnsupportedPiecesまで実行する(崩壊挙動をAIが自動検証するための経路)。
    bool DestroyPieceAtGrid(BuildingType type, const BuildingGridCoord& gridCoord);

    // -----------------------------
    //  判定の切り替え(docs/第3回審査会/根元判定_設計.md §7)。
    //  Legacy = 今までの判定(箱の重なりと決め打ちの幅・ピース単位と編集のマス単位の2本)。
    //  Lines  = 新しい判定(同じ線を持てばつながる・塊が点・地面から幅優先探索の1本)。今はフリービルドだけ。
    // -----------------------------
    enum class SupportRule
    {
        Legacy,
        Lines,
    };
    void SetSupportRule(SupportRule rule) { m_supportRule = rule; m_rootCacheValid = false; }
    SupportRule GetSupportRule() const { return m_supportRule; }

    // 崩れる順番のずらし(新しい判定だけ。壊れた所から近い順に、1歩ごとにこの秒数ずつ遅れて消える)。
    void SetCollapseStepSeconds(float seconds) { m_collapseStepSeconds = std::clamp(seconds, 0.0f, 2.0f); }
    float GetCollapseStepSeconds() const { return m_collapseStepSeconds; }
    // 崩れる途中(見た目だけ残っている)物を、時間が来たら消す。毎フレーム呼ぶ。
    void UpdatePendingCollapse(float deltaSeconds);
    std::size_t GetPendingCollapseCount() const { return m_pendingCollapse.size(); }
    // 一部の塊だけ崩れる時に、崩れるマスだけの「見た目だけの写し」を出す関数(GameScene が渡す。当たり判定・支えには入れない)。
    // 写しは近い順の時間が来たら消える(ピースごと崩れる時と同じく、その場で順に消える。2026-11-22)。
    using CollapseGhostSpawner = std::function<GameObject*(const BuildingPiecePlacement&, const BuildingPieceComponent*)>;
    void SetCollapseGhostSpawner(CollapseGhostSpawner spawner) { m_collapseGhostSpawner = std::move(spawner); }

    // -----------------------------
    //  見える化(つながりを見せる)用のデータ。今の判定・新しい判定のどちらでも同じ形で返す。
    //  今の判定: 点 = ピース1つ、線 = 地面からたどった時にどのピースから届いたか。
    //  新しい判定: 点 = 残っているマスの塊、線 = 同じ線を持つ点どうし。
    // -----------------------------
    struct RootViewNode
    {
        Vector3 position = Vector3(0.0f, 0.0f, 0.0f);
        int pieceIndex = -1;
        std::uint16_t cellMask = 0;   // 点のマス(壁 9・床 4。今の判定は全部)
        bool isGround = false;
        int step = -1;                // 地面から何歩目か(-1 = 届かない = 浮いている)
        int parent = -1;
    };
    struct RootView
    {
        SupportRule rule = SupportRule::Legacy;
        std::vector<RootViewNode> nodes;
        std::vector<std::pair<int, int>> edges;
        std::vector<int> searchOrder;
        std::vector<std::pair<int, std::uint16_t>> floatingCells;   // 今の判定の、編集で浮く塊のマス(ピース, マス)
        int maxStep = 0;
        std::size_t pieceCount = 0;
        std::size_t lineCount = 0;        // 新しい判定の線の数
        std::size_t comparisonCount = 0;  // 今の判定でピースどうしを比べた回数
        double milliseconds = 0.0;
    };
    void BuildRootView(RootView& out) const;
    // excluded を壊したら崩れる物(ピースの番号と、崩れるマス。ピースごと崩れるなら全部のマス)。
    std::vector<std::pair<int, std::uint16_t>> PredictCollapseIfRemoved(const BuildingPieceComponent* excluded) const;
    // ピースの全部の塊が地面に届いているか(台本・一覧用)。
    bool IsPieceRooted(std::size_t pieceIndex) const;
    // 新しい判定の単位(グリッド/6)を決めるグリッドの大きさ(GameScene の Grid Size)。
    // 毎フレーム呼ばれるので、変わった時だけ作り直す。
    void SetConnectivityGridSize(float gridSize)
    {
        const float next = std::max(1.0f, gridSize);
        if (next != m_connectivityGridSize) {
            m_connectivityGridSize = next;
            m_rootCacheValid = false;
        }
    }
    // 1段の高さ(0 = グリッドと同じ。フリービルドの試しの壁の高さ)。変わった時だけ作り直す。
    void SetConnectivityLevelHeight(float levelHeight)
    {
        const float next = std::max(0.0f, levelHeight);
        if (next != m_connectivityLevelHeight) {
            m_connectivityLevelHeight = next;
            m_rootCacheValid = false;
        }
    }

#pragma endregion

// -----------------------------
//  外部から状態を取得する関数をまとめる。
// -----------------------------
#pragma region 値取得

    std::size_t GetPlacedCount() const { return m_pieces.size(); }
    std::size_t GetPlayerPlacedCount() const;
    // プレイヤーと当たる箱の数(編集で開けたマスは数えない)。編集の全パターンの自走検証用。
    static std::size_t CountActiveCollisionRects(const BuildingPiecePlacement& placement) { return MakeActiveCollisionRects(placement).size(); }
    // プレイヤーと当たる箱の、角の点(低い角 lo・高い角 hi)を足す(編集で開けたマスは足さない)。上がるとげを床で止める時に使う。
    static void AppendActiveCollisionBoxes(const BuildingPiecePlacement& placement, std::vector<Vector3>& outLo, std::vector<Vector3>& outHi)
    {
        for (const CollisionRect& r : MakeActiveCollisionRects(placement)) {
            outLo.push_back(r.center - Vector3(r.halfX, r.halfY, r.halfZ));
            outHi.push_back(r.center + Vector3(r.halfX, r.halfY, r.halfZ));
        }
    }
    // 当たり判定の見える化用: 壁・床のマスごとの箱(中心と半分の大きさ)と、当たるか(編集で開けたマスは false)。
    // 壁・床以外(階段など)は何も足さない。
    static void AppendCellBoxes(const BuildingPiecePlacement& placement,
        std::vector<Vector3>& outCenter, std::vector<Vector3>& outHalf, std::vector<bool>& outSolid)
    {
        const bool isWall = placement.type == BuildingType::Wall;
        const bool isFloor = placement.type == BuildingType::Floor;
        if (!isWall && !isFloor) {
            return;
        }
        const int count = isWall ? 9 : 4;
        for (int i = 0; i < count; ++i) {
            const CollisionRect r = isWall ? MakeCollisionRect(placement, i) : MakeFloorCellCollisionRect(placement, i);
            outCenter.push_back(r.center);
            outHalf.push_back(Vector3(r.halfX, r.halfY, r.halfZ));
            outSolid.push_back(isWall ? placement.wallCells[i] : placement.floorCells[i]);
        }
    }
    // 壁・床を edited の形にした時、どこにも接していない(宙に浮く)塊があるか。outFloating に浮く塊のマス
    // (壁は wallCells、床は floorCells と同じ番号)。target 自身は「ほかの物」に数えない。
    // 仕様: docs/宙に浮く編集とホイール切り替え_仕様書.md §1
    bool FindFloatingEditCells(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::array<bool, 9>& outFloating) const;
    // target を edited の形にした時、それまで浮いていなかった周りの壁・床(プレイヤーの物)に宙に浮く塊ができるか。
    // できるピースと浮くマスを outPieces に入れる(2026-11-11 依頼者指摘: 隣の壁を編集すると、それに接していた壁が浮いた)。
    struct FloatingPiece
    {
        BuildingPieceComponent* component = nullptr;
        std::array<bool, 9> cells{};
    };
    bool FindNeighborsFloatingAfterEdit(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::vector<FloatingPiece>& outPieces) const;
    const std::vector<BuildingPieceRecord>& GetPieces() const { return m_pieces; }
    std::vector<BuildingPieceRecord>& GetMutablePieces() { return m_pieces; }

#pragma endregion

private:

// -----------------------------
//  内部判定用の型と補助関数をまとめる。
// -----------------------------
#pragma region 内部処理

    // self を selfPlacement の形にした時に浮く塊があるか。changed は「ほかの物」として changedPlacement の形で数える
    // (changedPlacement が nullptr なら無い物として数えない)。
    bool FindFloatingCellsWith(const BuildingPieceComponent* self, const BuildingPiecePlacement& selfPlacement,
        const BuildingPieceComponent* changed, const BuildingPiecePlacement* changedPlacement, std::array<bool, 9>& outFloating) const;
    // 地面までたどれなくなったピースを崩す(CollapseUnsupportedPieces の前半)。
    std::size_t CollapseUnrootedPieces();
    // 編集したピース(プレイヤーの物)の宙に浮く塊のマスを崩す。残るマスが無ければピースごと崩す。
    std::size_t CollapseFloatingEditedPieces();

    struct CollisionRect
    {
        Vector3 center = Vector3(0.0f, 0.0f, 0.0f);
        float halfX = 0.0f;
        float halfY = 0.0f;
        float halfZ = 0.0f;
    };

    static CollisionRect MakeCollisionRect(const BuildingPiecePlacement& placement, int cellIndex = -1);
    static CollisionRect MakeFloorCellCollisionRect(const BuildingPiecePlacement& placement, int cellIndex);
    static std::vector<CollisionRect> MakeActiveCollisionRects(const BuildingPiecePlacement& placement);
    // 床ピース1枚が position を支えるか(支える時は上面の高さ)。足元の余裕 margin は床の外周の外側にだけ効かせ、
    // 床の中で編集して抜いたマスの上では効かせない(抜いたマスへ落ちられるように)。
    static bool TryGetFloorPieceSupportTopY(const BuildingPiecePlacement& placement, const Vector3& position, float margin, float& outTopY);
    static bool IsOverlapping(const CollisionRect& left, const CollisionRect& right);
    static bool TryGetRayHitDistance(const CollisionRect& rect, const Vector3& origin, const Vector3& direction, float maxDistance, float& outDistance);
    // 根本判定用: 2つの建築のバウンディングがほぼ接している(=隣接している)かを見る。
    // IsOverlappingと違い、深い重なりだけでなく面が触れている程度の近さも接続とみなす。
    static bool AreBoundsAdjacent(const CollisionRect& left, const CollisionRect& right);
    static bool AnyBoundsAdjacent(const std::vector<CollisionRect>& left, const std::vector<CollisionRect>& right);
    // 支え合いの判定に使う箱(壁・床は編集で開けたマスも含めた形の全体)。
    static std::vector<CollisionRect> MakeSupportRects(const BuildingPiecePlacement& placement);
    // 事前計算済みの当たり矩形を使う支持判定(PieceSupports の本体)。
    static bool SupportsWithRects(
        const BuildingPiecePlacement& supporter, const std::vector<CollisionRect>& supporterRects,
        const BuildingPiecePlacement& supportee, const std::vector<CollisionRect>& supporteeRects);
    // rooted フラグ + 各ピースの当たり矩形をキャッシュする(O(N^2) フラッドフィルの再計算を避ける)。
    void EnsureRootCache() const;
    // 今の判定のたどり方の本体(見える化用に、どのピースから届いたか・何歩目か・比べた回数も返す)。
    void ComputeLegacyRoots(const std::vector<std::vector<CollisionRect>>& rects, std::vector<bool>& outRooted,
        std::vector<int>* outParent, std::vector<int>* outStep, std::vector<int>* outOrder, std::size_t* outComparisons,
        const BuildingPieceComponent* excluded) const;

    // ---- 新しい判定(線の表)。docs/第3回審査会/根元判定_設計.md ----
    // 地面(ステージのピース)か。今の判定の IsRootAnchor から「1段目はどこでも地面」を抜いた物。
    bool IsGroundPiece(const BuildingPiecePlacement& placement) const;
    // 高さ0の水平な線を地面にするか(地面のあるステージだけ。雲の上のステージはステージのピースだけが地面)。
    bool UsesGroundPlane() const { return m_groundPlaneEnabled && m_rootMode == RootMode::GroundPlaneAndFixed; }
    float GetConnectivityUnit() const { return std::max(1.0f, m_connectivityGridSize) / 6.0f; }
    // 縦の単位(1段の高さ/6)。段の高さが無ければ横と同じ。
    float GetConnectivityUnitY() const { return (m_connectivityLevelHeight > 0.0f) ? m_connectivityLevelHeight / 6.0f : GetConnectivityUnit(); }
    // 今のピースで表を作ってたどる。overrideTarget のピースは overridePlacement の形で、excluded のピースは無い物として数える。
    void BuildConnectivity(BuildingConnectivity& out, const BuildingPieceComponent* overrideTarget,
        const BuildingPiecePlacement* overridePlacement, const BuildingPieceComponent* excluded) const;
    const BuildingConnectivity& EnsureConnectivityCache() const;
    bool FindFloatingEditCellsByLines(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::array<bool, 9>& outFloating) const;
    bool FindNeighborsFloatingByLines(const BuildingPieceComponent* target, const BuildingPiecePlacement& edited, std::vector<FloatingPiece>& outPieces) const;
    std::size_t CollapseByLines();
    // 壊した物を控える(崩れる順番の始まりにする)。
    void RememberBroken(const BuildingPiecePlacement& placement);
    // 崩れる物を一覧から外し、見た目だけ残して delay 秒後に消す。
    void QueueCollapse(std::size_t pieceIndex, float delay);
    static bool TryGetStairsTopY(const BuildingPiecePlacement& placement, const Vector3& position, float radius, float& outTopY);

    // -----------------------------
    //  階段ピースの「45度に傾いた薄い踏み面スラブ」へ線分を当て、最初に入る距離を返す。
    //  カメラ遮蔽用。階段を軸平行 AABB にすると 90x64x64 の巨大な箱になり登坂中に
    //  カメラが背中へ張り付く。逆に完全な平面にすると水平レイが踏み面の下をすり抜けて
    //  下り坂でカメラが斜面へ埋まる。実体に合わせた「傾いた薄いスラブ」が唯一正しい。
    //  ピースローカルで |横| <= h / |奥| <= h / |縦 - 奥| <= 厚み/√2 の凸多面体なので、
    //  6 枚の半空間で線分区間 [tMin,tMax] を刻めば厳密かつ端で連続に解ける。
    //  戻り値 false = 交差なし。outInsideOrigin = true のとき origin がスラブ内部
    //  (= カメラ Pivot が踏み面に埋まっている。呼び出し側で無視させる)。
    // -----------------------------
    static bool TryGetStairsSlabHitDistance(
        const BuildingPiecePlacement& placement, const Vector3& origin, const Vector3& direction,
        float maxDistance, float inflate, float& outDistance, bool& outInsideOrigin);

#pragma endregion

// -----------------------------
//  クラスが保持するメンバー変数をまとめる。
// -----------------------------
#pragma region メンバー変数

    std::vector<BuildingPieceRecord> m_pieces;
    unsigned int m_nextObjectNumber = 1;

    // 階段の踏み面まで歩いて乗れる段差の上限。Inspectorから調整できる。
    float m_stairsStepUpHeight = kStairsStepUpHeight;
    // キャラの体の形(頭の判定で使う)。
    PlayerBodyShape m_playerShape;
    RootMode m_rootMode = RootMode::GroundPlaneAndFixed;
    bool m_groundPlaneEnabled = true;

    // 新しい判定(線の表)。
    SupportRule m_supportRule = SupportRule::Legacy;
    float m_connectivityGridSize = 90.0f;
    float m_connectivityLevelHeight = 0.0f;   // 1段の高さ(0 = グリッドと同じ)
    mutable BuildingConnectivity m_connectivityCache;
    // 崩れる順番のずらし。崩れる物は一覧(m_pieces)からすぐ外し(当たり判定・支えから外れる)、見た目だけ残して時間が来たら消す。
    struct PendingCollapse
    {
        GameObject* gameObject = nullptr;
        float delay = 0.0f;
        bool countsAsPlayerBuild = false;
    };
    std::vector<PendingCollapse> m_pendingCollapse;
    CollapseGhostSpawner m_collapseGhostSpawner;
    std::vector<BuildingPiecePlacement> m_recentlyBroken;
    float m_collapseStepSeconds = 0.3f;

    // 根本判定のキャッシュ。ピース追加/削除/移動で無効化する。
    mutable bool m_rootCacheValid = false;
    mutable std::vector<bool> m_rootedCache;
    mutable std::vector<std::vector<CollisionRect>> m_rectsCache;

#pragma endregion
};

