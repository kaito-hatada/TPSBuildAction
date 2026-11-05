#include "system/BoxDrawRecorder.h"

#include <algorithm>
#include <cmath>

namespace
{
bool s_recording = false;
std::string s_currentObjectName;
std::vector<BoxDrawRecorder::RecordedBox> s_boxes;

struct Face
{
    int box = 0;
    Vector3 normal;
    float planeOffset = 0.0f;   // dot(normal, 面の上の点)
    Vector3 corners[4];
    Vector3 boundsMin;
    Vector3 boundsMax;
};

// 平面上の凸多角形(2D)。重なりの広さを求めるのに使う。
using Polygon2 = std::vector<Vector2>;

float SignedArea(const Polygon2& p)
{
    float area = 0.0f;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Vector2& a = p[i];
        const Vector2& b = p[(i + 1) % p.size()];
        area += a.x * b.y - b.x * a.y;
    }
    return area * 0.5f;
}

// subject を clip(凸・反時計回り)の内側だけに切り取る(Sutherland-Hodgman)。
Polygon2 ClipPolygon(const Polygon2& subject, const Polygon2& clip)
{
    Polygon2 output = subject;
    for (std::size_t i = 0; i < clip.size() && !output.empty(); ++i) {
        const Vector2 a = clip[i];
        const Vector2 b = clip[(i + 1) % clip.size()];
        const auto inside = [&](const Vector2& p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= -1e-4f; };
        const auto intersect = [&](const Vector2& p, const Vector2& q) {
            const float a1 = (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
            const float a2 = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
            const float t = a1 / (a1 - a2);
            return Vector2(p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t);
        };
        Polygon2 input = output;
        output.clear();
        for (std::size_t j = 0; j < input.size(); ++j) {
            const Vector2 cur = input[j];
            const Vector2 prev = input[(j + input.size() - 1) % input.size()];
            const bool curIn = inside(cur);
            const bool prevIn = inside(prev);
            if (curIn) {
                if (!prevIn) output.push_back(intersect(prev, cur));
                output.push_back(cur);
            }
            else if (prevIn) {
                output.push_back(intersect(prev, cur));
            }
        }
    }
    return output;
}

Polygon2 ToPlane(const Vector3 corners[4], const Vector3& u, const Vector3& v)
{
    Polygon2 p;
    for (int i = 0; i < 4; ++i) {
        p.emplace_back(corners[i].Dot(u), corners[i].Dot(v));
    }
    if (SignedArea(p) < 0.0f) {
        std::reverse(p.begin(), p.end());
    }
    return p;
}

// 点が箱の中(面の上は含まない)にあるか。
bool InsideBox(const Vector3& point, const Matrix4x4& boxMatrix)
{
    Matrix4x4 inverse;
    boxMatrix.Invert(inverse);
    const Vector3 local = Vector3::Transform(point, inverse);
    constexpr float kInside = 0.5f - 1e-4f;
    return std::abs(local.x) < kInside && std::abs(local.y) < kInside && std::abs(local.z) < kInside;
}

bool SameMatrix(const Matrix4x4& a, const Matrix4x4& b)
{
    const float* pa = &a._11;
    const float* pb = &b._11;
    for (int i = 0; i < 16; ++i) {
        if (std::abs(pa[i] - pb[i]) > 1e-3f) {
            return false;
        }
    }
    return true;
}
}

namespace BoxDrawRecorder
{
void Begin()
{
    s_boxes.clear();
    s_currentObjectName.clear();
    s_recording = true;
}

bool IsRecording()
{
    return s_recording;
}

void SetCurrentObjectName(const std::string& name)
{
    s_currentObjectName = name;
}

void Record(const Matrix4x4& matrix, const Color& color)
{
    if (s_recording) {
        s_boxes.push_back({ matrix, color, s_currentObjectName });
    }
}

std::vector<RecordedBox> End()
{
    s_recording = false;
    std::vector<RecordedBox> result;
    result.swap(s_boxes);
    return result;
}

std::vector<OverlapPair> FindCoplanarOverlaps(std::vector<RecordedBox>& boxes, float maxGap, float minArea)
{
    // 全く同じ箱(影・SceneView/GameView で2回描いた物)は1つにまとめる。
    std::vector<RecordedBox> unique;
    for (const RecordedBox& box : boxes) {
        const bool duplicate = std::any_of(unique.begin(), unique.end(),
            [&](const RecordedBox& u) { return SameMatrix(u.matrix, box.matrix); });
        if (!duplicate) {
            unique.push_back(box);
        }
    }
    boxes.swap(unique);

    // 箱の6つの面を作る(1x1x1 の箱を行列で変形した物)。
    std::vector<Face> faces;
    for (int b = 0; b < static_cast<int>(boxes.size()); ++b) {
        const Matrix4x4& m = boxes[b].matrix;
        const Vector3 center = Vector3::Transform(Vector3(0.0f, 0.0f, 0.0f), m);
        for (int axis = 0; axis < 3; ++axis) {
            for (int sign = -1; sign <= 1; sign += 2) {
                Vector3 local[4];
                for (int k = 0; k < 4; ++k) {
                    const float s1 = (k == 0 || k == 3) ? -0.5f : 0.5f;
                    const float s2 = (k < 2) ? -0.5f : 0.5f;
                    float c[3] = { 0.0f, 0.0f, 0.0f };
                    c[axis] = 0.5f * static_cast<float>(sign);
                    c[(axis + 1) % 3] = s1;
                    c[(axis + 2) % 3] = s2;
                    local[k] = Vector3(c[0], c[1], c[2]);
                }
                Face f;
                f.box = b;
                for (int k = 0; k < 4; ++k) {
                    f.corners[k] = Vector3::Transform(local[k], m);
                }
                Vector3 n = (f.corners[1] - f.corners[0]).Cross(f.corners[3] - f.corners[0]);
                if (n.LengthSquared() < 1e-6f) {
                    continue;   // つぶれた面(厚み 0 の箱の側面など)
                }
                n.Normalize();
                const Vector3 faceCenter = (f.corners[0] + f.corners[2]) * 0.5f;
                if (n.Dot(faceCenter - center) < 0.0f) {
                    n = -n;   // 外向きにそろえる
                }
                f.normal = n;
                f.planeOffset = n.Dot(faceCenter);
                f.boundsMin = f.boundsMax = f.corners[0];
                for (int k = 1; k < 4; ++k) {
                    f.boundsMin = Vector3::Min(f.boundsMin, f.corners[k]);
                    f.boundsMax = Vector3::Max(f.boundsMax, f.corners[k]);
                }
                faces.push_back(f);
            }
        }
    }

    // 平面の位置で並べて、近い物どうしだけを比べる。
    std::sort(faces.begin(), faces.end(), [](const Face& a, const Face& b) { return a.planeOffset < b.planeOffset; });
    std::vector<OverlapPair> result;
    for (std::size_t i = 0; i < faces.size(); ++i) {
        for (std::size_t j = i + 1; j < faces.size() && faces[j].planeOffset - faces[i].planeOffset <= maxGap * 2.0f + 1.0f; ++j) {
            const Face& a = faces[i];
            const Face& c = faces[j];
            if (a.box == c.box || a.normal.Dot(c.normal) < 0.999f) {
                continue;   // 同じ箱、または向きが違う(裏どうしは片方しか見えない)
            }
            const float gap = std::abs(a.normal.Dot((c.corners[0] + c.corners[2]) * 0.5f) - a.planeOffset);
            if (gap > maxGap) {
                continue;
            }
            const float pad = maxGap + 0.01f;
            if (a.boundsMax.x + pad < c.boundsMin.x || c.boundsMax.x + pad < a.boundsMin.x
                || a.boundsMax.y + pad < c.boundsMin.y || c.boundsMax.y + pad < a.boundsMin.y
                || a.boundsMax.z + pad < c.boundsMin.z || c.boundsMax.z + pad < a.boundsMin.z) {
                continue;
            }
            // 面の平面の上で重なる広さを求める。
            Vector3 u = (std::abs(a.normal.y) < 0.9f) ? Vector3(0.0f, 1.0f, 0.0f).Cross(a.normal) : Vector3(1.0f, 0.0f, 0.0f).Cross(a.normal);
            u.Normalize();
            Vector3 v = a.normal.Cross(u);
            const Polygon2 pa = ToPlane(a.corners, u, v);
            const Polygon2 pc = ToPlane(c.corners, u, v);
            const Polygon2 overlap = ClipPolygon(pc, pa);
            if (overlap.size() < 3) {
                continue;
            }
            const float area = std::abs(SignedArea(overlap));
            if (area < minArea) {
                continue;
            }
            Vector2 mid(0.0f, 0.0f);
            for (const Vector2& p : overlap) mid += p;
            mid /= static_cast<float>(overlap.size());
            // 面のすぐ外側が別の箱の中なら、その面は埋まっていて見えない(L字の角の端の面など)。
            const Vector3 midA = u * mid.x + v * mid.y + a.normal * a.planeOffset;
            const Vector3 midC = midA + a.normal * (c.planeOffset - a.planeOffset);
            const auto hidden = [&](const Vector3& onFace, int ownBox) {
                const Vector3 outside = onFace + a.normal * 0.02f;
                for (int k = 0; k < static_cast<int>(boxes.size()); ++k) {
                    if (k != ownBox && InsideBox(outside, boxes[k].matrix)) {
                        return true;
                    }
                }
                return false;
            };
            if (hidden(midA, a.box) || hidden(midC, c.box)) {
                continue;
            }
            OverlapPair pair;
            pair.boxA = a.box;
            pair.boxB = c.box;
            pair.normal = a.normal;
            pair.gap = gap;
            pair.area = area;
            pair.center = u * mid.x + v * mid.y + a.normal * a.planeOffset;
            result.push_back(pair);
        }
    }
    return result;
}
}
