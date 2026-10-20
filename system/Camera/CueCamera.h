#pragma once

#include <cstdint>
#include <vector>

#include "system/camera.h"

// -----------------------------
//  カメラ演出の間だけ使う演出カメラ(docs/ゴールのアピール演出_仕様書.md §3)。
//  「キー(カメラの位置・注視点・着く時刻)」の並びをなめらかにつないで動く。
//  TPSカメラ(ばね・壁の回り込み・肩越し)には触らず、CameraManager で切り替えて使う。
//  壁はすり抜けて動く(上空を通るので、ほぼ当たらない)。
// -----------------------------
class CueCamera final : public Camera {
public:
    struct Key
    {
        Vector3 position;
        Vector3 lookat;
        float time = 0.0f;   // 演出の始めからこのキーに着くまでの秒数(前のキーより後)
    };

    CueCamera() = default;
    ~CueCamera() override = default;

    void Init() override {}
    void Update(uint64_t deltatime) override { (void)deltatime; }
    void Draw() override { Camera::Draw(); }
    void Dispose() override {}

    void SetKeys(const std::vector<Key>& keys);
    // 演出の始めからの秒数の所へ動かす(キーとキーの間は、着く時に減速する曲線でつなぐ)。
    void Evaluate(float seconds);
    float GetDuration() const;
    const std::vector<Key>& GetKeys() const { return m_keys; }

private:
    std::vector<Key> m_keys;
};
