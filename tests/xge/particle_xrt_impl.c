/* CPU tests compile the same vendored runtime/profile without the GPU or XUI. */
#if defined(__GNUC__) && !defined(__clang__)
/* GCC -O1 cannot prove that the vendored integer formatter initializes its outputs. */
#pragma GCC diagnostic push
#pragma GCC diagnostic warning "-Wmaybe-uninitialized"
#endif
#define XRT_IMPLEMENTATION
#include "xge.h"
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic pop
#endif
