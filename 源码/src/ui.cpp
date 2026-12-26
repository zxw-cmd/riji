// 日迹 · GDI+ 绘制辅助与图标
#include "app.h"

using namespace Gdiplus;

void fonts_free() {
    delete g_fonts.h1; delete g_fonts.h2; delete g_fonts.card; delete g_fonts.brand;
    delete g_fonts.body; delete g_fonts.bodyB; delete g_fonts.bodyS;
    delete g_fonts.small; delete g_fonts.smallB; delete g_fonts.tiny;
    delete g_fonts.btn; delete g_fonts.cal; delete g_fonts.calB; delete g_fonts.dateBig;
    delete g_fonts.ff;
    g_fonts = Fonts{};
}

void fonts_init(float /*s*/) {
    // 画布通过 ScaleTransform(S) 缩放，字体按逻辑像素(1x)创建即可
    fonts_free();
    g_fonts.ff = new FontFamily(L"Microsoft YaHei UI");
    auto F = [](float px, int style) { return new Font(g_fonts.ff, px, style, UnitPixel); };
    g_fonts.h1 = F(28.f, FontStyleBold);
    g_fonts.h2 = F(21.f, FontStyleBold);
    g_fonts.card = F(16.5f, FontStyleBold);
    g_fonts.brand = F(23.f, FontStyleBold);
    g_fonts.body = F(14.5f, FontStyleRegular);
    g_fonts.bodyB = F(14.5f, FontStyleBold);
    g_fonts.bodyS = F(13.5f, FontStyleRegular);
    g_fonts.small = F(12.f, FontStyleRegular);
    g_fonts.smallB = F(12.f, FontStyleBold);
    g_fonts.tiny = F(10.5f, FontStyleRegular);
    g_fonts.btn = F(13.f, FontStyleBold);
    g_fonts.cal = F(13.5f, FontStyleRegular);
    g_fonts.calB = F(13.5f, FontStyleBold);
    g_fonts.dateBig = F(21.f, FontStyleBold);
}

static GraphicsPath* round_path(float x, float y, float w, float h, float rad) {
    GraphicsPath* p = new GraphicsPath();
    float r = rad;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r <= 0.1f) { p->AddRectangle(RectF(x, y, w, h)); return p; }
    float d = r * 2;
    p->AddArc(x, y, d, d, 180, 90);
    p->AddArc(x + w - d, y, d, d, 270, 90);
    p->AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p->AddArc(x, y + h - d, d, d, 90, 90);
    p->CloseFigure();
    return p;
}

void fill_round(Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    if (rad <= 0.1f) { SolidBrush b(GC(rgb, alpha)); g.FillRectangle(&b, x, y, w, h); return; }
    GraphicsPath* p = round_path(x, y, w, h, rad);
    SolidBrush b(GC(rgb, alpha));
    g.FillPath(&b, p);
    delete p;
}
void fill_rect(Graphics& g, float x, float y, float w, float h, unsigned rgb, int alpha) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    SolidBrush b(GC(rgb, alpha));
    g.FillRectangle(&b, x, y, w, h);
}
void stroke_round(Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha, float lw) {
    if (w <= 0 || h <= 0 || alpha <= 0) return;
    GraphicsPath* p = round_path(x, y, w, h, rad);
    Pen pen(GC(rgb, alpha), lw);
    g.DrawPath(&pen, p);
    delete p;
}
void stroke_dash_round(Graphics& g, float x, float y, float w, float h, float rad, unsigned rgb, int alpha, float lw) {
    GraphicsPath* p = round_path(x, y, w, h, rad);
    Pen pen(GC(rgb, alpha), lw);
    pen.SetDashStyle(DashStyleDash);
    g.DrawPath(&pen, p);
    delete p;
}
void stroke_line(Graphics& g, float x1, float y1, float x2, float y2, unsigned rgb, int alpha, float lw) {
    Pen pen(GC(rgb, alpha), lw);
    g.DrawLine(&pen, x1, y1, x2, y2);
}

void txt(Graphics& g, const wstring& s, Font* f, unsigned rgb, float x, float y, float w, float h,
         int ha, int va, int alpha, bool wrap, bool ellipsis) {
    if (s.empty() || w <= 0 || h <= 0 || !f || alpha <= 0) return;
    StringFormat fmt;
    fmt.SetAlignment(ha == HA_CENTER ? StringAlignmentCenter : (ha == HA_RIGHT ? StringAlignmentFar : StringAlignmentNear));
    fmt.SetLineAlignment(va == VA_MID ? StringAlignmentCenter : (va == VA_BOT ? StringAlignmentFar : StringAlignmentNear));
    if (!wrap) fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    else fmt.SetFormatFlags(StringFormatFlagsLineLimit);
    fmt.SetTrimming(ellipsis ? StringTrimmingEllipsisCharacter : StringTrimmingNone);
    SolidBrush br(GC(rgb, alpha));
    g.DrawString(s.c_str(), (int)s.size(), f, RectF(x, y, w, h), &fmt, &br);
}

float text_w(Graphics& g, const wstring& s, Font* f) {
    if (s.empty() || !f) return 0;
    StringFormat fmt;
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    RectF layout;
    g.MeasureString(s.c_str(), (int)s.size(), f, PointF(0, 0), &fmt, &layout);
    return layout.Width;
}
float text_h(Graphics& g, const wstring& s, Font* f, float maxW, bool wrap) {
    if (s.empty() || !f) return 0;
    StringFormat fmt;
    if (!wrap) fmt.SetFormatFlags(StringFormatFlagsNoWrap);
    else fmt.SetFormatFlags(StringFormatFlagsLineLimit);
    fmt.SetTrimming(StringTrimmingEllipsisCharacter);
    // 注意：必须传 RectF 区域（含宽度上限）并接收 RectF；若传 SizeF 会被隐式转成 PointF，
    // 变成「无宽度约束」的测量，长文本按单行高度计算，导致换行后行高不足被截断。
    RectF area(0, 0, maxW, 4000), layout;
    g.MeasureString(s.c_str(), (int)s.size(), f, area, &fmt, &layout);
    return layout.Height;
}

static void round_pen(Pen& pen) { pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound); pen.SetLineJoin(LineJoinRound); }

void draw_tick(Graphics& g, float cx, float cy, float rad, unsigned rgb, float lw, int alpha) {
    Pen pen(GC(rgb, alpha), lw); round_pen(pen);
    PointF pts[3] = { PointF(cx - rad * 0.46f, cy + rad * 0.02f), PointF(cx - rad * 0.10f, cy + rad * 0.36f), PointF(cx + rad * 0.50f, cy - rad * 0.36f) };
    g.DrawLines(&pen, pts, 3);
}

void draw_circle_check(Graphics& g, float cx, float cy, float rad, bool checked, unsigned borderCol, unsigned fillChecked, unsigned tickCol, float lw, int alpha) {
    if (checked) {
        SolidBrush b(GC(fillChecked, alpha));
        g.FillEllipse(&b, cx - rad, cy - rad, rad * 2, rad * 2);
        draw_tick(g, cx, cy, rad * 0.92f, tickCol, lw + 0.4f, alpha);
    } else {
        Pen pen(GC(borderCol, alpha), lw);
        g.DrawEllipse(&pen, cx - rad, cy - rad, rad * 2, rad * 2);
    }
}

void draw_chevron(Graphics& g, float cx, float cy, float size, int dir, unsigned rgb, float lw, int alpha) {
    Pen pen(GC(rgb, alpha), lw); round_pen(pen);
    float s = size * 0.5f;
    PointF pts[3];
    if (dir == 0) { pts[0] = PointF(cx + s * 0.45f, cy - s); pts[1] = PointF(cx - s * 0.45f, cy); pts[2] = PointF(cx + s * 0.45f, cy + s); }
    else if (dir == 1) { pts[0] = PointF(cx - s * 0.45f, cy - s); pts[1] = PointF(cx + s * 0.45f, cy); pts[2] = PointF(cx - s * 0.45f, cy + s); }
    else { pts[0] = PointF(cx - s, cy - s * 0.35f); pts[1] = PointF(cx, cy + s * 0.5f); pts[2] = PointF(cx + s, cy - s * 0.35f); }
    g.DrawLines(&pen, pts, 3);
}

void draw_plus(Graphics& g, float cx, float cy, float size, unsigned rgb, float lw, int alpha) {
    Pen pen(GC(rgb, alpha), lw); round_pen(pen);
    float h = size * 0.5f;
    g.DrawLine(&pen, cx - h, cy, cx + h, cy);
    g.DrawLine(&pen, cx, cy - h, cx, cy + h);
}

void draw_icon_today(Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha) {
    Pen pen(GC(rgb, alpha), 1.6f * size / 16.f);
    pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    float r = size * 0.40f;
    g.DrawEllipse(&pen, cx - r, cy - r, r * 2, r * 2);
    draw_tick(g, cx, cy, r * 0.95f, rgb, 1.6f * size / 16.f, alpha);
}

void draw_icon_cal(Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha) {
    float w = size * 0.86f, h = size * 0.80f, x = cx - w / 2, y = cy - h / 2 + size * 0.04f;
    Pen pen(GC(rgb, alpha), 1.5f * size / 16.f);
    pen.SetLineJoin(LineJoinRound); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    g.DrawRectangle(&pen, x, y, w, h);
    g.DrawLine(&pen, x, y + h * 0.32f, x + w, y + h * 0.32f);
    g.DrawLine(&pen, x + w * 0.30f, y - size * 0.10f, x + w * 0.30f, y + h * 0.12f);
    g.DrawLine(&pen, x + w * 0.70f, y - size * 0.10f, x + w * 0.70f, y + h * 0.12f);
    SolidBrush b(GC(rgb, alpha));
    float dr = size * 0.065f;
    g.FillEllipse(&b, x + w * 0.34f - dr, y + h * 0.62f - dr, dr * 2, dr * 2);
    g.FillEllipse(&b, x + w * 0.66f - dr, y + h * 0.62f - dr, dr * 2, dr * 2);
}

void draw_icon_memo(Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha) {
    float w = size * 0.78f, h = size * 0.86f, x = cx - w / 2, y = cy - h / 2;
    Pen pen(GC(rgb, alpha), 1.5f * size / 16.f);
    pen.SetLineJoin(LineJoinRound); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    g.DrawRectangle(&pen, x, y, w, h);
    g.DrawLine(&pen, x + w * 0.25f, y + h * 0.34f, x + w * 0.75f, y + h * 0.34f);
    g.DrawLine(&pen, x + w * 0.25f, y + h * 0.60f, x + w * 0.62f, y + h * 0.60f);
}

void draw_icon_settings(Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha) {
    Pen pen(GC(rgb, alpha), 1.5f * size / 16.f);
    pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    float w = size * 0.82f, x0 = cx - w / 2, x1 = cx + w / 2;
    float ys[3] = { cy - size * 0.28f, cy, cy + size * 0.28f };
    float kn[3] = { 0.32f, 0.66f, 0.44f };
    SolidBrush bfill(GC(g_pal.bg, 255));
    for (int i = 0; i < 3; i++) {
        g.DrawLine(&pen, x0, ys[i], x1, ys[i]);
        float kx = x0 + w * kn[i];
        float r = size * 0.095f;
        g.FillEllipse(&bfill, kx - r - 1.2f, ys[i] - r - 1.2f, (r + 1.2f) * 2, (r + 1.2f) * 2);
        Pen pen2(GC(rgb, alpha), 1.5f * size / 16.f);
        g.DrawEllipse(&pen2, kx - r, ys[i] - r, r * 2, r * 2);
    }
}

void draw_icon_pin(Graphics& g, float cx, float cy, float size, unsigned rgb, int alpha) {
    // 简易图钉：上圆 + 尖底
    float r = size * 0.30f;
    SolidBrush b(GC(rgb, alpha));
    g.FillEllipse(&b, cx - r, cy - r * 1.5f, r * 2, r * 2);
    PointF tri[3] = { PointF(cx - r * 0.75f, cy - r * 0.05f), PointF(cx + r * 0.75f, cy - r * 0.05f), PointF(cx, cy + r * 1.2f) };
    g.FillPolygon(&b, tri, 3);
    Pen pen(GC(rgb, alpha), 1.5f * size / 16.f); pen.SetStartCap(LineCapRound); pen.SetEndCap(LineCapRound);
    g.DrawLine(&pen, cx, cy + r * 1.1f, cx, cy + r * 1.55f);
}

void draw_switch(Graphics& g, float x, float y, float w, float h, bool on, unsigned onCol, unsigned offCol, unsigned knobCol) {
    float r = h / 2.f;
    fill_round(g, x, y, w, h, r, on ? onCol : offCol, 255);
    float kr = r - 3.f;
    float kx = on ? x + w - r : x + r;
    SolidBrush sh(GC(0x000000, 28));
    g.FillEllipse(&sh, kx - kr, y + r - kr + 1.2f, kr * 2, kr * 2);
    SolidBrush kb(GC(knobCol, 255));
    g.FillEllipse(&kb, kx - kr, y + r - kr, kr * 2, kr * 2);
}

float pill_w(Graphics& g, const wstring& text, Font* f, float padX) {
    return text_w(g, text, f) - f->GetSize() * 0.15f + padX * 2.f; // 抵消 GDI+ MeasureString 自带留白
}

void draw_pill(Graphics& g, float x, float y, const wstring& text, Font* f, unsigned bgCol, unsigned fgCol, float padX, float h, int alpha) {
    float w = pill_w(g, text, f, padX);
    fill_round(g, x, y, w, h, h / 2.f, bgCol, alpha);
    txt(g, text, f, fgCol, x, y, w, h, HA_CENTER, VA_MID, alpha, false, true);
}