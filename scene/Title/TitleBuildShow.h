#pragma once

// -----------------------------
//  タイトル画面の ④「道を作って、扉を開けて、ゴールへ走る」演出(2026-12-07 依頼者決定)。
//  タイトル名の板(TitleWordWall)の手前に、左のスタートの島から板の下のゴールの島へ向かって、
//  壁・床・階段のピースが曲線を描いて飛んできて(水色のプレビュー)、ばねのように弾んで止まり、道が伸びていく。
//  キャラは左の画面外から床を建てながら歩いてきて、④ ではできた所まで走り(できていない所では待つ)、ロゴの「BUILZON」の O へ入ってロゴの後ろへ消える。
//  その後、根元のピースが壊れると、支えを失ったピースが根元から近い順に崩れ落ちる(重力・回転で雲の下へ。2026-12-07 依頼者「役割の無い足場を消す」で下の岩は外した)。
//  ピースは見た目だけ(BuildingManager に入れない。建築の判定・根元判定には関係しない)。
//  階段・床・壁の位置はゲームの置き方と同じ式(床の上面 = 段の高さ・階段の真ん中 = 段 + 半段・壁はグリッドの線の上)。
//  docs/タイトル画面_仕様書.md §7
// -----------------------------

#include <cstdint>
#include <functional>
#include <vector>

#include "GameObject/Building/BuildingTypes.h"
#include "system/commontypes.h"

class GameObject;
class BuildingPieceComponent;
class PlayerAnimationComponent;
class TitleParticles;

class TitleBuildShow
{
public:
    using SpawnFunction = std::function<GameObject*(const char* name)>;

    // 島・道のピース・キャラを作る(GameObject は TitleScene が持つ)。
    void Init(const SpawnFunction& spawn);
    // 待っている形に戻す(道は出ていない・キャラはスタートの島)。
    void Restart();
    // ④ を始める。
    void Begin();
    void Update(float dt, TitleParticles& particles, uint32_t& randomState);
    // ④ が終わったか(崩れ終わった)。
    bool IsFinished() const;
    // 道の根元が壊れた後(崩れる予告の間)か。O の真ん中の壁も同じく赤くする。
    bool IsRoadCollapsing() const { return m_cutDone; }
    // 道の最後のピースの次に、O の真ん中の壁(プレイヤーが編集した壁)が崩れる時刻を過ぎたか。
    bool ShouldBreakLogoDoor() const;
    bool IsRunning() const { return m_running; }
    // ロゴの O の真ん中にはめた壁(④ でキャラが編集して穴を開け、くぐる)と、その壁の下の端の真ん中。
    void SetLogoDoor(BuildingPieceComponent* wall, const Vector3& bottomCenter);

    // カメラの位置と注視点(ゆっくり揺れる)。
    void GetCameraPose(Vector3& position, Vector3& lookat) const;
    // 影(シャドウマップ)を作る範囲の中心。
    Vector3 GetShadowFocus() const;
    // 太陽の向き(太陽へ向かう向き。光の向きはこの逆)。
    static Vector3 GetSunDirection();

private:
    enum class PieceState
    {
        Waiting,   // まだ出ていない
        Flying,    // 曲線で飛んでいる(プレビューの見た目)
        Placed,    // はまった(ばねで揺れて止まる)
        Broken,    // 根元で壊れて消えた
        Falling,   // 支えを失って落ちている
        Gone,      // 雲の下へ消えた
    };

    struct Piece
    {
        GameObject* object = nullptr;
        BuildingPieceComponent* component = nullptr;
        BuildingPiecePlacement placement;
        Vector3 targetPosition;
        Vector3 targetRotation;
        // 飛んでくる曲線(2次のベジェ)。
        Vector3 startPosition;
        Vector3 controlPosition;
        Vector3 startRotation;
        float arriveTime = 0.0f;   // はまる時刻(④ の初めからの秒数)
        float flightSeconds = 0.8f;
        float fallTime = 0.0f;     // 落ち始める時刻
        float pathFrontier = 0.0f; // はまるとキャラがここ(道の初めからの距離)まで進める
        PieceState state = PieceState::Waiting;
        // 落ちる時の動き。
        Vector3 position;
        Vector3 velocity;
        Vector3 rotation;
        Vector3 angularVelocity;
        int bounces = 0;
        bool isDoor = false;       // 編集で扉を開ける壁
    };

    GameObject* SpawnPiece(const SpawnFunction& spawn, const BuildingPiecePlacement& placement, BuildingPieceComponent*& outComponent);
    BuildingPiecePlacement MakeFloor(int x, int level, int z, bool stage) const;
    BuildingPiecePlacement MakeStairs(int x, int level, int z, int yaw) const;
    BuildingPiecePlacement MakeWall(int x, int level, int z, int yaw) const;
    void ApplyPose(Piece& piece, const Vector3& position, const Vector3& rotation);
    void UpdateFalling(Piece& piece, float dt, TitleParticles& particles, uint32_t& randomState);
    void UpdateRunner(float dt);
    // 左の画面外から歩いてくる(足場の床は自分で建てながら進む。2026-12-07 依頼者)。
    struct Lane;
    void InitLane(Lane& lane, const SpawnFunction& spawn, int firstCell, int lastCell, int level, int z, int preplaced);
    void ResetLane(Lane& lane);
    float UpdateLane(Lane& lane, float runnerX, float laneTime, TitleParticles& particles, uint32_t& randomState);
    void UpdateLaneFall(Lane& lane, float dt, TitleParticles& particles, uint32_t& randomState);

    // キャラの走る道(折れ線)。距離 → 位置、位置 → 距離。
    Vector3 PathPoint(float distance) const;
    Vector3 PathDirection(float distance) const;
    float PathDistanceOf(float x, float z) const;
    float PathLength() const;

    std::vector<Piece> m_path;          // 組み上がって崩れる道(置く順)
    struct Lane
    {
        std::vector<Piece> floors;   // 左から右の順
        std::vector<int> cells;      // 床のマス(x)
        float y = 0.0f;              // 足元の高さ
        float z = 0.0f;              // 走る列(z)
        int preplaced = 0;           // 初めから置いてある数(画面の外)
        float fallStart = -1.0f;     // 使い終わって崩れ始める時刻(lane の時計)
    };
    Lane m_introLane;   // 左の画面外 → スタートの島
    float m_introTime = 0.0f;   // ① の初め(Restart)からの秒数
    float m_runnerX = 0.0f;     // 歩いてくる・出ていく間の x
    float m_introReach = 0.0f;  // 歩いてくる床の、続けて置けている右の端
    std::vector<GameObject*> m_stage;   // 島(崩れない)
    std::vector<Vector3> m_route;       // キャラの走る道の折れ線(足元の位置)
    float m_doorDistance = 0.0f;        // 扉の壁の位置(道の初めからの距離)
    float m_time = 0.0f;    // ④ の初めからの秒数
    float m_clock = 0.0f;   // ずっと進む秒数(カメラの揺れが切れ目で飛ばないように)
    bool m_running = false;
    bool m_doorOpened = false;
    bool m_doorTracing = false;
    float m_doorTraceStart = -1.0f;   // O の壁をなぞり始める時刻(-1 はまだ)
    BuildingPieceComponent* m_logoDoor = nullptr;
    Vector3 m_logoDoorBottom;
    bool m_cutDone = false;
    float m_cutTime = 0.0f;

    // キャラ。
    GameObject* m_runner = nullptr;
    PlayerAnimationComponent* m_runnerAnimation = nullptr;
    float m_runnerDistance = 0.0f;
    float m_runnerYaw = 0.0f;
    float m_runnerArrivedTime = -1.0f;
};
