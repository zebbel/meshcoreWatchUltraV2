# Daily step count

[Manual home](../README.md) · [Section index](README.md)

Application-only RAM accumulator; no SD files, persistence, new tasks, timers,
periodic polling or BHI260AP configuration changes.

From any WatchUI application screen/controller:

```cpp
#include "DailySteps.h"
const uint32_t steps = daily_steps::get_steps();
```

Both functions are WatchUI-owner-only. `get_steps()` reconciles before reading;
`update()` is called on startup and on the existing owner activity pass, including when the display sleeps. Global MotionStatusChanged remains subscribed to wake the owner; MotionStatusChanged/Overflow directly reconcile only in headless display-fault mode where the activity observer is skipped. Cached
sensor snapshots and the native clock are read; no hardware transaction or
refresh request is made. Repeated reads of one sample add zero.

The first valid sensor observation establishes a baseline (daily count zero).
Subsequent nondecreasing counts in the same generation and epoch add their
unsigned difference, saturating at UINT32_MAX. Invalid samples are ignored;
when the sensor restarts, the epoch changes, or the count decreases, the next
valid observation establishes a new baseline without discarding accumulated
steps. Steps before a new baseline cannot reliably be recovered. The raw
hardware counter is never reset by this application.

LocalTime.h shares the existing German CET/CEST calculation with InfoScreen,
including the local calendar date at midnight. The first valid date adopts the
current accumulated count. An observed date change (including a backward date
correction) clears the count and establishes a new baseline. Invalid time
postpones the reset until a valid date is available. There is no scheduled
midnight wake; the next update/read detects the rollover. Reports spanning
midnight cannot be split precisely; steps may be lost at rollover or attributed
to the new day when a delayed sample arrives. Watch restart clears all state.

Info refreshes the steps from the cached accumulator on entry/wake, MotionStatusChanged, overflow and its existing visible one-second clock timer. No separate step timer is needed.

Target verification: build with native ESP-IDF, confirm the first baseline,
walk with panel awake and asleep, check repeated reads, local midnight and
CET/CEST date boundaries, sensor restart/re-enable if practical, and watch
restart. Existing clock and wrist wake should remain unchanged.
