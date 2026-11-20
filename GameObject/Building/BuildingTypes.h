#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <array>

#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  建築システムで扱う共通型をまとめる。
// -----------------------------
#pragma region 建築型

enum class BuildingType
{
    Wall,
    Floor,
    Stairs
};

struct BuildingGridCoord
{
    int x = 0;
    int y = 0;
    int z = 0;
};

inline bool operator==(const BuildingGridCoord& left, const BuildingGridCoord& right)
{
    return left.x == right.x && left.y == right.y && left.z == right.z;
}

struct BuildingPiecePlacement
{
    BuildingType type = BuildingType::Wall;
    Vector3 position = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 size = Vector3(300.0f, 300.0f, 20.0f);
    BuildingGridCoord gridCoord;
    float gridSize = 300.0f;
    float wallThickness = 20.0f;
    int yawQuarterTurns = 0;
    std::array<bool, 9> wallCells = {
        true, true, true,
        true, true, true,
        true, true, true
    };
    std::array<bool, 4> floorCells = {
        true, true,
        true, true
    };

    // trueの場合、Sceneの建築ツールで調整するライブなGrid Size/Wall Thickness設定を
    // 反映しない(ステージ側で固定配置した障害物など、生成時のサイズを保つ必要がある壁に使う)。
    bool isFixedGeometry = false;

    // falseの場合、壁編集(Fキー)の対象から除外し、見た目も3x3分割ではなく
    // 継ぎ目のない1つの箱として描画する(ステージ用のただの壁で使う)。
    bool isEditable = true;

    // trueの場合、PlayerSpawn / Goal マーカー(小さな床ピースで表現)。
    // 参照点であって足場ではないため、Playerの支持面判定やカメラの後頭部プローブなど
    // 「歩ける面」を探す処理からは常に除外する。
    bool isMarker = false;

    // trueの場合、リスポーンゾーン(isMarkerも併せて立てる)。Playerがこの範囲(position±size/2)へ
    // 落ちた/やられた時、respawnPoint から復活する(GameScene::UpdateRespawnZones)。
    // Debug/Developでは薄いワイヤーフレームで範囲を示し、Release(提出・録画用)では何も描かない
    // (BuildingPieceComponent::OnDraw)。範囲(position/size)と復活地点(respawnPoint)は
    // それぞれ独立してエディタで変更できる(復活地点は範囲の中心である必要はない)。
    bool isRespawnZone = false;
    Vector3 respawnPoint = Vector3(0.0f, 0.0f, 0.0f);

    // trueの場合、半透明(ガラス)の見た目で描くステージの壁(10/4 依頼者指定: ステージの外周の壁)。
    // 当たり判定・迫る壁が止まる・建築の判定は普通の壁と同じで、変わるのは見た目だけ(影も落とさない)。
    bool isGlass = false;

    // trueの場合、砲台の弾で壊れるステージのピース(壁と床。docs/砲台_仕様書.md §3)。
    // 印の無いステージのピースは弾が当たっても壊れない。プレイヤーが建てた物は印が無くても壊れる。
    bool isBreakable = false;

    // 1段の高さ(壁の高さ・床を積む間隔・階段が登る高さ)。0 なら gridSize と同じ(今までどおり、横のマスと同じ高さ)。
    // フリービルドの試し「壁の高さ(幅に対する割合)」で、横のマス(gridSize)とは別に低くできる(2026-11-21。Fortnite は 0.75)。
    float levelHeight = 0.0f;

    // 1段の高さ(levelHeight が無ければ gridSize)。縦の計算はこれを使う(横の計算は gridSize)。
    float Rise() const { return (levelHeight > 0.0f) ? levelHeight : ((gridSize > 1.0f) ? gridSize : 1.0f); }
    // 階段の傾き(高さ ÷ 奥行き)。今までは 1(45°)。
    float StairsSlope() const { return Rise() / ((gridSize > 1.0f) ? gridSize : 1.0f); }
};

#pragma endregion
