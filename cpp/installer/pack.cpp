// Build tool of the installer. "pack version" writes build\version.h from the version in openlogbook.exe, so the two cannot differ;
// "pack files" writes build\payload.bin with the program files.
#include "payload.h"
#include <compressapi.h>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
using Bytes = std::vector<BYTE>;
static bool read(const std::wstring& p, Bytes& b) {
    FILE* f = _wfopen(p.c_str(), L"rb"); if (!f) { fwprintf(stderr, L"cannot read %ls\n", p.c_str()); return false; }
    fseek(f, 0, SEEK_END); b.resize(ftell(f)); rewind(f); const bool ok = fread(b.data(), 1, b.size(), f) == b.size(); fclose(f); return ok && !b.empty();
}
int main(int argc, char** argv) {
    const std::wstring root = L"..\\..\\", sources[] = {root + L"openlogbook.exe", root + L"libsqlite3-0.dll", L"..\\res\\README-Windows.txt", root + L"LICENSE", root + L"THIRD-PARTY-NOTICES.txt", L"build\\uninstall.exe"};
    if (argc > 1 && !strcmp(argv[1], "version")) {
        DWORD z, n = GetFileVersionInfoSizeW(sources[0].c_str(), &z); Bytes b(n + 1); VS_FIXEDFILEINFO* v; UINT len;
        if (!n || !GetFileVersionInfoW(sources[0].c_str(), 0, n, b.data()) || !VerQueryValueW(b.data(), L"\\", (void**)&v, &len)) { fprintf(stderr, "build openlogbook.exe first\n"); return 1; }
        const int a = HIWORD(v->dwFileVersionMS), c = LOWORD(v->dwFileVersionMS), d = HIWORD(v->dwFileVersionLS);
        FILE* f = fopen("build\\version.h", "w"); if (!f) return 1;
        fprintf(f, "#define VER_TEXT \"%d.%d.%d\"\n#define VER_WIDE L\"%d.%d.%d\"\n#define VER_NUM %d,%d,%d,0\n", a, c, d, a, c, d, a, c, d); fclose(f);
        printf("%d.%d.%d\n", a, c, d); return 0;
    }
    Bytes all; DWORD count = 0;
    for (auto name : PROGRAM_FILES) {
        Bytes b; if (!read(sources[count], b)) return 1;
        if (wcsstr(name, L".txt")) { Bytes t; for (BYTE c : b) if (c != '\r') { if (c == '\n') t.push_back('\r'); t.push_back(c); } b = t; }
        PayloadFile f = {}; wcscpy(f.name, name); f.size = (DWORD)b.size(); count++;
        all.insert(all.end(), (BYTE*)&f, (BYTE*)&f + sizeof f); all.insert(all.end(), b.begin(), b.end());
    }
    COMPRESSOR_HANDLE h; SIZE_T n = 0; Bytes out(all.size() + 65536);
    if (!CreateCompressor(COMPRESS_ALGORITHM_LZMS, nullptr, &h) || !Compress(h, all.data(), all.size(), out.data(), out.size(), &n)) { fprintf(stderr, "compression failed %lu\n", GetLastError()); return 1; }
    PayloadHead head = {(DWORD)all.size(), payload_crc(all.data(), all.size()), count};
    FILE* f = fopen("build\\payload.bin", "wb"); if (!f) return 1;
    const bool ok = fwrite(&head, sizeof head, 1, f) == 1 && fwrite(out.data(), 1, n, f) == n; 
    return fclose(f) == 0 && ok ? 0 : 1;
}
