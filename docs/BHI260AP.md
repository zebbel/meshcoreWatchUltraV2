# BHI260AP motion foundation (6.4)

User-approved: official Bosch SensorAPI, Klio RAM firmware, wrist tilt ID 67 without algorithm substitution, ALDO4 off when no supported requested feature remains. Independent functions; wrist and steps enabled by default. No custom gesture training, GPS policy or UI changes.

## Build preparation

The Bosch API and Klio firmware are a pinned Git submodule at `third_party/BHI2xy_SensorAPI`, alongside MeshCore and Monocypher. The upstream commit is [177681d120ac42760c9f19505697ccd5c7103e87](https://github.com/boschsensortec/BHI2xy_SensorAPI/tree/177681d120ac42760c9f19505697ccd5c7103e87).

**Legacy Stage 6.4 ZIP installation only:** current Git checkouts already contain the registered Bosch gitlink. If upgrading an old checkout without it, the old ZIP cannot encode a Git index entry (gitlink). From the repository root, register the exact Bosch gitlink and initialize it:

```sh
git add .gitmodules
git update-index --add --cacheinfo 160000,177681d120ac42760c9f19505697ccd5c7103e87,third_party/BHI2xy_SensorAPI
git submodule update --init --recursive
```

These commands stage only the submodule configuration/gitlink and fetch the pinned dependencies; they do not commit, push or publish. Do not run `git submodule update --remote`. If an earlier 6.4 overlay was installed, remove the obsolete `tools/fetch_bhi260ap.py` and its generated `hardware/BHI260AP/vendor/bosch/` directory; neither is used by this revision. If the intermediate patched Git overlay was installed, also remove `hardware/BHI260AP/patches/fifo_safety.patch` and `hardware/BHI260AP/prepare_bosch.cmake`; run `idf.py fullclean` before reconfiguring to discard old generated sources. A fresh installation of this ZIP needs no removal.

**Normal build after the gitlink is recorded:** root CMake configuration automatically initializes missing dependencies or restores clean checkouts to their recorded gitlink revisions. See [Submodules](Submodules.md). In the ESP-IDF environment, from the repository root:

```sh
idf.py reconfigure
idf.py build
```

CMake checks the exact Bosch commit, required files, tracked input cleanliness and original firmware Git blob hash and size. It embeds the immutable 123,696-byte `firmware/bhi260ap_klio/BHI260AP_klio.fw` directly, retaining the basename and existing linker symbols. The firmware is uploaded into sensor RAM; never program sensor flash. No Python downloader or automatic version selection. Root configuration may use Git network access only to obtain a missing pinned revision; the component verification remains read-only. Preserve the Bosch license in source and binary distribution materials (see `hardware/BHI260AP/LICENSE.Bosch`).

The component compiles `bhy2.c`, `bhy2_hif.c` and `bhy2_parse.c` directly from the pinned Bosch checkout, using the original headers and original Klio binary. There are no local SensorAPI patches, generated source copies, or source transformations. Verification is read-only. The ZIP contains only project-owned integration and driver files, not the upstream binary or API files.

The earlier defensive FIFO patches are intentionally removed at the user's request. The project-owned wrapper retains I2C error latching, callback size checks, sensor fault handling, IRQ progress monitoring and shutdown/retry behavior. These checks do not guarantee recovery if an upstream FIFO parser call never returns or masks a parse error. Malformed/truncated records and unknown FIFO events remain hardware validation risks; investigate actual upstream defects before proposing any changes.

## Hardware and ownership

Main owns the driver on shared I2C0, address 0x28, 400 kHz; no reconfiguration of other devices. ALDO4 1.8 V belongs to this motion component while in use. GPIO8 is active-high level IRQ/wake, using the existing GPIO ISR service; the ISR only signals Main. Firmware upload is split into at most eight 64-byte chunks per Main pass. Discovery and FIFO draining use the synchronous Bosch API; a full FIFO may require multiple I2C transfers. No extra permanent task, continuous host accelerometer polling or permanent sleep lock. Bosch context and 2048-byte FIFO buffer allocate in PSRAM, without internal fallback; small I2C transfer staging uses internal Main stack. Apply the LilyGO Ultra top-layer bottom-right orientation remap to both accelerometer and gyro. The actual physical axis orientation requires target verification.

## Features

| Feature | Virtual ID | Default | Host behavior |
|---|---:|---|---|
| wrist | 67 | On | WristTilt event hint |
| step_counter | 52 | On | Cached cumulative count, non-wake FIFO |
| activity | 63 | Off | Activity start/end bit masks |
| stationary | 75 | Off | Detection sequence and receipt time |
| significant_motion | 55 | Off | Detection sequence and receipt time; rearm after detection |
| orientation | 69 | Off | Cached four-way device orientation, non-wake FIFO |
| accelerometer | 4 | Off | One corrected XYZ sample, then disable |
| gyroscope | 13 | Off | One corrected XYZ sample, then disable |

Availability and expected event sizes are checked against the actual loaded firmware. An unsupported request is reported, not silently mapped to a different virtual sensor. `supported`, `requested`, and `active` distinguish capabilities, requested configuration and successfully submitted configuration commands. The hardware must still be validated. No substitute for wrist ID 67 without user approval.

Mask non-wake FIFO, status and debug interrupts; leave wake FIFO and fault interrupts enabled. Step and orientation records can be drained on a wrist/other wake or explicit refresh; no extra idle polling or per-step host wake. The FIFO is finite. Observed overflow meta events increment a counter and invalidate affected cached samples. Activity/stationary/significant-motion notifications can wake the CPU if enabled, but do not imply display wake. The BHI260AP stays powered while another requested supported feature remains active, including steps when wrist wake is disabled. Power-down loses sensor state and requires firmware reload on next enable. Faults mask this driver's own IRQ/wake, attempt rail shutdown and free driver allocations. Explicit retry only; MeshCore continues independently.

## API

```cpp
#include "BHI260AP.h"
using namespace hardware::bhi260ap;
request_enabled(Feature::activity, true);
request_refresh();
const auto s = get_status();
// Later, after the asynchronous command and sample have completed:
request_enabled(Feature::accelerometer, true);
```

`request_enabled`, `request_refresh`, `request_retry` and `get_status` are task-safe. Main-only `init` and `loop`. Requests return admission, not execution status. Persistent feature requests are latest-wins. Accelerometer/gyro requests are independent one-shots at 25 Hz, with 1 s acquisition timeout and 50 ms service deadlines only while pending. Repeated enable during a pending request is idempotent; disable cancels. Pending one-shots expose terminal status, range and signed corrected counts, not SI units. No continuous IMU streaming API. `request_refresh` drains pending records asynchronously; compare `refresh_completed` and `refresh_error`, not the immediate return value. On-change sensors need not produce a new sample during refresh.

`get_status` returns a copy without I2C access. Receipt timestamps are host monotonic time, not sensor measurement time. Steps are a raw cumulative sensor count with validity and an epoch for discontinuities (reenable/reset/decrease); do not infer daily count, persistence across power loss or distance. Activity is a bitset, with known and active masks; conflicting start/end bits mark that activity unknown. Stationary/significant sequences are detections, not continuously verified current motion state. Orientation is four-way device orientation, not a compass heading. No automatic GPS control.

`WristTilt` and `MotionStatusChanged{revision}` are best-effort EventBus hints. Read the cached status for current data; revision, detection sequences and dropped-event counts assist recovery. Wrist events may coalesce in a FIFO batch. Only future WatchUI applies display wake policy. Step events are not individually published. No UI, EEZ or user application changes.

## Verification

Host harness using the actual wrapper and EventBus with mocked Bosch and hardware interfaces: 19,906 assertions passed (includes repeated firmware transfer contract checks), ASan and UBSan enabled. Covered default features, feature independence, non-wake refresh, gesture/status events, FIFO overflow, one-shot sample/cancellation/timeout, unsupported ID 67, rail lifetime, fault/retry and event saturation. These are historical wrapper tests from the original Stage 6.4 delivery, not rerun for this revision; they do not exercise the unmodified Bosch FIFO parser. Host firmware is synthetic, not the Klio binary. Native dependency initialization on the target checkout, native ESP-IDF build, firmware boot, supported virtual IDs, physical gestures, step counts, power draw and automatic light-sleep behavior remain target checks. No harness or simulated firmware included in production delivery.

### Revised dependency integration verification

Ten local integration checks passed using a synthetic Git dependency (test-only commit and firmware hash substitutions) and a stub ESP-IDF registration function: gitlink initialization; direct registration of all three upstream C files, original headers and firmware path and host compilation of synthetic C files; byte-identical checkout and no generated source copies; repeated configuration/build; rejection of missing files, wrong commit, dirty inputs and wrong firmware hash; early component expansion without the checkout and recovery; and seven original hardware/event/license files byte-identical with no downloader or patch. The real Bosch C sources and firmware were not compiled or executed by these tests. Full ESP-IDF 6.1.1 compilation and physical sensor validation remain pending. No test fixture or harness is included in the delivery ZIP.

### Target startup and deferred tests (3 December 2026)

User compiled and booted the unmodified Bosch dependency version under ESP-IDF 6.1.1. Startup logged `BHI260AP: Starting` at 2037 ms with 123696-byte Klio RAM firmware, then `Ready: product=0x89 chip=0x70 kernel=5991 supported=0xFF; GPIO8 high-level wake, nonwake IRQ masked` at 7407 ms. Virtual IDs 67 and 52 enabled at 7407 ms. MeshCore reported ready at 3057 ms (identity valid, SD loaded, LoRa and BLE ready). This confirms native dependency compilation, firmware upload/boot and default virtual sensor configuration, not physical gesture or step event operation. User explicitly deferred physical motion tests: gesture/step accuracy, interrupt processing, automatic light-sleep wake, power draw and long-term stability. User confirmed GitHub update; Stage 6.5 baseline is `9998bbf`. No change to this driver in Stage 6.5.
