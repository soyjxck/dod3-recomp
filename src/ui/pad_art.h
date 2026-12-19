#pragma once
#include "input/pad_map.h"
#include "imgui_internal.h"

// Original front elevations. All positions are in the same coordinates
// as the launcher hit targets, including the two rows of shoulder buttons.
namespace dod3pad {
struct PadArt {
    ImDrawList* dl;
    ImVec2 origin;
    float scale;
    int family;
    enum { Xbox = 1, PS3, PS4, PS5, Switch };
    static constexpr float height = 374;
    static constexpr ImU32 ink = IM_COL32(12, 14, 19, 255), silver = IM_COL32(227, 232, 239, 255);
    bool offset() const { return family == Xbox || family == Switch; }

    ImVec2 at(float x, float y) const { return origin + ImVec2(x, y) * scale; }
    struct Layout {
        float menu, menuY, left, leftY, right, rightY, dx, dy, dr, fx, fy, fr, shoulder;
    };
    Layout layout() const
    {
        // Front elevations normalized to a 476-unit span. Shoulder pairs
        // are unfolded just enough to expose both inputs in the diagram.
        constexpr Layout layouts[] = { { 35, 121, 136, 121, 323, 192, 197, 198, 28, 383, 122, 33, 140 },
                                       { 44, 134, 187, 203, 333, 203, 119, 134, 28, 401, 134, 39, 119 },
                                       { 98, 79, 184, 191, 336, 191, 110, 126, 28, 410, 126, 35, 114 },
                                       { 111, 77, 184, 193, 336, 193, 112, 129, 28, 408, 129, 35, 112 },
                                       { 59, 93, 129, 130, 323, 195, 187, 195, 24, 387, 130, 35, 135 } };
        return layouts[family - 1];
    }
    ImVec2 center(int b) const
    {
        const auto l = layout();
        if (b == 0 || b == 3) return at(260 + (b ? l.menu : -l.menu), l.menuY);
        if (b == 1) return at(l.left, l.leftY);
        if (b == 2) return at(l.right, l.rightY);
        if (b >= 8 && b < 12) return at((b & 1) ? 520 - l.shoulder : l.shoulder, b < 10 ? 17 : 44);
        constexpr float x[] = { 0, 1, 0, -1 }, y[] = { -1, 0, 1, 0 };
        const float r = b < 8 ? l.dr : l.fr;
        return at((b < 8 ? l.dx : l.fx) + x[b % 4] * r, (b < 8 ? l.dy : l.fy) + y[b % 4] * r);
    }
    ImVec2 size(int b) const
    {
        if (b == 1 || b == 2) return ImVec2(60, 60) * scale;
        if (b >= 8 && b < 12) return ImVec2(64, 26) * scale;
        if (b >= 4 && b < 8) return ImVec2(29, 23) * scale;
        if (b >= 12) return ImVec2(38, 32) * scale;
        return ImVec2(32, 29) * scale;
    }
    void shade(int first, float top, float bottom, ImU32 c1, ImU32 c2) const
    { ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, at(0, top), at(0, bottom), c1, c2); }
    void disc(ImVec2 c, float r, ImU32 color) const { dl->AddCircleFilled(c, r * scale, color, 40); }
    void ring(ImVec2 c, float r, ImU32 color, float width = 1) const
    { dl->AddCircle(c, r * scale, color, 40, width * scale); }
    void box(ImVec2 c, float w, float h, float round, ImU32 color) const
    {
        ImVec2 d = ImVec2(w, h) * (.5f * scale);
        dl->AddRectFilled(c - d, c + d, color, round * scale);
    }
    // Draw the right half from the centre seam, then reflect the same
    // curves for the left grip. A thin bevel follows the actual contour.
    struct Curve {
        float ax, ay, bx, by, x, y;
    };
    template <size_t N> void shell(const Curve (&path)[N], ImU32 top, ImU32 bottom) const
    {
        auto outline = [&](float lift) {
            auto p = [&](float x, float y) { return at(x, y + lift); };
            dl->PathLineTo(p(260, path[0].y));
            for (size_t i = 1; i < N; i++) {
                auto& t = path[i];
                dl->PathBezierCubicCurveTo(p(t.ax, t.ay), p(t.bx, t.by), p(t.x, t.y), 10);
            }
            for (size_t i = N - 1; i > 0; i--) {
                auto& t = path[i];
                dl->PathBezierCubicCurveTo(p(520 - t.bx, t.by), p(520 - t.ax, t.ay),
                                           p(520 - path[i - 1].x, path[i - 1].y), 10);
            }
            dl->_Path.pop_back(); // closed contour
        };
        outline(6);
        dl->PathFillConcave(ink);
        outline(0);
        int first = dl->VtxBuffer.Size;
        dl->PathFillConcave(IM_COL32_WHITE);
        shade(first, 45, 340, top, bottom);
        outline(0);
        dl->PathStroke(IM_COL32(255, 255, 255, 75), 1.2f * scale, ImDrawFlags_Closed);
    }

    void body() const
    {
        const bool white = family == PS5;
        if (family == PS3 || white || family == PS4)
            for (int b : { 10, 11 }) box(center(b) + ImVec2(0, 14 * scale), family == PS3 ? 68 : 76, 32, 9, ink);
        if (family == Xbox) {
            shell({ { 0, 0, 0, 0, 260, 40 },
                    { 370, 40, 411, 38, 431, 74 },
                    { 459, 130, 503, 252, 498, 305 },
                    { 495, 342, 473, 361, 447, 360 },
                    { 426, 350, 394, 292, 373, 278 },
                    { 361, 268, 353, 268, 336, 268 },
                    { 305, 268, 288, 268, 260, 268 } },
                  IM_COL32(63, 65, 70, 255), IM_COL32(20, 21, 25, 255));
            disc(at(260, 73), 19, ink);
            disc(at(260, 73), 17, silver);
            for (float s : { -1.f, 1.f })
                dl->AddBezierCubic(at(260 + s * 14, 85), at(260 + s * 9, 71), at(260 - s * 6, 61), at(260 - s * 13, 62),
                                   ink, 4 * scale);
            box(at(260, 148), 25, 13, 6, ink);
            ring(at(260, 148), 3, silver);
            disc(at(197, 198), 40, ink);
            disc(at(197, 198), 37, IM_COL32(47, 49, 54, 255));
        } else if (family == PS3) {
            shell({ { 0, 0, 0, 0, 260, 67 },
                    { 309, 67, 340, 67, 367, 67 },
                    { 419, 44, 469, 79, 475, 129 },
                    { 481, 169, 491, 216, 497, 248 },
                    { 506, 295, 458, 321, 427, 289 },
                    { 419, 280, 404, 256, 372, 231 },
                    { 356, 260, 304, 260, 286, 219 },
                    { 276, 219, 268, 219, 260, 219 } },
                  IM_COL32(66, 70, 76, 255), IM_COL32(18, 20, 24, 255));
            for (int i = 0; i < 4; i++) box(at(245 + i * 10, 77), 6, 3, 1, i ? ink : IM_COL32(255, 67, 67, 255));
        } else if (family == PS4) {
            shell({ { 0, 0, 0, 0, 260, 52 },
                    { 310, 52, 343, 56, 360, 50 },
                    { 380, 43, 411, 42, 441, 52 },
                    { 465, 83, 495, 196, 498, 255 },
                    { 501, 306, 489, 331, 451, 331 },
                    { 411, 331, 403, 285, 376, 232 },
                    { 369, 224, 368, 234, 348, 239 },
                    { 325, 246, 314, 237, 302, 229 },
                    { 290, 227, 273, 229, 260, 229 } },
                  IM_COL32(65, 69, 78, 255), IM_COL32(23, 25, 31, 255));
        } else if (white) {
            shell({ { 0, 0, 0, 0, 260, 42 },
                    { 336, 42, 394, 49, 447, 62 },
                    { 484, 129, 517, 274, 486, 333 },
                    { 478, 347, 466, 352, 434, 354 },
                    { 424, 355, 403, 265, 379, 251 },
                    { 367, 239, 353, 245, 339, 245 },
                    { 312, 245, 284, 245, 260, 245 } },
                  IM_COL32(250, 251, 255, 255), IM_COL32(166, 175, 195, 255));
            shell({ { 0, 0, 0, 0, 260, 58 },
                    { 296, 58, 335, 58, 357, 58 },
                    { 344, 131, 336, 125, 364, 155 },
                    { 404, 198, 426, 282, 454, 347 },
                    { 447, 348, 441, 349, 434, 349 },
                    { 424, 350, 403, 260, 379, 246 },
                    { 367, 234, 353, 240, 339, 240 },
                    { 312, 240, 284, 240, 260, 240 } },
                  IM_COL32(46, 50, 60, 255), ink);
        } else {
            shell({ { 0, 0, 0, 0, 260, 39 },
                    { 363, 39, 442, 37, 460, 94 },
                    { 475, 143, 499, 264, 498, 310 },
                    { 497, 358, 450, 379, 424, 345 },
                    { 409, 326, 392, 263, 370, 263 },
                    { 327, 263, 296, 263, 260, 263 } },
                  IM_COL32(78, 82, 86, 255), IM_COL32(31, 34, 39, 255));
            box(at(227, 130), 20, 20, 4, ink);
            ring(at(227, 130), 6, IM_COL32(95, 98, 105, 255));
            disc(at(294, 130), 14, ink);
            ring(at(294, 130), 11, silver);
        }
        const auto l = layout();
        for (float side : { -1.f, 1.f }) {
            auto p = [&](float x, float y) { return at(260 + side * x, y); };
            if (family == PS3 || family == PS4) {
                float r = family == PS3 ? 74 : 58;
                disc(p(l.fx - 260, l.fy), r, IM_COL32(15, 17, 21, 125));
                ring(p(l.fx - 260, l.fy), r, IM_COL32(255, 255, 255, 42));
            }
            if (family == Switch) dl->AddBezierCubic(p(112, 262), p(152, 209), p(192, 159), p(210, 130), ink, scale);
            if (family == PS4) dl->AddBezierCubic(p(145, 293), p(166, 308), p(226, 303), p(237, 275), ink, scale);
        }
        if (family == PS4 || white) {
            if (white) {
                shell({ { 0, 0, 0, 0, 260, 43 },
                        { 298, 43, 349, 45, 358, 53 },
                        { 351, 86, 350, 143, 324, 143 },
                        { 300, 143, 280, 143, 260, 143 } },
                      IM_COL32(81, 138, 255, 255), IM_COL32(28, 56, 140, 255));
                shell({ { 0, 0, 0, 0, 260, 43 },
                        { 298, 43, 346, 45, 354, 53 },
                        { 347, 86, 346, 139, 324, 139 },
                        { 300, 139, 280, 139, 260, 139 } },
                      IM_COL32(245, 247, 253, 255), IM_COL32(201, 209, 226, 255));
                box(at(260, 218), 23, 4, 2, IM_COL32(230, 154, 61, 255));
            } else {
                box(at(260, 97), 162, 94, 10, ink);
                box(at(260, 96), 156, 89, 9, IM_COL32(32, 35, 42, 255));
                box(at(260, 64), 140, 2, 1, IM_COL32(92, 159, 245, 255));
                for (int i = -14; i <= 14; i++)
                    for (int j = 0; j < 13; j++) disc(at(260 + i * 5, 71 + j * 5), .7f, IM_COL32(255, 255, 255, 45));
            }
            for (int k = 0; k < 3; k++)
                for (int j = k - 3; j <= 3 - k; j++) disc(at(260 + j * 6, 155 + k * 6), 2, ink);
        }
        if (!offset()) {
            auto c = at(260, family == PS3 ? 160 : 193);
            disc(c, 15, ink);
            ring(c, 12, IM_COL32(132, 137, 144, 255));
        } else {
            auto c = at(l.dx, l.dy);
            float span = family == Switch ? 74 : 73;
            box(c, span, 25, 4, ink);
            box(c, 25, span, 4, ink);
            box(c, span - 4, 21, 3, IM_COL32(58, 60, 66, 255));
            box(c, 21, span - 4, 3, IM_COL32(58, 60, 66, 255));
        }
    }
    void button(int b, ImFont* font, bool focus, bool active, int physical, ImU32 accent) const
    {
        const auto c = center(b);
        const bool changed = physical != b, badge = changed || active;
        const bool stick = b == 1 || b == 2, face = b >= 12, arrow = b >= 4 && b < 8;
        const ImU32 light = IM_COL32(116, 124, 137, 255);
        const ImU32 edge = focus || active ? accent : changed ? silver : light;
        const ImU32 cap = focus ? IM_COL32(90, 34, 46, 255) : IM_COL32(33, 36, 44, 255);
        const float stroke = (focus || active ? 2.5f : 1.f) * scale;
        if (stick || face) {
            float r = stick ? 30 : 16;
            disc(c, stick ? 42 : 18, ink);
            if (stick) ring(c, 38, light, 1.5f);
            int first = dl->VtxBuffer.Size;
            disc(c, r, IM_COL32_WHITE);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, c - ImVec2(0, r * scale),
                                                          c + ImVec2(0, r * scale),
                                                          focus                   ? cap
                                                          : family == PS5 && face ? IM_COL32(255, 255, 255, 255)
                                                                                  : IM_COL32(69, 74, 85, 255),
                                                          family == PS5 && face ? IM_COL32(172, 183, 203, 255) : ink);
            ring(c, r, edge, stroke / scale);
            if (stick) {
                disc(c, 23, cap);
                ring(c, 23, IM_COL32(6, 8, 11, 255), 2);
                ring(c, 21, IM_COL32(255, 255, 255, 35));
            }
        } else if (arrow) {
            if (!offset()) {
                const auto v = (c - at(layout().dx, layout().dy)) * (1.f / layout().dr);
                ImVec2 t(-v.y, v.x);
                ImVec2 pts[] = { c + v * 13 - t * 12, c + v * 13 + t * 12, c - v * 4 + t * 12, c - v * 14,
                                 c - v * 4 - t * 12 };
                dl->AddConvexPolyFilled(pts, 5, focus ? cap : family == PS5 ? silver : cap);
                dl->AddPolyline(pts, 5, edge, stroke, ImDrawFlags_Closed);
            } else if (focus || badge)
                ring(c, 12, edge, 2);
        } else if (b == 0 || b == 3) {
            if (badge) {
                disc(c, 13, ink);
                ring(c, 13, edge, stroke / scale);
            } else if (family == PS4 || family == PS5) {
                box(c, 15, 27, 7, edge);
                box(c, 13, 25, 6, focus ? cap : family == PS5 ? silver : cap);
            } else if (family == PS3) {
                if (!b)
                    box(c, 24, 15, 3, ink);
                else
                    dl->AddTriangleFilled(c + ImVec2(-11, -9) * scale, c + ImVec2(13, 0) * scale,
                                          c + ImVec2(-11, 9) * scale, ink);
                if (focus || badge) ring(c, 15, edge, 2);
            } else {
                disc(c, 13, ink);
                ring(c, 12, edge);
                ImVec2 x(6 * scale, 0), y(0, 5 * scale);
                if (family == Xbox && b == 0) {
                    box(c - (x + y) * .3f, 11, 9, 1, silver);
                    box(c + (x + y) * .3f, 12, 10, 1, ink);
                    box(c + (x + y) * .3f, 10, 8, 1, silver);
                    box(c + (x + y) * .3f, 8, 6, 1, ink);
                } else {
                    dl->AddLine(c - x, c + x, silver, 2 * scale);
                    if (family == Xbox)
                        for (float s : { -1.f, 1.f }) dl->AddLine(c - x + y * s, c + x + y * s, silver, 1.5f * scale);
                    else if (b)
                        dl->AddLine(c - y, c + y, silver, 2 * scale);
                }
            }
        } else {
            // Curved trigger and bumper caps, stacked in projection.
            float half = b < 10 ? 27 : family == PS3 ? 36 : 43;
            auto pt = [&](float x, float y) { return c + ImVec2(x, y) * scale; };
            dl->PathLineTo(pt(-half, 12));
            dl->PathBezierCubicCurveTo(pt(-half + 3, -9), pt(-half + 5, -14), pt(0, -14), 10);
            dl->PathBezierCubicCurveTo(pt(half - 5, -14), pt(half - 3, -9), pt(half, 12), 10);
            dl->PathBezierCubicCurveTo(pt(half, 15), pt(-half, 15), pt(-half, 12), 10);
            dl->_Path.pop_back();
            int first = dl->VtxBuffer.Size;
            dl->PathFillConvex(IM_COL32_WHITE);
            ImGui::ShadeVertsLinearColorGradientKeepAlpha(dl, first, dl->VtxBuffer.Size, pt(0, -14), pt(0, 12),
                                                          focus ? accent : IM_COL32(83, 87, 96, 255), ink);
            dl->AddBezierCubic(pt(-half, 12), pt(-half + 3, -9), pt(-half + 5, -14), pt(0, -14), edge, stroke);
            dl->AddBezierCubic(pt(0, -14), pt(half - 5, -14), pt(half - 3, -9), pt(half, 12), edge, stroke);
        }
        auto text = [&](const char* s, float y, float size, ImU32 color) {
            size *= scale;
            const ImVec2 extent = font->CalcTextSizeA(size, 1000, 0, s);
            dl->AddText(font, size, c + ImVec2(0, y * scale) - extent * .5f, color, s);
        };
        // Keep the assignment inside the cap. The next bumper or face button
        // may be drawn over anything extending beyond the hit target.
        if (badge) {
            const ImU32 fill = active || focus ? accent : IM_COL32(173, 27, 47, 255);
            if (b >= 8 && b < 12)
                box(c, 40, 19, 8, fill);
            else
                disc(c, stick ? 21 : face ? 15 : arrow ? 10 : 11, fill);
            if (active) {
                text("...", 0, 14, IM_COL32_WHITE);
                return;
            }
        }
        const int key = physical;
        const float unit = scale * (badge && !stick && !face ? .69f : 1.f);
        if (key >= 4 && key < 8) {
            const auto l = layout();
            const auto v = (center(key) - at(l.dx, l.dy)) * (1.f / l.dr);
            ImVec2 t(-v.y, v.x);
            dl->AddTriangleFilled(c + v * 5, c - v * 3 + t * 5, c - v * 3 - t * 5,
                                  badge                     ? IM_COL32_WHITE
                                  : family == PS5 && !focus ? ink
                                                            : silver);
        } else if (key == 0 || key == 3) {
            if (!badge) {
                if (!offset()) text(label(family, b), family == PS3 ? -17 : 21, 11, family == PS5 ? ink : silver);
            } else if (family == Switch) {
                text(label(family, key), 0, 18, IM_COL32_WHITE);
            } else {
                const ImVec2 x(7 * unit, 0), y(0, 5 * unit);
                if (key == 3 && family == PS3)
                    dl->AddTriangleFilled(c - x - y, c - x + y, c + x, IM_COL32_WHITE);
                else if (key == 3) {
                    for (float s : { -1.f, 0.f, 1.f })
                        dl->AddLine(c - x + y * s, c + x + y * s, IM_COL32_WHITE, 1.7f * scale);
                } else if (family == PS4 || family == PS5) {
                    for (float s : { -1.f, 0.f, 1.f })
                        dl->AddLine(c + x * (s * .55f), c + x * s - y * (1.6f - s * s * .55f), IM_COL32_WHITE,
                                    1.7f * scale);
                } else {
                    dl->AddRect(c - x, c + x + y, IM_COL32_WHITE, 0, 1.5f * scale);
                    if (family == Xbox) dl->AddLine(c - x - y, c + x * .55f - y, IM_COL32_WHITE, 1.5f * scale);
                }
            }
        } else if (key >= 12 && !offset()) {
            constexpr ImU32 colors[] = { IM_COL32(71, 223, 182, 255), IM_COL32(255, 117, 119, 255),
                                         IM_COL32(124, 182, 255, 255), IM_COL32(249, 152, 216, 255) };
            ImU32 col = badge ? IM_COL32_WHITE : family == PS5 ? IM_COL32(71, 75, 86, 255) : colors[key - 12];
            const ImVec2 x(7 * unit, 0), y(0, 7 * unit);
            if (key == 12) dl->AddTriangle(c - y * 1.25f, c + x * 1.2f + y, c - x * 1.2f + y, col, 2 * scale);
            if (key == 13) ring(c, 8 * unit / scale, col, 2.3f);
            if (key == 14) {
                dl->AddLine(c - x - y, c + x + y, col, 2.5f * scale);
                dl->AddLine(c - x + y, c + x - y, col, 2.5f * scale);
            }
            if (key == 15) dl->AddRect(c - x - y, c + x + y, col, 1, 2 * scale);
        } else {
            constexpr ImU32 colors[] = { IM_COL32(255, 206, 66, 255), IM_COL32(255, 101, 89, 255),
                                         IM_COL32(135, 221, 98, 255), IM_COL32(89, 182, 255, 255) };
            const float size = key >= 12 ? 19 : key == 1 || key == 2 ? 16 : 14;
            text(label(family, key), 0, badge && (arrow || b == 0 || b == 3) ? (key >= 12 ? 14 : 11) : size,
                 badge                    ? IM_COL32_WHITE
                 : face && family == Xbox ? colors[key - 12]
                                          : silver);
        }
    }
};
} // namespace dod3pad
