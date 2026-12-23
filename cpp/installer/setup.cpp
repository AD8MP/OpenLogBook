// OpenLogBook installer and uninstaller, one source: with -DUNINSTALL it is uninstall.exe, else OpenLogBook-Setup-x.y.z.exe with the
// program files inside (resource PAYLOAD, made by pack.cpp). Installs for the current user only, so no administrator rights are needed.
// It never touches the data folder, the contest folder or anything else it did not bring.
// Switches: /quiet (no windows), /dir=<folder>, /noshortcuts. Exit code 0 = done, 1 = not done.
#include <windows.h>
#include <commctrl.h>
#include <compressapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include "build/version.h"
#include "payload.h"

using W = std::wstring;
namespace {
const wchar_t* const APP = L"OpenLogBook";
const wchar_t* const KEY = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\OpenLogBook";
const wchar_t* const EXE = L"openlogbook.exe";
bool quiet_ = false;
HWND main_ = nullptr;

W join(const W& a, const W& b) { return !a.empty() && a.back() == L'\\' ? a + b : a + L"\\" + b; }
bool exists(const W& p) { return GetFileAttributesW(p.c_str()) != INVALID_FILE_ATTRIBUTES; }
bool same(const W& a, const W& b) { return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL; }
W own_path() { wchar_t b[2048]; return W(b, GetModuleFileNameW(nullptr, b, 2048)); }
W parent(const W& p) { size_t i = p.find_last_of(L'\\'); return i == W::npos ? W() : p.substr(0, i); }
W known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr; W r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p))) r = p;
    CoTaskMemFree(p);
    return r;
}
W error_text(DWORD e) {
    wchar_t b[600]; DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, e, 0, b, 600, nullptr);
    while (n && (b[n - 1] == L'\n' || b[n - 1] == L'\r')) n--;
    return W(b, n);
}
int say(const W& s, UINT flags) { return quiet_ ? IDNO : MessageBoxW(main_, s.c_str(), APP, flags); }

W reg_text(const wchar_t* name) {
    wchar_t b[2048]; DWORD n = sizeof b;
    return RegGetValueW(HKEY_CURRENT_USER, KEY, name, RRF_RT_REG_SZ, nullptr, b, &n) == ERROR_SUCCESS ? W(b) : W();
}
bool locked(const W& p) {   // in use by a running program; a virus scanner holds a new file too, but only for a moment
    for (int i = 0; i < 20 && exists(p); i++) {
        HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h != INVALID_HANDLE_VALUE) { CloseHandle(h); return false; }
        const DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_USER_MAPPED_FILE && e != ERROR_ACCESS_DENIED) return false;
        Sleep(150);
        if (i == 19) return e != ERROR_ACCESS_DENIED;
    }
    return false;
}

// Shortcuts: one of the same name that starts another copy of the program is left alone
W link_target(const W& lnk) {
    IShellLinkW* l = nullptr; IPersistFile* f = nullptr; wchar_t b[2048] = L"";
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&l))) {
        if (SUCCEEDED(l->QueryInterface(IID_IPersistFile, (void**)&f))) {
            if (SUCCEEDED(f->Load(lnk.c_str(), STGM_READ))) l->GetPath(b, 2048, nullptr, SLGP_RAWPATH);
            f->Release();
        }
        l->Release();
    }
    return b;
}
#ifndef UNINSTALL
bool make_link(const W& folder, const W& dir) {
    const W exe = join(dir, EXE);
    W lnk = join(folder, W(APP) + L".lnk");
    if (exists(lnk) && !same(link_target(lnk), exe)) lnk = join(folder, W(APP) + L" (2).lnk");
    IShellLinkW* l = nullptr; IPersistFile* f = nullptr; bool ok = false;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&l))) return false;
    l->SetPath(exe.c_str()); l->SetWorkingDirectory(dir.c_str()); l->SetDescription(L"Amateur radio logbook");
    if (SUCCEEDED(l->QueryInterface(IID_IPersistFile, (void**)&f))) { ok = SUCCEEDED(f->Save(lnk.c_str(), TRUE)); f->Release(); }
    l->Release();
    return ok;
}

struct File { W name; const BYTE* data; DWORD size; };
std::vector<BYTE> raw_;
std::vector<File> files_;
bool load_payload() {
    HRSRC r = FindResourceW(nullptr, L"PAYLOAD", RT_RCDATA);
    if (!r) return false;
    const BYTE* p = (const BYTE*)LockResource(LoadResource(nullptr, r)); const DWORD n = SizeofResource(nullptr, r);
    PayloadHead h; if (n < sizeof h) return false;
    memcpy(&h, p, sizeof h);
    raw_.resize(h.size);
    DECOMPRESSOR_HANDLE d; SIZE_T out = 0;
    if (!CreateDecompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &d)) return false;
    const bool ok = Decompress(d, (void*)(p + sizeof h), n - sizeof h, raw_.data(), raw_.size(), &out) && out == h.size;
    CloseDecompressor(d);
    if (!ok || payload_crc(raw_.data(), raw_.size()) != h.crc) return false;
    size_t at = 0;
    for (DWORD i = 0; i < h.files; i++) {
        PayloadFile f; memcpy(&f, &raw_[at], sizeof f); at += sizeof f;
        files_.push_back({f.name, &raw_[at], f.size}); at += f.size;
    }
    return true;
}
bool move_file(const W& a, const W& b, DWORD flags = 0) {
    for (int i = 0;; i++) {
        if (MoveFileExW(a.c_str(), b.c_str(), flags)) return true;
        const DWORD e = GetLastError();
        if (i == 20 || (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED)) return false;
        Sleep(150); SetLastError(e);
    }
}
bool write_file(const W& p, const File& f) {
    HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD n = 0; bool ok = WriteFile(h, f.data, f.size, &n, nullptr) && n == f.size && FlushFileBuffers(h);
    const DWORD e = GetLastError(); CloseHandle(h);
    if (!ok) { DeleteFileW(p.c_str()); SetLastError(e); }
    return ok;
}
W file_version(const W& p) {
    DWORD z, n = GetFileVersionInfoSizeW(p.c_str(), &z); if (!n) return L"";
    std::vector<BYTE> b(n); VS_FIXEDFILEINFO* v; UINT len;
    if (!GetFileVersionInfoW(p.c_str(), 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&v, &len)) return L"";
    return std::to_wstring(HIWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(v->dwFileVersionMS)) + L"." + std::to_wstring(HIWORD(v->dwFileVersionLS));
}
int number(const W& v) { int a = 0, b = 0, c = 0; swscanf(v.c_str(), L"%d.%d.%d", &a, &b, &c); return a * 1000000 + b * 1000 + c; }
bool inside(const W& dir, const W& root) { return !root.empty() && dir.size() >= root.size() && same(dir.substr(0, root.size()), root) && (dir.size() == root.size() || dir[root.size()] == L'\\'); }
bool is_ours(const W& dir) { return exists(join(dir, EXE)) || exists(join(dir, L"data\\log.db")); }
bool empty_dir(const W& dir) {
    WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW(join(dir, L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return true;
    bool any = false;
    do any = any || (wcscmp(f.cFileName, L".") && wcscmp(f.cFileName, L"..")); while (!any && FindNextFileW(h, &f));
    FindClose(h);
    return !any;
}
W first_folder() {   // the copy installed before, a copy beside this file, or a new folder of the user's own
    W d = reg_text(L"InstallLocation");
    if (!d.empty() && exists(join(d, EXE))) return d;
    d = parent(own_path());
    if (exists(join(d, EXE))) return d;
    return join(known(FOLDERID_Profile), APP);
}

// Puts the files in place: all are written beside the old ones first, then swapped, and swapped back if one cannot be
W put_files(const W& dir) {
    const int r = SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    if (r != ERROR_SUCCESS && r != ERROR_ALREADY_EXISTS && r != ERROR_FILE_EXISTS) return L"The folder could not be made.\n\n" + error_text(r);
    auto tidy = [&](const wchar_t* ext) { for (auto& f : files_) DeleteFileW((join(dir, f.name) + ext).c_str()); };
    for (auto& f : files_) if (!write_file(join(dir, f.name) + L".new", f)) {
        const DWORD e = GetLastError(); tidy(L".new");
        return L"The files could not be written to this folder. Nothing was changed.\n\n" + error_text(e);
    }
    tidy(L".old");
    for (size_t i = 0; i < files_.size(); i++) {
        const W p = join(dir, files_[i].name); const bool had = exists(p);
        if ((!had || move_file(p, p + L".old")) && move_file(p + L".new", p)) continue;
        const DWORD e = GetLastError();
        for (size_t k = i + 1; k-- > 0;) {
            const W q = join(dir, files_[k].name);
            if (k < i) DeleteFileW(q.c_str());
            if (exists(q + L".old")) move_file(q + L".old", q, MOVEFILE_REPLACE_EXISTING);
        }
        tidy(L".new");
        return files_[i].name + L" could not be replaced. The version you had was put back.\n\n" + error_text(e);
    }
    tidy(L".old");
    return L"";
}
void register_app(const W& dir) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, KEY, 0, nullptr, 0, KEY_WRITE, nullptr, &k, nullptr) != ERROR_SUCCESS) return;
    auto text = [&](const wchar_t* n, const W& v) { RegSetValueExW(k, n, 0, REG_SZ, (const BYTE*)v.c_str(), DWORD((v.size() + 1) * 2)); };
    auto num = [&](const wchar_t* n, DWORD v) { RegSetValueExW(k, n, 0, REG_DWORD, (const BYTE*)&v, 4); };
    const W un = L"\"" + join(dir, L"uninstall.exe") + L"\"";
    text(L"DisplayName", APP); text(L"DisplayVersion", VER_WIDE); text(L"Publisher", L"AD8MP"); text(L"InstallLocation", dir);
    text(L"DisplayIcon", join(dir, EXE)); text(L"UninstallString", un); text(L"QuietUninstallString", un + L" /quiet");
    text(L"URLInfoAbout", L"https://github.com/AD8MP/OpenLogBook");
    DWORD size = 0; for (auto& f : files_) size += f.size;
    num(L"EstimatedSize", size / 1024); num(L"NoModify", 1); num(L"NoRepair", 1);
    RegCloseKey(k);
}
// Checks the folder, asks what must be asked, installs. "" when done, "-" when the user went back, else what went wrong
W install(W& dir, bool start_menu, bool desktop) {
    while (dir.size() > 3 && (dir.back() == L'\\' || dir.back() == L' ')) dir.pop_back();
    for (auto& c : dir) if (c == L'/') c = L'\\';
    if (dir.size() < 4 || !(dir[1] == L':' || dir.substr(0, 2) == L"\\\\")) return L"Give a full folder name, such as C:\\OpenLogBook.";
    if (inside(dir, known(FOLDERID_ProgramFilesX64)) || inside(dir, known(FOLDERID_ProgramFilesX86)) || inside(dir, known(FOLDERID_Windows)))
        return L"OpenLogBook keeps your log beside the program, and Windows does not let programs write in this folder.\n\nChoose a folder of your own.";
    if (!is_ours(dir) && !empty_dir(dir)) {
        const W sub = join(dir, APP);
        if (say(L"This folder has other files in it:\n" + dir + L"\n\nInstall in a new folder there instead?\n" + sub, MB_YESNO | MB_ICONQUESTION) != IDYES)
            return quiet_ ? L"The folder has other files in it." : L"-";
        dir = sub;
        if (!is_ours(dir) && !empty_dir(dir)) return L"That folder has other files in it too. Choose another one.";
    }
    const W had = file_version(join(dir, EXE));
    if (number(had) > number(VER_WIDE) && say(L"This folder has a newer version, " + had + L".\n\nReplace it with " VER_WIDE L"?", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
        return quiet_ ? L"A newer version is installed." : L"-";
    while (locked(join(dir, EXE)) || locked(join(dir, L"libsqlite3-0.dll")))
        if (quiet_ || say(L"OpenLogBook is running. Close it, then choose Retry.", MB_RETRYCANCEL | MB_ICONINFORMATION) != IDRETRY) return quiet_ ? L"OpenLogBook is running." : L"-";
    const W e = put_files(dir);
    if (!e.empty()) return e;
    register_app(dir);
    if (start_menu) make_link(known(FOLDERID_Programs), dir);
    if (desktop) make_link(known(FOLDERID_Desktop), dir);
    return L"";
}

enum { ID_DIR = 100, ID_BROWSE, ID_MENU, ID_DESK, ID_GO = IDOK, ID_CLOSE = IDCANCEL };
int dpi_ = 96; HFONT font_, bold_; HWND head_, info_, label_, edit_, browse_, menu_, desk_, note_, go_, close_;
W dir_; bool done_ = false;
int S(int v) { return MulDiv(v, dpi_, 96); }
HWND add(const wchar_t* cls, const W& t, DWORD style, int x, int y, int w, int h, int id = 0, DWORD ex = 0) {
    HWND c = CreateWindowExW(ex, cls, t.c_str(), WS_CHILD | WS_VISIBLE | style, S(x), S(y), S(w), S(h), main_, (HMENU)(INT_PTR)id, nullptr, nullptr);
    SendMessageW(c, WM_SETFONT, (WPARAM)font_, 0);
    return c;
}
W text_of(HWND h) { wchar_t b[2048]; return W(b, GetWindowTextW(h, b, 2048)); }
void show_kind() {   // new, update or the same again
    const W d = text_of(edit_), v = file_version(join(d, EXE));
    SetWindowTextW(info_, (!v.empty() ? (v == VER_WIDE ? L"This folder has version " + v + L" already. It will be put in again." : L"This folder has version " + v + L". It will be updated.") + L" Your log and settings stay as they are."
                          : is_ours(d) ? W(L"Your log from an earlier installation is in this folder and will be used.") : W(L"Your log will be kept in this folder, beside the program.")).c_str());
    SetWindowTextW(go_, v.empty() || v == VER_WIDE ? L"Install" : L"Update");
}
void browse() {
    IFileDialog* d = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileDialog, (void**)&d))) return;
    d->SetOptions(FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM); d->SetTitle(L"Folder for OpenLogBook");
    IShellItem* i = nullptr; PWSTR p = nullptr;
    if (SUCCEEDED(d->Show(main_)) && SUCCEEDED(d->GetResult(&i))) {
        if (SUCCEEDED(i->GetDisplayName(SIGDN_FILESYSPATH, &p))) { W t = p; if (!is_ours(t) && !empty_dir(t)) t = join(t, APP); SetWindowTextW(edit_, t.c_str()); }
        CoTaskMemFree(p); i->Release();
    }
    d->Release();
}
void go() {
    if (done_) {
        ShellExecuteW(nullptr, L"open", join(dir_, EXE).c_str(), nullptr, dir_.c_str(), SW_SHOWNORMAL);
        DestroyWindow(main_); return;
    }
    dir_ = text_of(edit_);
    EnableWindow(go_, FALSE); SetCursor(LoadCursor(nullptr, IDC_WAIT));
    const W e = install(dir_, SendMessageW(menu_, BM_GETCHECK, 0, 0) == BST_CHECKED, SendMessageW(desk_, BM_GETCHECK, 0, 0) == BST_CHECKED);
    EnableWindow(go_, TRUE); SetCursor(LoadCursor(nullptr, IDC_ARROW));
    if (e == L"-") return;
    if (!e.empty()) { say(e, MB_ICONWARNING); SetFocus(edit_); return; }
    done_ = true;
    SetWindowTextW(head_, L"OpenLogBook " VER_WIDE L" is installed");
    SetWindowTextW(info_, L"First time? Enter your callsign and grid square in Settings, then choose Data > Update ALL offline data.");
    SetWindowTextW(label_, L"Installed in:"); SetWindowTextW(edit_, dir_.c_str()); SendMessageW(edit_, EM_SETREADONLY, TRUE, 0);
    SetWindowTextW(note_, L"To remove it: Windows Settings > Apps > Installed apps. Your log is kept.");
    for (HWND h : {browse_, menu_, desk_}) ShowWindow(h, SW_HIDE);
    SetWindowTextW(go_, L"Start OpenLogBook"); SetWindowTextW(close_, L"Close"); SetFocus(go_);
}
LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_COMMAND:
        if (LOWORD(w) == ID_GO) go();
        else if (LOWORD(w) == ID_CLOSE) DestroyWindow(h);
        else if (LOWORD(w) == ID_BROWSE) browse();
        else if (LOWORD(w) == ID_DIR && HIWORD(w) == EN_CHANGE && !done_ && note_) show_kind();
        return 0;
    case WM_CTLCOLORSTATIC: SetBkMode((HDC)w, TRANSPARENT); return (LRESULT)GetSysColorBrush(COLOR_WINDOW);
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int window(HINSTANCE inst) {
    INITCOMMONCONTROLSEX ic = {sizeof ic, ICC_STANDARD_CLASSES}; InitCommonControlsEx(&ic);
    HDC dc = GetDC(nullptr); dpi_ = GetDeviceCaps(dc, LOGPIXELSY); ReleaseDC(nullptr, dc);
    NONCLIENTMETRICSW nm = {}; nm.cbSize = sizeof nm; SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof nm, &nm, 0);
    font_ = CreateFontIndirectW(&nm.lfMessageFont); LOGFONTW b = nm.lfMessageFont; b.lfHeight = b.lfHeight * 3 / 2; b.lfWeight = FW_SEMIBOLD; bold_ = CreateFontIndirectW(&b);
    WNDCLASSEXW c = {}; c.cbSize = sizeof c; c.lpfnWndProc = proc; c.hInstance = inst; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); c.hCursor = LoadCursor(nullptr, IDC_ARROW);
    c.hbrBackground = GetSysColorBrush(COLOR_WINDOW); c.lpszClassName = L"OpenLogBookSetup"; RegisterClassExW(&c);
    RECT r = {0, 0, S(560), S(286)}, a; const DWORD st = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    AdjustWindowRect(&r, st, FALSE); SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0);
    const int w = r.right - r.left, h = r.bottom - r.top;
    main_ = CreateWindowExW(0, c.lpszClassName, L"OpenLogBook Setup", st, (a.left + a.right - w) / 2, (a.top + a.bottom - h) / 2, w, h, nullptr, nullptr, inst, nullptr);
    HWND ico = add(L"STATIC", L"", SS_ICON | SS_REALSIZECONTROL, 20, 18, 48, 48);
    SendMessageW(ico, STM_SETICON, (WPARAM)LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, S(48), S(48), 0), 0);
    head_ = add(L"STATIC", L"Install OpenLogBook " VER_WIDE, SS_NOPREFIX, 84, 16, 456, 28); SendMessageW(head_, WM_SETFONT, (WPARAM)bold_, 0);
    info_ = add(L"STATIC", L"", SS_NOPREFIX, 84, 48, 456, 40);
    label_ = add(L"STATIC", L"&Folder:", 0, 20, 98, 520, 18);
    edit_ = add(L"EDIT", first_folder(), WS_TABSTOP | ES_AUTOHSCROLL, 20, 118, 424, 25, ID_DIR, WS_EX_CLIENTEDGE);
    browse_ = add(L"BUTTON", L"&Browse...", WS_TABSTOP, 452, 117, 88, 27, ID_BROWSE);
    menu_ = add(L"BUTTON", L"Add it to the &Start menu", WS_TABSTOP | BS_AUTOCHECKBOX, 20, 156, 520, 22, ID_MENU);
    desk_ = add(L"BUTTON", L"Put a shortcut on the &desktop", WS_TABSTOP | BS_AUTOCHECKBOX, 20, 180, 520, 22, ID_DESK);
    note_ = add(L"STATIC", L"Free software under the GNU General Public License v3. No administrator password is needed.", SS_NOPREFIX, 20, 212, 520, 18);
    go_ = add(L"BUTTON", L"Install", WS_TABSTOP | BS_DEFPUSHBUTTON, 288, 242, 156, 30, ID_GO);
    close_ = add(L"BUTTON", L"Cancel", WS_TABSTOP, 452, 242, 88, 30, ID_CLOSE);
    for (HWND k : {menu_, desk_}) SendMessageW(k, BM_SETCHECK, BST_CHECKED, 0);
    show_kind(); ShowWindow(main_, SW_SHOW); SetFocus(go_);
    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) if (!IsDialogMessageW(main_, &m)) { TranslateMessage(&m); DispatchMessageW(&m); }
    return done_ ? 0 : 1;
}
#else
void drop_link(const W& folder, const W& dir) {
    for (auto n : {L".lnk", L" (2).lnk"}) {
        const W p = join(folder, W(APP) + n);
        if (exists(p) && same(link_target(p), join(dir, EXE))) DeleteFileW(p.c_str());
    }
}
int uninstall(const W& dir) {   // runs from the temporary folder, so that uninstall.exe itself can go too
    if (dir.empty() || !(exists(join(dir, L"uninstall.exe")) || exists(join(dir, EXE)))) return 1;
    while (locked(join(dir, EXE)))
        if (quiet_ || say(L"OpenLogBook is running. Close it, then choose Retry.", MB_RETRYCANCEL | MB_ICONINFORMATION) != IDRETRY) return 1;
    bool ok = true;
    for (auto n : PROGRAM_FILES) {
        const W p = join(dir, n);
        for (int i = 0; i < 40 && exists(p) && !DeleteFileW(p.c_str()); i++) Sleep(150);   // the first uninstall.exe may still be closing
        ok = ok && !exists(p);
    }
    drop_link(known(FOLDERID_Programs), dir); drop_link(known(FOLDERID_Desktop), dir);
    if (same(reg_text(L"InstallLocation"), dir)) RegDeleteKeyW(HKEY_CURRENT_USER, KEY);
    SetCurrentDirectoryW(known(FOLDERID_Windows).c_str());
    const bool gone = RemoveDirectoryW(dir.c_str());   // only when nothing is left in it
    say(!ok ? L"Some program files could not be removed from\n" + dir : gone ? W(L"OpenLogBook was removed.") : L"OpenLogBook was removed.\n\nYour log, settings and other files are still in\n" + dir, MB_ICONINFORMATION);
    return ok ? 0 : 1;
}
#endif
}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    int n = 0; W dir, from; bool shortcuts = true; PWSTR* v = CommandLineToArgvW(GetCommandLineW(), &n);
    for (int i = 1; i < n; i++) {
        const W a = v[i];
        if (same(a, L"/quiet")) quiet_ = true;
        else if (same(a, L"/noshortcuts")) shortcuts = false;
        else if (same(a.substr(0, 5), L"/dir=")) dir = a.substr(5);
        else if (same(a.substr(0, 6), L"/from=")) from = a.substr(6);
    }
#ifdef UNINSTALL
    (void)inst; (void)shortcuts;
    if (!from.empty()) return uninstall(from);
    dir = parent(own_path());
    if (!quiet_ && say(L"Remove OpenLogBook from this computer?\n\n" + dir + L"\n\nOnly the program is removed. Your log, settings, photos and contests stay in the folder.", MB_YESNO | MB_ICONQUESTION) != IDYES) return 1;
    wchar_t t[MAX_PATH + 1]; GetTempPathW(MAX_PATH, t);
    const W copy = join(t, L"OpenLogBook-uninstall-" + std::to_wstring(GetCurrentProcessId()) + L".exe");
    if (!CopyFileW(own_path().c_str(), copy.c_str(), FALSE)) { say(L"The uninstaller could not start.\n\n" + error_text(GetLastError()), MB_ICONWARNING); return 1; }
    W cmd = L"\"" + copy + L"\" " + (quiet_ ? L"/quiet " : L"") + L"\"/from=" + dir + L"\"";
    STARTUPINFOW si = {}; si.cb = sizeof si; PROCESS_INFORMATION pi;
    if (!CreateProcessW(copy.c_str(), &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, t, &si, &pi)) return 1;
    AllowSetForegroundWindow(pi.dwProcessId);
    return 0;
#else
    if (!load_payload()) { say(L"This installer is damaged. Download it again.", MB_ICONERROR); return 1; }
    if (!quiet_) return window(inst);
    if (dir.empty()) dir = first_folder();
    return install(dir, shortcuts, shortcuts).empty() ? 0 : 1;
#endif
}
