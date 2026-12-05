# Stage 8.15 — Experimental 80 MHz Display QSPI

Baseline: user-published GitHub `main`, `f1f77a2dabce7257a583ef9081df8a5240c5ff09`.

## Change

The dedicated CO5300 SPI3 QSPI interface requests 80 MHz, as authorized. The single repository-owned setting is in `hardware/CO5300/include/CO5300.h`:

```cpp
constexpr unsigned qspi_clock_hz = 80000000;
```

The existing LCD IO initialization passes this to `cfg.pclk_hz`. This applies to commands and pixel data. ESP-IDF supports an 80 MHz master setting; this does not establish CO5300 or watch PCB timing margin. The public LCD IO interface does not expose an actual SPI device clock getter, so the log identifies the requested clock. Measure GPIO40 (SCLK) if exact frequency is needed.

Stage 8.14 features are preserved: TE enabled, dirty-region rendering, RGB565_SWAPPED, 41,000-byte internal DMA scratch, 21 transfers per ordinary complete frame, direct PSRAM DMA disabled, LVGL-only -O2 and 240 MHz render boost. No changes to shared SPI2, SD, LoRa, BLE, power policy, generated EEZ files or logo. No new build parameters.

## Build and flash

Extract the overlay into the existing repository root, replacing the included files.

```sh
idf.py build
idf.py flash monitor
```

Expected startup lines (timestamps omitted):

```text
CO5300: Initialized: 410x502 RGB565, SPI3 QSPI requested 80000000 Hz, offset=(22,0); sleeping, ALDO2 retained
CO5300: Direct PSRAM DMA: off (aligned full-frame regions only)
CO5300: TE synchronization: enabled/experimental (GPIO6)
LvglPort: Ready: ... mode=dirty ...
```

## Hardware comparison and acceptance

Stage 8.14 reference: 411,640-byte full frame at 40 MHz, 21 transfers, mean visible transfer phase excluding TE wait about 26.45 ms. All seven tested visible full frames observed a TE edge and zero timeouts. Dirty-region sample: 126,280 bytes, 7 transfers, 25.483 ms wall.

Theoretical pixel payload times (four bits per SCLK): 20.582 ms at 40 MHz, 10.291 ms at 80 MHz. These exclude command, DMA, copying, and scheduling overhead. The prior 16–17 ms copy time can limit the speedup despite overlapping copying with DMA. TE waits are also variable. Compare full-screen `flush_phase - te_wait` rather than raw wall time alone.

1. Check startup and colors, particularly fine text, all solid colors, full-screen transitions, and dirty clock/battery updates.
2. Repeat page switches and sleep/wake cycles, on USB and battery, with BLE and LoRa active. Check startup SD activity and safe shutdown. Look for wrong colors, missing pixels, horizontal artifacts, blank screen, freezes, DMA errors or TE timeouts. A successful driver return does not prove pixel integrity.
3. Capture several complete 411,640-byte refresh logs with `te_wait`, `flush_phase`, `copy` and `before_flush`, plus small updates. Compare visible tearing and latency with Stage 8.14.
4. If any instability or corruption occurs, revert `qspi_clock_hz` to `40000000`, build and flash normally. Keep direct PSRAM DMA disabled. No automatic speed switching or retry is added; a failed transfer uses existing fault behavior. If normal startup is impossible, the existing USB download/flash recovery remains available.

## Verification scope

Baseline files checked against GitHub blob hashes; the only baseline discrepancy in the Stage 8.14 overlay was the user's TE enable setting, restored and hash-verified before editing. The source change is limited to the clock constant, comment, compile-time range check, and requested-clock log. Host checks validate the header's 80 MHz and 40 MHz configurations and preservation of existing transfer/TE/byte-order settings. The ESP-IDF v6.1.1 toolchain is unavailable in this environment: no native build or physical display test performed. No tests, mocks, or patch scripts in delivery. No GitHub changes or release.

Suggested commit after hardware acceptance: `Stage 8.15 - 80 MHz QSPI Display Clock`.
