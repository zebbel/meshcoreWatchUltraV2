# Startup barrier — milestone 2.2

The Startup component is independent of EventBus and all application layers. It owns a statically allocated FreeRTOS EventGroup with one persistent readiness bit. It creates no task, performs no polling during normal waits and does not allocate the EventGroup dynamically.

## API

- `startup::init()`: Main only, once, before creating workers. Invalid initialization aborts rather than letting an unusable system continue.
- `startup::wait()`: blocks a worker until readiness; returns immediately after release. Does not clear the bit. Calling before initialization or from Main before release aborts. Task context only.
- `startup::release()`: Main only, after required initialization; sets the bit permanently. Repeated release is harmless. Invalid owner or missing initialization aborts.
- `startup::is_ready()`: task-safe snapshot, false before initialization. Not an ISR API.

## Integration

Core initializes Startup, Scheduler and then EventBus. Main initializes all layers in the existing order and enters its existing loop. The first call to Core's loop releases the barrier, logs readiness and attempts to publish `SystemReady` once. The existing EventBus and its dispatch budget are unchanged; `SystemReady` is informational, not the gate, and a queue-full failure is logged. A task may start running before this notification is delivered. Never wait for this event instead of the persistent bit.

Because Core runs last in the current main loop, the other layer loops are entered once before release. They are currently empty. When implementing them, guard normal processing with `startup::is_ready()` until the scheduler design explicitly resolves this ordering. Do not block Main on its own barrier.

Future task entry point (illustrative, no new task is created in this delivery):

```cpp
#include "Startup.h"

void worker_task(void *arg){
    startup::wait();
    // Begin normal owner-task processing.
}
```

Worker components declare `PRIV_REQUIRES Startup` if they include the header only in private implementation, or `REQUIRES Startup` if their public headers depend on it. Critical layer initialization must abort or otherwise prevent normal return to Main; optional failures disable the affected capability before return. Worker-specific initialization requiring owner context must complete before readiness if it is a prerequisite; never wait for the barrier while Main waits for that same worker's initialization. The precise worker readiness handshake will be implemented with those tasks.

## Verification

Source prepared; ESP-IDF target build and watch execution pending. Expected serial log: the existing five layer initialization lines, then `core: Startup barrier released` once. No production test tasks or test files are included. Actual blocking and wakeup of workers cannot be demonstrated until those tasks exist. Milestone 2.3 replaces the unconditional one-tick Core delay with Scheduler waiting. See SCHEDULER.md.
