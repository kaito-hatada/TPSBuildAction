#pragma once

#include <algorithm>
#include <cmath>

// -----------------------------
//  ゲームカメラの縦の視野角(度)。通常は 50°(docs/カメラ_仕様書.md)。
//  カメラ演出のズーム(新チュートリアル開始時のゴールへのドアップ)で一時的に狭め、
//  演出の終わり・中断・シーン終了で必ず 50° に戻す。
//  ダッシュ中は視野を広げる(2026-12-04 依頼者。Fortnite と同じ)。演出のズームとぶつからないよう、
//  ダッシュの広がりは「今の視野の tan(半分) に掛ける倍率」として別に持ち、GetDegrees で合わせて返す。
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

    // ダッシュの広がり(tan(視野の半分) に掛ける倍率。1 = 広げない)。
    inline float& DashTanScaleStorage()
    {
        static float scale = 1.0f;
        return scale;
    }

    // 演出のズームとダッシュの広がりを合わせた、今の縦の視野角(度)。
    inline float GetDegrees()
    {
        const float scale = DashTanScaleStorage();
        if (std::abs(scale - 1.0f) < 0.0001f) {
            return Storage();
        }
        constexpr float kDegToRad = 3.14159265358979f / 180.0f;
        const float half = std::atan(std::tan(Storage() * 0.5f * kDegToRad) * scale);
        return std::clamp(half * 2.0f / kDegToRad, 5.0f, 120.0f);
    }

    // 演出のズームで決めた視野(ダッシュの広がりを掛ける前)。
    inline float GetBaseDegrees() { return Storage(); }

    inline void SetDegrees(float degrees) { Storage() = std::clamp(degrees, 5.0f, 120.0f); }

    inline void SetDashTanScale(float scale) { DashTanScaleStorage() = std::clamp(scale, 0.5f, 2.0f); }
    inline float GetDashTanScale() { return DashTanScaleStorage(); }

    inline void Reset()
    {
        Storage() = kDefaultDegrees;
        DashTanScaleStorage() = 1.0f;
    }
}
