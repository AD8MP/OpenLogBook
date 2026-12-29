#pragma once
// A small PDF writer: Letter pages, the standard Helvetica / Symbol fonts and JPEG pictures. Used by RF Exposure and Net Logs.
#include "util.h"
#include <vector>
const short HELV[95] = {278, 278, 355, 556, 556, 889, 667, 191, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
                        556, 556, 278, 278, 584, 584, 584, 556, 1015, 667, 667, 722, 722, 667, 611, 778, 722, 278, 500, 667, 556, 833, 722, 778,
                        667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 278, 278, 278, 469, 556, 333, 556, 556, 500, 556, 556, 278, 556,
                        556, 222, 222, 500, 222, 833, 556, 556, 556, 556, 333, 500, 278, 556, 500, 722, 500, 500, 500, 334, 260, 334, 584};
const short HELVB[95] = {278, 333, 474, 556, 556, 889, 722, 238, 333, 333, 389, 584, 278, 333, 278, 278, 556, 556, 556, 556, 556, 556, 556, 556,
                         556, 556, 333, 333, 584, 584, 584, 611, 975, 722, 722, 722, 722, 667, 611, 778, 722, 278, 556, 722, 611, 833, 722, 778,
                         667, 778, 722, 667, 611, 722, 667, 944, 667, 667, 611, 333, 278, 333, 584, 556, 333, 556, 611, 556, 611, 556, 333, 611,
                         611, 278, 278, 556, 278, 889, 611, 611, 611, 611, 389, 556, 333, 611, 556, 778, 556, 556, 500, 389, 280, 389, 584};
// UTF-8 to the PDF's WinAnsi characters
inline Str winansi(const Str& s) {
    Str o;
    std::wstring w = u::W(s);
    for (wchar_t c : w) {
        if (c < 0x80) o += (char)c;
        else if (c >= 0xA0 && c <= 0xFF) o += (char)c;
        else if (c == 0x2013) o += (char)0x96;
        else if (c == 0x2014) o += (char)0x97;
        else if (c == 0x2022) o += (char)0x95;
        else if (c == 0x2019) o += '\'';
        else if (c == 0x2264) o += "<=";
        else if (c == 0x2265) o += ">=";
        else o += '?';
    }
    return o;
}
enum PF { HV = 1, HB = 2, SYM = 3, HI = 4 };
inline double text_width(const Str& ansi, int font, double size) {
    double w = 0;
    for (unsigned char c : ansi) {
        if (font == SYM) w += 550;
        else if (c >= 32 && c < 127) w += (font == HB ? HELVB : HELV)[c - 32];
        else w += 556;
    }
    return w * size / 1000;
}
struct PdfImage { Str jpeg; int w = 0, h = 0, comps = 3; };
inline bool jpeg_size(const Str& j, int& w, int& h, int& comps) {
    size_t i = 2;
    while (i + 9 < j.size()) {
        if ((unsigned char)j[i] != 0xFF) { i++; continue; }
        unsigned char m = (unsigned char)j[i + 1];
        int len = ((unsigned char)j[i + 2] << 8) | (unsigned char)j[i + 3];
        if ((m >= 0xC0 && m <= 0xC3) || (m >= 0xC5 && m <= 0xC7) || (m >= 0xC9 && m <= 0xCB) || (m >= 0xCD && m <= 0xCF)) {
            h = ((unsigned char)j[i + 5] << 8) | (unsigned char)j[i + 6];
            w = ((unsigned char)j[i + 7] << 8) | (unsigned char)j[i + 8];
            comps = (unsigned char)j[i + 9];
            return w > 0 && h > 0;
        }
        i += 2 + len;
    }
    return false;
}
class Pdf {
public:
    static constexpr double W = 612, H = 792, M = 54;   // Letter, 3/4 in. margins
    double y = M;                                       // from the top of the page
    void new_page() {
        flush();
        open_ = true;
        y = M;
    }
    void flush_page() { flush(); y = M; }   // the next text starts a new page
    void need(double h) { if (!open_ || y + h > H - M - 14) new_page(); }
    // plain text; "{S}" switches to the Symbol font and "{/}" back (for the square root and pi)
    double text(double x, double yy, const Str& s, double size, int font = HV) {
        double cx = x;
        int f = font;
        size_t i = 0;
        while (i < s.size()) {
            size_t a = s.find('{', i);
            Str part = s.substr(i, a == Str::npos ? Str::npos : a - i);
            if (!part.empty()) {
                Str an = f == SYM ? part : winansi(part);
                put(u::fmt("BT /F%d %.2f Tf %.2f %.2f Td (%s) Tj ET\n", f, size, cx, H - yy, esc(an).c_str()));
                cx += text_width(an, f, size);
            }
            if (a == Str::npos) break;
            size_t b = s.find('}', a);
            Str tag = s.substr(a + 1, b - a - 1);
            f = tag == "S" ? SYM : tag == "B" ? HB : tag == "I" ? HI : font;
            i = b + 1;
        }
        return cx - x;
    }
    double width(const Str& s, double size, int font = HV) { return text_width(winansi(s), font, size); }
    // a paragraph, wrapped at the margins; returns its height
    void para(const Str& s, double size = 10, int font = HV, double indent = 0) {
        double maxw = W - 2 * M - indent, lh = size * 1.3;
        StrVec words = u::split(s, ' ', true);
        Str line;
        auto out = [&]() { need(lh); text(M + indent, y + size, line, size, font); y += lh; line.clear(); };
        for (auto& w : words) {
            Str t = line.empty() ? w : line + " " + w;
            if (width(t, size, font) > maxw && !line.empty()) { out(); line = w; }
            else line = t;
        }
        if (!line.empty()) out();
        y += size * 0.35;
    }
    void heading(const Str& s, double size = 13) {
        need(size * 3 + 60);   // never alone at the bottom of a page
        y += size * 0.6;
        text(M, y + size, s, size, HB);
        y += size * 1.5;
    }
    void color(double r, double g, double b, bool fill) { put(u::fmt("%.3f %.3f %.3f %s\n", r, g, b, fill ? "rg" : "RG")); }
    void line(double x0, double y0, double x1, double y1, double wdt = 0.5, bool dashed = false) {
        put(u::fmt("%.2f w %s%.2f %.2f m %.2f %.2f l S [] 0 d\n", wdt, dashed ? "[4 3] 0 d " : "", x0, H - y0, x1, H - y1));
    }
    void rect(double x, double yy, double w, double h, bool fill, double wdt = 0.5) {
        put(u::fmt("%.2f w %.2f %.2f %.2f %.2f re %s\n", wdt, x, H - yy - h, w, h, fill ? "f" : "S"));
    }
    void circle(double cx, double cy, double r, bool fill, double wdt = 1, bool dashed = false) {
        const double k = 0.5523 * r;
        double Y = H - cy;
        Str d = dashed ? "[5 3] 0 d " : "";
        put(u::fmt("%.2f w %s%.2f %.2f m %.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c "
                   "%.2f %.2f %.2f %.2f %.2f %.2f c %.2f %.2f %.2f %.2f %.2f %.2f c %s [] 0 d\n",
                   wdt, d.c_str(), cx + r, Y, cx + r, Y + k, cx + k, Y + r, cx, Y + r, cx - k, Y + r, cx - r, Y + k, cx - r, Y,
                   cx - r, Y - k, cx - k, Y - r, cx, Y - r, cx + k, Y - r, cx + r, Y - k, cx + r, Y, fill ? "f" : "S"));
    }
    void clip(double x, double yy, double w, double h) { put(u::fmt("q %.2f %.2f %.2f %.2f re W n\n", x, H - yy - h, w, h)); }
    void unclip() { put("Q\n"); }
    int add_image(const Str& jpeg) {
        PdfImage im;
        im.jpeg = jpeg;
        if (!jpeg_size(jpeg, im.w, im.h, im.comps)) return -1;
        images_.push_back(im);
        return (int)images_.size() - 1;
    }
    void image(int i, double x, double yy, double w, double h) {
        put(u::fmt("q %.2f 0 0 %.2f %.2f %.2f cm /Im%d Do Q\n", w, h, x, H - yy - h, i));
    }
    void footer(const Str& left) { footer_ = left; }
    Str build() {
        flush();
        std::vector<Str> objs;   // objects 1..n
        int n_fonts = 4;
        int first_img = 3 + n_fonts;
        int first_page = first_img + (int)images_.size();
        int np = (int)pages_.size();
        Str kids;
        for (int i = 0; i < np; i++) kids += std::to_string(first_page + i * 2) + " 0 R ";
        objs.push_back("<< /Type /Catalog /Pages 2 0 R >>");
        objs.push_back("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(np) + " >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Bold /Encoding /WinAnsiEncoding >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Symbol >>");
        objs.push_back("<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica-Oblique /Encoding /WinAnsiEncoding >>");
        Str xo;
        for (size_t i = 0; i < images_.size(); i++) {
            auto& im = images_[i];
            objs.push_back(u::fmt("<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /%s /BitsPerComponent 8 "
                                  "/Filter /DCTDecode /Length %llu >>\nstream\n", im.w, im.h, im.comps == 1 ? "DeviceGray" : "DeviceRGB",
                                  (unsigned long long)im.jpeg.size()) + im.jpeg + "\nendstream");
            xo += u::fmt("/Im%d %d 0 R ", (int)i, first_img + (int)i);
        }
        Str res = "<< /Font << /F1 3 0 R /F2 4 0 R /F3 5 0 R /F4 6 0 R >> /XObject << " + xo + ">> >>";
        for (int i = 0; i < np; i++) {
            Str c = pages_[i];
            objs.push_back(u::fmt("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 612 792] /Resources %s /Contents %d 0 R >>", res.c_str(),
                                  first_page + i * 2 + 1));
            objs.push_back(u::fmt("<< /Length %llu >>\nstream\n", (unsigned long long)c.size()) + c + "\nendstream");
        }
        Str out = "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n";
        std::vector<size_t> off;
        for (size_t i = 0; i < objs.size(); i++) {
            off.push_back(out.size());
            out += std::to_string(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
        }
        size_t xref = out.size();
        out += u::fmt("xref\n0 %d\n0000000000 65535 f \n", (int)objs.size() + 1);
        for (size_t o : off) out += u::fmt("%010llu 00000 n \n", (unsigned long long)o);
        out += u::fmt("trailer\n<< /Size %d /Root 1 0 R >>\nstartxref\n%llu\n%%%%EOF\n", (int)objs.size() + 1, (unsigned long long)xref);
        return out;
    }
private:
    std::vector<Str> pages_;
    Str cur_, footer_;
    bool open_ = false;
    std::vector<PdfImage> images_;
    void put(const Str& s) {
        if (!open_) { open_ = true; y = y < M ? M : y; }
        cur_ += s;
    }
    void flush() {
        if (!open_) return;
        int n = (int)pages_.size() + 1;
        Str c = cur_;
        cur_.clear();
        // page footer
        Str f = u::fmt("BT /F1 8 Tf %.2f %.2f Td (%s) Tj ET\n", M, 30.0, esc(winansi(footer_)).c_str());
        Str pn = "Page " + std::to_string(n);
        f += u::fmt("BT /F1 8 Tf %.2f %.2f Td (%s) Tj ET\n", W - M - text_width(pn, HV, 8), 30.0, pn.c_str());
        pages_.push_back(c + "0 0 0 rg 0 0 0 RG\n" + f);
        open_ = false;
    }
    static Str esc(const Str& s) {
        Str o;
        for (char c : s) {
            if (c == '(' || c == ')' || c == '\\') o += '\\';
            o += c;
        }
        return o;
    }
};
