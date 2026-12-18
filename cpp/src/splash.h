#pragma once
#include <windows.h>
// Borderless splash with hamlog.png (per-pixel alpha). Closes after `ms` or when clicked,
// then brings `activate_after` (set later with splash_activate_after) to the front.
void show_splash(int ms);
void splash_activate_after(HWND h);
