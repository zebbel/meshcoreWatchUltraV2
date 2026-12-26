# Daily steps and Activity

[Manual home](../README.md) · [Section index](README.md)

Application-only RAM accumulator and seven-day history; no SD files, persistence, new tasks, timers,
periodic polling or BHI260AP configuration changes.

From any WatchUI application screen/controller:

```cpp
#include "DailySteps.h"
const uint32_t steps = daily_steps::get_steps();
const auto history = daily_steps::get_history();
```

All functions are WatchUI-owner-only. Both getters reconcile before reading;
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
current accumulated count. An observed date change clears the daily count and establishes a new baseline. A backward local date correction additionally clears the history to avoid mixing counts recorded under the wrong date. Invalid time
postpones the reset until a valid date is available. There is no scheduled
midnight wake; the next update/read detects the rollover. Reports spanning
midnight cannot be split precisely; steps may be lost at rollover or attributed
to the new day when a delayed sample arrives. Watch restart clears all state, including history.

Info refreshes the steps from the cached accumulator on entry/wake, MotionStatusChanged, overflow and its existing visible one-second clock timer. No separate step timer is needed.

Target verification: build with native ESP-IDF, confirm the first baseline,
walk with panel awake and asleep, check repeated reads, local midnight and
CET/CEST date boundaries, sensor restart/re-enable if practical, and watch
restart. Existing clock and wrist wake should remain unchanged.

## Activity page

The Activity screen shows today's step count and a seven-column bar chart.
The chart is always ordered Monday to Sunday, but its data represents today
and the preceding six local calendar days, not the current calendar week.
The current weekday is highlighted in green; earlier days are blue.
Missing days and days with zero recorded steps have no visible bar. If local
time has never been valid, the daily count is still available but no day is
highlighted or plotted. When time becomes valid, the accumulated count is
assigned to the current local day.

`History::days` contains one record per weekday, with a contiguous local day
number and step count. `DaySteps::valid()` distinguishes an empty slot from
a known zero. Entries seven or more calendar days old are discarded on
date changes. Forward clock jumps leave skipped days empty; the weekday
that expires is replaced when a new sample is available. The seven records
use 56 bytes of RAM; no data is saved across reboot.

EEZ supplies `activity_steps_value` and `activity_steps_chart`.
`ActivityScreen` configures the seven bars and creates the axis labels once.
The Y-axis starts at zero and rounds its upper bound up to four readable
divisions based on the largest daily count (0–1000 when all counts are zero
or absent). The plotted coordinates are normalized to a safe integer range
for LVGL; labels and the count show real step units. No new timer or task
is added. The screen refreshes on entry, wake and existing owner activity
passes while visible, skipping unchanged history. Back returns to Main.

Check the bar order on a week boundary, missing days after a clock jump,
today's bar and label color, Y-axis scaling and continued step accumulation
while other screens are selected or the display sleeps.
