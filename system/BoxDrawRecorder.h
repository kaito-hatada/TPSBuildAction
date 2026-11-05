#pragma once

#include <string>
#include <vector>

#include "CommonTypes.h"

// -----------------------------
//  1フレームに描いた箱を記録し、同じ平面で重なる面(Zファイティングでちらつく所)を探す(自走検証用)。
//  箱は BoxDrawerDraw / TexturedBoxDrawerDraw に渡された行列(1x1x1 の箱を変形する)で記録する。
// -----------------------------
namespace BoxDrawRecorder
{
    struct RecordedBox
    {
        Matrix4x4 matrix;
        Color color;
        std::string objectName;   // 描いた GameObject の名前(分からない時は空)
    };

    struct OverlapPair
    {
        int boxA = 0;
        int boxB = 0;
        Vector3 normal;           // 2つの面が向いている向き
        float gap = 0.0f;         // 2つの面の間の距離(0 = 同じ平面)
        float area = 0.0f;        // 重なっている広さ
        Vector3 center;           // 重なっている所の中心(おおよそ)
    };

    void Begin();
    bool IsRecording();
    void SetCurrentObjectName(const std::string& name);
    void Record(const Matrix4x4& matrix, const Color& color);
    std::vector<RecordedBox> End();

    // 同じ向きを向いた面どうしで、間の距離が maxGap 以下・重なる広さが minArea 以上の組を返す。
    // 全く同じ箱(影の描画などで2回描いた物)は1つにまとめてから調べる。
    std::vector<OverlapPair> FindCoplanarOverlaps(std::vector<RecordedBox>& boxes, float maxGap, float minArea);
}
