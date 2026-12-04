#pragma once

// -----------------------------
//  タイトル画面の後ろの 3D の演出(案A「組み上がる地平線」)。
//  雲海に浮かぶ島から、地平線(朝日)の方の島へ向かって、壁・床・階段のピースが
//  曲線を描いて飛んできて(水色のプレビュー)、ばねのように弾んで止まり、道が伸びていく。
//  最後の壁は編集で扉が開く。その後、根元のピースが壊れると、支えを失ったピースが
//  根元から近い順に崩れ落ち(重力・回転)、下の岩に当たって跳ねて、雲の下へ消える。
//  そしてまた最初から組み上がる。ゲームの「建てて道を作る」「根元が切れると崩れる」を見せる。
//  ピースは見た目だけ(BuildingManager に入れない。建築の判定・根元判定には関係しない)。
//  docs/タイトル画面_仕様書.md §2-1〜4
// -----------------------------

#include <cstdint>
#include <functional>
#include <vector>

#include "GameObject/Building/BuildingTypes.h"
#include "system/commontypes.h"

class GameObject;
class BuildingPieceComponent;
class TitleParticles;

class TitleBuildShow
{
public:
    using SpawnFunction = std::function<GameObject*(const char* name)>;

    // 島と道のピースを作る(GameObject は TitleScene が持つ)。
    void Init(const SpawnFunction& spawn);
    // 1周の初めに戻す。
    void Restart();
    void Update(float dt, TitleParticles& particles, uint32_t& randomState);

    // 1周の秒数と、今の周の経過秒数。
    static float GetCycleSeconds();
    float GetTime() const { return m_time; }
    bool IsCycleFinished() const { return m_time >= GetCycleSeconds(); }
    // ロゴをばらけさせる時刻(周の終わりの少し前)。
    static float GetLogoScatterTime();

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
        float arriveTime = 0.0f;   // はまる時刻(周の中の秒数)
        float flightSeconds = 0.8f;
        float fallTime = 0.0f;     // 落ち始める時刻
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

    std::vector<Piece> m_path;          // 組み上がって崩れる道(置く順)
    std::vector<GameObject*> m_stage;   // 島(崩れない)
    float m_time = 0.0f;    // 今の周の経過秒数
    float m_clock = 0.0f;   // 周をまたいで進む秒数(カメラの揺れが周の切れ目で飛ばないように)
    bool m_doorOpened = false;
    bool m_cutDone = false;
};
