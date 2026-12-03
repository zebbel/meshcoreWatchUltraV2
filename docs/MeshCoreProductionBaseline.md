# Production baseline — 4.6 and 4.7

**Historical 4.6 source:** [`5695b01905db77ff5b207dec6352834bdf696a5f`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/5695b01905db77ff5b207dec6352834bdf696a5f), user-published “implemented Full MeshCore protocol engine and messaging”, 2 December 2026. Target ESP32-S3 / ESP-IDF 6.1.1. This is the reference preceding the production-only cleanup. The subsequent 4.6 clean-tree commit is `84c696f`. No separate ordinary boot log for that clean commit was supplied; the four later 4.7 incremental builds used it. Neither cleanup is a release version increment.

## Recorded development evidence (historical)

| Stage | Reported checks | Failures |
|---|---:|---:|
| 4.6.7b | 249 | 0 |
| 4.6.7c | 249 | 0 |
| 4.6.7d Part 1 | 284 | 0 |
| 4.6.7d Part 2 | 301 | 0 |
| 4.6.7d Part 3 | 307 | 0 |

Totals include aggregate checks, not independent requirements. Final count: advertisement 16, messaging 15, inbox 15, sync 20, advanced 17, scope 10, data 38, CLI 28, local 17, reset 17, protocol 20, storage 36, integration 35, EventBus 8, live integration 9, stability 6. Earlier host storage/lifecycle faults 30/30 used mocks. Historical test implementations and detailed reports remain in the published revision; they are not part of the clean codebase.

- Actual EventBus startup queue filled to 64; overflow counted, dispatch budget 16, recovery observed. Owner burst: 512 attempts, 160 accepted/completed, 352 full-queue rejections, no unexpected errors. Engine and BLE service called on all 48 owner passes, 32 with backlog, but no BLE RX during burst.
- Stability: 384 attempts, 120 accepted/completed, 264 full, zero other errors; 143 read-only samples over 12.076 s. Internal free heap start/min/end 200943/200907/200943 B; PSRAM unchanged. This is not a long-term leak or sustained RF/concurrent BLE test.
- Snapshot sample maximum 439 us, not mutex duration. Instrumented Part 3 max held wall interval 2916 us, max wait 1519 us; Part 2 1663/19311 us. Scheduling and instrumentation included; not hard bounds. Reassess with UI load.
- Actual authenticated phone session, disconnect, authenticated reconnect. Three locally generated Public messages were submitted and marked; two retained while offline. Final observed counts 3/3 submitted/marked, 3 unread, 0 unsynchronized, no drops. By the supplied log end 107 received commands, 328 submitted responses, zero failures. User confirmed all three messages appeared once in the phone app. The final second-reconnect/settle marker was not supplied. These were local injected packets, not physical RF reception.

## Ordinary target boot (4.6.7e, before this cleanup)

User log: build 2 December 2026 15:00:28, ESP-IDF v6.1.1, ELF SHA256 prefix `ffa0313e8`, app version `ea5742f-dirty` (Git-derived, not a release number). Runtime ready at 2117 ms. Existing NVS identity loaded. Original SD mounted, 108 contacts / 2 channels, dirty `0x00`, released/unmounted/powered down. RTC UTC valid. SX1262 initialized, 869618000 Hz / 62500 Hz / SF8 / CR denominator 8, no device errors. BLE request accepted, LoRa and BLE startup reported successful. No development-only messages in this ordinary startup log. The production ELF audit output and phone authentication/reconnect confirmation were not supplied for this particular build.

| Production measurement | Value |
|---|---:|
| Runtime PSRAM | 641064 B |
| Native engine (within Runtime) | 633440 B |
| Internal heap before BLE | 271903 B |
| Internal free after BLE request | 227235 B |
| Largest internal free block after BLE | 147456 B |
| Free PSRAM after BLE request | 7729940 B |
| MeshCore stack allocation | 16384 B |

Earlier Part 3 layout was 641464/633712 B with local sync instrumentation enabled; its extra fields are absent now. Free heap varies with configuration/link state. No precise target memory claim for the new cleanup until flashed.

## Historical 4.6 clean-tree acceptance

The ordinary code path is retained; test-only alternate Main, EventBus probes, owner metrics, live packet injection, test macros, host harness and old audit tool are removed. Protocol v14 remains unconditional and legacy app-target message framing stays supported. Build from the cleaned tree using [DEVELOPMENT](DEVELOPMENT.md), with existing NVS and SD. Confirm normal foundations, identity/dataset, SD release, independent radio/BLE startup, actual phone authentication, data access and reconnect. Record any differences. No fixture run or synthetic packet required. No GitHub writes by assistant.

## Physical scope outstanding at 4.6

Real RF delivery and private ACK/repeater interoperability, sustained concurrent RF/BLE/SD/event-loss load, final CAD/timing under contention, physical SD write/power-loss recovery and prolonged heap stability, actual destructive reset/import/bond deletion and PMU shutdown, battery sleep/residency/USB reconnection, GPS application acquisition. Prior mocked fault paths and local encrypted packets do not certify physical behavior. Do not perform destructive tests on the normal installation without explicit approval and backup. See [ROADMAP](ROADMAP.md).

## 4.7 — Public application API (target-accepted and user-published; clean startup not separately observed)

Published starting point: [`84c696f`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/84c696f475ba82f4d7773e550d80eee264352893). The following evidence comes from the user's actual ESP-IDF 6.1.1 watch logs for the four local incremental builds. Git-derived app version was `84c696f-dirty` in each; the ELF prefixes distinguish the builds. These were ordinary firmware paths with a replaceable temporary WatchUI consumer, not four separate production releases. 4.7.4 was explicitly deferred; no outgoing smartphone-history extension is included.

| Increment | ELF SHA256 prefix | Target checks | Ready since boot | Consumer finished since boot |
|---|---|---:|---:|---:|
| 4.7.1 | `3b1c5e5a4` | 10/10 | 2.139 s | 9.409 s |
| 4.7.2 | `080e20d48` | 10/10 | 2.149 s | 3.519 s |
| 4.7.3 | `2e2dfec84` | 8/8 automatic + 2/2 RF | 2.169 s | 14.169 s |
| 4.7.5 | `a21afe9f9` | 10/10 | 2.302 s | 32.462 s |
| Total | — | 40/40, zero failures | — | — |

- **4.7.1:** eight stable snapshots, one retry; BLE connected and disconnected states observed. All 40 channel slots checked, stale/out-of-range reads rejected, identity/name/counts and contact access verified. No incoming record was available at that time.
- **4.7.2:** 40 accepted/completed tracked commands, 21 observed pending, oldest eight results expired and newest 32 retained. Correlated success/failure and legacy isolation verified. No mailbox-full rejection observed on target.
- **4.7.3:** private command 3 produced message 1, ACK observed 1.390 s after submission. Channel command 4 produced message 2, local transmission observed 0.770 s after submission. Both records and conversation pages verified with local origin, exact text and correct recipient. Phone was connected for both sends; channel peer reception not established. Ordinary SD save finished at 67.349 s with `dirty=0x00`; the cause of the dirty batch is not established.
- **4.7.5:** two independent completion subscribers saw exact IDs once after terminal result publication. A deliberately detached subscriber recovered the missed hint from the cursor and result lookup. Legacy command did not advance correlated cursor. Observed six state, one dataset, two inbox, one received and one ready hint; zero drops across all five counted event kinds. A genuine incoming channel message was read through the API and matched the channel recipient identity (`incoming_checked=1`, `incoming_channel_match=1`, `inbox_hint_current=1`). Both BLE states observed. This closes the missing incoming-message observations from 4.7.1, but does not prove target saturation or dynamic collection mutation after load.

### Measured target memory

All quantities in bytes. Native engine is included in Runtime, not additional to it. Free heap was measured after BLE request, not after extended operation or necessarily after phone connection. The four incremental builds include their temporary consumers.

| Build | Runtime PSRAM | Native engine | Free internal | Largest internal block | Free PSRAM |
|---|---:|---:|---:|---:|---:|
| 4.6.7e ordinary, pre-cleanup | 641064 | 633440 | 227235 | 147456 | 7729940 |
| 4.7.1 | 642392 | 633440 | 223219 | 147456 | 7729940 |
| 4.7.2 | 643296 | 633440 | 225731 | 147456 | 7729940 |
| 4.7.3 | 646504 | 633448 | 224611 | 147456 | 7729940 |
| 4.7.5 | 646504 | 633448 | 225999 | 147456 | 7729940 |

Runtime growth relative to 4.6.7e is 5440 B, including 8 B in the native engine: +1328 B recipient projection, +904 B command correlation, +3208 B local send support and no additional Runtime growth in 4.7.5. Final clean 4.7 heap and stack behavior must be measured on the production build. Latest dataset: 157 contacts, two channels, clean load with SD released/unmounted/powered down; identity and RTC valid, LoRa and BLE startup succeeded. The dataset size changed during normal use and is not a fixed acceptance criterion.

### External development evidence and limitations

Earlier development deliveries reported 38 read-API host assertions, 26 command assertions, 50 messaging assertions and 31 event assertions (with 50 messaging regressions rerun). These are historical reported host results, not tests rerun during the cleanup. They used simulated SDK/RTOS, radio and other interfaces; the event harness reportedly exercised the real 64-entry EventBus full-queue rejection. Host simulation and a detached subscriber on target do not certify actual target queue saturation. No historical harness or checker is retained in the production overlay.

### Clean 4.7 acceptance and next milestone

The cleanup restores only the two WatchUI source/registration files to their ordinary production versions, leaving the accepted MeshCore and EventBus source unchanged. See [DEVELOPMENT](DEVELOPMENT.md) for a fullclean build and ordinary startup. Confirm no development-only output, correct identity/SD lifecycle, radio/BLE readiness and normal phone operation. The user published the clean baseline [`bce0a6a30b6bc3ca048f40108b1dfdb9aaabe8b5`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/bce0a6a30b6bc3ca048f40108b1dfdb9aaabe8b5) on 3 December 2026. Clean WatchUI files and absence of old verification paths were checked. No separate ordinary startup log was supplied. No new release or assistant GitHub write is authorized.

The user explicitly skipped 4.8 and closed Stage 4 for development. BLE-disabled local sending, actual target EventBus saturation with the current API, prolonged concurrent RF/BLE/SD operation, remaining remote reception/repeater and storage recovery checks are not claimed verified. Address actual problems when observed. Stage 5.1 begins GPSService application acquisition; see [GPSService](GPSService.md). Continue to defer destructive lifecycle tests without separate authorization and backups, and power/GPS/UI work to their planned stages. See [ROADMAP](ROADMAP.md) and [MeshCoreApplicationAPI](MeshCoreApplicationAPI.md).

## Stage 5.1 ordinary target startup

User log: build 3 December 2026 08:04:53, ESP-IDF 6.1.1, ELF SHA256 prefix `30a14ca78`, Git-derived version `bce0a6a-dirty`. Ordinary WatchUI, no temporary smoke consumer. GPSService initialized disabled at 1.339 s; RTC valid, original NVS identity loaded, SD 157 contacts / 2 channels, clean load and release/unmount/power-off. SX1262 and BLE startup succeeded; runtime ready at 2.319 s. Runtime PSRAM 646504 B (includes native engine 633448 B), internal free after BLE request 226767 B, largest internal block 147456 B, free PSRAM 7729940 B. Memory difference from 4.7.5 includes checker removal and is not an isolated GPSService cost. Physical GPS acquisition, periodic and continuous operation were not exercised in this startup. 5.1 accepted for development; actual acquisition can be exercised once smartphone control is implemented. No separate unmodified clean 4.7 boot or Stage 4.8 regression is claimed.

Stage 5.2 extends only GPSService and the typed event declarations. Host simulation evidence and target limitations are recorded in [GPSService](GPSService.md). Ordinary target startup confirmed; no source publication by assistant.

## Stage 5.2 ordinary target startup

User log: build 3 December 2026 08:04:53, ESP-IDF 6.1.1, ELF SHA256 prefix `fbf16f9ed`, Git-derived version `bce0a6a-dirty`. Ordinary WatchUI, GPSService disabled at 1.340 s; valid RTC, 157 contacts / 2 channels, clean SD load and release, successful LoRa/BLE startup, ready at 2.290 s. Runtime PSRAM 646504 B (includes native engine 633448 B), internal free after BLE request 226559 B (-208 B relative to 5.1), largest internal block 147456 B, free PSRAM 7729940 B. No physical acquisition or cache/event observations in this boot. 5.2 accepted as development baseline.

## Stage 5.3 implementation and ordinary startup

Persistent enable/interval in owner settings v4, compatible legacy v1–v3 reader, both standard companion custom variables and authenticated local CLI, asynchronous Main GPSService policy binding. Existing position bridge and sharing behavior unchanged until 5.4. Host 138 assertions passed with C++17 strict warnings and ASan/UBSan; actual settings codec/validation and CLI/companion handler/length gate, actual Services/GPSService/EventBus, simulated lifecycle, owner/transport and hardware. Physical app, v4 save/reload, RF location and acquisition tests remain unverified. No checker or harness shipped. The published baseline storage interval is 600 s, not the previously documented 1800 s; no storage-policy source change is made. See [GPSService](GPSService.md) and [MeshCoreStorage](MeshCoreStorage.md).

User log: build 3 December 2026 08:04:53, ELF SHA256 prefix `cea77a360`, ESP-IDF 6.1.1, Git-derived `bce0a6a-dirty`. Ordinary WatchUI, disabled GPSService, valid RTC, existing identity, 157 contacts / 2 channels, SD loaded clean and released/unmounted/powered off, successful LoRa/BLE startup, ready at 2.289 s. Runtime PSRAM 646640 B (+136 B relative to 5.2), native engine 633448 B (included), internal free after BLE request 226527 B (-32 B), largest internal block 147456 B, free PSRAM 7729940 B. Existing dataset loaded without eager rewrite; log alone does not establish exact prior file version or v4 persistence. 5.3 accepted as development baseline.

## Stage 5.4 position integration and ordinary startup

The existing Services position callback reads the GPSService cache, with current owner settings passed into the selection call. Require source/sharing, live or eligible cached position, and matching applied acquisition configuration. Self-advert export and ordinary self-advert use common selection; no manual fallback for GPS source. Authenticated local manual settings read remains available only for manual source. Local/remote telemetry preserve authorization and altitude requirements. No automatic advertisement, packet format, persistent layout, additional task or driver changes. Focused host 156 assertions with strict C++17 warnings and ASan/UBSan passed (actual GPSService/EventBus/bridge/selector/telemetry/advanced handler and owner-advert body, simulated surrounding hardware, time, storage, transport and engine). No full ESP-IDF compilation, actual signed packet or physical RF test claimed. User cannot receive GPS at the PC and explicitly deferred physical GPS verification; ordinary startup is sufficient for development acceptance. See [GPSService](GPSService.md).

User log: build 3 December 2026 08:04:53, ELF SHA256 prefix `90b2f4d49`, ESP-IDF 6.1.1, Git-derived `bce0a6a-dirty`. GPSService disabled, valid RTC, existing identity, 157 contacts / 2 channels, clean SD load and power-off, radio/BLE ready at 2.288 s. Runtime PSRAM 646640 B (includes native engine 633448 B), internal free after BLE 226527 B, largest internal block 147456 B, free PSRAM 7729940 B (all unchanged from 5.3). Stage 5 accepted for development and user-published at `838a2d3390da3d53b206234e366fd6522d803ad7`. Physical GPS, phone settings, persistence and RF location testing remain deferred.

## Stage 6.0 and 6.1

EEZ Flow disabled, generated source user-published and native variables removed at `08286ec864c0ab2cee3a9dd96419e46f50a374a9`. User owns graphical design/application logic; exact LVGL 9.5.0 agreed. Stage 6 now precedes Stage 7 power management. [CO5300](CO5300.md) 6.1 implements approved normal sleep plus XL9555 gate and official Espressif 2.2.0 driver, no change to MeshCore/EEZ. Focused host 99 assertions passed, previous Stage 5.4 host executable reran 156 assertions successfully. Hardware/SDK calls mocked; no real target build, display, wake, or consumption measurement yet.

## Stage 6.1 target acceptance and 6.2

User logs 3 December 2026 10:01:04, ESP-IDF 6.1.1, Git version `08286ec-dirty`, ELF prefixes `bfb82b65a` (original) and `e75c855d9` (COLMOD warning cleanup). Clean boot panel initialized sleeping, 40 MHz SPI3 QSPI, ALDO2 retained, no duplicate 0x3A warning. Ready at 2800 ms; internal free after BLE 224691 B (−1836 B versus 5.4), largest 147456 B, PSRAM free 7729940 B, runtime 646640 B, native engine 633448 B, all unchanged between original and cleanup. Existing identity, valid RTC, GPS disabled, 157 contacts/2 channels, SD clean and released, LoRa/BLE ready. User-published `8381773` on 3 December. Physical display behavior deferred.

6.2 [CST9217](CST9217.md) native driver uses Main, retained supply and GPIO12 wake, default wake-only normal scanning; disabled wake uses reset-required controller sleep. External host 552 assertions passed (mock I/O and real EventBus); ESP-IDF target startup and physical input/wake pending. No new test task, source changes outside hardware coordinator/new component and docs, or UI integration. Added user requirements: VBUS wake/stay-awake and PSRAM-first graphical allocations.
