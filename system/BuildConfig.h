#pragma once

// ImGui本体はゲームUIでも使用するため、Releaseでも有効にする。
#define GAME_ENABLE_IMGUI 1

// ポーズ画面、メニュー画面、インベントリなどの本編UI。
#define GAME_ENABLE_GAME_UI 1

// Debug / Developだけ、開発用機能を有効にする。
#if defined(NDEBUG) && !defined(DEVELOP_BUILD)
#define GAME_ENABLE_DEBUG_TOOLS 0
#else
#define GAME_ENABLE_DEBUG_TOOLS 1
#endif

// DebugUIは開発用機能なのでReleaseでは無効にする。
#define GAME_ENABLE_DEBUG_UI GAME_ENABLE_DEBUG_TOOLS
#define GAME_ENABLE_DEBUG_CAMERA GAME_ENABLE_DEBUG_TOOLS
#define GAME_ENABLE_DEBUG_DRAW GAME_ENABLE_DEBUG_TOOLS
#define GAME_ENABLE_VERBOSE_LOG GAME_ENABLE_DEBUG_TOOLS