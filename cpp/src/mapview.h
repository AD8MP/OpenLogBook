// Offline world map window (flat or azimuthal), drawn with GDI+.
#pragma once
#include "ui.h"
#include "bands.h"

class App;
class CountryResolver;

struct MapPoint {
    Str call, name, qth, state, country, band, group;
    double lat = 0, lon = 0;
    bool approx = false;
    COLORREF color = RGB(0x15, 0x65, 0xc0);
    int count = 1;
    BYTE alpha = 255;    // spot map: older spots paler
    StrVec lines;
    StrVec my_grids;     // My Grid of its contacts, newest first ("" = not given); paths start there
};
Str valid_grid(const Str& g);   // in capitals, "" if not a grid square

// (lat, lon, approx) for a QSO record
// outline of a state/province (or else a country) by name, as (lon, lat) rings; empty if unknown
std::vector<std::vector<std::pair<float, float>>> map_feature_rings(const Str& name);
bool qso_location(const Row& q, CountryResolver* resolver, double& lat, double& lon, bool& approx);
std::vector<MapPoint> qsos_to_points(const std::vector<Row>& qsos, CountryResolver* resolver, const Str& color_by,
                                     int& skipped);
Str load_resource(const wchar_t* name);   // RCDATA resource as bytes ("" if missing)
COLORREF spot_type_color(const Str& group);   // "DX cluster", "POTA", "SOTA", "Tiles on the Air"
COLORREF map_band_color(const Str& band);     // the map's colour for a band ("20m")

class MapWindow : public ui::Window {
public:
    // spots = true: the DX spot map (live spots, no log plotting; a click picks a station through on_pick)
    explicit MapWindow(App* app, bool spots = false);
    ~MapWindow();
    void set_data(const std::vector<MapPoint>& pts, std::optional<LatLon> home, const Str& home_call, int focus,
                  const Str& units, const Str& title, std::optional<bool> paths);
    void plot_qsos(const std::vector<Row>& qsos, const Str& title, std::optional<bool> paths = std::nullopt);
    void raise();
    // spot map: new points, keeping the view and the picked station
    void update_points(const std::vector<MapPoint>& pts, const Str& status, bool notice = false);   // notice: show status even if a station is picked
    void show_point(int idx);           // spot map: pick a station without on_pick (the list did)
    std::function<void(int)> on_pick;   // spot map: a station was clicked (index into the points)
    std::function<void()> on_gone;      // the window is going away
    bool group_legend = false;          // spot mode: the legend lists the points' groups (who hears me: bands), not spot types
    std::optional<LatLon> home;
    Str home_call, units = "mi";
    LRESULT canvas_proc(HWND h, UINT m, WPARAM wp, LPARAM lp);
private:
    App* app_;
    bool spots_ = false;
    Str status_;                          // spot map: the line shown while nothing is picked
    void* proj_ = nullptr;                // the last render's projection, for the path under the mouse
    std::vector<double> copies_;          // flat map: longitude offsets of the world copies drawn
    void pick(int idx);
    void fit_home_and(int idx);
    std::vector<LatLon> origins(const MapPoint& p);       // where its paths start: each My Grid, else home
    std::optional<LatLon> origin(const MapPoint& p);      // the newest contact's
    std::vector<int> hits_at(int x, int y);
    HWND canvas_ = nullptr, style_cb_, proj_cb_, info_, count_lbl_;
    std::map<Str, HWND> opt_;
    std::map<Str, HWND> f_;
    std::vector<MapPoint> points_;
    int focus_ = -1;
    double flat_scale_ = 0, clon_ = 0, clat_ = 0, az_zoom_ = 1, az_offx_ = 0, az_offy_ = 0;
    bool dragging_ = false, drag_moved_ = false;
    POINT drag0_{}, dragl_{};            // where the current render was made / the mouse now
    DWORD last_drag_render_ = 0;
    void apply_drag();
    int hover_ = -2;
    POINT hover_pt_{};
    void* bmp_ = nullptr;                 // Gdiplus::Bitmap* cache of the last render
    void* az_cache_ = nullptr;            // Gdiplus::Bitmap* azimuthal raster
    Str az_key_;
    std::vector<std::tuple<int, int, int, int>> hits_;   // x, y, r, point index (-1 = home)
    void build_plot_panel(ui::Grid* g);
    std::vector<Row> query();
    void style_changed();
    void proj_changed();
    void reset_view();       // the whole world
    void center_contacts();  // all contacts and my station, with 10% of the map free at each edge
    void zoom(double f, double mx, double my);
    void clamp(bool dragging = false);
    double edge_lat(double lat);
    double base_scale();
    bool is_az();
    void redraw();          // re-render into the cache bitmap and repaint
    void render(int w, int h);
    void show_point_info(int idx);
    void save_image();
    void open_online();
    void paint(HDC dc);
};
