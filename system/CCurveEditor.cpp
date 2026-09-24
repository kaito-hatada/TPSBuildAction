#include "CCurveEditor.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

// ============================================================================
//  無名名前空間 : このファイル内だけで使う定数とヘルパ
// ============================================================================
namespace {

    // チャンネルの色。軸で色相を分ける（X=赤系 / Y=緑系 / Z=青系）
    const ImU32 CHANNEL_COLORS[CAnimationClip::CHANNELCOUNT] = {
        IM_COL32(224,  90,  90, 255),   // PosX
        IM_COL32( 90, 200,  90, 255),   // PosY
        IM_COL32( 90, 150, 224, 255),   // PosZ
        IM_COL32(255, 150,  64, 255),   // RotX
        IM_COL32(180, 230,  90, 255),   // RotY
        IM_COL32(120, 190, 255, 255),   // RotZ
        IM_COL32(200, 100, 180, 255),   // SclX
        IM_COL32(150, 220, 200, 255),   // SclY
        IM_COL32(170, 170, 255, 255),   // SclZ
    };

    // 余白（値のラベル用に左、時刻のラベル用に下）
    constexpr float MARGIN_L = 56.0f;
    constexpr float MARGIN_R = 10.0f;
    constexpr float MARGIN_T = 8.0f;
    constexpr float MARGIN_B = 20.0f;

    constexpr float HIT_RADIUS   = 7.0f;    // キーの当たり判定（ピクセル）
    constexpr float HANDLE_PIXEL = 46.0f;   // 接線ハンドルの長さ（ピクセル）

    // 目盛りの「きりのいい」間隔を求める
    float NiceStep(float range, int divisions)
    {
        if (range <= 0.0f || divisions <= 0) return 1.0f;

        const float raw = range / static_cast<float>(divisions);
        const float mag = std::pow(10.0f, std::floor(std::log10(raw)));
        const float n   = raw / mag;

        float step = 10.0f;
        if      (n < 1.5f) step = 1.0f;
        else if (n < 3.0f) step = 2.0f;
        else if (n < 7.0f) step = 5.0f;

        return step * mag;
    }

} // namespace


CCurveEditor::CCurveEditor()
{
    // 既定では回転の3チャンネルだけ表示する（実際に触るのはここが大半）
    for (auto& v : m_visible) v = false;
    m_visible[static_cast<int>(CAnimationClip::Channel::RotX)] = true;
    m_visible[static_cast<int>(CAnimationClip::Channel::RotY)] = true;
    m_visible[static_cast<int>(CAnimationClip::Channel::RotZ)] = true;
}


// ============================================================================
//  座標変換
//
//  カーブ空間（時刻[秒], 値）と 画面座標（ピクセル）の相互変換。
//  ★ ToScreen と ToCurve は必ず互いの逆変換になっていること。
//    往復させて元に戻るかを確かめるのが、この手のコードの基本の検算。
// ============================================================================

ImVec2 CCurveEditor::ToScreen(float t, float v) const
{
    const float tw = (m_timeMax - m_timeMin);
    const float vh = (m_valMax - m_valMin);

    return ImVec2(
        m_plotPos.x + ((tw != 0.0f) ? (t - m_timeMin) / tw : 0.0f) * m_plotSize.x,
        m_plotPos.y + ((vh != 0.0f) ? (m_valMax - v) / vh : 0.0f) * m_plotSize.y);
}

void CCurveEditor::ToCurve(const ImVec2& s, float& outT, float& outV) const
{
    outT = m_timeMin + (s.x - m_plotPos.x) / m_plotSize.x * (m_timeMax - m_timeMin);
    outV = m_valMax  - (s.y - m_plotPos.y) / m_plotSize.y * (m_valMax - m_valMin);
}

float CCurveEditor::PixelsToTime(float px) const
{
    return px / m_plotSize.x * (m_timeMax - m_timeMin);
}

float CCurveEditor::PixelsToValue(float px) const
{
    return px / m_plotSize.y * (m_valMax - m_valMin);
}


// ============================================================================
//  表示範囲を中身に合わせる
// ============================================================================
void CCurveEditor::FitView(const CAnimationClip& clip, int joint)
{
    m_timeMin = 0.0f;
    m_timeMax = (clip.m_duration > 0.0f) ? clip.m_duration : 1.0f;

    bool  found = false;
    float lo = 0.0f, hi = 0.0f;

    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
    {
        if (!m_visible[c]) continue;

        const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(c));
        for (int k = 0; k < curve.GetKeyCount(); ++k)
        {
            const float v = curve.GetKey(k).value;
            if (!found) { lo = hi = v; found = true; }
            else { lo = std::min(lo, v); hi = std::max(hi, v); }
        }
    }

    if (!found) { m_valMin = -1.0f; m_valMax = 1.0f; return; }

    float margin = (hi - lo) * 0.2f;
    if (margin < 1e-3f) margin = 0.5f;      // 全部同じ値のときでも潰れないように

    m_valMin = lo - margin;
    m_valMax = hi + margin;
}


// ============================================================================
//  本体
// ============================================================================
CCurveEditor::Result CCurveEditor::Draw(CAnimationClip& clip, int joint, float currentTime)
{
    Result result;

    // ホイールでウィンドウがスクロールしてしまうと拡大縮小できないので止める
    ImGui::Begin("Curve Editor", nullptr, ImGuiWindowFlags_NoScrollWithMouse);

    // TPSBuildAction: 関節数はクリップごとに変わる（Mixamo のボーンを名前で持つ）ので GetJointCount で調べる
    if (joint < 0 || joint >= clip.GetJointCount())
    {
        ImGui::TextDisabled("no joint selected");
        ImGui::End();
        return result;
    }

    // 選択が範囲外になっていたら解除（キーを消した直後など）
    if (m_selChannel >= 0)
    {
        const CAnimationCurve& c = clip.Curve(joint, static_cast<Channel>(m_selChannel));
        if (m_selKey < 0 || m_selKey >= c.GetKeyCount()) { m_selChannel = -1; m_selKey = -1; }
    }

    DrawToolbar(clip, joint, result);

    if (m_fitRequested) { FitView(clip, joint); m_fitRequested = false; }

    // ---- キャンバスの領域を決める ----
    const ImVec2 canvasPos  = ImGui::GetCursorScreenPos();
    ImVec2       canvasSize = ImGui::GetContentRegionAvail();
    canvasSize.x = std::max(canvasSize.x, 120.0f);
    canvasSize.y = std::max(canvasSize.y, 120.0f);

    m_plotPos  = ImVec2(canvasPos.x + MARGIN_L, canvasPos.y + MARGIN_T);
    m_plotSize = ImVec2(std::max(canvasSize.x - MARGIN_L - MARGIN_R, 10.0f),
                        std::max(canvasSize.y - MARGIN_T - MARGIN_B, 10.0f));

    // ★ InvisibleButton で「この領域はこのウィジェットのもの」と ImGui に伝える。
    //   これで IsItemHovered / IsItemActive によるマウス判定が使えるようになる。
    ImGui::InvisibleButton("##curvecanvas", canvasSize);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    // 背景
    dl->AddRectFilled(canvasPos,
        ImVec2(canvasPos.x + canvasSize.x, canvasPos.y + canvasSize.y),
        IM_COL32(28, 28, 32, 255));

    // グラフの外にはみ出して描かないよう、クリップ範囲を設定する
    dl->PushClipRect(m_plotPos,
        ImVec2(m_plotPos.x + m_plotSize.x, m_plotPos.y + m_plotSize.y), true);

    DrawGrid(clip);
    DrawCurves(clip, joint);
    DrawKeysAndHandles(clip, joint);
    DrawPlayhead(currentTime);

    dl->PopClipRect();

    // 目盛りのラベルはクリップの外側に描く
    {
        char buf[64];
        const float vstep = NiceStep(m_valMax - m_valMin, 6);
        for (float v = std::ceil(m_valMin / vstep) * vstep; v <= m_valMax; v += vstep)
        {
            const ImVec2 p = ToScreen(m_timeMin, v);
            std::snprintf(buf, sizeof(buf), "%.3g", v);
            dl->AddText(ImVec2(canvasPos.x + 4.0f, p.y - 7.0f), IM_COL32(160, 160, 170, 255), buf);
        }

        const float tstep = NiceStep(m_timeMax - m_timeMin, 8);
        for (float t = std::ceil(m_timeMin / tstep) * tstep; t <= m_timeMax; t += tstep)
        {
            const ImVec2 p = ToScreen(t, m_valMin);
            std::snprintf(buf, sizeof(buf), "%.3g", t);
            dl->AddText(ImVec2(p.x - 10.0f, m_plotPos.y + m_plotSize.y + 3.0f),
                IM_COL32(160, 160, 170, 255), buf);
        }
    }

    // 枠
    dl->AddRect(m_plotPos,
        ImVec2(m_plotPos.x + m_plotSize.x, m_plotPos.y + m_plotSize.y),
        IM_COL32(90, 90, 100, 255));

    HandleInput(clip, joint, currentTime, result);

    ImGui::End();
    return result;
}


// ============================================================================
//  ツールバー
// ============================================================================
void CCurveEditor::DrawToolbar(CAnimationClip& clip, int joint, Result& result)
{
    // ---- チャンネルの表示切替 ----
    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
    {
        if (c % 3 != 0) ImGui::SameLine();

        const ImU32 col = CHANNEL_COLORS[c];
        ImGui::PushStyleColor(ImGuiCol_Text, col);
        ImGui::Checkbox(CAnimationClip::ChannelName(static_cast<Channel>(c)), &m_visible[c]);
        ImGui::PopStyleColor();
    }

    ImGui::Separator();

    if (ImGui::Button("Fit")) m_fitRequested = true;
    ImGui::SameLine();
    ImGui::Checkbox("snap to frame", &m_snapToFrame);
    ImGui::SameLine();
    ImGui::TextDisabled("(wheel:zoom  middle-drag:pan)");

    // ---- 選択中のキーの設定 ----
    if (m_selChannel < 0 || m_selKey < 0)
    {
        ImGui::TextDisabled("no key selected  -  click a key on the graph");
        ImGui::Separator();
        return;
    }

    CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(m_selChannel));
    CKeyframe&       key   = curve.GetKey(m_selKey);

    ImGui::Text("%s  key[%d]  t=%.3f  v=%.4f",
        CAnimationClip::ChannelName(static_cast<Channel>(m_selChannel)),
        m_selKey, key.time, key.value);

    // -------- 補間モード --------
    ImGui::Text("Interp:");
    ImGui::SameLine();
    if (ImGui::RadioButton("Step##i",    key.interp == InterpMode::Step))
    {
        key.interp = InterpMode::Step;    result.curveEdited = true;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Linear##i",  key.interp == InterpMode::Linear))
    {
        key.interp = InterpMode::Linear;  result.curveEdited = true;
    }
    ImGui::SameLine();
    if (ImGui::RadioButton("Hermite##i", key.interp == InterpMode::Hermite))
    {
        key.interp = InterpMode::Hermite; result.curveEdited = true;
    }

    // -------- 接線モード --------
    //
    //  ★ モードを変えたら必ず RefreshTangents を呼ぶ。
    //    しかも「自分と両隣」の 3 つ。Auto は隣のキーの値に依存しているので、
    //    自分だけ更新すると隣のカーブが追従せずズレる。
    ImGui::Text("Tangent:");
    struct { const char* label; TangentMode mode; } kModes[] = {
        { "Auto##t",   TangentMode::Auto   },
        { "Flat##t",   TangentMode::Flat   },
        { "Linear##t", TangentMode::Linear },
        { "Free##t",   TangentMode::Free   },
        { "Broken##t", TangentMode::Broken },
    };

    for (const auto& m : kModes)
    {
        ImGui::SameLine();
        if (ImGui::RadioButton(m.label, key.tangent == m.mode))
        {
            key.tangent = m.mode;
            for (int k = m_selKey - 1; k <= m_selKey + 1; ++k)
                if (k >= 0 && k < curve.GetKeyCount()) curve.RefreshTangents(k);
            result.curveEdited = true;
        }
    }

    // -------- 接線の数値入力（ハンドルで合わせにくいときの逃げ道）--------
    if (key.tangent == TangentMode::Free || key.tangent == TangentMode::Broken)
    {
        ImGui::SetNextItemWidth(120.0f);
        if (ImGui::DragFloat("in##tan", &key.inTangent, 0.05f))
        {
            if (key.tangent == TangentMode::Free) key.outTangent = key.inTangent;
            result.curveEdited = true;
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(120.0f);
        if (ImGui::DragFloat("out##tan", &key.outTangent, 0.05f))
        {
            if (key.tangent == TangentMode::Free) key.inTangent = key.outTangent;
            result.curveEdited = true;
        }
    }

    ImGui::SameLine();
    if (ImGui::Button("Delete Key"))
    {
        curve.RemoveKey(m_selKey);
        m_selChannel = -1;
        m_selKey     = -1;
        result.curveEdited = true;
    }

    ImGui::Separator();
}


// ============================================================================
//  グリッド
// ============================================================================
void CCurveEditor::DrawGrid(const CAnimationClip& clip)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // ---- 値の横線 ----
    const float vstep = NiceStep(m_valMax - m_valMin, 6);
    for (float v = std::ceil(m_valMin / vstep) * vstep; v <= m_valMax; v += vstep)
    {
        const ImVec2 a = ToScreen(m_timeMin, v);
        const ImVec2 b = ToScreen(m_timeMax, v);
        const bool   isZero = (std::fabs(v) < vstep * 0.01f);

        dl->AddLine(a, b,
            isZero ? IM_COL32(120, 120, 130, 255) : IM_COL32(56, 56, 64, 255),
            isZero ? 1.5f : 1.0f);
    }

    // ---- 時刻の縦線 ----
    const float tstep = NiceStep(m_timeMax - m_timeMin, 8);
    for (float t = std::ceil(m_timeMin / tstep) * tstep; t <= m_timeMax; t += tstep)
    {
        const ImVec2 a = ToScreen(t, m_valMin);
        const ImVec2 b = ToScreen(t, m_valMax);
        dl->AddLine(a, b, IM_COL32(56, 56, 64, 255), 1.0f);
    }

    // ---- フレームの細線（詰まりすぎるときは描かない）----
    if (clip.m_fps > 0.0f)
    {
        const float framePx = m_plotSize.x / ((m_timeMax - m_timeMin) * clip.m_fps);
        if (framePx > 6.0f)
        {
            const int f0 = static_cast<int>(std::ceil(m_timeMin * clip.m_fps));
            const int f1 = static_cast<int>(std::floor(m_timeMax * clip.m_fps));
            for (int f = f0; f <= f1; ++f)
            {
                const float  t = static_cast<float>(f) / clip.m_fps;
                const ImVec2 a = ToScreen(t, m_valMin);
                const ImVec2 b = ToScreen(t, m_valMax);
                dl->AddLine(a, b, IM_COL32(44, 44, 50, 255), 1.0f);
            }
        }
    }

    // ---- クリップの終端 ----
    if (clip.m_duration > m_timeMin && clip.m_duration < m_timeMax)
    {
        const ImVec2 a = ToScreen(clip.m_duration, m_valMin);
        const ImVec2 b = ToScreen(clip.m_duration, m_valMax);
        dl->AddLine(a, b, IM_COL32(200, 160, 60, 160), 1.5f);
    }
}


// ============================================================================
//  カーブ本体
//
//  区間ごとに数式で描くのではなく、画面上 2px ごとに Evaluate() を呼んで
//  点列を作り、まとめて折れ線で描く。
//  こうすると Step も Linear も Hermite も同じコードで描ける。
//  「描画は評価関数を信じる」ことで、絵とデータが必ず一致する。
// ============================================================================
void CCurveEditor::DrawCurves(const CAnimationClip& clip, int joint)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const int steps = std::max(2, static_cast<int>(m_plotSize.x / 2.0f));
    std::vector<ImVec2> pts;
    pts.reserve(steps + 1);

    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
    {
        if (!m_visible[c]) continue;

        const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(c));
        if (curve.GetKeyCount() == 0) continue;      // キーの無いカーブは描かない

        pts.clear();
        for (int i = 0; i <= steps; ++i)
        {
            const float t = m_timeMin + (m_timeMax - m_timeMin) * (static_cast<float>(i) / steps);
            const float v = curve.Evaluate(t, 0.0f);
            pts.push_back(ToScreen(t, v));
        }

        const bool isSelected = (c == m_selChannel);
        dl->AddPolyline(pts.data(), static_cast<int>(pts.size()),
            CHANNEL_COLORS[c], 0, isSelected ? 2.5f : 1.5f);
    }
}


// ============================================================================
//  キーと接線ハンドル
// ============================================================================
void CCurveEditor::DrawKeysAndHandles(CAnimationClip& clip, int joint)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();

    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
    {
        if (!m_visible[c]) continue;

        const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(c));

        for (int k = 0; k < curve.GetKeyCount(); ++k)
        {
            const CKeyframe& key = curve.GetKey(k);
            const ImVec2     p   = ToScreen(key.time, key.value);
            const bool       sel = (c == m_selChannel && k == m_selKey);
            const float      r   = sel ? 5.0f : 3.5f;

            dl->AddRectFilled(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r),
                sel ? IM_COL32(255, 255, 255, 255) : CHANNEL_COLORS[c]);

            if (sel)
                dl->AddRect(ImVec2(p.x - r - 2, p.y - r - 2), ImVec2(p.x + r + 2, p.y + r + 2),
                    CHANNEL_COLORS[c], 0.0f, 0, 2.0f);
        }
    }

    // ---- 選択中のキーの接線ハンドル ----
    if (m_selChannel < 0 || m_selKey < 0) return;

    const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(m_selChannel));
    if (m_selKey >= curve.GetKeyCount()) return;

    const CKeyframe& key = curve.GetKey(m_selKey);
    if (key.interp != InterpMode::Hermite) return;    // 接線を使うのは Hermite のときだけ

    const float  dt = PixelsToTime(HANDLE_PIXEL);
    const ImVec2 kp = ToScreen(key.time, key.value);
    const ImVec2 ip = ToScreen(key.time - dt, key.value - dt * key.inTangent);
    const ImVec2 op = ToScreen(key.time + dt, key.value + dt * key.outTangent);

    dl->AddLine(kp, ip, IM_COL32(255, 255, 255, 180), 1.5f);
    dl->AddLine(kp, op, IM_COL32(255, 255, 255, 180), 1.5f);
    dl->AddCircleFilled(ip, 4.0f, IM_COL32(255, 230, 120, 255));
    dl->AddCircleFilled(op, 4.0f, IM_COL32(255, 230, 120, 255));
}


// ============================================================================
//  再生ヘッド
// ============================================================================
void CCurveEditor::DrawPlayhead(float currentTime)
{
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 a = ToScreen(currentTime, m_valMax);
    const ImVec2 b = ToScreen(currentTime, m_valMin);
    dl->AddLine(a, b, IM_COL32(255, 60, 60, 200), 2.0f);
}


// ============================================================================
//  当たり判定
// ============================================================================
bool CCurveEditor::HitTestKey(const CAnimationClip& clip, int joint, const ImVec2& mouse,
                              int& outChannel, int& outKey) const
{
    float best = HIT_RADIUS * HIT_RADIUS;
    bool  hit  = false;

    for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
    {
        if (!m_visible[c]) continue;

        const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(c));
        for (int k = 0; k < curve.GetKeyCount(); ++k)
        {
            const ImVec2 p  = ToScreen(curve.GetKey(k).time, curve.GetKey(k).value);
            const float  dx = p.x - mouse.x;
            const float  dy = p.y - mouse.y;
            const float  d2 = dx * dx + dy * dy;

            if (d2 <= best) { best = d2; outChannel = c; outKey = k; hit = true; }
        }
    }
    return hit;
}


// ============================================================================
//  選択中のキーを移動する
//
//  CAnimationCurve は「時刻の昇順」という不変条件を持っているので、
//  時刻を書き換えるときは配列の並びも直さなければならない。
//  ここでは いったん削除 → 新しい時刻で挿入 という手順にして、
//  並べ替えの責任を SetKey() に任せている。
// ============================================================================
void CCurveEditor::MoveSelectedKey(CAnimationClip& clip, int joint, float newTime, float newValue)
{
    if (m_selChannel < 0 || m_selKey < 0) return;

    CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(m_selChannel));
    if (m_selKey >= curve.GetKeyCount()) return;

    const CKeyframe saved = curve.GetKey(m_selKey);   // 補間・接線の設定を退避

    curve.RemoveKey(m_selKey);
    const int ni = curve.SetKey(newTime, newValue);

    CKeyframe& nk = curve.GetKey(ni);
    nk.interp  = saved.interp;
    nk.tangent = saved.tangent;

    // 手動で決めた接線は、そのまま引き継ぐ（Auto などは下の再計算で上書きされる）
    if (saved.tangent == TangentMode::Free || saved.tangent == TangentMode::Broken)
    {
        nk.inTangent  = saved.inTangent;
        nk.outTangent = saved.outTangent;
    }

    // 自分と両隣を更新
    for (int k = ni - 1; k <= ni + 1; ++k)
        if (k >= 0 && k < curve.GetKeyCount()) curve.RefreshTangents(k);

    m_selKey = ni;
}


// ============================================================================
//  マウス操作
// ============================================================================
void CCurveEditor::HandleInput(CAnimationClip& clip, int joint, float currentTime, Result& result)
{
    (void)currentTime;   // いまは使っていないが、将来スナップ対象にするので残す

    const ImGuiIO& io      = ImGui::GetIO();
    const bool     hovered = ImGui::IsItemHovered();
    const ImVec2   mouse   = io.MousePos;

    // ------------------------------------------------------------
    //  ホイールで拡大縮小
    //  ★ カーソルの下にある点が動かないように拡大するのがコツ。
    //    そうしないと「見たい所を見続ける」操作にならない。
    // ------------------------------------------------------------
    if (hovered && io.MouseWheel != 0.0f)
    {
        const float scale = std::pow(0.9f, io.MouseWheel);

        float ct, cv;
        ToCurve(mouse, ct, cv);

        if (!io.KeyCtrl)    // 時刻方向
        {
            m_timeMin = ct + (m_timeMin - ct) * scale;
            m_timeMax = ct + (m_timeMax - ct) * scale;
        }
        if (!io.KeyShift)   // 値方向
        {
            m_valMin = cv + (m_valMin - cv) * scale;
            m_valMax = cv + (m_valMax - cv) * scale;
        }
    }

    // ------------------------------------------------------------
    //  中ボタンドラッグで平行移動
    // ------------------------------------------------------------
    if (hovered && ImGui::IsMouseDragging(ImGuiMouseButton_Middle))
    {
        const float dt = PixelsToTime(io.MouseDelta.x);
        const float dv = PixelsToValue(io.MouseDelta.y);

        m_timeMin -= dt; m_timeMax -= dt;
        m_valMin  += dv; m_valMax  += dv;     // 画面 Y は下向きなので符号が逆
    }

    // ------------------------------------------------------------
    //  左ボタンを押した瞬間 : 何を掴んだのかを決める
    // ------------------------------------------------------------
    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        m_drag = Drag::None;

        // 1) 接線ハンドル（選択中のキーのものだけ）
        if (m_selChannel >= 0 && m_selKey >= 0)
        {
            const CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(m_selChannel));
            if (m_selKey < curve.GetKeyCount())
            {
                const CKeyframe& key = curve.GetKey(m_selKey);
                if (key.interp == InterpMode::Hermite)
                {
                    const float  dt = PixelsToTime(HANDLE_PIXEL);
                    const ImVec2 ip = ToScreen(key.time - dt, key.value - dt * key.inTangent);
                    const ImVec2 op = ToScreen(key.time + dt, key.value + dt * key.outTangent);

                    auto isNear = [&](const ImVec2& p) {
                        const float dx = p.x - mouse.x, dy = p.y - mouse.y;
                        return (dx * dx + dy * dy) <= HIT_RADIUS * HIT_RADIUS;
                        };

                    if      (isNear(ip)) m_drag = Drag::TangentIn;
                    else if (isNear(op)) m_drag = Drag::TangentOut;
                }
            }
        }

        // 2) キー
        if (m_drag == Drag::None)
        {
            int hc = -1, hk = -1;
            if (HitTestKey(clip, joint, mouse, hc, hk))
            {
                m_selChannel = hc;
                m_selKey     = hk;
                m_drag       = Drag::Key;
            }
            else
            {
                // 3) 何も無い所 → 選択解除して、その時刻へ頭出し
                m_selChannel = -1;
                m_selKey     = -1;
                m_drag       = Drag::Playhead;
            }
        }
    }

    // ------------------------------------------------------------
    //  ドラッグ中
    // ------------------------------------------------------------
    if (m_drag != Drag::None && ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        float mt, mv;
        ToCurve(mouse, mt, mv);

        // Shift でフレームにスナップ
        if (m_snapToFrame && io.KeyShift && clip.m_fps > 0.0f)
            mt = std::round(mt * clip.m_fps) / clip.m_fps;

        switch (m_drag)
        {
        case Drag::Playhead:
            result.timeChanged = true;
            result.newTime     = std::clamp(mt, 0.0f, clip.m_duration);
            break;

        case Drag::Key:
        {
            const float t = std::clamp(mt, 0.0f, clip.m_duration);
            MoveSelectedKey(clip, joint, t, mv);
            result.curveEdited = true;
            break;
        }

        case Drag::TangentIn:
        case Drag::TangentOut:
        {
            if (m_selChannel < 0 || m_selKey < 0) break;

            CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(m_selChannel));
            if (m_selKey >= curve.GetKeyCount()) break;

            CKeyframe& key = curve.GetKey(m_selKey);

            // 傾き ＝ （マウスの値 − キーの値）÷（マウスの時刻 − キーの時刻）
            const float dtime = mt - key.time;
            if (std::fabs(dtime) > 1e-5f)
            {
                const float slope = (mv - key.value) / dtime;

                // Alt を押していれば in / out を別々に（折る）
                key.tangent = io.KeyAlt ? TangentMode::Broken : TangentMode::Free;

                if (m_drag == Drag::TangentIn)
                {
                    key.inTangent = slope;
                    if (key.tangent == TangentMode::Free) key.outTangent = slope;
                }
                else
                {
                    key.outTangent = slope;
                    if (key.tangent == TangentMode::Free) key.inTangent = slope;
                }

                // 接線を触ったなら、そのキーは Hermite で繋ぐのが自然
                key.interp = InterpMode::Hermite;
                result.curveEdited = true;
            }
            break;
        }

        default: break;
        }
    }

    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) m_drag = Drag::None;

    // ------------------------------------------------------------
    //  ダブルクリックでキーを追加
    // ------------------------------------------------------------
    if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
    {
        // どのチャンネルに打つかは「表示中で、いちばん番号の小さいもの」にする
        int target = -1;
        if (m_selChannel >= 0) target = m_selChannel;
        else for (int c = 0; c < CAnimationClip::CHANNELCOUNT; ++c)
            if (m_visible[c]) { target = c; break; }

        if (target >= 0)
        {
            float mt, mv;
            ToCurve(mouse, mt, mv);
            if (m_snapToFrame && clip.m_fps > 0.0f)
                mt = std::round(mt * clip.m_fps) / clip.m_fps;

            CAnimationCurve& curve = clip.Curve(joint, static_cast<Channel>(target));
            m_selChannel = target;
            m_selKey     = curve.SetKey(std::clamp(mt, 0.0f, clip.m_duration), mv);
            m_drag       = Drag::None;
            result.curveEdited = true;
        }
    }
}
