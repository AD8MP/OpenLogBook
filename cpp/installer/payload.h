// The files inside the installer: shared by pack.cpp, which packs them, and setup.cpp, which unpacks them
#pragma once
#include <windows.h>
static const wchar_t* const PROGRAM_FILES[] = {L"openlogbook.exe", L"libsqlite3-0.dll", L"README.txt", L"LICENSE.txt", L"THIRD-PARTY-NOTICES.txt", L"uninstall.exe"};
struct PayloadHead { DWORD size, crc, files; };      // then the files, compressed together (LZMS)
struct PayloadFile { wchar_t name[40]; DWORD size; };   // then its bytes
inline DWORD payload_crc(const BYTE* p, size_t n) {
    DWORD c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (c & 1 ? 0xEDB88320u : 0); }
    return ~c;
}
