// Force-included by build_timer.cmd: the timer sources use two GCC/Clang spellings that MSVC does not know.
#if defined(_MSC_VER) && !defined(__clang__)
#define __thread __declspec(thread)
#define __attribute__(x)
#endif
