#include "patches.h"
#include "misc_funcs.h"

typedef void* (*PrintCallback)(void*, const char*, size_t);
int _Printf(PrintCallback pfn, void* arg, const char* fmt, va_list ap);

static void* puts_callback(void* dst, const char* fmt, size_t size) {
    recomp_puts(fmt, size);
    return (void*)1;
}

RECOMP_EXPORT int recomp_printf(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);

    int ret = _Printf(&puts_callback, NULL, fmt, args);

    va_end(args);

    return ret;
}
