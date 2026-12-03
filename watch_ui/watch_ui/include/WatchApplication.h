#pragma once

// User-owned application hooks. Called exclusively from the WatchUI task.
// Generated ui_init/ui_tick are invoked by the infrastructure, not by these hooks.
// Keep callbacks bounded and nonblocking. Use public value/mailbox interfaces
// for other owners; no direct access to hardware or other owners' internals.
namespace watch_ui::application {
    void init();  // Once, after EEZ objects exist, before first visible frame.
    void tick();  // Immediately on wake and every 100 ms while awake.
}
