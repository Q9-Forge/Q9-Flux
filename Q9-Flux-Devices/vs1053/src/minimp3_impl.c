//-------------------------------------------------------------------------------------------------
// File:        minimp3_impl.c
//
// Description: The one translation unit with the minimp3 decoder implementation (vendored,
//              third_party/minimp3, CC0). Compiled with relaxed warnings like other third-party
//              code; the emulator code includes only the declarations.
// Owner:       afoe / ada
// Version:     0.10
//
// Edition History
//---------+-----+--------------------------------------------------------------------------+------
// Date    | Ver.| Description                                                              | By
//---------+-----+--------------------------------------------------------------------------+------
// 26-11-28| 0.10| Initial version                                                          | ada
//---------+-----+--------------------------------------------------------------------------+------

#define MINIMP3_IMPLEMENTATION
#include "../third_party/minimp3/minimp3.h"
