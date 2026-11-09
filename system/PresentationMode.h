#pragma once

#include "system/BuildConfig.h"

// -----------------------------
//  審査会モード(docs/審査会モード_仕様書.md)。
//  Develop を起動の引数 --shinsa で起動した時だけ有効。タイトルから始まり、ステージセレクトは
//  チュートリアル1 だけ選べ、ゲーム中は F2 で「審査会パネル」を出し入れできる。
//  Release には入れない(GAME_ENABLE_DEBUG_UI が 0 の時は常に無効)。
//  パネルの設定(速さ・ハートが減らない・当たり判定・HUD を隠す)はステージを移っても続ける。
// -----------------------------
class PresentationMode final
{
public:
#if GAME_ENABLE_DEBUG_UI
    static bool IsActive() { return s_active; }
    static void SetActive(bool active) { s_active = active; }
#else
    static bool IsActive() { return false; }
    static void SetActive(bool) {}
#endif

    static bool IsPanelVisible() { return IsActive() && s_panelVisible; }
    static void SetPanelVisible(bool visible) { s_panelVisible = visible; }

    // ゲームの時間の速さ(1・0.5・0.25)。審査会モードのゲーム中だけ効く。
    static float GetTimeScale() { return IsActive() ? s_timeScale : 1.0f; }
    static void SetTimeScale(float scale) { s_timeScale = scale; }

    static bool IsInfiniteLives() { return IsActive() && s_infiniteLives; }
    static void SetInfiniteLives(bool on) { s_infiniteLives = on; }

    static bool IsCollisionViewOn() { return IsActive() && s_collisionView; }
    static void SetCollisionView(bool on) { s_collisionView = on; }

    static bool IsHudHidden() { return IsActive() && s_hudHidden; }
    static void SetHudHidden(bool on) { s_hudHidden = on; }

private:
    static inline bool s_active = false;
    static inline bool s_panelVisible = false;
    static inline float s_timeScale = 1.0f;
    static inline bool s_infiniteLives = false;
    static inline bool s_collisionView = false;
    static inline bool s_hudHidden = false;
};
