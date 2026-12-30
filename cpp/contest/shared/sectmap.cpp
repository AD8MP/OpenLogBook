// ARRL / RAC section map and checklist (see sectmap.h).
#include "sectmap.h"
#include <objidl.h>
#include <gdiplus.h>
#include <cmath>
#include <algorithm>

using namespace Gdiplus;
namespace sectmap {
namespace {
const double PI = 3.14159265358979323846;
struct Box { double x0, y0, x1, y1; };   // lon/lat
using Ring = std::vector<std::pair<float, float>>;

// ---------------------------------------------------------------- what each section is made of
struct Def { Str code; StrVec features; std::vector<Box> clips; };   // no clips = whole features
std::vector<Def> own_areas;   // use_areas
bool own_north = false;
const std::vector<Def>& defs() {
    if (!own_areas.empty()) return own_areas;
    static const std::vector<Def> v = {
        {"AL", {"Alabama"}, {}}, {"AK", {"Alaska"}, {}}, {"AZ", {"Arizona"}, {}}, {"AR", {"Arkansas"}, {}},
        {"CO", {"Colorado"}, {}}, {"CT", {"Connecticut"}, {}}, {"DE", {"Delaware"}, {}}, {"GA", {"Georgia"}, {}},
        {"ID", {"Idaho"}, {}}, {"IL", {"Illinois"}, {}}, {"IN", {"Indiana"}, {}}, {"IA", {"Iowa"}, {}}, {"KS", {"Kansas"}, {}},
        {"KY", {"Kentucky"}, {}}, {"LA", {"Louisiana"}, {}}, {"ME", {"Maine"}, {}}, {"MI", {"Michigan"}, {}},
        {"MN", {"Minnesota"}, {}}, {"MS", {"Mississippi"}, {}}, {"MO", {"Missouri"}, {}}, {"MT", {"Montana"}, {}},
        {"NE", {"Nebraska"}, {}}, {"NV", {"Nevada"}, {}}, {"NH", {"New Hampshire"}, {}}, {"NM", {"New Mexico"}, {}},
        {"NC", {"North Carolina"}, {}}, {"ND", {"North Dakota"}, {}}, {"OH", {"Ohio"}, {}}, {"OK", {"Oklahoma"}, {}},
        {"OR", {"Oregon"}, {}}, {"RI", {"Rhode Island"}, {}}, {"SC", {"South Carolina"}, {}}, {"SD", {"South Dakota"}, {}},
        {"TN", {"Tennessee"}, {}}, {"UT", {"Utah"}, {}}, {"VT", {"Vermont"}, {}}, {"VA", {"Virginia"}, {}},
        {"WV", {"West Virginia"}, {}}, {"WI", {"Wisconsin"}, {}}, {"WY", {"Wyoming"}, {}}, {"PAC", {"Hawaii"}, {}},
        {"MDC", {"Maryland", "District of Columbia"}, {}}, {"PR", {"Puerto Rico"}, {}}, {"VI", {"U.S. Virgin Is."}, {}},
        {"MX", {"Mexico"}, {}},
        // divided states (approximate lines)
        {"EPA", {"Pennsylvania"}, {{-77.75, 38, -73, 43}}}, {"WPA", {"Pennsylvania"}, {{-81, 38, -77.75, 43}}},
        {"EMA", {"Massachusetts"}, {{-71.55, 40, -69, 43.5}}}, {"WMA", {"Massachusetts"}, {{-74, 40, -71.55, 43.5}}},
        {"NNJ", {"New Jersey"}, {{-76, 40.27, -73, 42}, {-74.55, 40.1, -73, 40.27}}},
        {"SNJ", {"New Jersey"}, {{-76, 38, -73, 40.1}, {-76, 40.1, -74.55, 40.27}}},
        {"NLI", {"New York"}, {{-74.27, 40.4, -71, 40.92}}},
        {"WNY", {"New York"}, {{-80.5, 40, -75.4, 43.15}, {-80.5, 43.15, -76.25, 46}}},
        {"NNY", {"New York"}, {{-76.25, 43.15, -74.25, 46}, {-74.25, 43.8, -71, 46}, {-75.0, 42.7, -74.25, 43.15}}},
        {"ENY", {"New York"}, {{-75.4, 40.92, -71, 42.7}, {-75.4, 40, -74.27, 40.92}, {-75.4, 42.7, -75.0, 43.15}, {-74.25, 42.7, -71, 43.8}}},
        {"EWA", {"Washington"}, {{-120.75, 44, -115, 50}}}, {"WWA", {"Washington"}, {{-125, 44, -120.75, 50}}},
        {"NFL", {"Florida"}, {{-88, 28.75, -79, 31.5}}}, {"WCF", {"Florida"}, {{-88, 26.3, -81.35, 28.75}}},
        {"SFL", {"Florida"}, {{-81.35, 24, -79, 28.75}, {-88, 24, -81.35, 26.3}}},
        {"WTX", {"Texas"}, {{-107, 29.5, -99.6, 37}, {-107, 25, -100.6, 29.5}}},
        {"STX", {"Texas"}, {{-100.6, 25, -99.6, 29.5}, {-99.6, 25, -93, 31.2}}}, {"NTX", {"Texas"}, {{-99.6, 31.2, -93, 37}}},
        {"SDG", {"California"}, {{-125, 32, -114, 33.45}}}, {"ORG", {"California"}, {{-117.67, 33.45, -114, 35.8}}},
        {"LAX", {"California"}, {{-118.95, 33.45, -117.67, 34.82}}}, {"SB", {"California"}, {{-125, 33.45, -118.95, 35.8}}},
        {"SJV", {"California"}, {{-121.2, 35.8, -114, 37.45}, {-121.55, 37.45, -114, 38.3}, {-118.95, 34.82, -117.67, 35.8}}},
        {"SCV", {"California"}, {{-125, 35.8, -121.2, 37.45}, {-125, 37.45, -122.45, 37.55}}},
        {"EB", {"California"}, {{-122.45, 37.45, -121.55, 38.6}}}, {"SF", {"California"}, {{-125, 37.55, -122.45, 43}}},
        {"SV", {"California"}, {{-122.45, 38.6, -114, 43}, {-121.55, 38.3, -114, 38.6}}},
        // Canada (cut at 63 N so the far north does not take over the map)
        {"AB", {"Alberta"}, {{-180, 0, 0, 63}}}, {"BC", {"British Columbia"}, {{-180, 0, 0, 63}}},
        {"MB", {"Manitoba"}, {{-180, 0, 0, 63}}}, {"NB", {"New Brunswick"}, {}}, {"NL", {"Newfoundland and Labrador"}, {{-180, 0, 0, 63}}},
        {"NS", {"Nova Scotia"}, {}}, {"PE", {"Prince Edward Island"}, {}}, {"QC", {"Quebec"}, {{-180, 0, 0, 63}}},
        {"SK", {"Saskatchewan"}, {{-180, 0, 0, 63}}}, {"YT", {"Yukon"}, {{-180, 0, 0, 63}}},
        {"TER", {"Northwest Territories", "Nunavut"}, {{-180, 0, 0, 63}}},
        {"ONN", {"Ontario"}, {{-96, 46.3, -74, 63}}}, {"ONE", {"Ontario"}, {{-77.6, 41, -74, 46.3}}},
        {"GH", {"Ontario"}, {{-80.3, 42.8, -78.6, 44.4}}},
        {"ONS", {"Ontario"}, {{-96, 41, -80.3, 46.3}, {-80.3, 41, -77.6, 42.8}, {-80.3, 44.4, -77.6, 46.3}, {-78.6, 42.8, -77.6, 44.4}}},
    };
    return v;
}
// small sections are labelled out at sea, with a line to them
const std::map<Str, std::pair<double, double>>& callouts() {
    static const std::map<Str, std::pair<double, double>> m = {
        {"VT", {-58, 43.6}}, {"NH", {-58, 41.8}}, {"WMA", {-58, 40.0}}, {"EMA", {-58, 38.2}}, {"RI", {-58, 36.4}},
        {"CT", {-58, 34.6}}, {"NLI", {-58, 32.8}}, {"NNJ", {-58, 31.0}}, {"SNJ", {-58, 29.2}}, {"DE", {-58, 27.4}},
        {"MDC", {-58, 25.6}}, {"PE", {-58.5, 47.6}}};
    static const std::map<Str, std::pair<double, double>> own = {   // whole states
        {"VT", {-58, 43.6}}, {"NH", {-58, 41.8}}, {"MA", {-58, 40.0}}, {"RI", {-58, 38.2}}, {"CT", {-58, 36.4}}, {"NJ", {-58, 34.6}},
        {"DE", {-58, 32.8}}, {"MD", {-58, 31.0}}, {"DC", {-58, 29.2}}, {"PE", {-58.5, 47.6}}};
    static const std::map<Str, std::pair<double, double>> canada = {{"PE", {-60.5, 43.6}}, {"NB", {-67.5, 42.6}}, {"NS", {-64, 42.2}}};
    if (!own_areas.empty()) return own_north ? canada : own;
    return m;
}

// Sutherland-Hodgman against an axis-aligned box
Ring clip(const Ring& in, const Box& b) {
    Ring cur = in;
    for (int side = 0; side < 4 && !cur.empty(); side++) {
        auto inside = [&](const std::pair<float, float>& p) {
            switch (side) {
                case 0: return p.first >= b.x0;
                case 1: return p.first <= b.x1;
                case 2: return p.second >= b.y0;
                default: return p.second <= b.y1;
            }
        };
        auto cut = [&](const std::pair<float, float>& a, const std::pair<float, float>& c) {
            double t;
            if (side < 2) {
                double x = side == 0 ? b.x0 : b.x1;
                t = (x - a.first) / (c.first - a.first);
            } else {
                double y = side == 2 ? b.y0 : b.y1;
                t = (y - a.second) / (c.second - a.second);
            }
            return std::make_pair((float)(a.first + t * (c.first - a.first)), (float)(a.second + t * (c.second - a.second)));
        };
        Ring out;
        for (size_t i = 0; i < cur.size(); i++) {
            auto& p = cur[i];
            auto& q = cur[(i + 1) % cur.size()];
            bool pi = inside(p), qi = inside(q);
            if (pi) out.push_back(p);
            if (pi != qi) out.push_back(cut(p, q));
        }
        cur.swap(out);
    }
    return cur.size() >= 3 ? cur : Ring();
}

// Albers equal-area conic, map units (y up)
struct Albers {
    double n, C, r0, l0;
    Albers(double lon0, double lat0, double p1, double p2) : l0(lon0 * PI / 180) {
        double a = p1 * PI / 180, b = p2 * PI / 180;
        n = (std::sin(a) + std::sin(b)) / 2;
        C = std::cos(a) * std::cos(a) + 2 * n * std::sin(a);
        r0 = std::sqrt(C - 2 * n * std::sin(lat0 * PI / 180)) / n;
    }
    std::pair<double, double> operator()(double lon, double lat) const {
        double r = std::sqrt(std::max(0.0, C - 2 * n * std::sin(lat * PI / 180))) / n, t = n * (lon * PI / 180 - l0);
        return {r * std::sin(t), r0 - r * std::cos(t)};
    }
};

struct Area {
    Str code;
    std::vector<std::vector<PointF>> rings;   // map units, y up
    PointF label{0, 0}, anchor{0, 0};
    bool callout = false;
};
struct Geo {
    std::vector<Area> areas;
    std::vector<RectF> frames;   // inset frames
    double x0 = 0, y0 = 0, x1 = 1, y1 = 1;
};
double ring_area(const std::vector<PointF>& r, PointF* centroid) {
    double a = 0, cx = 0, cy = 0;
    for (size_t i = 0; i < r.size(); i++) {
        auto& p = r[i];
        auto& q = r[(i + 1) % r.size()];
        double k = (double)p.X * q.Y - (double)q.X * p.Y;
        a += k;
        cx += (p.X + q.X) * k;
        cy += (p.Y + q.Y) * k;
    }
    a /= 2;
    if (centroid && std::fabs(a) > 1e-12) *centroid = PointF((REAL)(cx / (6 * a)), (REAL)(cy / (6 * a)));
    return std::fabs(a);
}
const Geo& geo() {
    static Geo g;
    static bool done = false;
    if (done) return g;
    done = true;
    Albers main(-96, 40, own_north ? 50 : 30, own_north ? 72 : 55), ak(-154, 50, 55, 65), hi(-157, 20, 19, 22), pr(-66, 18, 17, 19);
    auto proj_of = [&](const Str& code) -> const Albers& {
        return code == "AK" ? ak : code == "PAC" || code == "HI" ? hi : (code == "PR" || code == "VI") ? pr : main;
    };
    for (auto& d : defs()) {
        Area a;
        a.code = d.code;
        const Albers& P = proj_of(d.code);
        for (auto& f : d.features) {
            for (Ring ring : map_feature_rings(f)) {
                if (a.code == "AK") for (auto& p : ring) if (p.first > 0) p.first -= 360;
                std::vector<Ring> pieces;
                if (d.clips.empty()) pieces.push_back(ring);
                else for (auto& b : d.clips) { Ring c = clip(ring, b); if (!c.empty()) pieces.push_back(c); }
                for (auto& pc : pieces) {
                    std::vector<PointF> pts;
                    pts.reserve(pc.size());
                    for (auto& p : pc) { auto xy = P(p.first, p.second); pts.push_back(PointF((REAL)xy.first, (REAL)xy.second)); }
                    a.rings.push_back(std::move(pts));
                }
            }
        }
        g.areas.push_back(std::move(a));
    }
    auto bbox = [](const std::vector<const Area*>& v, double& x0, double& y0, double& x1, double& y1) {
        x0 = y0 = 1e9; x1 = y1 = -1e9;
        for (auto* a : v) for (auto& r : a->rings) for (auto& p : r) {
            x0 = std::min(x0, (double)p.X); x1 = std::max(x1, (double)p.X);
            y0 = std::min(y0, (double)p.Y); y1 = std::max(y1, (double)p.Y);
        }
    };
    std::vector<const Area*> mains, aks, his, prs;
    for (auto& a : g.areas)
        (a.code == "AK" ? aks : a.code == "PAC" || a.code == "HI" ? his : (a.code == "PR" || a.code == "VI") ? prs : mains).push_back(&a);
    double mx0, my0, mx1, my1;
    bbox(mains, mx0, my0, mx1, my1);
    double W = mx1 - mx0, H = my1 - my0;
    // insets: move and scale into the empty sea at the bottom left (Alaska, Hawaii) and bottom right (Puerto Rico, Virgin Is.)
    auto inset = [&](std::vector<const Area*>& v, double width, double left, double bottom) {
        double x0, y0, x1, y1;
        bbox(v, x0, y0, x1, y1);
        if (x1 <= x0) return left;
        double s = width / (x1 - x0);
        for (auto* ca : v) {
            Area* a = const_cast<Area*>(ca);
            for (auto& r : a->rings) for (auto& p : r) p = PointF((REAL)(left + (p.X - x0) * s), (REAL)(bottom + (p.Y - y0) * s));
        }
        double pad = W * 0.006;
        g.frames.push_back(RectF((REAL)(left - pad), (REAL)(bottom - pad), (REAL)(width + 2 * pad), (REAL)((y1 - y0) * s + 2 * pad)));
        return left + width;
    };
    double right = inset(aks, W * 0.17, mx0 + W * 0.01, my0 + H * 0.01);
    inset(his, W * 0.10, right + W * 0.025, my0 + H * 0.01);
    inset(prs, W * 0.09, mx1 - W * 0.10, my0 + H * 0.03);
    // labels: middle of the largest piece, or out at sea for the small ones
    for (auto& a : g.areas) {
        double best = 0;
        for (auto& r : a.rings) {
            PointF c;
            double ar = ring_area(r, &c);
            if (ar > best) { best = ar; a.label = c; }
        }
        a.anchor = a.label;
        auto it = callouts().find(a.code);
        if (it != callouts().end()) {
            auto xy = main(it->second.first, it->second.second);
            a.label = PointF((REAL)xy.first, (REAL)xy.second);
            a.callout = true;
        }
    }
    std::vector<const Area*> all;
    for (auto& a : g.areas) all.push_back(&a);
    bbox(all, g.x0, g.y0, g.x1, g.y1);
    for (auto& a : g.areas) {
        g.x1 = std::max(g.x1, (double)a.label.X + W * 0.02);
        g.y0 = std::min(g.y0, (double)a.label.Y - H * 0.02);
    }
    return g;
}
bool inside(const std::vector<PointF>& r, double x, double y) {
    bool in = false;
    for (size_t i = 0, j = r.size() - 1; i < r.size(); j = i++) {
        if (((r[i].Y > y) != (r[j].Y > y)) && (x < (r[j].X - r[i].X) * (y - r[i].Y) / (r[j].Y - r[i].Y) + r[i].X)) in = !in;
    }
    return in;
}
Color rgb(COLORREF c, BYTE a = 255) { return Color(a, GetRValue(c), GetGValue(c), GetBValue(c)); }
const COLORREF WORKED = RGB(0x2e, 0x7d, 0x32), NEEDED = RGB(0xc6, 0x28, 0x28);
const COLORREF WORKED_FILL = RGB(0x66, 0xbb, 0x6a), NEEDED_FILL = RGB(0xef, 0x9a, 0x9a);

LRESULT CALLBACK canvas_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    auto* c = (Canvas*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if ((m == WM_SIZE || m == WM_VSCROLL || m == WM_MOUSEWHEEL) && c && c->message(m, wp, lp)) return 0;
    switch (m) {
        case WM_ERASEBKGND: return 1;
        case WM_SIZE: InvalidateRect(h, nullptr, FALSE); return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(h, &ps);
            RECT r;
            GetClientRect(h, &r);
            int w = std::max(1L, r.right), hh = std::max(1L, r.bottom);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, w, hh);
            HGDIOBJ old = SelectObject(mem, bmp);
            {
                Graphics g(mem);
                g.SetSmoothingMode(SmoothingModeAntiAlias);
                g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
                if (c) c->paint(&g, w, hh);
            }
            BitBlt(dc, 0, 0, w, hh, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteObject(bmp);
            DeleteDC(mem);
            EndPaint(h, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (c && c->on_pick) c->on_pick(c->hit((short)LOWORD(lp), (short)HIWORD(lp)));
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) != HTCLIENT) break;   // the scroll bar
            SetCursor(LoadCursor(nullptr, IDC_HAND)); return TRUE;
    }
    return DefWindowProcW(h, m, wp, lp);
}
}  // namespace

void use_areas(const std::vector<std::pair<Str, StrVec>>& areas, bool north) {
    static const std::set<Str> cut = {"AB", "BC", "MB", "NL", "QC", "SK", "YT", "NT", "NU"};
    own_north = north;
    own_areas.clear();
    for (auto& [code, names] : areas)
        if (code == "NF") own_areas.push_back({code, {"Newfoundland and Labrador"}, {{-60, 46, -50, 51.36}, {-56.4, 51.36, -50, 51.7}}});   // the island
        else if (code == "LB") own_areas.push_back({code, {"Newfoundland and Labrador"}, {{-70, 51.7, -50, 63}, {-70, 51.36, -56.4, 51.7}}});
        else own_areas.push_back({code, names, !north && cut.count(code) ? std::vector<Box>{{-180, 0, 0, 63}} : std::vector<Box>{}});
}
const std::vector<std::pair<Str, StrVec>>& groups() {
    static const std::vector<std::pair<Str, StrVec>> v = {
        {"1", {"CT", "EMA", "ME", "NH", "RI", "VT", "WMA"}},
        {"2", {"ENY", "NLI", "NNJ", "NNY", "SNJ", "WNY"}},
        {"3", {"DE", "EPA", "MDC", "WPA"}},
        {"4", {"AL", "GA", "KY", "NC", "NFL", "PR", "SC", "SFL", "TN", "VA", "VI", "WCF"}},
        {"5", {"AR", "LA", "MS", "NM", "NTX", "OK", "STX", "WTX"}},
        {"6", {"EB", "LAX", "ORG", "PAC", "SB", "SCV", "SDG", "SF", "SJV", "SV"}},
        {"7", {"AK", "AZ", "EWA", "ID", "MT", "NV", "OR", "UT", "WWA", "WY"}},
        {"8", {"MI", "OH", "WV"}},
        {"9", {"IL", "IN", "WI"}},
        {"0", {"CO", "IA", "KS", "MN", "MO", "ND", "NE", "SD"}},
        {"Canada", {"AB", "BC", "GH", "MB", "NB", "NL", "NS", "ONE", "ONN", "ONS", "PE", "QC", "SK", "TER", "YT"}},
        {"MX / DX", {"MX", "DX"}}};
    return v;
}
Str name(const Str& code) {
    static const std::map<Str, Str> m = {
        {"AB", "Alberta"}, {"AK", "Alaska"}, {"AL", "Alabama"}, {"AR", "Arkansas"}, {"AZ", "Arizona"}, {"BC", "British Columbia"},
        {"CO", "Colorado"}, {"CT", "Connecticut"}, {"DE", "Delaware"}, {"DX", "outside the US, Canada and Mexico"},
        {"EB", "East Bay"}, {"EMA", "Eastern Massachusetts"}, {"ENY", "Eastern New York"}, {"EPA", "Eastern Pennsylvania"},
        {"EWA", "Eastern Washington"}, {"GA", "Georgia"}, {"GH", "Golden Horseshoe"}, {"IA", "Iowa"}, {"ID", "Idaho"},
        {"IL", "Illinois"}, {"IN", "Indiana"}, {"KS", "Kansas"}, {"KY", "Kentucky"}, {"LA", "Louisiana"}, {"LAX", "Los Angeles"},
        {"MB", "Manitoba"}, {"MDC", "Maryland - DC"}, {"ME", "Maine"}, {"MI", "Michigan"}, {"MN", "Minnesota"}, {"MO", "Missouri"},
        {"MS", "Mississippi"}, {"MT", "Montana"}, {"MX", "Mexico"}, {"NB", "New Brunswick"}, {"NC", "North Carolina"},
        {"ND", "North Dakota"}, {"NE", "Nebraska"}, {"NFL", "Northern Florida"}, {"NH", "New Hampshire"},
        {"NL", "Newfoundland and Labrador"}, {"NLI", "New York City - Long Island"}, {"NM", "New Mexico"},
        {"NNJ", "Northern New Jersey"}, {"NNY", "Northern New York"}, {"NS", "Nova Scotia"}, {"NTX", "North Texas"},
        {"NV", "Nevada"}, {"OH", "Ohio"}, {"OK", "Oklahoma"}, {"ONE", "Ontario East"}, {"ONN", "Ontario North"},
        {"ONS", "Ontario South"}, {"OR", "Oregon"}, {"ORG", "Orange"}, {"PAC", "Pacific"}, {"PE", "Prince Edward Island"},
        {"PR", "Puerto Rico"}, {"QC", "Quebec"}, {"RI", "Rhode Island"}, {"SB", "Santa Barbara"}, {"SC", "South Carolina"},
        {"SCV", "Santa Clara Valley"}, {"SD", "South Dakota"}, {"SDG", "San Diego"}, {"SF", "San Francisco"},
        {"SFL", "Southern Florida"}, {"SJV", "San Joaquin Valley"}, {"SK", "Saskatchewan"}, {"SNJ", "Southern New Jersey"},
        {"STX", "South Texas"}, {"SV", "Sacramento Valley"}, {"TER", "Northwest Territories / Nunavut"}, {"TN", "Tennessee"},
        {"UT", "Utah"}, {"VA", "Virginia"}, {"VI", "US Virgin Islands"}, {"VT", "Vermont"}, {"WCF", "West Central Florida"},
        {"WI", "Wisconsin"}, {"WMA", "Western Massachusetts"}, {"WNY", "Western New York"}, {"WPA", "Western Pennsylvania"},
        {"WTX", "West Texas"}, {"WV", "West Virginia"}, {"WWA", "Western Washington"}, {"WY", "Wyoming"}, {"YT", "Yukon"}};
    auto it = m.find(code);
    return it == m.end() ? code : it->second;
}

// ---------------------------------------------------------------- canvas
Canvas::~Canvas() { if (hwnd && IsWindow(hwnd)) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0); }
HWND Canvas::create(ui::Window* parent) {
    static bool reg = false;
    if (!reg) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = canvas_proc;
        wc.hInstance = ui::hinst;
        wc.lpszClassName = L"OpenLogBookSectionCanvas";
        wc.hCursor = LoadCursor(nullptr, IDC_HAND);
        RegisterClassW(&wc);
        reg = true;
    }
    hwnd = CreateWindowExW(0, L"OpenLogBookSectionCanvas", L"", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, parent->hwnd, nullptr,
                           ui::hinst, nullptr);
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)this);
    return hwnd;
}
void Canvas::set(const std::map<Str, int>& counts, const Str& selected) {
    counts_ = counts;
    sel_ = selected;
    if (hwnd) InvalidateRect(hwnd, nullptr, FALSE);
}

// ---------------------------------------------------------------- map
void MapView::paint(void* gp, int w, int h) {
    Graphics& g = *(Graphics*)gp;
    const Geo& G = geo();
    g.Clear(rgb(ui::theme.bg));   // the window colour of the chosen color scheme
    double gw = G.x1 - G.x0, gh = G.y1 - G.y0, m = 4;
    sx_ = std::min((w - 2 * m) / gw, (h - 2 * m) / gh);
    ox_ = (w - gw * sx_) / 2 - G.x0 * sx_;
    oy_ = (h - gh * sx_) / 2 + G.y1 * sx_;   // y flipped
    auto px = [&](const PointF& p) { return PointF((REAL)(ox_ + p.X * sx_), (REAL)(oy_ - p.Y * sx_)); };
    Pen frame(rgb(RGB(0x8a, 0x9b, 0xad)), 1);
    for (auto& f : G.frames) {
        PointF a = px(PointF(f.X, f.Y + f.Height)), b = px(PointF(f.X + f.Width, f.Y));
        g.DrawRectangle(&frame, a.X, a.Y, b.X - a.X, b.Y - a.Y);
    }
    Pen edge(rgb(RGB(0x55, 0x55, 0x55)), 0.8f), hl(rgb(RGB(0x0d, 0x47, 0xa1)), 2.5f);
    SolidBrush worked(rgb(WORKED_FILL)), needed(rgb(NEEDED_FILL)), dx(rgb(RGB(0xe0, 0xe0, 0xe0)));
    const Area* selected = nullptr;
    for (auto& a : G.areas) {
        bool on = counts_.count(a.code) && counts_.at(a.code) > 0;
        if (a.code == sel_) selected = &a;
        for (auto& r : a.rings) {
            std::vector<PointF> pts;
            pts.reserve(r.size());
            for (auto& p : r) pts.push_back(px(p));
            g.FillPolygon(skip.count(a.code) ? &dx : on ? &worked : &needed, pts.data(), (INT)pts.size());
            g.DrawPolygon(&edge, pts.data(), (INT)pts.size());
        }
    }
    if (selected)
        for (auto& r : selected->rings) {
            std::vector<PointF> pts;
            for (auto& p : r) pts.push_back(px(p));
            g.DrawPolygon(&hl, pts.data(), (INT)pts.size());
        }
    REAL fs = (REAL)std::max(8.0, std::min(12.0, w / 70.0));
    Font font(L"Segoe UI", fs, FontStyleBold, UnitPixel);
    SolidBrush ink(rgb(RGB(0x1a, 0x1a, 0x1a))), halo(Color(170, 255, 255, 255));
    Pen lead(rgb(RGB(0x60, 0x60, 0x60)), 0.8f);
    StringFormat sf;
    sf.SetAlignment(StringAlignmentCenter);
    sf.SetLineAlignment(StringAlignmentCenter);
    for (auto& a : G.areas) {
        if (a.rings.empty()) continue;
        PointF p = px(a.label);
        if (a.callout) g.DrawLine(&lead, p, px(a.anchor));
        std::wstring t = u::W(a.code);
        RectF box;
        g.MeasureString(t.c_str(), -1, &font, PointF(0, 0), &box);
        RectF r(p.X - box.Width / 2, p.Y - box.Height / 2, box.Width, box.Height);
        if (a.callout) {
            bool on = counts_.count(a.code) && counts_.at(a.code) > 0;
            SolidBrush tag(rgb(on ? WORKED_FILL : NEEDED_FILL));
            g.FillRectangle(&tag, r);
            g.DrawRectangle(&lead, r);
        }
        g.DrawString(t.c_str(), -1, &font, r, &sf, &ink);
    }
    (void)halo;
    (void)dx;
}
Str MapView::hit(int x, int y) {
    if (sx_ <= 0) return "";
    double mx = (x - ox_) / sx_, my = (oy_ - y) / sx_;
    const Geo& G = geo();
    double lim = 12 / sx_;   // the callout tags too
    for (auto& a : G.areas)
        if (a.callout && std::fabs(mx - a.label.X) < lim * 1.6 && std::fabs(my - a.label.Y) < lim) return a.code;
    for (auto& a : G.areas)
        for (auto& r : a.rings) if (inside(r, mx, my)) return a.code;
    return "";
}

// ---------------------------------------------------------------- checklist
namespace {
}
int ListBlock::height_for(int w) {
    const int LBL = compact ? 54 : 56, BW = compact ? 32 : 38, BH = compact ? 16 : 19, GAP = compact ? 2 : 3;
    int per = std::max(1, (w - ui::S(LBL)) / ui::S(BW + GAP)), lines = 0;
    for (auto& [a, all] : groups()) {
        size_t n = 0;
        for (auto& c : all) n += !skip.count(c);
        lines += ((int)n + per - 1) / per;
    }
    return lines * ui::S(BH + GAP) + ui::S(4);
}
void ListBlock::paint(void* gp, int w, int h) {
    const int LBL = compact ? 54 : 56, BW = compact ? 32 : 38, BH = compact ? 16 : 19, GAP = compact ? 2 : 3;
    Graphics& g = *(Graphics*)gp;
    g.Clear(rgb(ui::theme.bg));
    boxes_.clear();
    int per = std::max(1, (w - ui::S(LBL)) / ui::S(BW + GAP)), y = ui::S(2);
    Font lf(L"Segoe UI", (REAL)ui::S(compact ? 11 : 12), FontStyleBold, UnitPixel),
        bf(L"Segoe UI", (REAL)ui::S(compact ? 10 : 11), FontStyleBold, UnitPixel);
    SolidBrush ink(rgb(RGB(0x20, 0x20, 0x20))), white(Color(255, 255, 255, 255));
    SolidBrush on(rgb(WORKED)), off(rgb(NEEDED));
    Pen sel(rgb(RGB(0x0d, 0x47, 0xa1)), 3);
    StringFormat c;
    c.SetAlignment(StringAlignmentCenter);
    c.SetLineAlignment(StringAlignmentCenter);
    StringFormat l;
    l.SetLineAlignment(StringAlignmentCenter);
    for (auto& [area0, all] : groups()) {
        StrVec codes;
        for (auto& c : all) if (!skip.count(c)) codes.push_back(c);
        Str area = area0;
        if (codes.size() < all.size()) {   // "MX / DX" without MX
            StrVec parts;
            for (auto& p : u::split(area0, '/', true)) if (!skip.count(u::trim(p))) parts.push_back(u::trim(p));
            area = u::join(parts, " / ");
        }
        std::wstring at = u::W(area);
        g.DrawString(at.c_str(), -1, &lf, RectF(0, (REAL)y, (REAL)ui::S(LBL), (REAL)ui::S(BH)), &l, &ink);
        for (size_t i = 0; i < codes.size(); i++) {
            int col = (int)i % per;
            if (i && col == 0) y += ui::S(BH + GAP);
            int x = ui::S(LBL) + col * ui::S(BW + GAP);
            RectF r((REAL)x, (REAL)y, (REAL)ui::S(BW), (REAL)ui::S(BH));
            bool w2 = counts_.count(codes[i]) && counts_.at(codes[i]) > 0;
            g.FillRectangle(w2 ? &on : &off, r);
            if (codes[i] == sel_) g.DrawRectangle(&sel, r);
            std::wstring t = u::W(codes[i]);
            g.DrawString(t.c_str(), -1, &bf, r, &c, &white);
            boxes_.push_back({RECT{x, y, x + ui::S(BW), y + ui::S(BH)}, codes[i]});
        }
        y += ui::S(BH + GAP);
    }
    (void)h;
}
Str ListBlock::hit(int x, int y) {
    for (auto& [r, code] : boxes_) if (x >= r.left && x < r.right && y >= r.top && y < r.bottom) return code;
    return "";
}
}  // namespace sectmap
