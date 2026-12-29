// Only for the released Linux program, see linux.sh: libstdc++ 16 has these two inside the library, so a program built with it
// wouldn't start on a system with an older one. They wait for an int to change, the only kind this program waits for.
// The names are hidden, other libraries keep using the system's.
#include <atomic>
#include <climits>
#include <cstdlib>

#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>

using Args = std::__detail::__wait_args_base;
using Result = std::__detail::__wait_result_type;

extern "C" {
__attribute__((visibility("hidden"))) Result ut_wait(const void* address, Args& args) __asm__("_ZNSt8__detail11__wait_implEPKvRNS_16__wait_args_baseE");
__attribute__((visibility("hidden"))) void ut_notify(const void* address, bool all, const Args& args) __asm__("_ZNSt8__detail13__notify_implEPKvbRKNS_16__wait_args_baseE");

Result ut_wait(const void* address, Args& args) {
    if (args._M_obj != address || args._M_obj_size != sizeof(int)) abort();
    int old = (int)args._M_old;
    int now = __atomic_load_n((const int*)address, __ATOMIC_SEQ_CST);
    if (now == old) {
        syscall(SYS_futex, address, FUTEX_WAIT_PRIVATE, old, nullptr);
        now = __atomic_load_n((const int*)address, __ATOMIC_SEQ_CST);
    }
    Result out{};
    out._M_val = (unsigned)now;
    out._M_has_val = 1;
    return out;
}

void ut_notify(const void* address, bool all, const Args&) {
    syscall(SYS_futex, address, FUTEX_WAKE_PRIVATE, all ? INT_MAX : 1);
}
}
