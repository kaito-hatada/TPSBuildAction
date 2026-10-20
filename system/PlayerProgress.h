#pragma once

// -----------------------------
//  プレイヤーの進み具合の記録(PlayerProgress.txt)。
//  今は「チュートリアル1〜3 を通しでクリアしたか」だけを持つ。設定(GameSettings.txt)とは分ける。
//  仕様: docs/チュートリアル3分割_仕様書.md §5.2〜§5.4
// -----------------------------
class PlayerProgress final
{
public:
    // チュートリアル1〜3 を一度通しでクリアしたか(チュートリアル2・3 を選べるか)。
    static bool IsTutorialCompleted();
    // チュートリアル3 をクリアした時に呼ぶ。すぐファイルへ保存する。
    static void MarkTutorialCompleted();
    // 記録を消して「初めて遊ぶ状態」に戻す(審査会で次の人に遊んでもらう時用)。
    static void Reset();
    // ファイルから読み直す(自走検証で、保存した記録を確かめる時用)。
    static void Reload();

private:
    static void EnsureLoaded();
    static bool Save();
    static const char* GetFileName();

    static inline bool s_loaded = false;
    static inline bool s_tutorialCompleted = false;
};
