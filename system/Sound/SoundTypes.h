#pragma once

// -----------------------------
//  Soundシステムで扱うID型をまとめる。
//  ゲーム側はファイルパスを直接扱わず、このIDを指定して再生を指示する。
//  今後BGM/SEの種類を増やす場合は、ここへ追加してSoundManager::GetBgmFilePath/
//  GetSeFilePathの対応表を伸ばすだけでよい。
// -----------------------------

enum class BgmId
{
    Title,
    Game,
};

enum class SeId
{
    UiSelect,
    Build,
    Edit,
    Destroy,
    PlayerJump,
    BuildDenied,    // 置けない所へ建築しようとした(ブブッ)
    StageBoundary,  // ステージの外へ出ようとして見えない壁に当たった
    GuideAppear,    // ゴールの方向の矢印が画面の端に出た(短い2音のチャイム。仮の音)
    LessonStep,     // やることリストの1行ができた「OK！」(明るい3音。仮の音)
    StageClear,     // クリア画面の帯が止まった時の短いファンファーレ(仮の音)
    PlayerDown,     // やられた瞬間(低い「ドン」と下がる音。仮の音)
    GameOver,       // ゲームオーバー画面の帯が止まった時(下がっていく3音。仮の音)
    SpikeWarn,      // 上がるとげの予告(金属のカタカタ。仮の音)
    TurretFire,     // 砲台が撃った(低い「ポン」。仮の音)
    TurretHit,      // 砲台の弾が何かに当たった(短い「カン」。仮の音)
};
