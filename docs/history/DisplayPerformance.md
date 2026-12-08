# Display performance history and cleanup

[Current display driver](../hardware/CO5300.md) · [Current LVGL port](../watch_ui/LvglPort.md) · [Stage 8 specification](../WATCH_UI_STAGE8.md) · [Roadmap](../ROADMAP.md)

## Published milestones and evidence

The display is 410 × 502 pixels (205,820 pixels / 411,640 RGB565 bytes). Timing reports measure elapsed software phases, including scheduling and overlap, not isolated renderer CPU time, optical scan-out or electrical SCLK. Values below refer to the supplied historical logs; startup contention outliers are not silently treated as a representative steady-state frame.

| Stage | Implemented change | Target observations / decision |
| --- | --- | --- |
| 8.9 | 50-row PSRAM double-buffer pipeline and internal scratch | Native startup and full-frame timings reported; 153–409 ms in six early passes. |
| 8.10 | Full-capacity render-first buffer, scoped 240 MHz lock, wake reuse | Full-frame flush roughly 74 ms; user continued optimization. |
| 8.11 | Two internal DMA slots, bulk copy and byte swap | Full flush 61.6–68.5 ms; routine brightness-driver INFO suppressed, BHI sensor names improved. |
| 8.12 | LVGL RGB565_SWAPPED, no LVGL-path byte conversion | Scratch mode 26.37–28.99 ms flush; direct PSRAM DMA failed with TX underflow during startup. User disabled direct DMA and published `86c00ee`. |
| 8.13 | Private LVGL-only `-O2` | Main screen repeat 199.792 ms total, 172.666 ms before flush and 27.126 ms flush; one earlier 541.558 ms outlier. Published `3fb8f625`. |
| 8.14 | Screen-sized PARTIAL dirty bands; bounded TE | One widget update: 126,280 B, 7 transfers, 25.483 ms total, 9.316 ms flush. Seven visible complete frames with TE: 7 edges, 0 timeouts, mean wait 5.377 ms, mean phase excluding TE 26.453 ms. Published `f1f77a2` with TE enabled. |
| 8.15 | Dedicated display QSPI requested 80 MHz | Native startup passed. Three visible frames with TE edges and zero timeouts. Two normal visible full-frame phases excluding TE: 23.599 and 21.163 ms (mean 22.381 ms); one slow startup Main frame excluded. Published `8e51b1ba`. |

The ideal raw full-frame data time is 20.582 ms at 40 MHz and 10.291 ms at 80 MHz with four lanes, ignoring overhead. Actual 80 MHz signal frequency, long-term optical stability and energy savings have not been independently measured. TE aligns transfer start, not an atomic frame swap. At 80 MHz, CPU memory preparation is a likely limiting factor; the supplied timings do not prove an exclusive bottleneck. No further speculative transport optimization is planned.

## Stage 8.16 — cleanup

**Baseline:** `zebbel/meshcoreWatchUltraV2`, `main`, `8e51b1ba030e5ccf293d4f4237e98439d7081b72`. The user requested removal of unnecessary test code and READMEs, documentation update, and deferral of SD image loading until needed. The Main screen image is test content, but its designer/export files remain user-owned and unchanged. Stage 9 follows this cleanup after target verification and user publication.

### Removed or simplified

- Failed direct-PSRAM DMA path, pointer/alignment checks, borrowed-frame tail allocation, direct-DMA flag/switch and `TransferStats::direct_bytes` experiment counter; the `draw_wire_frame` convenience API now always uses private scratch. Both public draw APIs and native-to-wire conversion remain available.
- Legacy renderer/transport A/B switches (`render_swapped_rgb565`, `prefer_full_frame`, `dirty_regions`, `use_double_buffer`, `pipeline_full_transfer`, `boost_render_cpu`, `reuse_blank_frame`). Production behavior is the previously published enabled path, including real low-memory and lock-failure fallbacks.
- Detailed refresh INFO log defaults to off (`log_refresh_timings=false` in `LvglPort.cpp`); enable in source only for deliberate measurements. Driver transfer counters remain active; the port skips diagnostic snapshots/clock sampling by default. Normal startup, fault and TE warnings remain. Stage labels removed from current build/System comments/logs.
- Eight temporary stage-specific root READMEs; historical instructions and evidence survive in the pinned previous tree and this history record. No tracked standalone test/mocks folder was found in the baseline inventory. No tests or patch/deletion scripts are shipped.

### Preserved

80 MHz requested QSPI, 40 MHz source rollback, TE enabled with bounded wait and failure recovery, RGB565_SWAPPED, screen-sized PARTIAL mode, automatic small/single-buffer allocation fallback, 41,000-byte internal scratch, one outstanding SDK color transfer, final drain, fail-closed recovery, blank-frame reuse, 80–240 MHz system policy, scoped CPU boost, LVGL-only `-O2`, SDK pins and assertions. No network, sensor, storage, EEZ/application or persistent schema changes. The optional wrist diagnostics are retained because they are a documented public mechanism, not a temporary checker. The driver still supports native-order drawing and its conversion helper. The direct-PSRAM experiment is recoverable from Git history, not a live fallback.

### Local installation and deletions

Extract the Stage 8.16 ZIP into the repository root at the verified baseline, preserving any overlapping local user edits. A ZIP cannot delete existing files. Remove **only** these eight tracked root files:

```bash
git rm -- README_STAGE8_8_APPLICATION.md README_STAGE8_9.md README_STAGE8_10.md README_STAGE8_11.md README_STAGE8_12.md README_STAGE8_13.md README_STAGE8_14.md README_STAGE8_15.md
```

This stages deletions locally; it does not commit or push. Do not delete the root `README.md`, documentation index files, licenses, generated UI files or pinned dependencies. Original copies of the eight files are preserved at [the exact Stage 8.15 baseline](https://github.com/zebbel/meshcoreWatchUltraV2/tree/8e51b1ba030e5ccf293d4f4237e98439d7081b72).

```bash
idf.py build
idf.py flash monitor
```

Expected startup: requested `80000000 Hz`, `TE synchronization: enabled (GPIO6)`, `Internal DMA transport: pipelined`, and `mode=dirty` (or `mode=partial` only if screen-sized PSRAM allocation fails). The obsolete direct-DMA startup line and routine `LvglPort: service/full: wall=...` timing reports should no longer appear in the normal build. Verify page transitions and widget updates look correct, blank wake/sleep works, touch/buttons/wrist operate normally, charging state/brightness behaves as before and MeshCore/SD/BLE initialize. No erasing NVS or formatting SD. Publish locally only after verification.

### Regression and limitations

The two actual driver/port translation units and the associated headers used for regression were reconstructed from previous complete-file overlays and checked against the GitHub blob IDs at the stated baseline. GCC C++17, `-O2 -Wall -Wextra -Werror -fsanitize=undefined` and the existing external SDK/LVGL mocks were used. Tests executed outside the firmware tree.

| Suite | Executions | Result |
| --- | ---: | --- |
| Baseline driver / LVGL port | 13 + 19 | Passed |
| Cleaned 80 MHz driver (with explicit SPI configuration and wire-order checks) | 14 | Passed |
| Cleaned driver with 40 MHz and TE disabled (temporary source variant) | 14 | Passed |
| Cleaned LVGL port, default diagnostics off | 19 | Passed |
| Cleaned LVGL port with diagnostics enabled in temporary host source | 19 | Passed |
| System/VBUS guard | 1 | Passed |
| CMake fixture, LVGL C/C++ and unrelated component | Configuration, build and compile-command check | Passed |

The 67 cleaned C++ scenario executions (32 baseline executions separately) passed with no UBSan report. The LCD IO mock also asserted quad mode, queue depth one, the configured clock and no direct PSRAM DMA; wire-order full-frame bytes matched the source exactly. The normal LVGL logs contained no per-refresh timing or blank-reuse INFO lines; the diagnostic build produced timing output. The CMake fixture retained `-Og -O2` for both LVGL languages, with `-Og` only for the unrelated component. The suites cover full-frame native conversion and scratch slot integrity, invalid geometry, allocation failures, submission/drain faults including retained scratch, asynchronous completion, blank wake, dirty band exact counts and nonzero Y, screen changes, TE edge/timeout/setup failure and wake recovery, CPU lock failure and low-memory single/double-buffer fallback. Mock tests do not render actual LVGL pixels or verify physical QSPI timing. Native ESP-IDF toolchain unavailable in the host; full target build, physical regression and Stage 9 power measurements remain pending. No firmware release or GitHub modification has been made by the assistant.

## Stage 11 note

The earlier profiling controls and transfer counters described above are historical; Stage 11 removes them. No new performance or electrical measurement is claimed.
