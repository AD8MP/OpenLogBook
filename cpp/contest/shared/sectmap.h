#pragma once
// ARRL / RAC section map and section checklist for the Winter Field Day and ARRL Field Day windows.
// Shapes come from the state/province outlines in assets/worldmap.json (built in packed, as worldmap.deflate); states that hold several sections are divided
// along approximate lines (the map has no county borders).
#include "../../src/ui.h"
#include <functional>
#include <map>
#include <set>

std::vector<std::vector<std::pair<float, float>>> map_feature_rings(const Str& name);   // (lon, lat); module.cpp

namespace sectmap {
const std::vector<std::pair<Str, StrVec>>& groups();   // call area 1..9, 0, Canada, MX / DX
// another set of areas for the map: code and the names of its outlines. north: Canada to the pole; otherwise it is cut at 63 N
void use_areas(const std::vector<std::pair<Str, StrVec>>& areas, bool north);
Str name(const Str& code);                               // "EPA" -> "Eastern Pennsylvania"

// a child window drawn with GDI+; counts[code] > 0 marks a section worked
class Canvas {
public:
    virtual ~Canvas();
    HWND create(ui::Window* parent);
    void set(const std::map<Str, int>& counts, const Str& selected);
    std::function<void(const Str&)> on_pick;   // a section clicked ("" = none)
    std::set<Str> skip;                        // sections not in this contest (MX in ARRL Field Day): grey / left out
    HWND hwnd = nullptr;
    virtual void paint(void* graphics, int w, int h) = 0;
    virtual Str hit(int x, int y) = 0;
    virtual bool message(UINT, WPARAM, LPARAM) { return false; }   // scrolling; true = done
protected:
    std::map<Str, int> counts_;
    Str sel_;
};
class MapView : public Canvas {
public:
    void paint(void* graphics, int w, int h) override;
    Str hit(int x, int y) override;
private:
    double sx_ = 1, ox_ = 0, oy_ = 0;   // map units -> pixels
};
class ListBlock : public Canvas {
public:
    void paint(void* graphics, int w, int h) override;
    Str hit(int x, int y) override;
    int height_for(int w);
    bool compact = false;   // smaller boxes (View > Small screen)
private:
    std::vector<std::pair<RECT, Str>> boxes_;
};
}  // namespace sectmap
