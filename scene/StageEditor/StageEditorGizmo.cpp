// -----------------------------
//  SceneView のギズモ操作と、マウスが指しているピースの拾い上げ(レイ判定)。
//  StageEditorController の一部。分け方は docs/StageEditor_ファイル分け.md を参照。
// -----------------------------

#include "scene/StageEditor/StageEditorInternal.h"

using namespace StageEditorInternal;

void StageEditorController::DrawAndHandleGizmo(
    const Matrix4x4& view, const Matrix4x4& projection,
    const ImVec2& imageMin, float imageW, float imageH,
    float localMouseX, float localMouseY, bool panelHovered)
{
    // グループ選択中はギズモ対象 = そのピボット(合成 placement)。個別ピース選択時は従来通り。
    SceneGroup* group = (m_selectedGroupId != 0) ? FindGroup(m_selectedGroupId) : nullptr;
    if ((!m_selected && !group) || m_handToolActive) {
        m_gizmoHoverHandle = -1;
        return;
    }
    const bool groupMode = (group != nullptr);
    BuildingPiecePlacement placement;
    if (groupMode) {
        placement.type = BuildingType::Floor;
        placement.position = group->pivot;
        placement.yawQuarterTurns = group->yawQuarterTurns;
        const float gs = std::max(40.0f, m_owner.m_buildGridSpacing * 0.5f);
        placement.size = Vector3(gs, gs, gs);
    }
    else {
        placement = m_selected->GetPlacement();
    }
    const Vector3 c = placement.position;

    // --- スクリーン一定サイズ: ギズモ中心のカメラ距離から world/pixel を出す ---
    const float ccp = std::cos(m_camera.pitch);
    const Vector3 camDir(
        ccp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), ccp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + camDir * m_camera.distance;
    const float eyeDist = std::max(1.0f, (eye - c).Length());
    const float worldPerPixel = 2.0f * eyeDist * std::tan(kSceneFovYRadians * 0.5f) / std::max(1.0f, imageH);
    const float handleLen = std::max(1.0f, worldPerPixel * kGizmoScreenPixels);

    ImVec2 centerPx;
    if (!WorldToPanel(c, view, projection, imageW, imageH, imageMin, centerPx)) {
        m_gizmoHoverHandle = -1;
        return;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mousePx(imageMin.x + localMouseX, imageMin.y + localMouseY);

    const ImU32 axisCol[3]    = { IM_COL32(230, 70, 70, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 240, 255) };
    const ImU32 axisDimCol[3] = { IM_COL32(140, 60, 60, 150), IM_COL32(60, 130, 60, 150), IM_COL32(60, 95, 140, 150) };
    const ImU32 kHiCol = IM_COL32(255, 220, 60, 255);

    // グループは拡縮しない。Scale モードが選ばれていても Move 扱いにする。
    const bool isScale = (m_gizmoMode == GizmoMode::Scale) && !groupMode;
    const bool isRotate = (m_gizmoMode == GizmoMode::Rotate);
    const bool isMove = !isScale && !isRotate;

    // --- 各軸方向(Scale はローカル軸、他はワールド軸) ---
    Vector3 axisDir[3];
    for (int a = 0; a < 3; ++a) {
        axisDir[a] = isScale
            ? LocalAxisWorld(a, placement.yawQuarterTurns)
            : Vector3(a == 0 ? 1.0f : 0.0f, a == 1 ? 1.0f : 0.0f, a == 2 ? 1.0f : 0.0f);
    }
    ImVec2 tipPx[3];
    bool tipOk[3] = { false, false, false };
    for (int a = 0; a < 3; ++a) {
        tipOk[a] = WorldToPanel(c + axisDir[a] * handleLen, view, projection, imageW, imageH, imageMin, tipPx[a]);
    }

    // --- プレーンハンドル(Move のみ): k=0:XY 1:XZ 2:YZ ---
    static const int planeAxes[3][2] = { {0, 1}, {0, 2}, {1, 2} };
    ImVec2 planeQuad[3][4];
    bool planeOk[3] = { false, false, false };
    // プレーン k の垂直軸(色付けに使う): XY->Z, XZ->Y, YZ->X
    static const int planePerpAxis[3] = { 2, 1, 0 };
    if (isMove) {
        const float pIn = 0.20f, pOut = 0.44f;
        for (int k = 0; k < 3; ++k) {
            const Vector3& A = axisDir[planeAxes[k][0]];
            const Vector3& B = axisDir[planeAxes[k][1]];
            const Vector3 corner[4] = {
                c + (A * pIn + B * pIn) * handleLen,
                c + (A * pOut + B * pIn) * handleLen,
                c + (A * pOut + B * pOut) * handleLen,
                c + (A * pIn + B * pOut) * handleLen,
            };
            bool ok = true;
            for (int i = 0; i < 4; ++i) {
                ok = ok && WorldToPanel(corner[i], view, projection, imageW, imageH, imageMin, planeQuad[k][i]);
            }
            planeOk[k] = ok;
        }
    }

    // --- 回転リング(3 軸)の画面投影点。Y リングのみ操作可、X/Z は見た目のみ ---
    constexpr int kRingSeg = 48;
    ImVec2 ringPx[3][kRingSeg];
    bool ringOk[3] = { false, false, false };
    if (isRotate) {
        // ring 0=X(YZ平面) 1=Y(XZ平面) 2=Z(XY平面)
        static const Vector3 ringA[3] = { {0,1,0}, {1,0,0}, {1,0,0} };
        static const Vector3 ringB[3] = { {0,0,1}, {0,0,1}, {0,1,0} };
        const float rr = handleLen * 0.5f;
        for (int r = 0; r < 3; ++r) {
            bool ok = true;
            for (int i = 0; i < kRingSeg; ++i) {
                const float t = (static_cast<float>(i) / kRingSeg) * 6.2831853f;
                const Vector3 wp = c + (ringA[r] * std::cos(t) + ringB[r] * std::sin(t)) * rr;
                ok = ok && WorldToPanel(wp, view, projection, imageW, imageH, imageMin, ringPx[r][i]);
            }
            ringOk[r] = ok;
        }
    }

    // --- ホバー判定(ドラッグ中でなければ) ---
    int hover = -1;
    if (!m_gizmoDrag.active && panelHovered && !io.KeyAlt) {
        if (isRotate) {
            if (ringOk[1]) {
                float best = kHandlePickPixels;
                for (int i = 0; i < kRingSeg; ++i) {
                    const float dd = PointSegmentDistance(mousePx, ringPx[1][i], ringPx[1][(i + 1) % kRingSeg]);
                    if (dd < best) { best = dd; hover = 0; }
                }
            }
        }
        else {
            if (isMove) {
                for (int k = 0; k < 3 && hover < 0; ++k) {
                    if (planeOk[k] && PointInQuad(mousePx, planeQuad[k])) {
                        hover = 3 + k;
                    }
                }
            }
            // 中心ハンドル: Move=スクリーン移動(6) / Scale=均一(7)
            if (hover < 0
                && std::abs(mousePx.x - centerPx.x) < kScreenHandlePixels
                && std::abs(mousePx.y - centerPx.y) < kScreenHandlePixels) {
                hover = isScale ? 7 : (isMove ? 6 : -1);
            }
            if (hover < 0) {
                float best = kHandlePickPixels;
                for (int a = 0; a < 3; ++a) {
                    if (!tipOk[a]) {
                        continue;
                    }
                    const float dd = PointSegmentDistance(mousePx, centerPx, tipPx[a]);
                    if (dd < best) {
                        best = dd;
                        hover = a;
                    }
                }
            }
        }
    }
    m_gizmoHoverHandle = hover;
    const int lit = m_gizmoDrag.active ? m_gizmoDrag.axis : hover;

    // ============ 描画 ============
    if (isRotate) {
        // 外側スクリーンリング(カメラ前方軸)
        dl->AddCircle(centerPx, handleLen * 0.62f, IM_COL32(210, 210, 210, 150), 64, 1.5f);
        // X(赤) / Z(青) は見た目のみ、Y(緑) が操作対象
        static const ImU32 ringDim[3] = {
            IM_COL32(230, 70, 70, 90), IM_COL32(90, 220, 90, 90), IM_COL32(90, 150, 240, 90) };
        for (int r = 0; r < 3; ++r) {
            if (!ringOk[r]) {
                continue;
            }
            const bool interactive = (r == 1);
            const bool on = interactive && (lit == 0);
            const ImU32 col = on ? kHiCol : interactive ? axisCol[r] : ringDim[r];
            dl->AddPolyline(ringPx[r], kRingSeg, col, ImDrawFlags_Closed, on ? 3.0f : (interactive ? 2.2f : 1.6f));
        }
    }
    else {
        // Move / Scale: プレーンハンドル(Move のみ)
        if (isMove) {
            for (int k = 0; k < 3; ++k) {
                if (!planeOk[k]) {
                    continue;
                }
                const bool on = (lit == 3 + k);
                const ImU32 edge = on ? kHiCol : axisCol[planePerpAxis[k]];
                dl->AddConvexPolyFilled(planeQuad[k], 4, on ? IM_COL32(255, 220, 60, 90) : IM_COL32(150, 150, 160, 55));
                dl->AddPolyline(planeQuad[k], 4, edge, ImDrawFlags_Closed, on ? 2.0f : 1.5f);
            }
        }
        // 軸(Move=矢印 / Scale=キューブ)
        for (int a = 0; a < 3; ++a) {
            if (!tipOk[a]) {
                continue;
            }
            const bool on = (lit == a);
            const ImU32 col = on ? kHiCol : (m_gizmoDrag.active ? axisDimCol[a] : axisCol[a]);
            float dvx = tipPx[a].x - centerPx.x, dvy = tipPx[a].y - centerPx.y;
            const float dlen = std::max(1.0f, std::sqrt(dvx * dvx + dvy * dvy));
            dvx /= dlen; dvy /= dlen;
            if (isScale) {
                const float s = on ? 6.0f : 5.0f;
                dl->AddLine(centerPx, tipPx[a], col, on ? 3.5f : 2.5f);
                dl->AddRectFilled(ImVec2(tipPx[a].x - s, tipPx[a].y - s), ImVec2(tipPx[a].x + s, tipPx[a].y + s), col);
                dl->AddRect(ImVec2(tipPx[a].x - s, tipPx[a].y - s), ImVec2(tipPx[a].x + s, tipPx[a].y + s), IM_COL32(255, 255, 255, 90));
            }
            else {
                const float ah = on ? 13.0f : 11.0f;
                const float aw = on ? 5.5f : 4.5f;
                const ImVec2 base(tipPx[a].x - dvx * ah, tipPx[a].y - dvy * ah);
                dl->AddLine(centerPx, base, col, on ? 3.5f : 2.5f);
                dl->AddTriangleFilled(
                    tipPx[a],
                    ImVec2(base.x - dvy * aw, base.y + dvx * aw),
                    ImVec2(base.x + dvy * aw, base.y - dvx * aw),
                    col);
            }
        }
        // 中心ハンドル
        if (isMove) {
            const bool on = (lit == 6);
            const float s = kScreenHandlePixels;
            dl->AddRect(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s),
                on ? kHiCol : IM_COL32(225, 225, 225, 220), 0.0f, 0, on ? 2.0f : 1.5f);
        }
        else if (isScale) {
            const bool on = (lit == 7);
            const float s = kScreenHandlePixels + 1.0f;
            dl->AddRectFilled(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s),
                on ? kHiCol : IM_COL32(220, 220, 220, 220));
            dl->AddRect(ImVec2(centerPx.x - s, centerPx.y - s), ImVec2(centerPx.x + s, centerPx.y + s), IM_COL32(255, 255, 255, 110));
        }
    }
    dl->AddCircleFilled(centerPx, 3.0f, IM_COL32(255, 255, 255, 255));

    // 移動 / 回転の反映先を groupMode で振り分ける小ヘルパ。
    auto applyMoveTo = [&](const Vector3& newPos) {
        if (groupMode) {
            MoveGroupBy(*group, newPos - group->pivot);
        }
        else {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.position = newPos;
            ApplyPlacement(m_selected, p, "Move Gizmo", true, false);
        }
    };
    auto currentYaw = [&]() -> int {
        return groupMode ? group->yawQuarterTurns
                         : ((((m_selected->GetPlacement().yawQuarterTurns) % 4) + 4) % 4);
    };
    auto applyRotateDelta = [&](int deltaQuarters) {
        const int d = ((deltaQuarters % 4) + 4) % 4;
        if (d == 0) return;
        if (groupMode) RotateGroupQuarters(*group, d);
        else RotateSelected(d);
    };

    // --- 入力: ドラッグ更新 ---
    if (m_gizmoDrag.active) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            if (groupMode) {
                if (isRotate) {
                    applyRotateDelta(m_gizmoDrag.startYaw - group->yawQuarterTurns);
                }
                else {
                    MoveGroupBy(*group, m_gizmoDrag.startPlacement.position - group->pivot);
                }
            }
            else {
                m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, m_gizmoDrag.startPlacement);
            }
            m_gizmoDrag.active = false;
        }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_gizmoDrag.active = false;
        }
        else {
            const int h = m_gizmoDrag.axis;
            const float dxTotal = mousePx.x - m_gizmoDrag.startMouseX;
            const float dyTotal = mousePx.y - m_gizmoDrag.startMouseY;

            if (isRotate) {
                // リング上のマウス角を累積(±pi をまたいでも連続)。
                //  一定角(kRotateStepAngle)なぞるごとに 1 クォーターターン回す。
                //  90° 相当だとドラッグ量が多すぎるという指摘を受け、40° に短縮
                //  (= 最初の 1 回転は約 20° の掃引で発生。以降 40° ごと)。
                //  カーソルがギズモ中心に近いと atan2 が不安定で yaw がバタつくため、
                //  中心付近の一定半径内(kMinRotateRadiusPx)は追従を止め、抜けた
                //  瞬間に基準角を取り直す。1 更新あたりの角変化も 1 ステップ分に制限。
                constexpr float kRotateStepAngle = 0.69813170f;   // 40 度
                const float rdx = mousePx.x - centerPx.x;
                const float rdy = mousePx.y - centerPx.y;
                const float rDist = std::sqrt(rdx * rdx + rdy * rdy);
                constexpr float kMinRotateRadiusPx = 30.0f;
                if (rDist < kMinRotateRadiusPx) {
                    m_gizmoDrag.rotateEngaged = false;   // デッドゾーン: 追従停止
                }
                else {
                    const float ang = std::atan2(rdy, rdx);
                    if (m_gizmoDrag.rotateEngaged) {
                        float da = ang - m_gizmoDrag.prevAngle;
                        while (da > 3.14159265f) da -= 6.2831853f;
                        while (da < -3.14159265f) da += 6.2831853f;
                        da = std::clamp(da, -kRotateStepAngle, kRotateStepAngle);
                        m_gizmoDrag.accumAngle += da;
                    }
                    m_gizmoDrag.prevAngle = ang;
                    m_gizmoDrag.rotateEngaged = true;

                    const int steps = static_cast<int>(std::round(m_gizmoDrag.accumAngle / kRotateStepAngle));
                    const int wantYaw = (((m_gizmoDrag.startYaw + steps) % 4) + 4) % 4;
                    if (currentYaw() != wantYaw) {
                        // 開始 yaw を基点に絶対で設定(RotateSelected の相対でも可だが明示)。
                        applyRotateDelta(wantYaw - currentYaw());
                    }
                }
            }
            else if (isMove && h >= 3 && h <= 6) {
                Vector3 normal;
                if (h == 6) {
                    normal = camDir;
                }
                else {
                    normal = axisDir[planeAxes[h - 3][0]].Cross(axisDir[planeAxes[h - 3][1]]);
                }
                normal.Normalize();
                Vector3 hitNow;
                if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection,
                        m_gizmoDrag.startPlacement.position, normal, hitNow)) {
                    applyMoveTo(m_gizmoDrag.startPlacement.position + (hitNow - m_gizmoDrag.startHit));
                }
            }
            else if (isScale && h == 7) {
                // 均一スケール: 右/上ドラッグで拡大。
                const float drag = dxTotal - dyTotal;
                const float factor = std::max(0.05f, 1.0f + drag / std::max(40.0f, handleLen));
                BuildingPiecePlacement p = m_gizmoDrag.startPlacement;
                p.size.x = std::max(4.0f, m_gizmoDrag.startPlacement.size.x * factor);
                p.size.y = std::max(4.0f, m_gizmoDrag.startPlacement.size.y * factor);
                p.size.z = std::max(4.0f, m_gizmoDrag.startPlacement.size.z * factor);
                m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
                MarkChanged(m_selected, "Scale Gizmo", "uniform");
            }
            else if (h >= 0 && h < 3) {
                const Vector3 dragAxis = isScale
                    ? LocalAxisWorld(h, m_gizmoDrag.startPlacement.yawQuarterTurns)
                    : Vector3(h == 0 ? 1.0f : 0.0f, h == 1 ? 1.0f : 0.0f, h == 2 ? 1.0f : 0.0f);
                ImVec2 cPx, ePx;
                const bool okC = WorldToPanel(m_gizmoDrag.startPlacement.position, view, projection, imageW, imageH, imageMin, cPx);
                const bool okE = WorldToPanel(m_gizmoDrag.startPlacement.position + dragAxis * handleLen, view, projection, imageW, imageH, imageMin, ePx);
                if (okC && okE) {
                    const float sx = ePx.x - cPx.x;
                    const float sy = ePx.y - cPx.y;
                    const float sLen = std::sqrt(sx * sx + sy * sy);
                    if (sLen > 8.0f) {
                        const float alongPixels = (dxTotal * (sx / sLen)) + (dyTotal * (sy / sLen));
                        const float amount = alongPixels * (handleLen / sLen);
                        BuildingPiecePlacement p = m_gizmoDrag.startPlacement;
                        if (isMove) {
                            applyMoveTo(m_gizmoDrag.startPlacement.position + dragAxis * amount);
                        }
                        else {
                            float* comp = (h == 0) ? &p.size.x : (h == 1) ? &p.size.y : &p.size.z;
                            *comp = std::max(4.0f, *comp + amount);
                            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
                            MarkChanged(m_selected, "Scale Gizmo", "");
                        }
                    }
                }
            }
        }
    }
    else if (panelHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt && hover >= 0
             && GuardEditDuringPlay()) {
        PushUndo();   // F4: ドラッグ開始時に 1 回だけ(以降 ApplyPlacement は active 中 push しない)
        m_gizmoDrag.active = true;
        m_gizmoDrag.axis = hover;
        m_gizmoDrag.startMouseX = mousePx.x;
        m_gizmoDrag.startMouseY = mousePx.y;
        m_gizmoDrag.startPlacement = placement;
        m_gizmoDrag.startHit = c;
        m_gizmoDrag.startYaw = (((placement.yawQuarterTurns) % 4) + 4) % 4;
        m_gizmoDrag.prevAngle = std::atan2(mousePx.y - centerPx.y, mousePx.x - centerPx.x);
        m_gizmoDrag.accumAngle = 0.0f;
        m_gizmoDrag.rotateEngaged = false;
        if (isMove && hover >= 3 && hover <= 6) {
            Vector3 normal = (hover == 6)
                ? camDir
                : axisDir[planeAxes[hover - 3][0]].Cross(axisDir[planeAxes[hover - 3][1]]);
            normal.Normalize();
            Vector3 h0;
            if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection, c, normal, h0)) {
                m_gizmoDrag.startHit = h0;
            }
        }
    }

    // --- ドラッグ中の数値表示(ギズモ横) ---
    if (m_gizmoDrag.active) {
        const BuildingPiecePlacement p = groupMode ? placement : m_selected->GetPlacement();
        char buf[96];
        if (groupMode) {
            const Vector3 d = group->pivot - m_gizmoDrag.startPlacement.position;
            std::snprintf(buf, sizeof(buf), "group  yaw %d  d %.0f / %.0f / %.0f",
                group->yawQuarterTurns, d.x, d.y, d.z);
        }
        else if (isRotate) {
            std::snprintf(buf, sizeof(buf), "yaw %d  (%d deg)  drag %.0f",
                p.yawQuarterTurns, p.yawQuarterTurns * 90,
                m_gizmoDrag.accumAngle * 57.29578f);
        }
        else if (isScale) {
            std::snprintf(buf, sizeof(buf), "size %.0f / %.0f / %.0f", p.size.x, p.size.y, p.size.z);
        }
        else {
            const Vector3 d = p.position - m_gizmoDrag.startPlacement.position;
            std::snprintf(buf, sizeof(buf), "d %.0f / %.0f / %.0f", d.x, d.y, d.z);
        }
        const ImVec2 tp(centerPx.x + 14.0f, centerPx.y - 28.0f);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 4.0f, tp.y - 2.0f), ImVec2(tp.x + ts.x + 4.0f, tp.y + ts.y + 2.0f), IM_COL32(0, 0, 0, 190));
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);
    }
}

// =============================================================
//  復活地点のギズモ(RespawnZone 選択中のみ)
// =============================================================
// 範囲のギズモとは別に、復活地点(respawnPoint)にも常に移動ギズモを出す(9/14 依頼者と合意:
// 2つ同時に表示)。呼び出し側で範囲のギズモより先に処理し、こちらに触れている間は範囲のギズモ・
// 選択・本体ドラッグを止める。ツールバーの Move の丸めだけ効かせ、床への自動着地はしない。
void StageEditorController::DrawAndHandleRespawnPointGizmo(
    const Matrix4x4& view, const Matrix4x4& projection,
    const ImVec2& imageMin, float imageW, float imageH,
    float localMouseX, float localMouseY, bool panelHovered)
{
    m_respawnGizmoHoverHandle = -1;
    if (!m_selected || m_selectedGroupId != 0 || m_handToolActive
        || !m_selected->GetPlacement().isRespawnZone) {
        m_respawnDrag.active = false;
        return;
    }
    const Vector3 c = m_selected->GetPlacement().respawnPoint;

    // 範囲のギズモと同じく画面上で一定の大きさにする(見分けやすいよう少し小さく)。
    const float ccp = std::cos(m_camera.pitch);
    const Vector3 camDir(
        ccp * std::sin(m_camera.yaw), std::sin(m_camera.pitch), ccp * std::cos(m_camera.yaw));
    const Vector3 eye = m_camera.target + camDir * m_camera.distance;
    const float eyeDist = std::max(1.0f, (eye - c).Length());
    const float worldPerPixel = 2.0f * eyeDist * std::tan(kSceneFovYRadians * 0.5f) / std::max(1.0f, imageH);
    const float handleLen = std::max(1.0f, worldPerPixel * kGizmoScreenPixels * 0.75f);

    ImVec2 centerPx;
    if (!WorldToPanel(c, view, projection, imageW, imageH, imageMin, centerPx)) {
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mousePx(imageMin.x + localMouseX, imageMin.y + localMouseY);

    const Vector3 axisDir[3] = { Vector3(1.0f, 0.0f, 0.0f), Vector3(0.0f, 1.0f, 0.0f), Vector3(0.0f, 0.0f, 1.0f) };
    const ImU32 axisCol[3] = { IM_COL32(230, 70, 70, 255), IM_COL32(90, 220, 90, 255), IM_COL32(90, 150, 240, 255) };
    const ImU32 kHiCol = IM_COL32(255, 220, 60, 255);
    const ImU32 kMarkCol = IM_COL32(64, 255, 102, 255);   // 復活地点の目印(BuildingPieceComponent)と同じ緑

    ImVec2 tipPx[3];
    bool tipOk[3] = { false, false, false };
    for (int a = 0; a < 3; ++a) {
        tipOk[a] = WorldToPanel(c + axisDir[a] * handleLen, view, projection, imageW, imageH, imageMin, tipPx[a]);
    }
    // XZ 平面ハンドル(床に沿って動かす用)。
    ImVec2 quad[4];
    bool quadOk = true;
    {
        const float pIn = 0.20f, pOut = 0.44f;
        const Vector3 corner[4] = {
            c + (axisDir[0] * pIn + axisDir[2] * pIn) * handleLen,
            c + (axisDir[0] * pOut + axisDir[2] * pIn) * handleLen,
            c + (axisDir[0] * pOut + axisDir[2] * pOut) * handleLen,
            c + (axisDir[0] * pIn + axisDir[2] * pOut) * handleLen,
        };
        for (int i = 0; i < 4; ++i) {
            quadOk = quadOk && WorldToPanel(corner[i], view, projection, imageW, imageH, imageMin, quad[i]);
        }
    }

    // ホバー: 3=XZ 平面 / 4=スクリーン(中心) / 0-2=軸。範囲のギズモを掴んでいる間は反応しない。
    int hover = -1;
    if (!m_respawnDrag.active && !m_gizmoDrag.active && panelHovered && !io.KeyAlt) {
        if (quadOk && PointInQuad(mousePx, quad)) {
            hover = 3;
        }
        else if (std::abs(mousePx.x - centerPx.x) < kScreenHandlePixels
            && std::abs(mousePx.y - centerPx.y) < kScreenHandlePixels) {
            hover = 4;
        }
        else {
            float best = kHandlePickPixels;
            for (int a = 0; a < 3; ++a) {
                if (!tipOk[a]) {
                    continue;
                }
                const float dd = PointSegmentDistance(mousePx, centerPx, tipPx[a]);
                if (dd < best) {
                    best = dd;
                    hover = a;
                }
            }
        }
    }
    m_respawnGizmoHoverHandle = hover;
    const int lit = m_respawnDrag.active ? m_respawnDrag.axis : hover;

    // 描画。中心の緑の輪で「復活地点のギズモ」だと分かるようにする。
    if (quadOk) {
        const bool on = (lit == 3);
        dl->AddConvexPolyFilled(quad, 4, on ? IM_COL32(255, 220, 60, 90) : IM_COL32(64, 255, 102, 50));
        dl->AddPolyline(quad, 4, on ? kHiCol : kMarkCol, ImDrawFlags_Closed, on ? 2.0f : 1.5f);
    }
    for (int a = 0; a < 3; ++a) {
        if (!tipOk[a]) {
            continue;
        }
        const bool on = (lit == a);
        const ImU32 col = on ? kHiCol : axisCol[a];
        float dvx = tipPx[a].x - centerPx.x, dvy = tipPx[a].y - centerPx.y;
        const float dlen = std::max(1.0f, std::sqrt(dvx * dvx + dvy * dvy));
        dvx /= dlen;
        dvy /= dlen;
        const float ah = on ? 12.0f : 10.0f;
        const float aw = on ? 5.0f : 4.0f;
        const ImVec2 base(tipPx[a].x - dvx * ah, tipPx[a].y - dvy * ah);
        dl->AddLine(centerPx, base, col, on ? 3.0f : 2.0f);
        dl->AddTriangleFilled(
            tipPx[a],
            ImVec2(base.x - dvy * aw, base.y + dvx * aw),
            ImVec2(base.x + dvy * aw, base.y - dvx * aw),
            col);
    }
    {
        const bool on = (lit == 4);
        dl->AddCircle(centerPx, kScreenHandlePixels + 4.0f, on ? kHiCol : kMarkCol, 24, 2.5f);
        dl->AddCircleFilled(centerPx, 3.0f, kMarkCol);
    }

    const auto applyPoint = [&](Vector3 newPoint) {
        if (m_moveSnapEnabled) {
            newPoint = ApplyMoveSnap(newPoint);
        }
        BuildingPiecePlacement p = m_selected->GetPlacement();
        p.respawnPoint = newPoint;
        m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
        MarkChanged(m_selected, "Respawn Gizmo", "");
    };

    if (m_respawnDrag.active) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            BuildingPiecePlacement p = m_selected->GetPlacement();
            p.respawnPoint = m_respawnDrag.startPoint;
            m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
            m_respawnDrag.active = false;
        }
        else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            m_respawnDrag.active = false;
        }
        else {
            const int h = m_respawnDrag.axis;
            if (h == 3 || h == 4) {
                Vector3 normal = (h == 4) ? camDir : Vector3(0.0f, 1.0f, 0.0f);
                normal.Normalize();
                Vector3 hitNow;
                if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection,
                        m_respawnDrag.startPoint, normal, hitNow)) {
                    applyPoint(m_respawnDrag.startPoint + (hitNow - m_respawnDrag.startHit));
                }
            }
            else if (h >= 0 && h < 3) {
                ImVec2 cPx, ePx;
                const bool okC = WorldToPanel(m_respawnDrag.startPoint, view, projection, imageW, imageH, imageMin, cPx);
                const bool okE = WorldToPanel(m_respawnDrag.startPoint + axisDir[h] * handleLen, view, projection, imageW, imageH, imageMin, ePx);
                if (okC && okE) {
                    const float sx = ePx.x - cPx.x;
                    const float sy = ePx.y - cPx.y;
                    const float sLen = std::sqrt(sx * sx + sy * sy);
                    if (sLen > 8.0f) {
                        const float dxTotal = mousePx.x - m_respawnDrag.startMouseX;
                        const float dyTotal = mousePx.y - m_respawnDrag.startMouseY;
                        const float alongPixels = dxTotal * (sx / sLen) + dyTotal * (sy / sLen);
                        applyPoint(m_respawnDrag.startPoint + axisDir[h] * (alongPixels * (handleLen / sLen)));
                    }
                }
            }
        }
    }
    else if (panelHovered && hover >= 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt
             && GuardEditDuringPlay()) {
        PushUndo();   // ドラッグ開始時に 1 回だけ
        m_respawnDrag.active = true;
        m_respawnDrag.axis = hover;
        m_respawnDrag.startMouseX = mousePx.x;
        m_respawnDrag.startMouseY = mousePx.y;
        m_respawnDrag.startPoint = c;
        m_respawnDrag.startHit = c;
        if (hover == 3 || hover == 4) {
            Vector3 normal = (hover == 4) ? camDir : Vector3(0.0f, 1.0f, 0.0f);
            normal.Normalize();
            Vector3 h0;
            if (RayToPlane(localMouseX, localMouseY, imageW, imageH, view, projection, c, normal, h0)) {
                m_respawnDrag.startHit = h0;
            }
        }
    }

    // ドラッグ中は今の座標をギズモの横に出す。
    if (m_respawnDrag.active) {
        const Vector3 p = m_selected->GetPlacement().respawnPoint;
        char buf[96];
        std::snprintf(buf, sizeof(buf), "respawn %.0f / %.0f / %.0f", p.x, p.y, p.z);
        const ImVec2 tp(centerPx.x + 14.0f, centerPx.y - 28.0f);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        dl->AddRectFilled(ImVec2(tp.x - 4.0f, tp.y - 2.0f), ImVec2(tp.x + ts.x + 4.0f, tp.y + ts.y + 2.0f), IM_COL32(0, 0, 0, 190));
        dl->AddText(tp, IM_COL32(255, 255, 255, 255), buf);
    }
}

bool StageEditorController::DropSelectedRespawnPointToFloor()
{
    if (!m_selected || !m_selected->GetPlacement().isRespawnZone) {
        return false;
    }
    BuildingPiecePlacement p = m_selected->GetPlacement();
    float topY = 0.0f;
    if (!m_owner.TryGetFloorTopBelow(p.respawnPoint, topY)) {
        return false;
    }
    PushUndo();
    p.respawnPoint.y = topY;
    m_owner.m_buildingManager.UpdatePiecePlacement(m_selected, p);
    MarkChanged(m_selected, "Inspector", "Respawn Point dropped to floor");
    return true;
}

// =============================================================
//  ピック / 平面レイ
// =============================================================
void StageEditorController::PickPieceAt(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection)
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    Vector3 dir = farP - nearP;
    const float len = dir.Length();
    if (len < 0.0001f) {
        return;
    }
    dir /= len;
    PickPieceAlongRay(nearP, dir, len);
}

void StageEditorController::PickPieceAlongRay(const Vector3& nearP, const Vector3& dir, float len)
{
    // SceneView クリックでの選択は常に個別ピース。グループ選択は解除する
    // (グループを選ぶのは Hierarchy のグループ行から)。
    m_selectedGroupId = 0;

    // Play 中はプレイヤー本体(AABB)も選択対象にする。
    bool playerHit = false;
    float playerT = 3.0e38f;
    if (m_playing && m_owner.m_playerObject) {
        const Vector3 pp = m_owner.m_playerObject->GetTransform().GetPosition();
        const float r = std::max(4.0f, m_owner.m_playerCollisionRadius);
        const float h = std::max(4.0f, m_owner.m_playerCollisionHeight);
        playerHit = RayIntersectsAabb(nearP, dir,
            Vector3(pp.x - r, pp.y, pp.z - r), Vector3(pp.x + r, pp.y + h, pp.z + r), playerT);
    }

    const float maxT = len + 1.0f;
    float hitDistance = maxT;
    BuildingPieceRecord* hit = m_owner.m_buildingManager.FindPieceAlongRay(nearP, dir, maxT, false, &hitDistance);

    // 階段の当たり判定は高さの真ん中の薄い板なので、見えている斜面をクリックしても外れやすい。
    // 選択では階段の見た目の箱(1段分の高さ)で当てる。
    const auto nearestStairs = [&](float limit, float& outT) -> BuildingPieceRecord* {
        const BuildingPieceRecord* best = nullptr;
        for (const BuildingPieceRecord& r : m_owner.m_buildingManager.GetPieces()) {
            if (r.placement.type != BuildingType::Stairs || !r.gameObject || r.gameObject->IsDestroyRequested()) {
                continue;
            }
            const BuildingPiecePlacement& p = r.placement;
            const bool swap = (std::abs(p.yawQuarterTurns) % 2) != 0;
            const Vector3 half((swap ? p.size.z : p.size.x) * 0.5f,
                std::max(1.0f, p.gridSize) * 0.5f,
                (swap ? p.size.x : p.size.z) * 0.5f);
            float t = 0.0f;
            if (RayIntersectsAabb(nearP, dir, p.position - half, p.position + half, t) && t < limit) {
                limit = t;
                outT = t;
                best = &r;
            }
        }
        return best ? m_owner.m_buildingManager.FindRecordByComponent(best->component) : nullptr;
    };
    {
        float stairsT = 0.0f;
        if (BuildingPieceRecord* stairs = nearestStairs(hitDistance, stairsT)) {
            hit = stairs;
            hitDistance = stairsT;
        }
    }

    // RespawnZone 等の見えない範囲の箱は、中にあるピースより先に当たってしまう。
    // 箱の中で当たったピースがあれば、そちらを選ぶ(箱の底面に接する床は箱の中とみなさない)。
    if (hit && hit->placement.isMarker) {
        float solidDistance = maxT;
        BuildingPieceRecord* solid = m_owner.m_buildingManager.FindPieceAlongRay(
            nearP, dir, maxT, /*skipMarkers=*/true, &solidDistance);
        float stairsT = 0.0f;
        if (BuildingPieceRecord* stairs = nearestStairs(solid ? solidDistance : maxT, stairsT)) {
            solid = stairs;
            solidDistance = stairsT;
        }
        if (solid) {
            constexpr float kInsideMargin = 1.0f;
            const Vector3 p = nearP + dir * solidDistance;
            const Vector3 c = hit->placement.position;
            const Vector3 h = hit->placement.size * 0.5f;
            const bool inside =
                p.x > c.x - h.x + kInsideMargin && p.x < c.x + h.x - kInsideMargin
                && p.y > c.y - h.y + kInsideMargin && p.y < c.y + h.y - kInsideMargin
                && p.z > c.z - h.z + kInsideMargin && p.z < c.z + h.z - kInsideMargin;
            if (inside) {
                hit = solid;
            }
        }
    }

    // SceneView クリックでの選択変更 → Hierarchy を対応行までスクロールさせる。
    m_hierarchyScrollToSelection = true;

    // プレイヤーとピースの両方に当たった時は、レイ原点から近い方を優先する
    // (ピース側は中心までの距離で近似)。
    bool pickPlayer = playerHit;
    if (playerHit && hit && hit->component) {
        const Vector3 c = hit->component->GetPlacement().position;
        const float pieceT = (c - nearP).Dot(dir);
        pickPlayer = (playerT <= pieceT);
    }

    if (pickPlayer) {
        if (!m_playerSelected) {
            AddLog("[StageEditer] Selected: Player");
        }
        m_selected = nullptr;
        m_playerSelected = true;
        m_stageManagerSelected = false;
        return;
    }

    BuildingPieceComponent* prev = m_selected;
    m_playerSelected = false;
    if (hit) {
        m_stageManagerSelected = false;
    }
    m_selected = hit ? hit->component : nullptr;
    if (hit && m_selected != prev) {
        AddLog(std::string("[StageEditer] Selected: ") + (hit->gameObject ? hit->gameObject->GetName() : "piece"));
    }
}

bool StageEditorController::RayIntersectsAabb(const Vector3& origin, const Vector3& dir,
    const Vector3& boxMin, const Vector3& boxMax, float& tHit)
{
    float tNear = 0.0f;
    float tFar = 3.0e38f;
    const float o[3] = { origin.x, origin.y, origin.z };
    const float d[3] = { dir.x, dir.y, dir.z };
    const float mn[3] = { boxMin.x, boxMin.y, boxMin.z };
    const float mx[3] = { boxMax.x, boxMax.y, boxMax.z };
    for (int i = 0; i < 3; ++i) {
        if (std::abs(d[i]) < 1e-8f) {
            if (o[i] < mn[i] || o[i] > mx[i]) return false;
            continue;
        }
        float t1 = (mn[i] - o[i]) / d[i];
        float t2 = (mx[i] - o[i]) / d[i];
        if (t1 > t2) std::swap(t1, t2);
        tNear = std::max(tNear, t1);
        tFar = std::min(tFar, t2);
        if (tNear > tFar) return false;
    }
    tHit = tNear;
    return true;
}

bool StageEditorController::RayToGroundPlane(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection, float planeY, Vector3& outHit) const
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 dir = farP - nearP;
    if (std::abs(dir.y) < 0.0001f) {
        return false;
    }
    const float t = (planeY - nearP.y) / dir.y;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    outHit = nearP + dir * t;
    return true;
}

// 任意平面(planePoint を通り法線 planeNormal)とマウスレイの交点。
bool StageEditorController::RayToPlane(
    float localX, float localY, float imageW, float imageH,
    const Matrix4x4& view, const Matrix4x4& projection,
    const Vector3& planePoint, const Vector3& planeNormal, Vector3& outHit) const
{
    const Vector3 nearP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 0.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 farP = utility::UnprojectSimpleMath(
        Vector3(localX, localY, 1.0f), 0.0f, 0.0f, imageW, imageH, 0.0f, 1.0f, projection, view, Matrix4x4::Identity);
    const Vector3 dir = farP - nearP;
    const float denom = dir.Dot(planeNormal);
    if (std::abs(denom) < 1e-6f) {
        return false;
    }
    const float t = (planePoint - nearP).Dot(planeNormal) / denom;
    if (t < 0.0f || t > 1.0f) {
        return false;
    }
    outHit = nearP + dir * t;
    return true;
}

// =============================================================
//  パネル
// =============================================================
// =============================================================
//  レイアウト(比率ベースの固定グリッド + スプリッター)

