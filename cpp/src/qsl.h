// QSL card drawing and printing (used by the QSL card window).
#pragma once
#include "ui.h"
#include "qrz.h"
#include <memory>

class App;

struct QslBox { float x = 0, y = 0, w = 0, h = 0; };   // on the card, in card units

struct QslCard {
    Str my_call, my_lines;        // header: callsign; name, street, city / state / ZIP ("\n" separated)
    Str my_equip;                 // rig and antenna lines, below the address
    Str my_info;                  // grid, county, state
    Str to_call, to_lines;        // station worked: callsign; name and address lines
    std::vector<StrVec> rows;     // Date, UTC, MHz, Band, Mode, RST sent, RST received (at most 5)
    Str station;                  // power / park line
    Str message, signature;
    int show = 20;                // how much of the picture shows through the panels, 0-100 %
    int request = 0;              // 0 = none, 1 = PSE QSL, 2 = TNX QSL
    StrVec logos;                 // logo picture files, drawn side by side in the bottom left corner
    int logo_h = 165;             // their height in card units (300 per inch)
    std::vector<QslBox>* logo_boxes = nullptr;   // filled in by drawing: where each of logos is (w = 0: not drawn)
    int drag_logo = -1;           // the logo being moved with the mouse: drawn at drag_x, its place left open
    float drag_x = 0;
};
constexpr int QSL_W = 1650, QSL_H = 1050;       // 5.5 x 3.5 inches in 300ths
constexpr size_t QSL_ROWS = 5;                  // contacts on one card
const StrVec& qsl_styles();
// Name and address: {name, street, city, state, zip, country} and an error text. QRZ.com first when use_qrz, then the
// offline callbook. Call from a worker thread.
std::pair<Row, Str> qsl_address_lookup(App* app, const Str& call, std::shared_ptr<QRZLookup> qrz, bool use_qrz);
// picture: Gdiplus::Bitmap* or nullptr
void* qsl_load_picture(const Str& path, int max_w = 3300, int max_h = 2100);   // nullptr if it cannot be read
void qsl_free_picture(void* picture);
bool qsl_save(const QslCard& c, const Str& style, void* picture, const Str& path);   // .png / .jpg, 600 dpi
void qsl_paint(HDC dc, RECT area, const QslCard& c, const Str& style, void* picture);
// The card on the clipboard at 300 dpi, as a bitmap and as PNG. False if the clipboard could not be opened.
bool qsl_copy(HWND owner, const QslCard& c, const Str& style, void* picture);
bool copy_bitmap(HWND owner, void* gdiplus_bitmap);   // any picture on the clipboard, as a bitmap and as PNG
// The Logos folder beside openlogbook.exe, and its pictures: {name (the file name without extension), path},
// the well-known programs first.
Str qsl_logo_dir();
std::vector<std::pair<Str, Str>> qsl_logo_files();
// Prints the cards at true size, as many as fit on a page. out_file is for "print to file" drivers.
// step(n) is called before card n; return false to cancel.
bool qsl_print(HDC printer, const std::vector<QslCard>& cards, const Str& style, void* picture, const Str& out_file = "",
               std::function<bool(size_t)> step = nullptr);
