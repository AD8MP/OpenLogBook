#pragma once
#include "util.h"
// A small zip reader (stored and deflated members, no encryption, under 4 GB). Built in so that the callsign
// lists do not depend on Windows' tar.exe, which Wine on Linux does not have. Both throw std::runtime_error.
StrVec zip_names(const Str& zip);                                       // the names of the files inside
void zip_extract(const Str& zip, const Str& member, const Str& dest);   // unpack one of them to the file dest
Str inflate_bytes(const Str& packed);                                   // raw deflate data (no zip around it) unpacked
