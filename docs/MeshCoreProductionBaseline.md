# Published 4.6 production baseline

**Source:** [`5695b01905db77ff5b207dec6352834bdf696a5f`](https://github.com/zebbel/meshcoreWatchUltraV2/tree/5695b01905db77ff5b207dec6352834bdf696a5f), user-published “implemented Full MeshCore protocol engine and messaging”, 2 December 2026. Target ESP32-S3 / ESP-IDF 6.1.1. This is the reference preceding the production-only cleanup. The cleanup itself requires a new target build and startup; it does not increment a release version.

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

## Clean-tree acceptance

The ordinary code path is retained; test-only alternate Main, EventBus probes, owner metrics, live packet injection, test macros, host harness and old audit tool are removed. Protocol v14 remains unconditional and legacy app-target message framing stays supported. Build from the cleaned tree using [DEVELOPMENT](DEVELOPMENT.md), with existing NVS and SD. Confirm normal foundations, identity/dataset, SD release, independent radio/BLE startup, actual phone authentication, data access and reconnect. Record any differences. No fixture run or synthetic packet required. No GitHub writes by assistant.

## Remaining physical scope

Real RF delivery and private ACK/repeater interoperability, sustained concurrent RF/BLE/SD/event-loss load, final CAD/timing under contention, physical SD write/power-loss recovery and prolonged heap stability, actual destructive reset/import/bond deletion and PMU shutdown, battery sleep/residency/USB reconnection, GPS application acquisition. Prior mocked fault paths and local encrypted packets do not certify physical behavior. Do not perform destructive tests on the normal installation without explicit approval and backup. See [ROADMAP](ROADMAP.md).
