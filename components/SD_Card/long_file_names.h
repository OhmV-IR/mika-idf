// Put in front of every file that can use FatFS, by the project's CMakeLists.txt.
//
// FatFS lists file names in a buffer of 255 bytes. A name has up to 255 characters, which in UTF-8 are up to 3 bytes
// each, and a longer one is given as its short form, such as "______~1.MP3". ESP-IDF has no setting for this, so this
// includes its configuration first and then changes it. All files must agree, because FILINFO holds the buffer.
#pragma once
#if __has_include("ffconf.h")
// As ff.h includes it: it declares functions, which are written in C
#ifdef __cplusplus
extern "C" {
#endif
#include "ffconf.h"
#ifdef __cplusplus
}
#endif
#undef FF_LFN_BUF
#define FF_LFN_BUF (255 * 3)
#endif
