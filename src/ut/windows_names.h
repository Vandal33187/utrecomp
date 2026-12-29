#pragma once

// In front of the files that use the names near and far, which the headers of Windows take (CMakeLists.txt)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef near
#undef far
