#pragma once

// -----------------------------
//  使用するヘッダーファイルをまとめる。
// -----------------------------
#pragma region インクルード

#include <string>
#include <vector>

#include "system/commontypes.h"

#pragma endregion

// -----------------------------
//  ステージのピース以外の物(スタート・ゴール・ギミック・UI・案内)の設定値。
//  <レイアウト名>.objects.txt に1行1オブジェクトの「キー=値」形式で保存する
//  (docs/チュートリアルステージ_実装仕様書.md §3.2)。動いている状態(迫る壁の今の位置など)は
//  ここに持たず GameScene 側で持つ。エディタの Undo / Play の控えはこの構造体だけをコピーする。
// -----------------------------

// 迫る壁の動き方。Cycle=周期で開閉 / Trap=範囲に入ったら閉じる。
enum class CrusherMode { Cycle, Trap };
// 板が動く向き。X なら左右の板は ±X から中心へ動く。
enum class CrusherAxis { X, Z };

struct CrusherDef
{
    std::string name;
    CrusherMode mode = CrusherMode::Cycle;
    CrusherAxis axis = CrusherAxis::X;
    Vector3 center = Vector3(0.0f, 0.0f, 0.0f);   // レーン中心の床の高さの点
    float lane = 270.0f;          // 開いた時の面と面の間隔
    float length = 270.0f;        // レーンの長さ
    float height = 180.0f;        // 板の高さ
    float thickness = 60.0f;      // 板の厚み
    float closeSpeed = 120.0f;    // 閉じる速さ(/秒)。左右共通
    float openSpeed = 90.0f;      // 開く速さ(/秒)。左右共通
    float closedHold = 2.0f;      // 閉じ切ってから開き始めるまで(秒)
    float openHold = 2.0f;        // 開き切ってから閉じ始めるまで(秒。Cycle のみ)
    float startDelay = 0.0f;      // 最初に閉じ始めるまでの待ち(秒。Cycle のみ)
    bool kill = true;             // 挟まれたらやられるか
    Vector3 respawn = Vector3(0.0f, 0.0f, 0.0f);  // 既定の復活地点(チェックポイントがあればそちらが優先)
    Vector3 triggerMin = Vector3(0.0f, 0.0f, 0.0f);  // 罠の範囲(Trap のみ)
    Vector3 triggerMax = Vector3(0.0f, 0.0f, 0.0f);
};

struct SpikeDef
{
    std::string name;
    float minX = 0.0f, minZ = 0.0f, maxX = 90.0f, maxZ = 90.0f;
    float baseY = 0.0f;           // とげの根元の高さ
    float killY = 45.0f;          // 範囲内でこれより下に来たらやられる
    float radius = 18.0f;
    float height = 70.0f;
    float spacing = 50.0f;
};

struct NoBuildDef
{
    std::string name;
    Vector3 min = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 max = Vector3(0.0f, 0.0f, 0.0f);
};

struct GuideDef
{
    int order = 1;
    Vector3 pos = Vector3(0.0f, 0.0f, 0.0f);
    float radius = 135.0f;
};

struct CamCueDef
{
    std::string name;
    bool startOnSpawn = false;    // true=ステージ開始時 / false=範囲に入った時
    Vector3 triggerMin = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 triggerMax = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 look = Vector3(0.0f, 0.0f, 0.0f);
    float turn = 0.6f;
    float hold = 1.2f;
    float ret = 0.6f;
    float zoomFov = 50.0f;        // 縦の視野角(度)。50 ならズームしない
    float zoomIn = 0.5f;          // zoomFov まで狭める時間(秒)
    bool lock = true;             // 再生中は操作を止める
    bool once = true;             // 1回の挑戦で1度だけ
};

struct TextUiDef
{
    std::string name;
    std::string text;             // UTF-8
    float posX = 0.5f, posY = 0.5f;  // ゲーム画面の正規化座標(文字の中心)
    float size = 48.0f;           // 高さ720の画面での px
    float scale = 1.0f;
    float rot = 0.0f;             // 度
    Color color = Color(1.0f, 1.0f, 1.0f, 1.0f);
    bool shadow = true;
    Vector3 areaMin = Vector3(0.0f, 0.0f, 0.0f);  // 表示する範囲(ワールド)。大きさ0なら常に範囲内
    Vector3 areaMax = Vector3(0.0f, 0.0f, 0.0f);
    float seconds = 3.0f;         // 範囲に入ってから消えるまで(0=範囲にいる間ずっと)
    float fadeIn = 0.25f;
    float fadeOut = 0.4f;
    bool once = true;
};

struct StageObjectSet
{
    bool hasSpawn = false;
    Vector3 spawnPos = Vector3(0.0f, 0.0f, 0.0f);
    float spawnYaw = 0.0f;
    bool hasGoal = false;
    Vector3 goalPos = Vector3(0.0f, 0.0f, 0.0f);
    float goalRadius = 42.0f;
    float goalPole = 130.0f;
    float goalClothYaw = 0.0f;    // 度
    bool hasFallDeathY = false;
    float fallDeathY = -400.0f;

    std::vector<CrusherDef> crushers;
    std::vector<SpikeDef> spikes;
    std::vector<NoBuildDef> noBuilds;
    std::vector<GuideDef> guides;
    std::vector<CamCueDef> camCues;
    std::vector<TextUiDef> texts;

    bool operator==(const StageObjectSet& other) const;
    bool operator!=(const StageObjectSet& other) const { return !(*this == other); }
};

namespace StageObjectsIO
{
    // "TutorialStageLayout.txt" -> "TutorialStageLayout.objects.txt"
    std::string ObjectsFileNameFor(const std::string& layoutFileName);

    // 1行を読み、set へ追加(SPAWN/GOAL/FALL_DEATH_Y は上書き)。空行・コメントは true で何もしない。
    // 読めない行は false と error。未知のキーは無視する。
    bool ParseLine(const std::string& line, StageObjectSet& set, std::string& error);

    // ファイルを読む。無ければ false(set は空のまま)。壊れた行は読み飛ばして log に残す。
    bool Load(const std::string& path, StageObjectSet& set, std::vector<std::string>& log);
    bool Save(const std::string& path, const StageObjectSet& set);

    // 1オブジェクトを1行へ(Save と同じ書式)。
    std::string FormatCrusher(const CrusherDef& d);
    std::string FormatSpike(const SpikeDef& d);
    std::string FormatNoBuild(const NoBuildDef& d);
    std::string FormatGuide(const GuideDef& d);
    std::string FormatCamCue(const CamCueDef& d);
    std::string FormatText(const TextUiDef& d);

    // name の重複を _2, _3 … で解消する(読み込み時・追加時に使う)。変えた数を返す。
    int MakeNamesUnique(StageObjectSet& set);

    // UTF-8 文字列の文字数(コードポイント数)。
    std::size_t Utf8Length(const std::string& text);
}
