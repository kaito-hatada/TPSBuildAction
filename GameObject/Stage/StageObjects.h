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
// カメラ演出の動き方。Turn=キャラの位置のまま向きを回して寄る(今まで) / Flyover=上がって俯瞰でゴールへ飛ぶ /
// Overhead=キャラの真上へ上がって見下ろす(docs/ゴールのアピール演出_仕様書.md §3)。
enum class CamCueStyle { Turn, Flyover, Overhead };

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
    // 板の枚数(docs/迫る壁_止め方_仕様書.md)。2 = 左右から挟む(今まで) / 1 = 片側の板だけがレーンの反対の端まで進む。
    int plates = 2;
    bool fromB = false;           // 1枚の時にどちらから来るか。false = A(座標の小さい側から+向き) / true = B(大きい側から-向き)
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
    // 上がるとげ(docs/動く壁と上がるとげ_仕様書.md §2)。rise=1 の時、baseY は「床の上面」になり、
    // とげはふだん床の下に隠れていて、決まった間隔で上がる(下がって待つ → 予告 → 上がる → 上がって待つ → 下がる)。
    // 範囲の床はステージのピースで作っておく(この行は床を作らない)。
    bool rise = false;
    float downHold = 2.0f;
    float warn = 0.5f;
    float riseTime = 0.15f;
    float upHold = 1.0f;
    float lowerTime = 0.5f;
    float startDelay = 0.0f;
};

// 砲台(docs/砲台_仕様書.md)。決まった向きへ、来る前から一定の間隔で弾を撃ち続ける(キャラは狙わない)。
enum class TurretDir { North, South, East, West, Up, Down };   // North = +Z / South = -Z / East = +X / West = -X
struct TurretDef
{
    std::string name;
    Vector3 pos = Vector3(0.0f, 0.0f, 0.0f);   // 砲台の中心(弾はここから dir の向きへ出る)
    TurretDir dir = TurretDir::North;
    float interval = 1.5f;        // 撃つ間隔(秒)
    float startDelay = 0.0f;      // 最初に撃つまでの待ち(秒。並べた時に順番に撃つように)
    float speed = 270.0f;         // 弾の速さ(/秒。初めは1秒に約3マス)
    float range = 1800.0f;        // 弾が飛ぶ距離(初めは20マス)
    int hits = 3;                 // 壊せるピースが何発で壊れるか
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
    // ---- 演出カメラ(docs/ゴールのアピール演出_仕様書.md §3)----
    CamCueStyle style = CamCueStyle::Turn;
    float height = 600.0f;        // 俯瞰の高さ(キャラの足元から)
    float dist = 350.0f;          // ③で注目先からどれだけ離れて見るか
    float rise = 0.8f;            // ① 上がる(秒)
    float travel = 1.6f;          // ② 注目先へ進む(秒)
    std::string marker;           // ③の間に演出を入れる目印(MARKER の名前)
    // 演出に合わせる迫る壁(CRUSHER の名前)。演出が始まったら開いた状態に戻し、カメラが着いた瞬間に閉じ始める。
    // docs/迫る壁の見本と1枚化_仕様書.md §2.2
    std::string crusher;
    bool skip = true;             // Space / 左クリックで飛ばせるか
};

// 目印(ゴールなどの上に浮かべる「ここを見て！」の矢印。docs/ゴールのアピール演出_仕様書.md §4)。
struct MarkerDef
{
    std::string name;
    bool targetGoal = true;       // true = ゴールの上(ゴールが動いても付いていく) / false = pos の上
    Vector3 pos = Vector3(0.0f, 0.0f, 0.0f);
    Color color = Color(1.0f, 0.86f, 0.2f, 1.0f);
    float size = 1.0f;            // 大きさの倍率
    float height = 300.0f;        // 目標の足元から矢印の先までの高さ
    bool bob = true;              // 上下に弾む
    bool spin = true;             // ゆっくり回る
    bool beam = true;             // 目標から空へ伸びる光の柱
    bool showAlways = false;      // いつも見せる(演出の後も浮かべ続ける)
    bool showCue = true;          // この目印を使う演出の③の間に見せる(ポンと出る)
    bool hideNear = true;         // キャラが近く(2マス以内)に来たら消す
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
    bool plate = true;            // 文字の後ろに帯を敷く
    Vector3 areaMin = Vector3(0.0f, 0.0f, 0.0f);  // 表示する範囲(ワールド)。大きさ0なら常に範囲内
    Vector3 areaMax = Vector3(0.0f, 0.0f, 0.0f);
    float seconds = 3.0f;         // 範囲に入ってから消えるまで(0=範囲にいる間ずっと)
    float fadeIn = 0.25f;
    float fadeOut = 0.4f;
    bool once = true;
    // カメラ演出の名前。書いてあれば、範囲の代わりにその演出の③(注目先で止まっている間)だけ出す。
    std::string cue;
};

// ---- 練習のやることリスト(docs/練習場と編集の直し_仕様書.md §3)----
// やることリスト。範囲に入ったら出し始める。
struct LessonDef
{
    std::string name;
    std::string title;            // 欄の見出し(UTF-8)
    Vector3 areaMin = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 areaMax = Vector3(0.0f, 0.0f, 0.0f);
    std::string doneText;         // 全部終わった時に出す文
    // 進めない所(2026-12-07 依頼者「練習の所に気づかず先へ行く人がほとんど。それまでは進めないように」)。
    // この箱には、blockUntil 行目ができるまで入れない(入ろうとすると押し戻し、blockText を出す)。大きさ0なら無し。
    Vector3 blockMin = Vector3(0.0f, 0.0f, 0.0f);
    Vector3 blockMax = Vector3(0.0f, 0.0f, 0.0f);
    int blockUntil = 0;           // 何行目ができたら通れるか(0 = 全部終わったら)
    std::string blockText;        // 入ろうとした時に出す文(空なら「やることをしよう！」)
};

// やることリストの1行。
struct StepDef
{
    std::string lesson;           // LESSON の名前
    int order = 1;                // 何行目か(小さい順)
    std::string text;             // 出す文(UTF-8)
    std::string padText;          // コントローラーを使っている時の文(任意。無ければ text。{BuildWall} のように書くと、そのボタンの名前に置き換わる)
    std::string done;             // ✓ が付く条件(build:wall / ghost:名前 / area:箱 / edit:start|pattern|applied。| でどちらか)
    std::string key;              // この行の間、点滅させる札(wall / floor / stairs / wheel / place / edit / confirm。空なら無し)
    // 説明の札(第2回審査会の指摘「1つずつフォーカスし、決定で次へ。その間は入力を絞る」。2026-11-26)。
    std::string intro;            // この行になった時、画面の真ん中に出す説明(空なら出さない)。出ている間はゲームを止め、決定で閉じる
    std::string padIntro;         // コントローラーの時の説明(任意。{操作名} はボタンの名前に置き換わる)
    std::string allow;            // 説明を閉じた後、この行の間だけ使える操作(move,jump,dash,build,place,edit,destroy をカンマで。空なら全部)
    // この行を出す時(2026-12-07 依頼者「行動を1つずつ。次をすぐ出すと切羽詰まって感じる・ジャンプはとげの所まで来たら」)。
    float delay = 0.0f;           // 前の行ができてから、この行(札・欄の行)を出すまで待つ秒数
    std::string start;            // この条件を満たすまで、この行を出さない(done と同じ書き方。例: area:0,0,900..270,400,990。空ならすぐ)
    // 札を出す前にそろえる状態(カンマで。2026-12-07 依頼者「建築の状態を説明してから」)。
    //  build:wall|floor|stairs … その建築を持たせる / focus:preview … カメラをプレビューへ向ける
    //  focus:lastbuilt … カメラを最後に建てた物へ向け、黄色く光らせる(壊す相手が分かるように)
    std::string setup;
};

// 置く場所・開けるマスの目印(黄色の半透明)。
enum class GhostKind { Wall, Floor, Stairs, EditWall, EditFloor };
struct GhostDef
{
    std::string name;
    GhostKind kind = GhostKind::Wall;
    int gridX = 0, gridY = 0, gridZ = 0;  // 建築のマスの番号
    int yaw = 0;                  // 向き(0〜3)
    std::string cells;            // EditWall / EditFloor の時、開けるマス(# 残す・. 開ける。EditPatterns.txt と同じ書き方)
    std::string step;             // どの行の間だけ出すか("LESSON名:行の番号")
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
    // このステージで建てられる数(壁・床・階段の合計。今残っている数で数える。0 = 上限なし。2026-11-11 依頼者確定)。
    int buildLimit = 0;

    std::vector<CrusherDef> crushers;
    std::vector<SpikeDef> spikes;
    std::vector<TurretDef> turrets;
    std::vector<NoBuildDef> noBuilds;
    std::vector<GuideDef> guides;
    std::vector<CamCueDef> camCues;
    std::vector<TextUiDef> texts;
    std::vector<MarkerDef> markers;
    std::vector<LessonDef> lessons;
    std::vector<StepDef> steps;
    std::vector<GhostDef> ghosts;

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
    // Save が書く行(先頭のコメント行を除く)。
    std::vector<std::string> FormatLines(const StageObjectSet& set);
    // before → after で変わった所を、エディタの名前で1行ずつ(Apply To Stage の窓に出す。UTF-8)。
    // 例: "StageManager > 建築の上限 > 建てられる数: 30 -> 35" / "CR_B (動く壁) > speed: 1 -> 2" / "追加: T_NEW (テキスト)"
    std::vector<std::string> DescribeChanges(const StageObjectSet& before, const StageObjectSet& after);

    // 1オブジェクトを1行へ(Save と同じ書式)。
    std::string FormatCrusher(const CrusherDef& d);
    std::string FormatSpike(const SpikeDef& d);
    std::string FormatTurret(const TurretDef& d);
    const char* TurretDirName(TurretDir dir);
    // 砲台の向きの単位ベクトル。
    Vector3 TurretDirVector(TurretDir dir);
    std::string FormatNoBuild(const NoBuildDef& d);
    std::string FormatGuide(const GuideDef& d);
    std::string FormatCamCue(const CamCueDef& d);
    std::string FormatText(const TextUiDef& d);
    std::string FormatMarker(const MarkerDef& d);
    std::string FormatLesson(const LessonDef& d);
    std::string FormatStep(const StepDef& d);
    std::string FormatGhost(const GhostDef& d);
    const char* GhostKindName(GhostKind kind);

    // name の重複を _2, _3 … で解消する(読み込み時・追加時に使う)。変えた数を返す。
    int MakeNamesUnique(StageObjectSet& set);

    // UTF-8 文字列の文字数(コードポイント数)。
    std::size_t Utf8Length(const std::string& text);
}
