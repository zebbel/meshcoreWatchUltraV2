# Architecture decision log — current consolidated decisions

The full earlier decision history and rationale remain in the [published 4.6 revision](https://github.com/zebbel/meshcoreWatchUltraV2/tree/5695b01905db77ff5b207dec6352834bdf696a5f/docs/DECISIONS.md). This register consolidates the currently effective decisions rather than retaining obsolete instructions as active policy. New requirements must be agreed before implementation.

| ID | Effective decision |
|---|---|
| D001 | Separate V2 repository; original firmware remains reference only. |
| D002–D004 | Five downward-dependent layers; explicit ESP-IDF components; Main only coordinates layers. |
| D005 | NVS is named separately from SD and MeshCore persistence. |
| D006 | Optional hardware owned by its consumers; separate device access from application policy. |
| D007–D009 | One typed, bounded EventBus; pull state, command APIs for actions, events for occurrences. |
| D010–D012 | Main, MeshCore, on-demand GPS and future WatchUI are the application owners. No arbitrary affinity; GPS UART affinity exception below. |
| D013 | Persistent Startup barrier; initialize before worker activation. |
| D014 | Critical foundation failure stops normal execution; optional feature errors remain visible. |
| D015 | EEZ Studio for future visual design only; no Flow runtime. |
| D016–D018 | Incremental agreed design, explicit ownership, task-safe copies and monotonic deadlines. |
| D019 | No first-party automated test sources, mocks, scripts or harnesses in the active firmware tree. Temporary external development checks may be used. |
| D020 | Enable automatic light sleep and 80–160 MHz DFS; retain USB Serial/JTAG protection and VBUS guard. |
| D021 | Headless MeshCore first, then application API and UI/power work. |
| D022 | Named SD ownership, exclusive sessions, power on first request and off after last successful cleanup. |
| D023 | RTC is hardware-only; TimeService owns UTC policy. |
| D024, D027 | Earlier temporary/retained verification exceptions are superseded by the user's post-4.6 full-cleanup instruction. |
| D025 | One shared BLE stack, independent bounded registered transports. |
| D026 | GPS driver and TimeService foundations precede MeshCore integration. |
| D028 | On-demand GPS, named owners, UART worker pinned to core 1 for IRQ lifecycle. |
| D029 | RTC restore/check, GNSS deadlines/backoff, phone UTC synchronization through Services. |
| D030 | Pinned upstream MeshCore/Monocypher, native compatibility port, no upstream edits. |
| D031 | Single PSRAM MeshCore Runtime, owner mailbox, snapshots and bounded work. |
| D032 | SX1262 native adapter, fail-closed final CAD, owner IRQ/deadline scheduling. |
| D033 | USB/VBUS protection and no-light-sleep guard; actual battery residency still to measure. |
| D034 | Mandatory removal of development-only code; current instruction additionally removes the formerly retained optional verification entry point. |
| D035 | NVS identity/preferences; SD settings/contacts/channels with 1800 s dirty batching. No automatic format/erase or unapproved storage redesign. |
| D036 | Independent automatic LoRa and BLE startup after successful dataset load, PSRAM policy. |
| D037 | Local companion commands, time/telemetry, layer-only Main; native protocol subsequently expanded to v14. |

## Effective 4.6 decisions

- Companion only; no repeating, no invented noise-floor or unsupported radio controls. Native v14 DEVICE_QUERY (82 bytes), independent app-target response selection and strict command lengths/content checks. Legacy text sync layout remains supported.
- Native contact ownership; automatic discovery/add/overwrite follows configured policy, explicit import validates original signed advert. Stable full-key identity, opaque channel identities, bounded volatile repositories. Read flags, companion sync and notification counts independent. No durable message history.
- One outstanding advanced request and generation-bound response; monotonic keepalive connection table; temporary unknown-peer anonymous request slot is not a permanent contact. Authorized remote CLI limited to reads and node-name update. No remote destructive operations.
- Signing overflow/invalid append cancels and wipes; secure temporary application buffers; shared FIFO mechanics but separate ID namespaces. SD release failure blocks initial loaded state. Validate repeating/tuning in shared settings policy.
- Authenticated local identity import/export, persisted PIN applied at reboot, UTC-offset preference, controlled reboot/shutdown and card-bound reset intent. Unknown/shared bonds refuse reset. Preserve unrelated storage and NVS; no fake power-off success.
- 4.6.7a–e restructured source and established the practical integration baseline. The new user instruction (2 December 2026) removes all first-party test/verification code, rather than retaining disabled hooks. Keep real validation, fault recovery, counters, SDK and upstream sources. Consolidate current docs, retain historical evidence in Git. No release version change, automatic GitHub update or unrelated feature change.

## Open decisions

O001–O007 foundation/ownership decisions are implemented to the current headless extent. 4.7 must agree public application API, coherent snapshot/revision semantics, command correlation and event-loss recovery (remaining O004/O006 consumer concerns). 4.8 covers headless integration; O008 physical power/wake policy and O009 UI/EEZ/LVGL/input contracts remain for later stages. O010 NFC and other deferred hardware integration remain separate. Storage/persistence evolution requires explicit approval; no transactional SD or NVS migration silently introduced. See [ROADMAP](ROADMAP.md) and [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md).
