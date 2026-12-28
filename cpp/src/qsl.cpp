// QSL card window: makes cards from the contacts highlighted in the log.
#include "qsl.h"
#include "app.h"
#include "undo.h"
#include <regex>
#include <objidl.h>
#include <commdlg.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <gdiplus.h>
#include <algorithm>
#include <cmath>
#include <memory>
#include <mutex>

using namespace Gdiplus;

// ------------------------------------------------------------------ drawing
namespace {
struct Style { const char* name; COLORREF head, paper, ink; };
const Style STYLES[] = {
    {"Navy", RGB(0x14, 0x2d, 0x5c), RGB(0xf7, 0xf5, 0xee), RGB(0x14, 0x1c, 0x2e)},
    {"Forest green", RGB(0x1c, 0x4a, 0x2e), RGB(0xf6, 0xf6, 0xec), RGB(0x16, 0x24, 0x1a)},
    {"Maroon", RGB(0x6b, 0x16, 0x22), RGB(0xfa, 0xf5, 0xee), RGB(0x2b, 0x14, 0x16)},
    {"Slate", RGB(0x37, 0x42, 0x4d), RGB(0xf4, 0xf5, 0xf6), RGB(0x1b, 0x20, 0x25)},
    {"Black and white", RGB(0, 0, 0), RGB(255, 255, 255), RGB(0, 0, 0)},
};
const Style& style_of(const Str& n) {
    for (auto& s : STYLES) if (n == s.name) return s;
    return STYLES[0];
}
Color col(COLORREF c, int a = 255) { return Color((BYTE)a, GetRValue(c), GetGValue(c), GetBValue(c)); }

// Outline drawn behind text when much of the picture shows through (alpha 0 = none)
thread_local Color g_halo(0, 0, 0, 0);
void put_text(Graphics& g, const std::wstring& t, const FontFamily& ff, const Font& font, const RectF& r, const StringFormat& f, Color c) {
    if (g_halo.GetAlpha()) {
        GraphicsPath p;
        p.AddString(t.c_str(), -1, &ff, font.GetStyle(), font.GetSize(), r, &f);
        Pen pen(g_halo, std::max<REAL>(5, font.GetSize() / 9));
        pen.SetLineJoin(LineJoinRound);
        g.DrawPath(&pen, &p);
    }
    SolidBrush br(c);
    g.DrawString(t.c_str(), -1, &font, r, &f, &br);
}
// One line of text in a box; the size shrinks until the text fits the width.
void text_in(Graphics& g, const Str& s, REAL x, REAL y, REAL w, REAL h, REAL size, Color c, bool bold = false,
             StringAlignment al = StringAlignmentNear) {
    if (s.empty()) return;
    std::wstring t = u::W(s);
    StringFormat f(StringFormat::GenericTypographic());
    f.SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip);
    f.SetAlignment(al);
    f.SetLineAlignment(StringAlignmentCenter);
    FontFamily ff(L"Segoe UI");
    int st = bold ? FontStyleBold : FontStyleRegular;
    for (;;) {
        Font font(&ff, size, st, UnitPixel);
        RectF b;
        g.MeasureString(t.c_str(), -1, &font, PointF(0, 0), &f, &b);
        if (b.Width <= w || size <= 14) {
            put_text(g, t, ff, font, RectF(x, y, w, h), f, c);
            return;
        }
        size = std::max<REAL>(14, std::min<REAL>(size - 1, size * w / b.Width));
    }
}
// Wrapped text, shrunk until it fits the height.
void text_block(Graphics& g, const Str& s, REAL x, REAL y, REAL w, REAL h, REAL size, Color c) {
    if (s.empty()) return;
    std::wstring t = u::W(s);
    FontFamily ff(L"Segoe UI");
    StringFormat f(StringFormat::GenericTypographic());
    for (;; size -= 2) {
        Font font(&ff, size, FontStyleRegular, UnitPixel);
        RectF b;
        g.MeasureString(t.c_str(), -1, &font, RectF(0, 0, w, 10000), &f, &b);
        if (b.Height <= h || size <= 16) {
            put_text(g, t, ff, font, RectF(x, y, w, h), f, c);
            return;
        }
    }
}
// Draws in card units: the caller sets the transform.
// Logos are read once and kept (a copy is drawn, so the preview, saving and printing threads never share one).
std::unique_ptr<Bitmap> logo_copy(const Str& path) {
    static std::mutex mu;
    static auto* cache = new std::map<Str, std::pair<int64_t, Bitmap*>>();   // kept until the program ends
    std::lock_guard<std::mutex> lock(mu);
    int64_t mt = u::file_mtime(path);
    auto it = cache->find(path);
    if (it == cache->end() || it->second.first != mt) {
        if (it != cache->end()) { delete it->second.second; cache->erase(it); }
        Bitmap* keep = nullptr;
        Str bytes;
        if (u::read_file(path, bytes) && !bytes.empty())
            if (IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size())) {
                std::unique_ptr<Bitmap> src(Bitmap::FromStream(st));
                st->Release();
                if (src && src->GetLastStatus() == Ok && src->GetWidth() && src->GetHeight()) {
                    // at most 0.75 in tall at 600 dpi, transparency kept
                    double k = std::min(1.0, 450.0 / src->GetHeight());
                    int w = std::max(1, (int)(src->GetWidth() * k)), h = std::max(1, (int)(src->GetHeight() * k));
                    keep = new Bitmap(w, h, PixelFormat32bppARGB);
                    Graphics g(keep);
                    g.Clear(Color(0, 255, 255, 255));
                    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
                    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
                    g.DrawImage(src.get(), 0, 0, w, h);
                }
            }
        it = cache->emplace(path, std::make_pair(mt, keep)).first;
    }
    Bitmap* b = it->second.second;
    if (!b) return nullptr;
    return std::unique_ptr<Bitmap>(b->Clone(0, 0, (INT)b->GetWidth(), (INT)b->GetHeight(), PixelFormat32bppARGB));
}
void draw_card(Graphics& g, const QslCard& c, const Style& st, Bitmap* pic) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAlias);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    const REAL W = QSL_W, H = QSL_H, M = 50, top = 320;
    const int show = std::max(0, std::min(100, c.show));
    const int panel_a = pic ? 255 * (100 - show) / 100 : 255;                   // opacity of the panels over the picture
    const int halo_a = pic ? std::max(0, std::min(230, (show - 25) * 5)) : 0;   // keeps the text readable
    SolidBrush paper(col(st.paper)), head(col(st.head, panel_a));
    g.FillRectangle(&paper, RectF(0, 0, W, H));
    if (pic) {   // fill the card, cropping whatever does not fit
        REAL iw = (REAL)pic->GetWidth(), ih = (REAL)pic->GetHeight(), k = std::max(W / iw, H / ih);
        REAL sw = W / k, sh = H / k;
        ImageAttributes ia;
        ia.SetWrapMode(WrapModeTileFlipXY);
        g.DrawImage(pic, RectF(0, 0, W, H), (iw - sw) / 2, (ih - sh) / 2, sw, sh, UnitPixel, &ia);
    }
    g.FillRectangle(&head, RectF(0, 0, W, top));
    Color white(255, 255, 255), ink = col(st.ink), grey = halo_a ? ink : Color(255, 0x50, 0x50, 0x50), accent = col(st.head);
    // header: call on the left; name, address, rig and antenna next to it
    g_halo = col(st.head, halo_a);
    const REAL cw_max = 820;
    text_in(g, c.my_call, M, 25, cw_max, 200, 190, white, true);
    REAL call_w = cw_max;
    {
        FontFamily ff(L"Segoe UI");
        Font f(&ff, 190, FontStyleBold, UnitPixel);
        RectF b;
        g.MeasureString(u::W(c.my_call).c_str(), -1, &f, PointF(0, 0), StringFormat::GenericTypographic(), &b);
        call_w = std::min(cw_max, b.Width);
    }
    const REAL ax = std::max<REAL>(M + call_w + 90, 780), aw = W - M - ax;
    text_in(g, c.my_info, M, 232, ax - M - 40, 56, 36, white);
    StrVec lines, equip;
    for (auto& l : u::split(c.my_lines, '\n')) if (!u::trim(l).empty()) lines.push_back(u::trim(l));
    for (auto& l : u::split(c.my_equip, '\n')) if (!u::trim(l).empty()) equip.push_back(u::trim(l));
    if (lines.size() > 4) lines.resize(4);
    REAL lh = 48, gap = lines.empty() || equip.empty() ? 0.f : 14.f;
    REAL y = (top - lh * (REAL)(lines.size() + equip.size()) - gap) / 2;
    for (size_t i = 0; i < lines.size(); i++, y += lh) text_in(g, lines[i], ax, y, aw, lh, i ? 37.f : 43.f, white, i == 0);
    y += gap;
    for (size_t i = 0; i < equip.size(); i++, y += lh) text_in(g, equip[i], ax, y, aw, lh, 34, white);
    // body panel
    const REAL px = pic ? 35 : 0, py = pic ? top + 25 : top, pw = W - 2 * px, ph = H - py - (pic ? 30 : 0);
    if (pic) {
        SolidBrush panel(col(st.paper, panel_a));
        g.FillRectangle(&panel, RectF(px, py, pw, ph));
    }
    g_halo = col(st.paper, halo_a);
    const REAL x0 = M + 15, x1 = W - M - 15, bw = x1 - x0;
    y = py + (pic ? 10 : 20);
    // station worked: call on the left, name and address on the right
    text_in(g, "To radio", x0, y, 150, 100, 32, grey);
    text_in(g, c.to_call, x0 + 155, y, 600, 100, 80, accent, true);
    text_in(g, c.rows.size() > 1 ? "Confirming our contacts" : "Confirming our contact", x0, y + 98, 700, 44, 32, grey);
    StrVec to;
    for (auto& l : u::split(c.to_lines, '\n')) if (!u::trim(l).empty()) to.push_back(u::trim(l));
    if (to.size() > 5) to.resize(5);
    REAL tl = to.size() > 4 ? 30.f : 37.f;
    for (size_t i = 0; i < to.size(); i++)
        text_in(g, to[i], x0 + 800, y + tl * (REAL)i, bw - 800, tl, (i ? 0.83f : 0.9f) * tl, ink, i == 0);
    y += 154;
    // contact table
    static const REAL cw[] = {0.20f, 0.11f, 0.15f, 0.12f, 0.16f, 0.13f, 0.13f};
    static const char* heads[] = {"Date", "UTC", "", "Band", "Mode", "RST sent", "RST rcvd"};
    const int nc = 7;
    size_t n = std::min(c.rows.size(), QSL_ROWS);
    REAL hh = 42, rh = n > 3 ? 52.f : n > 1 ? 66.f : 90.f, ts = n > 3 ? 35.f : n > 1 ? 41.f : 48.f, th = hh + rh * (REAL)n;
    SolidBrush hb(col(st.head, std::max(150, panel_a))), cell(Color((BYTE)(panel_a * 4 / 5), 255, 255, 255));
    g.FillRectangle(&cell, RectF(x0, y + hh, bw, th - hh));
    g.FillRectangle(&hb, RectF(x0, y, bw, hh));
    Pen line(col(st.head, 140), 2), edge(accent, 3);
    REAL cx = x0;
    const Color body_halo = g_halo;
    for (int i = 0; i < nc; i++) {
        REAL w = bw * cw[i];
        g_halo = Color(0, 0, 0, 0);
        text_in(g, i == 2 ? freq_unit() : Str(heads[i]), cx, y, w, hh, 27, white, true, StringAlignmentCenter);
        g_halo = body_halo;
        for (size_t r = 0; r < n; r++)
            if (i < (int)c.rows[r].size())
                text_in(g, c.rows[r][i], cx + 8, y + hh + rh * (REAL)r, w - 16, rh, ts, ink, false, StringAlignmentCenter);
        if (i) g.DrawLine(&line, cx, y + hh, cx, y + th);
        cx += w;
    }
    for (size_t r = 1; r < n; r++) g.DrawLine(&line, x0, y + hh + rh * (REAL)r, x1, y + hh + rh * (REAL)r);
    g.DrawRectangle(&edge, RectF(x0, y, bw, th));
    y += th + 8;
    // power / park line, message, request, signature
    if (!c.station.empty()) { text_in(g, c.station, x0, y, bw, 42, 30, ink); y += 44; }
    const REAL bottom = py + ph - (pic ? 10 : 28), right = 420;
    REAL msg_bottom = bottom;
    {   // logos side by side in the bottom left corner, smaller when the card is full
        std::vector<std::unique_ptr<Bitmap>> lg;
        std::vector<size_t> which;   // its number in c.logos
        for (size_t i = 0; i < c.logos.size(); i++)
            if (auto b = logo_copy(c.logos[i])) { lg.push_back(std::move(b)); which.push_back(i); }
        if (c.logo_boxes) c.logo_boxes->assign(c.logos.size(), QslBox{});
        if (!lg.empty()) {
            const REAL gap = 24, maxw = bw - right - 30;
            REAL aspect = 0;
            for (auto& b : lg) aspect += (REAL)b->GetWidth() / (REAL)b->GetHeight();
            REAL h = std::min<REAL>((REAL)c.logo_h, bottom - y - 2 - (c.message.empty() ? 0.f : 50.f));
            h = std::min(h, (maxw - gap * (REAL)(lg.size() - 1)) / aspect);
            if (h >= 40) {
                REAL lx = x0;
                Bitmap* moving = nullptr;
                RectF at;
                for (size_t i = 0; i < lg.size(); i++) {
                    REAL w = h * (REAL)lg[i]->GetWidth() / (REAL)lg[i]->GetHeight();
                    if (c.logo_boxes) (*c.logo_boxes)[which[i]] = {lx, bottom - h, w, h};
                    if ((int)which[i] == c.drag_logo) { moving = lg[i].get(); at = RectF(c.drag_x, bottom - h, w, h); }
                    else g.DrawImage(lg[i].get(), RectF(lx, bottom - h, w, h));
                    lx += w + gap;
                }
                if (moving) {   // on top of the others, with a frame
                    g.DrawImage(moving, at);
                    Pen frame(Color(255, 0x1a, 0x73, 0xe8), 4);
                    g.DrawRectangle(&frame, RectF(at.X - 4, at.Y - 4, at.Width + 8, at.Height + 8));
                }
                msg_bottom = bottom - h - 12;
            }
        }
    }
    text_block(g, c.message, x0, y + 2, bw - right - 30, msg_bottom - y - 2, 38, ink);
    REAL by = bottom - 46;
    text_in(g, c.signature, x1 - right, by, right, 46, 36, ink, true, StringAlignmentFar);
    if (!c.signature.empty()) by -= 44;
    if (c.request) {
        static const char* names[] = {"PSE QSL", "TNX QSL"};
        for (int i = 0; i < 2; i++) {
            REAL qx = x1 - right + (REAL)i * 215 + 10;
            Pen box(ink, 3);
            g.DrawRectangle(&box, RectF(qx, by + 9, 26, 26));
            if (c.request == i + 1) {
                Pen x(accent, 6);
                g.DrawLine(&x, qx + 4, by + 13, qx + 22, by + 31);
                g.DrawLine(&x, qx + 22, by + 13, qx + 4, by + 31);
            }
            text_in(g, names[i], qx + 38, by, 157, 44, 30, ink);
        }
    }
    g_halo = Color(0, 0, 0, 0);
}
std::unique_ptr<Bitmap> render(const QslCard& c, const Str& style, void* pic, int w) {
    int h = (int)std::lround((double)w * QSL_H / QSL_W);
    auto b = std::make_unique<Bitmap>(w, h, PixelFormat24bppRGB);
    if (b->GetLastStatus() != Ok) return nullptr;
    Graphics g(b.get());
    g.ScaleTransform((REAL)w / QSL_W, (REAL)h / QSL_H);
    draw_card(g, c, style_of(style), (Bitmap*)pic);
    b->SetResolution((REAL)(w / 5.5), (REAL)(w / 5.5));
    return b;
}
bool encoder(const wchar_t* mime, CLSID& out) {
    UINT n = 0, sz = 0;
    GetImageEncodersSize(&n, &sz);
    if (!sz) return false;
    std::vector<BYTE> buf(sz);
    auto* info = (ImageCodecInfo*)buf.data();
    GetImageEncoders(n, sz, info);
    for (UINT i = 0; i < n; i++) if (!wcscmp(info[i].MimeType, mime)) { out = info[i].Clsid; return true; }
    return false;
}
}  // namespace

const StrVec& qsl_styles() {
    static const StrVec v = [] { StrVec o; for (auto& s : STYLES) o.push_back(s.name); return o; }();
    return v;
}
void* qsl_load_picture(const Str& path, int max_w, int max_h) {
    Str bytes;
    if (path.empty() || !u::file_exists(path) || !u::read_file(path, bytes) || bytes.empty()) return nullptr;
    IStream* st = SHCreateMemStream((const BYTE*)bytes.data(), (UINT)bytes.size());
    if (!st) return nullptr;
    std::unique_ptr<Bitmap> src(Bitmap::FromStream(st));
    st->Release();
    if (!src || src->GetLastStatus() != Ok || !src->GetWidth() || !src->GetHeight()) return nullptr;
    UINT sz = src->GetPropertyItemSize(PropertyTagOrientation);   // phone photos: turn upright
    if (sz) {
        std::vector<BYTE> buf(sz);
        auto* p = (PropertyItem*)buf.data();
        if (src->GetPropertyItem(PropertyTagOrientation, sz, p) == Ok && p->type == PropertyTagTypeShort) {
            static const RotateFlipType rf[] = {RotateNoneFlipNone, RotateNoneFlipNone, RotateNoneFlipX, Rotate180FlipNone,
                                                RotateNoneFlipY, Rotate90FlipX, Rotate90FlipNone, Rotate270FlipX, Rotate270FlipNone};
            int o = *(WORD*)p->value;
            if (o >= 1 && o <= 8) src->RotateFlip(rf[o]);
        }
    }
    // keep a copy no larger than needed (the default suits a 600 dpi card)
    double k = std::min(1.0, std::max((double)max_w / src->GetWidth(), (double)max_h / src->GetHeight()));
    int w = std::max(1, (int)(src->GetWidth() * k)), h = std::max(1, (int)(src->GetHeight() * k));
    auto out = std::make_unique<Bitmap>(w, h, PixelFormat24bppRGB);
    Graphics g(out.get());
    g.Clear(Color(255, 255, 255));
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    if (g.DrawImage(src.get(), 0, 0, w, h) != Ok) return nullptr;
    return out.release();
}
void qsl_free_picture(void* p) { delete (Bitmap*)p; }
bool qsl_save(const QslCard& c, const Str& style, void* pic, const Str& path) {
    auto b = render(c, style, pic, QSL_W * 2);
    CLSID cl;
    Str low = u::lower(path);
    bool jpg = u::ends(low, ".jpg") || u::ends(low, ".jpeg");
    if (!b || !encoder(jpg ? L"image/jpeg" : L"image/png", cl)) return false;
    EncoderParameters ep;
    ULONG q = 92;
    ep.Count = 1;
    ep.Parameter[0].Guid = EncoderQuality;
    ep.Parameter[0].Type = EncoderParameterValueTypeLong;
    ep.Parameter[0].NumberOfValues = 1;
    ep.Parameter[0].Value = &q;
    return b->Save(u::W(path).c_str(), &cl, jpg ? &ep : nullptr) == Ok;
}
void qsl_paint(HDC dc, RECT a, const QslCard& c, const Str& style, void* pic) {
    int w = a.right - a.left;
    if (w < 20) return;
    auto b = render(c, style, pic, w);
    if (!b) return;
    Graphics g(dc);
    g.DrawImage(b.get(), (INT)a.left, (INT)a.top, (INT)b->GetWidth(), (INT)b->GetHeight());
}
bool qsl_copy(HWND owner, const QslCard& c, const Str& style, void* pic) {
    auto b = render(c, style, pic, QSL_W);
    return b && copy_bitmap(owner, b.get());
}
bool copy_bitmap(HWND owner, void* bitmap) {
    auto* b = (Bitmap*)bitmap;
    if (!b) return false;
    const int w = (int)b->GetWidth(), h = (int)b->GetHeight(), stride = (w * 3 + 3) & ~3;
    // a bottom-up 24-bit DIB for every program
    HGLOBAL dib = GlobalAlloc(GMEM_MOVEABLE, sizeof(BITMAPINFOHEADER) + (SIZE_T)stride * h);
    if (!dib) return false;
    {
        auto* bi = (BITMAPINFOHEADER*)GlobalLock(dib);
        *bi = BITMAPINFOHEADER{};
        bi->biSize = sizeof *bi;
        bi->biWidth = w;
        bi->biHeight = h;
        bi->biPlanes = 1;
        bi->biBitCount = 24;
        bi->biCompression = BI_RGB;
        bi->biXPelsPerMeter = bi->biYPelsPerMeter = (LONG)(b->GetHorizontalResolution() / 0.0254 + 0.5);
        BYTE* dst = (BYTE*)(bi + 1);
        Rect all(0, 0, w, h);
        BitmapData bd;
        if (b->LockBits(&all, ImageLockModeRead, PixelFormat24bppRGB, &bd) == Ok) {
            for (int y = 0; y < h; y++) memcpy(dst + (SIZE_T)stride * (h - 1 - y), (BYTE*)bd.Scan0 + (SSIZE_T)bd.Stride * y, (size_t)w * 3);
            b->UnlockBits(&bd);
        }
        GlobalUnlock(dib);
    }
    // and PNG, which keeps it sharp in programs that take it
    HGLOBAL png = nullptr;
    CLSID cl;
    IStream* st = nullptr;
    if (encoder(L"image/png", cl) && CreateStreamOnHGlobal(nullptr, TRUE, &st) == S_OK) {
        if (b->Save(st, &cl, nullptr) == Ok) {
            STATSTG ss{};
            st->Stat(&ss, STATFLAG_NONAME);
            SIZE_T n = (SIZE_T)ss.cbSize.QuadPart;
            if ((png = GlobalAlloc(GMEM_MOVEABLE, n))) {
                LARGE_INTEGER zero{};
                st->Seek(zero, STREAM_SEEK_SET, nullptr);
                ULONG got = 0;
                st->Read(GlobalLock(png), (ULONG)n, &got);
                GlobalUnlock(png);
            }
        }
        st->Release();
    }
    if (!OpenClipboard(owner)) { GlobalFree(dib); if (png) GlobalFree(png); return false; }
    EmptyClipboard();
    if (!SetClipboardData(CF_DIB, dib)) GlobalFree(dib);
    if (png && !SetClipboardData(RegisterClipboardFormatW(L"PNG"), png)) GlobalFree(png);
    CloseClipboard();
    return true;
}
Str qsl_logo_dir() { return u::path_join(u::app_dir(), "Logos"); }
std::vector<std::pair<Str, Str>> qsl_logo_files() {
    static const char* known[] = {"POTA", "SOTA", "WWFF", "IOTA", "Tiles on the Air", "ARRL", "AMSAT", "SKCC", "FISTS", "CWops",
                                  "NAQCC", "LoTW", "QRZ.com", "eQSL", "Club Log", "ARES", "QCWA", "10-10 International", "ARLHS"};
    std::vector<std::pair<Str, Str>> v;
    Str dir = qsl_logo_dir();
    for (auto& f : u::list_dir(dir)) {
        size_t dot = f.rfind('.');
        Str ext = dot == Str::npos ? Str() : u::lower(f.substr(dot));
        if (ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".gif" || ext == ".bmp" || ext == ".tif" || ext == ".tiff")
            v.push_back({u::stem(f), u::path_join(dir, f)});
    }
    auto rank = [&](const Str& n) {
        for (size_t i = 0; i < sizeof known / sizeof *known; i++) if (u::lower(n) == u::lower(known[i])) return (int)i;
        return 1000;
    };
    std::sort(v.begin(), v.end(), [&](auto& a, auto& b) {
        int ra = rank(a.first), rb = rank(b.first);
        return ra != rb ? ra < rb : u::lower(a.first) < u::lower(b.first);
    });
    return v;
}
bool qsl_print(HDC dc, const std::vector<QslCard>& cards, const Str& style, void* pic, const Str& out_file,
               std::function<bool(size_t)> step) {
    std::wstring out = u::W(out_file);
    DOCINFOW di{sizeof di};
    di.lpszDocName = L"OpenLogBook QSL cards";
    if (!out.empty()) di.lpszOutput = out.c_str();
    if (StartDocW(dc, &di) <= 0) return false;
    const int dx = GetDeviceCaps(dc, LOGPIXELSX), dy = GetDeviceCaps(dc, LOGPIXELSY);
    const int pw = GetDeviceCaps(dc, HORZRES), ph = GetDeviceCaps(dc, VERTRES);
    int cw = (int)(5.5 * dx), ch = (int)(3.5 * dy);
    // card stock slightly smaller than the card: scale to the printable area
    double k = std::min({1.0, (double)pw / cw, (double)ph / ch});
    cw = (int)(cw * k); ch = (int)(ch * k);
    const int nx = std::max(1, pw / cw), ny = std::max(1, ph / ch);
    const size_t per = (size_t)(nx * ny);
    bool ok = true;
    for (size_t i = 0; i < cards.size() && ok; i++) {
        if (step && !step(i)) { ok = false; break; }
        size_t slot = i % per;
        if (!slot) ok = StartPage(dc) > 0;
        if (!ok) break;
        auto b = render(cards[i], style, pic, QSL_W * 2);
        if (!b) { ok = false; break; }
        int x = (pw - nx * cw) / 2 + (int)(slot % nx) * cw, y = (ph - ny * ch) / 2 + (int)(slot / nx) * ch;
        Rect full(0, 0, b->GetWidth(), b->GetHeight());
        BitmapData bd;
        if (b->LockBits(&full, ImageLockModeRead, PixelFormat24bppRGB, &bd) != Ok) { ok = false; break; }
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof bi.bmiHeader;
        bi.bmiHeader.biWidth = bd.Width;
        bi.bmiHeader.biHeight = -(LONG)bd.Height;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 24;
        SetStretchBltMode(dc, HALFTONE);
        int done = StretchDIBits(dc, x, y, cw, ch, 0, 0, bd.Width, bd.Height, bd.Scan0, &bi, DIB_RGB_COLORS, SRCCOPY);
        b->UnlockBits(&bd);
        if (done == 0 || done == (int)GDI_ERROR) ok = false;
        if (ok && per > 1) {   // cutting outline when cards share a page
            HGDIOBJ op = SelectObject(dc, GetStockObject(BLACK_PEN)), ob = SelectObject(dc, GetStockObject(NULL_BRUSH));
            Rectangle(dc, x, y, x + cw, y + ch);
            SelectObject(dc, op);
            SelectObject(dc, ob);
        }
        if (ok && (slot + 1 == per || i + 1 == cards.size())) ok = EndPage(dc) > 0;
    }
    if (ok) return EndDoc(dc) > 0;
    AbortDoc(dc);
    return false;
}

// ------------------------------------------------------------------ name and address
static Str city_line(const Str& city, const Str& state, const Str& zip) {
    Str s = city;
    if (!state.empty()) s += (s.empty() ? "" : ", ") + state;
    if (!zip.empty()) s += (s.empty() ? "" : " ") + zip;
    return s;
}
std::pair<Row, Str> qsl_address_lookup(App* app, const Str& call, std::shared_ptr<QRZLookup> qrz, bool use_qrz) {
    Row out;
    Str err;
    auto take = [&](const Row& r) {
        if (u::get(out, "name").empty()) out["name"] = u::get(r, "fullname", u::get(r, "name"));
        if (u::get(out, "street").empty() && !u::get(r, "street").empty()) {   // keep the address parts together
            out["street"] = r.at("street");
            out["city"] = u::get(r, "qth");
            out["state"] = u::get(r, "state");
            out["zip"] = u::get(r, "zip");
            out["country"] = u::get(r, "country");
        }
    };
    if (use_qrz && qrz) {
        try {
            auto o = qrz->lookup(call);
            if (!o && base_call(call) != call) o = qrz->lookup(base_call(call));
            if (o) take(*o);
            else err = call + " was not found on QRZ.com.";
        } catch (std::exception& e) { err = Str("QRZ: ") + e.what(); }
    }
    if (u::get(out, "street").empty()) {
        try {
            auto lk = app->lookup;
            if (auto o = lk->offline(call)) take(*o);
        } catch (std::exception&) {}
    }
    return {out, err};
}

// ------------------------------------------------------------------ window
using namespace ui;

class QslWindow : public Window {
public:
    QslWindow(App* app, const std::vector<long long>& ids) : app_(app) {
        // one card per station worked, in log order; a station with more contacts than fit continues on another card
        std::map<Str, size_t> where;
        std::vector<std::vector<Row>> groups;
        for (auto id : ids) {
            auto q = app->log->get_qso(id);
            if (!q) continue;
            total_++;
            Str key = u::get(*q, "call") + "|" + u::get(*q, "station_callsign");
            auto it = where.find(key);
            if (it == where.end()) {
                where[key] = groups.size();
                groups.push_back(std::vector<Row>(1, *q));
            } else groups[it->second].push_back(*q);
        }
        for (auto& g : groups) {
            std::stable_sort(g.begin(), g.end(), [](const Row& a, const Row& b) {
                return u::get(a, "qso_date") + u::get(a, "time_on") < u::get(b, "qso_date") + u::get(b, "time_on");
            });
            for (size_t i = 0; i < g.size(); i += QSL_ROWS)
                cards_.push_back(std::vector<Row>(g.begin() + i, g.begin() + std::min(g.size(), i + QSL_ROWS)));
            const Str call = u::get(g[0], "call");
            for (auto& q : g) {   // what the log has, until a lookup finds more
                Str ad = u::get(q, "address"), v = u::get(q, "name");
                size_t p = ad.find(", ");
                if (p != Str::npos) ad.replace(p, 2, "\n");
                if (!ad.empty()) v += "\n" + ad;
                if (v.size() > to_[call].size()) to_[call] = v;
            }
        }
        Settings& s = app->settings;
        picture_path_ = u::get(s, "qsl_picture");
        picture_ = qsl_load_picture(picture_path_, PREVIEW_W, PREVIEW_H);

        create("OpenLogBook - QSL card", 860, 860, app, true, false, 700, 660);
        root.margin = S(10);
        root.col_weight(0, 1);
        root.row_weight(1, 1);
        Grid* nav = root.add_grid(0, 0, EW, 1, 1, {0, 0, 0, S(6)});
        nav->hgap = S(6);
        nav->col_weight(1, 1);
        prev_ = button("< Previous", [this]() { go(-1); });
        nav->add(prev_, 0, 0, button_w("< Previous"), button_h(), W_);
        title_ = label("", f_bold, SS_CENTER | SS_CENTERIMAGE | SS_NOPREFIX);
        nav->add(title_, 0, 1, S(300), button_h(), EW);
        next_ = button("Next >", [this]() { go(1); });
        nav->add(next_, 0, 2, button_w("< Previous"), button_h(), E_);
        canvas_ = label("", nullptr, SS_NOTIFY);
        SetWindowSubclass(canvas_, canvas_proc, 1, (DWORD_PTR)this);
        root.add(canvas_, 1, 0, S(550), S(350), NSEW);

        Grid* f = root.add_grid(2, 0, EW, 1, 1, {0, S(8), 0, 0});
        f->col_weight(1, 1);
        f->col_weight(3, 1);
        auto lab = [&](int r, int c, const Str& t) {
            HWND h = label(t);
            f->add(h, r, c, text_w(t) + S(4), line_h(), W_ | N_, 1, 1, {c ? S(12) : 0, S(6), S(6), 0});
        };
        Pad pd{0, S(2), 0, S(2)};
        lab(0, 0, "Their address");
        to_box_ = memo("");
        f->add(to_box_, 0, 1, edit_w(30), line_h() * 4 + S(8), EW, 1, 1, pd);
        lab(0, 2, "Message");
        msg_ = memo(u::get(s, "qsl_message", "Thank you for the contact. 73!"));
        f->add(msg_, 0, 3, edit_w(30), line_h() * 4 + S(8), EW, 1, 1, pd);
        Grid* lk = f->add_grid(1, 1, W_, 1, 1, pd);
        lk->hgap = S(6);
        qrz_btn_ = button("Get from QRZ", [this]() { look_up(true); });
        lk->add(qrz_btn_, 0, 0, button_w("Get from QRZ"), button_h(), W_);
        HWND my = button("My station...", [this]() { app_->open_settings(0); redraw(); });
        lk->add(my, 0, 1, button_w("My station..."), button_h(), W_);
        logos_btn_ = button("Logos...", [this]() { logo_menu(); });
        lk->add(logos_btn_, 0, 2, button_w("Logos..."), button_h(), W_);
        for (auto& n : u::split(u::get(s, "qsl_logos"), '|')) if (!n.empty()) logos_.push_back(n);
        logo_size_ = (int)std::clamp<long long>(u::to_int(u::get(s, "qsl_logo_size", "1")).value_or(1), 0, 2);
        logo_files_ = qsl_logo_files();
        if (u::get(s, "qsl_logo_order") != "1") {   // before 1.58 they were always in the folder's order: keep that look
            StrVec v;
            for (auto& [name, path] : logo_files_)
                if (std::find(logos_.begin(), logos_.end(), name) != logos_.end()) v.push_back(name);
            for (auto& n : logos_) if (std::find(v.begin(), v.end(), n) == v.end()) v.push_back(n);
            logos_ = v;
        }
        lab(1, 2, "QSL request");
        static const StrVec reqs = {"None", "PSE QSL", "TNX QSL"};
        Str rq = u::get(s, "qsl_request", "PSE QSL");
        req_ = combo(reqs, false, std::find(reqs.begin(), reqs.end(), rq) == reqs.end() ? "PSE QSL" : rq, [this]() { redraw(); });
        f->add(req_, 1, 3, edit_w(12) + S(18), edit_h(), W_, 1, 1, pd);
        lab(2, 0, "Signature");
        sig_ = edit(u::get(s, "qsl_signature"));
        f->add(sig_, 2, 1, edit_w(20), edit_h(), EW, 1, 1, pd);
        lab(2, 2, "Color");
        Str sty = u::get(s, "qsl_style");
        auto& ss = qsl_styles();
        style_ = combo(ss, false, std::find(ss.begin(), ss.end(), sty) == ss.end() ? ss[0] : sty, [this]() { redraw(); });
        f->add(style_, 2, 3, edit_w(16) + S(18), edit_h(), W_, 1, 1, pd);
        lab(3, 0, "Background");
        Grid* pb = f->add_grid(3, 1, W_, 1, 1, pd);
        pb->hgap = S(6);
        HWND ch = button("Choose picture...", [this]() { choose_picture(); });
        pb->add(ch, 0, 0, button_w("Choose picture..."), button_h(), W_);
        nopic_ = button("No picture", [this]() {
            qsl_free_picture(picture_);
            picture_ = nullptr;
            picture_path_.clear();
            picture_changed();
        });
        pb->add(nopic_, 0, 1, button_w("No picture"), button_h(), W_);
        lab(3, 2, "Show picture");
        Grid* fg = f->add_grid(3, 3, EW, 1, 1, pd);
        fg->col_weight(0, 1);
        fade_ = make(TRACKBAR_CLASSW, "", WS_TABSTOP | TBS_HORZ | TBS_NOTICKS);
        SendMessageW(fade_, TBM_SETRANGE, FALSE, MAKELPARAM(0, 100));
        SendMessageW(fade_, TBM_SETPAGESIZE, 0, 10);
        SendMessageW(fade_, TBM_SETPOS, TRUE, (LPARAM)u::to_int(u::get(s, "qsl_show", "20")).value_or(20));
        fg->add(fade_, 0, 0, S(160), button_h(), EW);
        fade_lbl_ = label("", nullptr, SS_CENTERIMAGE | SS_RIGHT);
        fg->add(fade_lbl_, 0, 1, text_w("100 %") + S(6), button_h(), E_);
        const Str tt = "Thank them for the park, summit, WWFF area or tile";
        thanks_ = check(tt, u::get(s, "qsl_thanks", "1") == "1", [this]() { redraw(); });
        f->add(thanks_, 4, 3, text_w(tt) + S(26), edit_h(), W_, 1, 1, pd);
        for (HWND h : {msg_, sig_}) on_command(h, [this](int code) { if (code == EN_CHANGE) redraw(); });
        on_command(to_box_, [this](int code) {
            if (code != EN_CHANGE || filling_) return;
            to_[call()] = u::replace_all(text(to_box_), "\r", "");
            edited_.insert(call());
            redraw();
        });

        Grid* b = root.add_grid(3, 0, EW, 1, 1, {0, S(10), 0, 0});
        b->hgap = S(6);
        int c = 0;
        auto btn = [&](const Str& t, std::function<void()> fn, int st = W_) {
            HWND x = button(t, fn);
            b->add(x, 0, c++, button_w(t), button_h(), st);
        };
        btn("Save image...", [this]() { save_image(); });
        btn("Copy image", [this]() {
            set_text(status_, qsl_copy(hwnd, card(cur_), combo_text(style_), picture_) ? "The card is on the clipboard: paste it anywhere"
                                                                                      : "The clipboard could not be opened");
        });
        btn("Save all...", [this]() { save_all(); });
        if (cards_.size() > 1) {   // applies to the two buttons after it
            Str t = "All " + u::commas((long long)cards_.size()) + " cards";
            all_ = check(t, true);
            b->add(all_, 0, c++, text_w(t) + S(26), button_h(), W_, 1, 1, {S(10), 0, 0, 0});
        }
        btn("Print...", [this]() { print(); });
        btn("Mark QSL sent", [this]() { mark_sent(); });
        status_ = label("", nullptr, SS_CENTERIMAGE | SS_ENDELLIPSIS | SS_NOPREFIX);
        b->col_weight(c, 1);
        b->add(status_, 0, c++, S(120), button_h(), EW);
        btn("Close", [this]() { remember(); close(); }, E_);
        on_close = [this]() { remember(); return true; };
        on_destroy = [this]() { qsl_free_picture(picture_); picture_ = nullptr; };
        picture_changed();
        go(0);
        destroy_later();
        show();
    }
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override {
        if (msg == WM_HSCROLL && fade_ && (HWND)lp == fade_) { fade_changed(); return 0; }
        if (msg == WM_ACTIVATE && canvas_ && LOWORD(wp) != WA_INACTIVE) {   // station settings or logo files may have changed
            logo_files_ = qsl_logo_files();
            redraw();
        }
        return Window::handle(msg, wp, lp);
    }
private:
    static constexpr int PREVIEW_W = 1400, PREVIEW_H = 900;
    App* app_;
    std::vector<std::vector<Row>> cards_;
    std::map<Str, Str> to_;              // name and address by callsign
    std::set<Str> looked_, edited_;      // callsigns looked up / typed over by the user
    size_t cur_ = 0, total_ = 0;
    bool filling_ = false;
    void* picture_ = nullptr;            // reduced copy for the preview
    Str picture_path_;
    HWND canvas_ = nullptr, title_, prev_, next_, to_box_, msg_, sig_, req_, style_, nopic_, status_, qrz_btn_, all_ = nullptr;
    HWND fade_ = nullptr, fade_lbl_, logos_btn_ = nullptr, thanks_ = nullptr;
    StrVec logos_;                                    // chosen logo names, in their order on the card
    int logo_size_ = 1;                               // small, medium, large
    std::vector<std::pair<Str, Str>> logo_files_;     // what the Logos folder has: {name, path}
    StrVec logo_names_;                               // the name of each logo on the card on screen, with its box
    std::vector<QslBox> logo_boxes_;
    Str drag_;                                        // the logo held with the mouse
    bool moving_ = false;                             // it has been moved far enough to count
    int down_x_ = 0;
    float grab_ = 0, drag_x_ = 0;                     // where on the logo it is held; its left edge now
    static constexpr int LOGO_H[] = {120, 165, 225};  // 0.4, 0.55 and 0.75 inch
    void logo_menu() {
        logo_files_ = qsl_logo_files();
        HMENU m = CreatePopupMenu(), sz = CreatePopupMenu();
        for (size_t i = 0; i < logo_files_.size(); i++) {
            bool on = std::find(logos_.begin(), logos_.end(), logo_files_[i].first) != logos_.end();
            AppendMenuW(m, MF_STRING | (on ? MF_CHECKED : 0), 100 + i, u::W(logo_files_[i].first).c_str());
        }
        if (logo_files_.empty()) AppendMenuW(m, MF_STRING | MF_GRAYED, 0, L"No logos yet: put picture files in the Logos folder");
        AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
        static const wchar_t* sizes[] = {L"Small (0.4 in)", L"Medium (0.55 in)", L"Large (0.75 in)"};
        for (int i = 0; i < 3; i++) AppendMenuW(sz, MF_STRING, 90 + i, sizes[i]);
        CheckMenuRadioItem(sz, 90, 92, 90 + logo_size_, MF_BYCOMMAND);
        AppendMenuW(m, MF_POPUP, (UINT_PTR)sz, L"Size");
        AppendMenuW(m, MF_STRING, 80, L"Open the Logos folder");
        RECT r;
        GetWindowRect(logos_btn_, &r);
        int id = TrackPopupMenu(m, TPM_RETURNCMD | TPM_LEFTALIGN | TPM_TOPALIGN, r.left, r.bottom, 0, hwnd, nullptr);
        DestroyMenu(m);
        if (id >= 100 && id < 100 + (int)logo_files_.size()) {
            const Str& n = logo_files_[id - 100].first;
            auto it = std::find(logos_.begin(), logos_.end(), n);
            if (it == logos_.end()) logos_.push_back(n);
            else logos_.erase(it);
        } else if (id >= 90 && id <= 92) logo_size_ = id - 90;
        else if (id == 80) {
            Str d = qsl_logo_dir();
            u::make_dirs(d);
            ShellExecuteW(nullptr, L"open", u::W(d).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            return;
        } else return;
        redraw();
    }

    Str call() { return u::get(cards_[cur_][0], "call"); }
    int shown() { return (int)SendMessageW(fade_, TBM_GETPOS, 0, 0); }
    bool all() { return all_ && checked(all_); }
    QslCard card(size_t i) {
        const auto& g = cards_[i];
        const Row& q = g[0];
        const Settings& s = app_->settings;
        // a value logged the same on every contact of the card, else the station setting
        auto mine = [&](const char* k) {
            Str v = u::get(q, k);
            for (auto& r : g) if (u::get(r, k) != v) v.clear();
            return v.empty() ? u::get(s, k) : v;
        };
        QslCard c;
        c.my_call = u::upper(mine("station_callsign"));
        c.my_lines = u::get(s, "my_name");
        if (!u::get(s, "my_street").empty() || !u::get(s, "my_city").empty())
            c.my_lines += "\n" + u::get(s, "my_street") + "\n" +
                          city_line(u::get(s, "my_city"), u::get(s, "my_state"), u::get(s, "my_zip"));
        StrVec eq;
        if (!mine("my_rig").empty()) eq.push_back("Rig: " + mine("my_rig"));
        if (!mine("my_antenna").empty()) eq.push_back("Antenna: " + mine("my_antenna"));
        c.my_equip = u::join(eq, "\n");
        StrVec info;
        if (!mine("my_gridsquare").empty()) info.push_back("Grid " + mine("my_gridsquare"));
        Str cty = mine("my_cnty"), state = mine("my_state");
        size_t comma = cty.find(',');   // "MI,Macomb"
        if (comma != Str::npos) cty = u::trim(cty.substr(comma + 1));
        auto home = app_->resolver->resolve(c.my_call);
        if (!cty.empty() && home && home->dxcc == "291" && !u::icontains(cty, " co")) cty += " Co.";   // not mistaken for a city
        if (!cty.empty()) info.push_back(state.empty() ? cty : cty + ", " + state);
        else if (!state.empty()) info.push_back(state);
        c.my_info = u::join(info, "  \xC2\xB7  ");
        c.to_call = u::get(q, "call");
        auto t = to_.find(c.to_call);
        if (t != to_.end()) c.to_lines = t->second;
        StrVec parks;
        for (auto& r : g) {
            c.rows.push_back({fmt_date(u::get(r, "qso_date")), fmt_time(u::get(r, "time_on")), fmt_freq(u::get(r, "freq")),
                              u::get(r, "band"), adif_to_display_mode(u::get(r, "mode"), u::get(r, "submode")),
                              u::get(r, "rst_sent"), u::get(r, "rst_rcvd")});
            for (auto k : {"my_pota_ref", "my_sota_ref", "my_wwff_ref"}) {
                Str v = u::get(r, k);
                if (v.find('-') != Str::npos && std::find(parks.begin(), parks.end(), v) == parks.end()) parks.push_back(v);
            }
        }
        StrVec st;
        Str pw = u::get(q, "tx_pwr");
        for (auto& r : g) if (u::get(r, "tx_pwr") != pw) pw.clear();
        if (!pw.empty()) st.push_back("Power: " + pw + " W");
        if (!parks.empty()) st.push_back("From " + u::join(parks, ", "));
        c.station = u::join(st, "   \xC2\xB7   ");
        c.message = u::trim(u::replace_all(text(msg_), "\r", ""));
        if (thanks_ && checked(thanks_)) {
            Str t = thanks_line(g);
            if (!t.empty()) c.message = c.message.empty() ? t : t + "\n" + c.message;
        }
        c.signature = u::trim(text(sig_));
        c.show = shown();
        Str rq = combo_text(req_);
        c.request = rq == "PSE QSL" ? 1 : rq == "TNX QSL" ? 2 : 0;
        for (auto& n : logos_)
            for (auto& [name, path] : logo_files_) if (name == n) c.logos.push_back(path);
        c.logo_h = LOGO_H[logo_size_];
        return c;
    }
    void redraw() { InvalidateRect(canvas_, nullptr, FALSE); }
    // "Thanks for the contact from POTA US-1234 and WWFF KFF-1234!" when they were at a park, summit, WWFF area or tile;
    // "Thanks for contacting me at POTA US-5678!" when I was. Each place once, at most 4 named.
    static Str thanks_line(const std::vector<Row>& g) {
        StrVec theirs, mine;
        auto add = [](StrVec& v, const Str& prog, const Str& refs) {
            for (auto& x : u::split(refs, ',')) {
                Str ref = u::upper(u::trim(x));
                if (ref.empty()) continue;
                Str s = prog + " " + ref;
                if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
            }
        };
        static const std::regex tile("Tiles on the Air ([A-Z]{2}[0-9]{2}[A-Za-z0-9]*)");
        for (auto& q : g) {
            add(theirs, "POTA", u::get(q, "pota_ref"));
            add(theirs, "SOTA", u::get(q, "sota_ref"));
            add(theirs, "WWFF", u::get(q, "wwff_ref"));
            std::smatch m;
            Str cm = u::get(q, "comment");
            if (std::regex_search(cm, m, tile)) add(theirs, "Tiles on the Air", m[1].str());
            add(mine, "POTA", u::get(q, "my_pota_ref"));
            add(mine, "SOTA", u::get(q, "my_sota_ref"));
            add(mine, "WWFF", u::get(q, "my_wwff_ref"));
        }
        auto list = [](StrVec v) {
            if (v.size() > 4) { v.resize(4); v.back() += " and more"; }
            if (v.size() == 1) return v[0];
            Str last = v.back();
            v.pop_back();
            return u::join(v, ", ") + " and " + last;
        };
        StrVec out;
        if (!theirs.empty()) out.push_back("Thanks for the contact from " + list(theirs) + "!");
        if (!mine.empty()) out.push_back("Thanks for contacting me at " + list(mine) + "!");
        return u::join(out, "\n");
    }
    void go(int d) {
        long n = (long)cards_.size(), i = std::max(0L, std::min(n - 1, (long)cur_ + d));
        cur_ = (size_t)i;
        const auto& g = cards_[cur_];
        set_text(title_, call() + "  -  " + std::to_string(g.size()) + (g.size() == 1 ? " contact" : " contacts") +
                             (n > 1 ? "  -  card " + u::commas(i + 1) + " of " + u::commas(n) + "   (" +
                                          u::commas((long long)total_) + " contacts highlighted)" : Str()));
        ui::enable(prev_, i > 0);
        ui::enable(next_, i + 1 < n);
        show_to();
        redraw();
        look_up(false);
    }
    void show_to() {
        filling_ = true;
        set_text(to_box_, u::replace_all(to_[call()], "\n", "\r\n"));
        filling_ = false;
    }
    void fade_changed() {
        set_text(fade_lbl_, std::to_string(shown()) + " %");
        redraw();
        UpdateWindow(canvas_);
    }
    void picture_changed() {
        ui::enable(nopic_, picture_ != nullptr);
        ui::enable(fade_, picture_ != nullptr);
        fade_changed();
    }
    // ---------------------------------------------------------------- their name and address
    bool qrz_allowed() {
        return app_->qrz && lookup_on(app_->settings, "qrz");
    }
    void apply(const Str& call, const Row& r) {
        looked_.insert(call);
        if (edited_.count(call) || (u::get(r, "name").empty() && u::get(r, "street").empty())) return;
        Str v = u::get(r, "name");
        if (!u::get(r, "street").empty()) {
            v += "\n" + r.at("street") + "\n" + city_line(u::get(r, "city"), u::get(r, "state"), u::get(r, "zip"));
            auto a = app_->resolver->resolve(call), b = app_->resolver->resolve(u::get(app_->settings, "station_callsign"));
            if (!(a && b && a->dxcc == b->dxcc) && !u::get(r, "country").empty()) v += "\n" + r.at("country");
        } else {   // name only: keep an address the log already has
            size_t p = to_[call].find('\n');
            if (p != Str::npos) v += to_[call].substr(p);
        }
        to_[call] = u::trim(v);
    }
    void look_up(bool asked) {   // asked = the button: always QRZ, and replaces typed text
        const Str c = call();
        if (!asked && (looked_.count(c) || edited_.count(c))) return;
        if (asked && !app_->qrz) {
            warn(this, "Enter your QRZ username and password in Settings > Online Data first.");
            return;
        }
        if (asked) edited_.erase(c);
        looked_.insert(c);
        bool use = asked || qrz_allowed();
        auto qrz = app_->qrz;
        App* app = app_;
        HWND me = hwnd;
        if (use) set_text(status_, "Looking up " + c + " on QRZ...");
        run_bg<std::pair<Row, Str>>(
            [app, c, qrz, use]() { return qsl_address_lookup(app, c, qrz, use); },
            [this, me, c, use](std::pair<Row, Str> r) {
                if (!IsWindow(me)) return;
                apply(c, r.first);
                if (c != call()) return;
                if (use) set_text(status_, !r.second.empty() ? r.second : u::get(r.first, "street").empty() ? "QRZ has no address for " + c : Str());
                show_to();
                redraw();
            });
    }
    // Looks up every station not looked up yet, then runs `then` (not when cancelled).
    void look_up_all(std::function<void()> then) {
        StrVec calls;
        std::set<Str> seen;
        for (auto& g : cards_) {
            Str c = u::get(g[0], "call");
            if (!looked_.count(c) && !edited_.count(c) && seen.insert(c).second) calls.push_back(c);
        }
        if (calls.empty()) { then(); return; }
        auto* dlg = new ProgressDialog(this, "Looking up names and addresses");
        auto qrz = app_->qrz;
        const bool allowed = qrz_allowed();
        App* app = app_;
        struct R { std::vector<std::pair<Str, Row>> found; Str err; bool cancelled = false; };
        run_bg<R>(
            [dlg, calls, qrz, allowed, app]() {
                R r;
                int failed = 0;
                for (size_t i = 0; i < calls.size(); i++) {
                    if (dlg->cancel) { r.cancelled = true; break; }
                    size_t n = i + 1, t = calls.size();
                    post([dlg, n, t]() { dlg->set_progress((int64_t)n, (int64_t)t); });
                    // three failures in a row: QRZ is not answering, take the rest from the offline callbook
                    auto x = qsl_address_lookup(app, calls[i], qrz, allowed && failed < 3);
                    if (u::starts(x.second, "QRZ:")) { r.err = x.second; failed++; }
                    else if (failed < 3) failed = 0;
                    r.found.push_back({calls[i], x.first});
                }
                return r;
            },
            [this, dlg, then](R r) {
                dlg->finish();
                for (auto& [c, row] : r.found) apply(c, row);
                show_to();
                redraw();
                if (r.cancelled) { set_text(status_, "Cancelled"); return; }
                if (!r.err.empty() && !ask(this, "Some addresses could not be read from QRZ.\n\n" + r.err + "\n\nContinue anyway?")) return;
                then();
            });
    }
    // ---------------------------------------------------------------- preview
    static RECT card_area(const RECT& r) {   // the card in the preview; empty if there is no room
        int w = r.right, h = r.bottom;
        int cw = std::min(w - 2, (int)((double)(h - 2) * QSL_W / QSL_H)), ch = (int)std::lround((double)cw * QSL_H / QSL_W);
        if (cw < 50) return RECT{};
        int x = (w - cw) / 2, y = (h - ch) / 2;
        return RECT{x, y, x + cw, y + ch};
    }
    // ---------------------------------------------------------------- moving the logos with the mouse
    bool card_point(int mx, int my, float& x, float& y) {   // preview pixels to card units
        RECT r;
        GetClientRect(canvas_, &r);
        RECT a = card_area(r);
        if (a.right <= a.left) return false;
        float k = (float)QSL_W / (float)(a.right - a.left);
        x = (float)(mx - a.left) * k;
        y = (float)(my - a.top) * k;
        return true;
    }
    int logo_at(int mx, int my) {
        float x, y;
        if (!card_point(mx, my, x, y)) return -1;
        for (size_t i = 0; i < logo_boxes_.size() && i < logo_names_.size(); i++) {
            const QslBox& b = logo_boxes_[i];
            if (b.w > 0 && x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return (int)i;
        }
        return -1;
    }
    void logo_down(int mx, int my) {
        int i = logo_at(mx, my);
        float x, y;
        if (i < 0 || !card_point(mx, my, x, y)) return;
        drag_ = logo_names_[(size_t)i];
        moving_ = false;
        down_x_ = mx;
        grab_ = x - logo_boxes_[(size_t)i].x;
        drag_x_ = logo_boxes_[(size_t)i].x;
        SetCapture(canvas_);
    }
    void logo_move(int mx, int my) {
        float x, y;
        if (drag_.empty() || !card_point(mx, my, x, y)) return;
        if (!moving_ && std::abs(mx - down_x_) < GetSystemMetrics(SM_CXDRAG)) return;
        moving_ = true;
        // the logos drawn, in order, without the held one
        std::vector<std::pair<Str, float>> rest;
        float held = 0, left = 1e9f, right = 0;
        for (size_t i = 0; i < logo_boxes_.size() && i < logo_names_.size(); i++) {
            const QslBox& b = logo_boxes_[i];
            if (b.w <= 0) continue;
            left = std::min(left, b.x);
            right = std::max(right, b.x + b.w);
            if (logo_names_[i] == drag_) held = b.w;
            else rest.push_back({logo_names_[i], b.w});
        }
        if (held <= 0) return;
        drag_x_ = std::max(left, std::min(right - held, x - grab_));
        // its place is the one nearest to where it is held: before rest[slot]
        float gap = rest.empty() ? 0.f : (right - left - held), at = left, best = 1e9f;
        for (auto& p : rest) gap -= p.second;
        if (!rest.empty()) gap /= (float)rest.size();
        size_t slot = 0;
        for (size_t i = 0; i <= rest.size(); i++) {
            float d = std::fabs(at - drag_x_);
            if (d < best) { best = d; slot = i; }
            if (i < rest.size()) at += rest[i].second + gap;
        }
        StrVec v;
        for (size_t i = 0; i <= rest.size(); i++) {
            if (i == slot) v.push_back(drag_);
            if (i < rest.size()) v.push_back(rest[i].first);
        }
        // the chosen logos that are not on the card (their file is gone) keep their places
        size_t k = 0;
        for (auto& n : logos_) if (std::find(v.begin(), v.end(), n) != v.end() && k < v.size()) n = v[k++];
        redraw();
        UpdateWindow(canvas_);
    }
    void logo_up() {
        if (drag_.empty()) return;
        drag_.clear();
        moving_ = false;
        if (GetCapture() == canvas_) ReleaseCapture();
        redraw();
    }
    void paint(HDC dc, RECT r) {
        FillRect(dc, &r, brush(theme.bg));
        RECT a = card_area(r);
        if (a.right <= a.left) return;
        QslCard c = card(cur_);
        logo_names_.clear();
        for (auto& n : logos_)
            for (auto& f : logo_files_) if (f.first == n) logo_names_.push_back(n);
        logo_boxes_.clear();
        c.logo_boxes = &logo_boxes_;
        if (moving_) {
            auto it = std::find(logo_names_.begin(), logo_names_.end(), drag_);
            if (it != logo_names_.end()) { c.drag_logo = (int)(it - logo_names_.begin()); c.drag_x = drag_x_; }
        }
        qsl_paint(dc, a, c, combo_text(style_), picture_);
        InflateRect(&a, 1, 1);
        FrameRect(dc, &a, brush(RGB(0x80, 0x80, 0x80)));
    }
    static LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR self) {
        switch (m) {
            case WM_ERASEBKGND: return 1;
            case WM_SIZE: InvalidateRect(h, nullptr, FALSE); break;
            case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: ((QslWindow*)self)->logo_down((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
            case WM_MOUSEMOVE: ((QslWindow*)self)->logo_move((short)LOWORD(lp), (short)HIWORD(lp)); return 0;
            case WM_LBUTTONUP: case WM_CAPTURECHANGED: ((QslWindow*)self)->logo_up(); return 0;
            case WM_SETCURSOR: {   // a hand over a logo
                POINT p;
                GetCursorPos(&p);
                ScreenToClient(h, &p);
                if (((QslWindow*)self)->logo_at(p.x, p.y) < 0) break;
                SetCursor(LoadCursor(nullptr, IDC_HAND));
                return TRUE;
            }
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(h, &ps);
                RECT r;
                GetClientRect(h, &r);
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bm = CreateCompatibleBitmap(dc, std::max<int>(1, r.right), std::max<int>(1, r.bottom));
                HGDIOBJ old = SelectObject(mem, bm);
                ((QslWindow*)self)->paint(mem, r);
                BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, old);
                DeleteObject(bm);
                DeleteDC(mem);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_NCDESTROY: RemoveWindowSubclass(h, canvas_proc, 1); break;
        }
        return DefSubclassProc(h, m, wp, lp);
    }
    void choose_picture() {
        size_t cut = picture_path_.find_last_of("\\/");
        Str p = open_file(this, "Choose a background picture", "Pictures|*.jpg;*.jpeg;*.png;*.bmp;*.gif;*.tif|All|*.*",
                          cut == Str::npos ? Str() : picture_path_.substr(0, cut));
        if (p.empty()) return;
        void* pic = qsl_load_picture(p, PREVIEW_W, PREVIEW_H);
        if (!pic) { warn(this, "That file could not be read as a picture:\n" + p); return; }
        qsl_free_picture(picture_);
        picture_ = pic;
        picture_path_ = p;
        picture_changed();
    }
    // ---------------------------------------------------------------- output
    std::vector<QslCard> chosen() {
        std::vector<QslCard> v;
        if (all()) for (size_t i = 0; i < cards_.size(); i++) v.push_back(card(i));
        else v.push_back(card(cur_));
        return v;
    }
    static Str file_stem(const QslCard& c) {
        Str d;
        for (char ch : c.rows[0][0]) if (ch != '-') d += ch;
        return "QSL_" + u::replace_all(c.to_call, "/", "-") + "_" + d;
    }
    void save_image() {
        Str p = save_file(this, "Save QSL card", "PNG image|*.png|JPEG image|*.jpg", ".png", file_stem(card(cur_)) + ".png");
        if (!p.empty()) save_to({card(cur_)}, StrVec(1, p));
    }
    void save_all() {
        Str dir = pick_folder(this, "Choose a folder for the card images");
        if (dir.empty()) return;
        look_up_all([this, dir]() {
            std::vector<QslCard> v;
            for (size_t i = 0; i < cards_.size(); i++) v.push_back(card(i));
            StrVec paths;
            std::set<Str> used;
            for (auto& c : v) {   // never overwrite an earlier image
                Str stem = file_stem(c), p = u::path_join(dir, stem + ".png");
                for (int n = 2; used.count(p) || u::file_exists(p); n++) p = u::path_join(dir, stem + "_" + std::to_string(n) + ".png");
                used.insert(p);
                paths.push_back(p);
            }
            save_to(v, paths);
        });
    }
    void save_to(std::vector<QslCard> v, StrVec paths) {
        auto* dlg = new ProgressDialog(this, "Saving QSL cards");
        Str style = combo_text(style_), pic = picture_ ? picture_path_ : Str();
        struct R { size_t ok = 0; Str bad; };
        run_bg<R>(
            [dlg, v, paths, style, pic]() {
                R r;
                void* p = qsl_load_picture(pic);
                for (size_t i = 0; i < v.size() && !dlg->cancel; i++) {
                    size_t n = i + 1, t = v.size();
                    post([dlg, n, t]() { dlg->set_progress((int64_t)n, (int64_t)t); });
                    if (qsl_save(v[i], style, p, paths[i])) r.ok++;
                    else { r.bad = paths[i]; break; }
                }
                qsl_free_picture(p);
                return r;
            },
            [this, dlg, v, paths](R r) {
                dlg->finish();
                set_text(status_, v.size() == 1 && r.ok ? "Saved " + paths[0]
                                                        : "Saved " + u::commas((long long)r.ok) + " of " + u::commas((long long)v.size()) + " cards");
                if (!r.bad.empty()) error(this, "Could not save " + r.bad);
            });
    }
    void print() {
        if (all()) look_up_all([this]() { print_now(); });
        else print_now();
    }
    void print_now() {
        auto v = chosen();
        if (v.size() > 20 && !ask(this, "Print " + u::commas((long long)v.size()) + " QSL cards?")) return;
        PRINTDLGW pd{};
        pd.lStructSize = sizeof pd;
        pd.hwndOwner = hwnd;
        pd.Flags = PD_RETURNDC | PD_NOSELECTION | PD_NOPAGENUMS | PD_USEDEVMODECOPIESANDCOLLATE;
        BOOL ok = PrintDlgW(&pd);
        if (pd.hDevMode) GlobalFree(pd.hDevMode);
        if (pd.hDevNames) GlobalFree(pd.hDevNames);
        if (!ok || !pd.hDC) {
            if (!ok && CommDlgExtendedError()) error(this, "No printer is available.");
            return;
        }
        auto* dlg = new ProgressDialog(this, "Printing QSL cards");
        HDC dc = pd.hDC;
        Str style = combo_text(style_), pic = picture_ ? picture_path_ : Str();
        run_bg<bool>(
            [dlg, dc, v, style, pic]() {
                void* p = qsl_load_picture(pic);
                size_t t = v.size();
                bool done = qsl_print(dc, v, style, p, "", [dlg, t](size_t i) {
                    post([dlg, i, t]() { dlg->set_progress((int64_t)i + 1, (int64_t)t); });
                    return !dlg->cancel;
                });
                qsl_free_picture(p);
                DeleteDC(dc);
                return done;
            },
            [this, dlg](bool done) {
                dlg->finish();
                set_text(status_, done ? "Sent to the printer" : "Printing was cancelled or failed");
            });
    }
    void mark_sent() {
        std::vector<size_t> which;
        if (all()) for (size_t i = 0; i < cards_.size(); i++) which.push_back(i);
        else which.push_back(cur_);
        size_t n = 0;
        for (auto i : which) n += cards_[i].size();
        if (which.size() > 1 && !ask(this, "Mark " + u::commas((long long)n) + " contacts on " + u::commas((long long)which.size()) +
                                               " cards as QSL sent?")) return;
        Row upd = {{"qsl_sent", "Y"}, {"qslsdate", u::utc_str("%Y%m%d")}};
        std::vector<long long> ids;
        for (auto i : which)
            for (auto& q : cards_[i]) ids.push_back(u::to_int(u::get(q, "id")).value_or(0));
        undo::save(app_->log->cfg->conn(), *app_->log, "log", "mark QSL sent (" + std::to_string(ids.size()) + ")", ids, false, {"qsl_sent", "qslsdate"});
        app_->undo_changed();
        for (auto i : which)
            for (auto& q : cards_[i]) app_->log->update_qso(u::to_int(u::get(q, "id")).value_or(0), upd);
        app_->refresh_log();
        set_text(status_, "Marked " + u::commas((long long)n) + (n == 1 ? " contact" : " contacts") + " as QSL sent");
    }
    void remember() {   // keep the card texts and look for next time
        Settings v = {{"qsl_message", u::trim(u::replace_all(text(msg_), "\r", ""))}, {"qsl_signature", u::trim(text(sig_))},
                      {"qsl_request", combo_text(req_)}, {"qsl_style", combo_text(style_)}, {"qsl_picture", picture_path_},
                      {"qsl_show", std::to_string(shown())}, {"qsl_logos", u::join(logos_, "|")}, {"qsl_logo_order", "1"},
                      {"qsl_logo_size", std::to_string(logo_size_)}, {"qsl_thanks", checked(thanks_) ? "1" : "0"}};
        for (auto& [k, x] : v) app_->settings[k] = x;
        app_->log->set_settings(v);
    }
};

void open_qsl_card(App* app, std::vector<long long> ids) {
    if (ids.empty()) {
        ui::info(app, "Highlight one or more contacts in the log first (Ctrl+click or Shift+click to pick several).");
        return;
    }
    new QslWindow(app, ids);
}
