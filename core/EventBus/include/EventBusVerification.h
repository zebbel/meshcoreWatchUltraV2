#pragma once
// Only defined by a hardware-verification build. Not a production API.
namespace events::verification {
    struct StartupQueueResult { unsigned passed=0, failed=0; };
    inline constexpr unsigned expected=8;
    StartupQueueResult startup_queue_result();
}
