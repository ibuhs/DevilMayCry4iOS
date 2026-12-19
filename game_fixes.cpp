// Devil May Cry 4, default.xex 0.0.0.3 (title 434307DF, media 6729D527). Hooks into the translated
// code, added as the port needs them.
#include "dmc4_pch.h"

#include <sched.h>
#include <time.h>

#include <chrono>

// The XDK Direct3D library waits for the GPU (ring buffer space, fences, the swap) in loops that
// call sub_82161DA8 until the GPU has caught up. The check looks for a GPU hang and returns 1 to
// keep waiting, and pauses with db16cyc instructions, which translate to nothing, so the render
// thread spun a host core (97-100% on the Mac behind the logos and the opening scene). A check that
// says "keep waiting" yields during the first millisecond of a wait, so short waits end as soon as
// the GPU catches up, and sleeps 0.1 ms at a time after that. A check that comes more than 2 ms
// after the previous one starts a new wait.
namespace {
using Clock = std::chrono::steady_clock;
thread_local Clock::time_point g_gpu_wait_started;
thread_local Clock::time_point g_gpu_wait_last;
}  // namespace

REX_EXTERN(__imp__sub_82161DA8);
REX_HOOK_RAW(sub_82161DA8) {
  __imp__sub_82161DA8(ctx, base);
  if (ctx.r3.u32 == 0) {
    return;
  }
  const Clock::time_point now = Clock::now();
  if (now - g_gpu_wait_last > std::chrono::milliseconds(2)) {
    g_gpu_wait_started = now;
  }
  g_gpu_wait_last = now;
  if (now - g_gpu_wait_started < std::chrono::milliseconds(1)) {
    sched_yield();
  } else {
    const timespec pause = {0, 100000};
    nanosleep(&pause, nullptr);
  }
}
