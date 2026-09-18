#pragma once

#include <algorithm>

// -----------------------------
//  ゲームカメラの縦の視野角(度)。通常は 50°(docs/カメラ_仕様書.md)。
//  カメラ演出のズーム(新チュートリアル開始時のゴールへのドアップ)で一時的に狭め、
//  演出の終わり・中断・シーン終了で必ず 50° に戻す。
//  system/camera.cpp の射影と、StageEditer の GameView の射影の両方がここを読む。
// -----------------------------
namespace CameraFov
{
    constexpr float kDefaultDegrees = 50.0f;

    inline float& Storage()
    {
        static float degrees = kDefaultDegrees;
        return degrees;
    }

    inline float GetDegrees() { return Storage(); }

    inline void SetDegrees(float degrees) { Storage() = std::clamp(degrees, 5.0f, 120.0f); }

    inline void Reset() { Storage() = kDefaultDegrees; }
}
