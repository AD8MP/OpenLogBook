// The arrangement of the New Contact boxes: which are shown, where, and how wide. Saved layouts have a name and two
// arrangements, for New Contact alone and for New Contact beside the DX spots. "Default" is the built-in one and never changes.
#pragma once
#include "util.h"
#include "database.h"

const int FORM_UNITS = 36;       // a row is this many units wide
const int FORM_ROWS = 14;        // and there are never more rows than this
const int FORM_LAYOUTS = 40;     // saved layouts at most

// Not fields of the log, but things on the form that can be moved and left out too
#define BOX_REALTIME "_realtime"
#define BOX_CLOCK "_clock"
#define BOX_PARKS_TODAY "_today"

struct FormBox {
    Str key;
    int row = 0, x = 0, w = 4, h = 1;   // h: more than one row only for Notes
    bool operator==(const FormBox& b) const { return key == b.key && row == b.row && x == b.x && w == b.w && h == b.h; }
};
using FormBoxes = std::vector<FormBox>;
struct FormLayout { Str name; FormBoxes full, dock; };

FormLayout default_form_layout();
std::vector<FormLayout> read_form_layouts(const Str& json);     // only what is usable: a damaged entry is put right or left out
Str write_form_layouts(const std::vector<FormLayout>& v);
const FormBox* form_box(const FormBoxes& v, const Str& key);
bool form_settle(FormBoxes& v, const Str& key, bool dock);      // the others make room for `key`; false: there is none
bool form_add(FormBoxes& v, const Str& key, bool dock, int rows);   // in the first gap, or in a new row
void form_compact(FormBoxes& v);                                // empty rows go
int form_min_w(const Str& key, bool dock);
const StrVec& form_extra_fields();                              // log fields that are not on the default form
Str form_box_title(const Str& key);
class App;
void open_form_layouts(App* app);                               // View > New Contact layout > Design layouts
