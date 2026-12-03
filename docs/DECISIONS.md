> **Current status:** Stage 7 accepted for development and user-published at `ac206a8`; extended physical tests deferred by user. Approved documentation rewrite organizes current architecture, task, hardware and application references by subsystem. Original design history remains below; no runtime decisions or code changes accompany the rewrite. See [Validation](history/Validation.md) and [documentation home](README.md).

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
| D035 | NVS identity/preferences; SD settings/contacts/channels with 600 s dirty batching in current published baseline. No automatic format/erase or unapproved storage redesign. |
| D036 | Independent automatic LoRa and BLE startup after successful dataset load, PSRAM policy. |
| D037 | Local companion commands, time/telemetry, layer-only Main; native protocol subsequently expanded to v14. |

## Effective 4.6 decisions

- Companion only; no repeating, no invented noise-floor or unsupported radio controls. Native v14 DEVICE_QUERY (82 bytes), independent app-target response selection and strict command lengths/content checks. Legacy text sync layout remains supported.
- Native contact ownership; automatic discovery/add/overwrite follows configured policy, explicit import validates original signed advert. Stable full-key identity, opaque channel identities, bounded volatile repositories. Read flags, companion sync and notification counts independent. No durable message history.
- One outstanding advanced request and generation-bound response; monotonic keepalive connection table; temporary unknown-peer anonymous request slot is not a permanent contact. Authorized remote CLI limited to reads and node-name update. No remote destructive operations.
- Signing overflow/invalid append cancels and wipes; secure temporary application buffers; shared FIFO mechanics but separate ID namespaces. SD release failure blocks initial loaded state. Validate repeating/tuning in shared settings policy.
- Authenticated local identity import/export, persisted PIN applied at reboot, UTC-offset preference, controlled reboot/shutdown and card-bound reset intent. Unknown/shared bonds refuse reset. Preserve unrelated storage and NVS; no fake power-off success.
- 4.6.7a–e restructured source and established the practical integration baseline. The new user instruction (2 December 2026) removes all first-party test/verification code, rather than retaining disabled hooks. Keep real validation, fault recovery, counters, SDK and upstream sources. Consolidate current docs, retain historical evidence in Git. No release version change, automatic GitHub update or unrelated feature change.

## Effective 4.7 decisions

- WatchUI is a lightweight local messaging and status interface, not a standalone MeshCore administration tool. The smartphone remains responsible for configuration, contacts, channels and advanced operations. Existing public configuration functions are retained; they are not expanded in this milestone.
- Both private contacts and channels are valid recipients. Predefined messages, selection and confirmation are UI policy. MeshCore accepts ordinary text via the typed API and owns timestamp, encryption, transmission and delivery tracking. No Bluetooth dependency for local sending.
- The user originally requested outgoing watch messages in smartphone history, then explicitly deferred 4.7.4 after the compatibility investigation. The v14 receive-frame protocol has no documented outgoing-history representation. Preserve locally originated messages in the volatile inbox and leave existing incoming synchronization unchanged. Do not falsify message direction, repeat RF or change wire semantics.
- Keep one authoritative owner and bounded value-copy reads. 4.7.1 combines status and provides revision-checked channel recipient IDs using the existing boot-local keyed conversation identity, with owner-computed derived metadata and no secret disclosure. Preserve bounded existing contact/inbox reads. 4.7.2 establishes a generic bounded result mechanism without a raw BLE command interface or another authoritative database; 4.7.5 finalizes the event-loss recovery contract.

- 4.7.2: retain the 16-entry FIFO and budget four. Correlated application actions reserve one of 32 PSRAM result slots atomically with admission; IDs are monotonic within a boot. A pending result is protected, while the oldest completed result may be evicted on successful new admission. Preserve existing untracked APIs and their latest-operation fields. Execution status is distinct from radio delivery. No synchronous wait/cancellation API or extra task.
- The local 4.7 exception allowed one replaceable temporary consumer. That exception ends with final 4.7 cleanup; restore the ordinary WatchUI coordinator and dependencies. D019/D034 apply to the production tree. No conditional verification modes or retained harnesses.

- 4.7.3 implementation policy: local private sends resolve the full 32-byte public key, and channel sends resolve the boot-local conversation ID against the authoritative current channel table. Reject deleted/rekeyed destinations instead of trusting old slots; duplicate channel-key aliases select the first configured slot. Copy text into the existing bounded FIFO. Validate against the current sender-prefix length; no truncation, automatic retries or simulated BLE commands. Use the existing native unique timestamp convention only with valid UTC. Local flood uses the saved default, not a temporary phone session override. The inbox records local origin independently of phone sends; local ACK tracking does not enqueue a companion send-confirmation. The receive-only phone synchronization remains unchanged; 4.7.4 is deferred. No new persistent data, task or production polling.
- 4.7.5: reuse the existing EventBus with small revision/ID-only hints. State projection covers relevant startup, availability, error, BLE session, storage and recipient-readiness changes, not signal/traffic or TX/RX toggles. Collection revision changes coalesce; terminal tracked results have one attempted notification each. Expose drop counters and completion cursor alongside authoritative getters. No retry on overflow, no event-as-RPC, no new production polling. A consumer must independently refresh on activation/resume and normal updates. The production overlay restores the ordinary coordinator and CMake dependencies; the event integration target checks passed.

## Effective Stage 5 decisions

- User decision: skip 4.8 and proceed with Stage 5 on clean published `bce0a6a`; no claim that skipped physical checks passed. Do not reintroduce a comprehensive regression framework.
- GPS application modes disabled, periodic and continuous are agreed. Smartphone enable/interval configuration is agreed for 5.3. Acquisition does not grant location sharing permission; eligible cached positions may be shared in 5.4. Manual coordinates only when explicitly selected. No automatic advertisements or position broadcasts.
- 5.1 implementation policy: a Main-owned GPSService with a separate named request; volatile enable/interval configuration (default disabled, interval 300 s, zero means continuous when enabled, max 86400 s). Periodic deadline 120 s; wait configured interval after successful release or unsuccessful attempt. Continuous intentionally seeks until disabled/reconfigured or driver fault, including when no position is available; retry after driver faults at 300 s. Release failure retains and retries own ownership after 5 s; mode changes cancel the previous acquisition and wait for cleanup before restarting. No change to TimeService, driver, MeshCore or persistent formats in 5.1. No new permanent task or fixed-rate poll. Public position cache/events and persisted settings follow in 5.2–5.3. Ordinary 5.1 startup was observed; no physical acquisition demonstrated in that build.
- 5.2 implementation policy: retain one most recent fresh observation with original monotonic sample time and native units. Live requires current driver observation and age below 3 s; cached (non-continuous) requires age below twice configured interval, using 300 s when disabled with zero interval. Continuous effective mode requires live data. Stale data remains historical only. Observations from TimeService are usable if still fresh when sampled by Main, but disabled mode creates no GPS request. One-shot requests coalesce; a single temporary continuous UI override does not overwrite the configured mode or release other consumers. Reuse existing EventBus with revision/validity transition hints and drop counters; ordinary navigation samples increment position revision without event spam. No automatic transmission, position-sharing change, storage migration or persistent position history.

- 5.3: user approved both companion custom variables and authenticated local CLI for enable/interval. Persist in existing owner settings, default false/300 s; v4 appends five bytes and reads v1–v3 without eager migration. Strict unsigned decimal 0..86400, zero continuous when enabled. Preserve legacy app-target <14 `gps` source alias, use local CLI for actual acquisition with older clients. Main forwards changed saved acquisition policy after load on ordinary passes; no owner waits for GPS, new timer, task or sharing-policy mutation. Existing SD batching remains unchanged; source and share permission independent. Actual storage constant is 600 s (older 1800 s documentation corrected). No automatic advertisements; ordinary 5.3 startup confirmed with existing dataset. Physical controls and persistence deferred.


- 5.4: route the platform position callback to GPSService (current NodeSettings passed by const reference for the call). Fail closed on unavailable/stale positions or mismatched applied acquisition policy. Reuse shared source selection for explicit self-advert and signed self-advert export; authenticated local manual coordinates remain readable only with manual source, even if sharing disabled. GPS sharing requires selected GPS source, permission and eligible live/cached sample, independent of receiver power. Preserve altitude-mandatory LPP GPS encoding and existing telemetry authorization; no invented altitude, new wire fields or automatic transmission. Check age at composition, not retroactively after queueing. Preserve existing settings/storage/driver/TimeService/WatchUI. Physical testing deferred by user because GPS reception is unavailable at PC; ordinary build/startup sufficient to proceed.

## Stage 6 decisions — display and UI infrastructure

- User swapped original Stages 6 and 7: display, touch and LVGL before full-system power management. Stage 8 remains user-authored WatchUI application logic and design.
- User owns `watch_ui/designer/`, `watch_ui/generated/` and application logic. Flow disabled; firmware and designer both LVGL 9.5.0 exactly (dependency added in 6.5, not 6.1).
- Agreed defaults: 10 s inactivity, 40% brightness, BOOT and POWER wake, touch wake, BHI260AP wrist wake enabled. Display and LVGL may sleep independently of MeshCore/ESP32; configurable touch/wrist wake. No automatic display wake on mesh traffic; application selects screen. Actual touch/wrist modes, gesture firmware and UI/graphics scheduling contracts remain to be resolved in their own increments.
- 6.1 user approved 1B (retain ALDO2, CO5300 normal sleep + XL9555 gate; lower power reference evidence not yet measured here) and 2A (official Espressif driver `esp_lcd_co5300` 2.2.0). See [CO5300](CO5300.md). Implemented optional startup initialization into sleep, no LVGL/EEZ changes, blank wake followed by caller redraw/show, small synchronous DMA transport scratch only, official 40 MHz default and conservative portrait alignment; review final buffer/speed policy later. Explicit fault recovery, no automatic retry, no GPIO37 reset or TE interrupt.
- User requires consultation before unapproved architectural/behavioral choices when requesting implementation. Preserve approved scope, explain tradeoffs (especially power), wait for the user decision on affected functionality; routine details may be implemented and disclosed. No GitHub writes/releases without explicit instruction.

- 6.2 approved 1B native CST9217 and 2A manufacturer normal-scanning wake strategy; no experimental low-power scan until Stage 7. Main-owned, fixed address 0x1A, existing shared I2C, XL9555 reset, retain ALDO2. Active/wake-only logical modes; deep touch sleep only when touch wake disabled, reset on return. Task-safe latest-wins mode requests, cached pointer and existing events; no idle polling/worker. Fault masks only touch IRQ/wake and requires explicit retry. See [CST9217](CST9217.md).
- User added external power display wake and stay-awake while VBUS connected (including fully charged); on disconnect resume 10-second inactivity policy. Implement in 6.6 using current PMU state/events.
- User requires PSRAM-first allocation. Use PSRAM for eligible LVGL heap, buffers/caches, UI state and stack where supported; flash for immutable assets; internal memory for required DMA, ISR, SDK/cache-critical data. Final buffer/stack strategy discussed in 6.5/6.6; no extra RAM allocation in 6.2.

- 6.3 user approved 1B individual POWER press/release/long IRQs, preserving legacy short IRQ; 2A events only, application chooses actions. BOOT GPIO0 active-low uses 30 ms debounce, rearm opposite raw level for both runtime IRQ and light-sleep wake; no software long threshold or idle polling. Preserve existing PMU hardware power-on/off settings. New best-effort edge/long event hints with cached sequences and explicit level validity; existing short and charger retry remains. No fabricated ordering for coalesced PMU flags. See [Buttons](Buttons.md).

## Open decisions

O001–O007 foundation/ownership decisions are implemented to the current headless extent. 4.7 scope and recipient requirements are agreed; outgoing-history compatibility is deferred, event integration is target-accepted; final ordinary 4.7 startup remains pending, and the final graphical consumer contract continues in later UI stages (remaining O004/O006 concerns). 4.8 is skipped by user decision; investigate remaining unverified behavior when a defect appears. O008 overall physical power optimization remains Stage 7; O009 UI/EEZ/LVGL/input contracts proceed incrementally in revised Stage 6. O010 NFC and other deferred hardware integration remain separate. Storage/persistence evolution requires explicit approval; no transactional SD or NVS migration silently introduced. See [ROADMAP](ROADMAP.md) and [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md).

## Effective 6.4 decisions

- User approved official Bosch API, Klio RAM firmware, wrist tilt virtual ID 67 without automatic fallback, ALDO4 off when no sensor feature remains active. Extended scope: independent step counter, activity, stationary/significant motion, orientation and on-demand acceleration/gyro; wrist and steps default on. Mask non-wake FIFO interrupts, use explicit refresh, no persistent daily steps or GPS policy. Preserve EEZ and WatchUI.
- Implementation details: exact upstream commit `177681d120ac42760c9f19505697ccd5c7103e87`, pinned Bosch Git submodule in `third_party/`, exact firmware blob verification and direct compilation of unmodified upstream API sources; no local patches, generated source copies or changes to upstream sources, no bundled vendor downloads in the delivery ZIP or build-time automatic fetching. Single Main owner, sliced upload, PSRAM context/FIFO, one-shot 25 Hz IMU with a 1 s deadline. Report unsupported virtual sensors, cache validity, request state and detection sequences. Physical support and wake behavior pending.
- User approved Stage 7 coordinated shutdown: short POWER wake, 2 s hold prompts user-owned confirmation, confirmed graceful shutdown with state save and recovery on failure; independent 10 s PMU emergency cutoff and subsequent power-on. No change to shutdown behavior in 6.4.

## Effective 6.5 decisions

- User approved 1A `lvgl/lvgl` official Component Registry, exactly 9.5.0; 2A one 50-row partial RGB565 PSRAM buffer (41,000 bytes); 3A dynamic project-owned PSRAM allocator hooks, no fixed LVGL pool. No edits to managed dependencies or Git submodules.
- Implementation details: configure LVGL via Kconfig, one software draw unit and no LVGL OS integration or worker; existing Main initializes only the suspended port. Use the existing CO5300 synchronous draw interface, full-width even-row invalidation and native RGB565 (no second byte swap). Preserve the internal DMA scratch policy. Reject unsupported flush geometry/stride, always release the LVGL buffer and latch errors; no automatic recovery or show on failure. Eligible LVGL allocations use PSRAM without silent internal fallback; LVGL standard allocation assertions remain enabled. The port exposes explicit owner-only resume/suspend/full refresh/service, with scheduling, wake, input and EEZ behavior deferred to 6.6/6.7. No user-authored files changed.
- User confirmed Stage 6.4 GitHub update and deferred physical motion testing; native boot log confirmed sensor ready and default virtual IDs enabled, but not motion events, wake or current. No release authorized.

## Combined 6.6/6.7 decisions

- User approved 1A startup awake, 2A 16 KiB internal task stack, 3A EEZ/application tick every 100 ms while awake, 4A wrist only wakes (does not extend awake timeout), 5A infrastructure only; no clock/battery/pairing/charging logic. Combine the two increments into a single delivery, user-published 6.5 baseline `208ec611`.
- Implementation: unpinned priority 4 below MeshCore (5); Main snapshot bridge (existing pass only), 16 touch samples with overflow cancellation, notification/deadline scheduling, event-mode LVGL pointer plus 33 ms held-contact reads, wake touch consumed. Initial 250 ms blank transition window accommodates the existing EEZ 200 ms fade. Volatile owner-only display settings, no persistence. Last valid VBUS state retained on invalid PMU sample; no extra I2C. POWER short sequence and BOOT press wake; no shutdown policy before Stage 7. No third-party or generated edits.
- User observed native 6.5 startup (ELF `c07699ff9`), MeshCore ready at 3.137 s, BHI ready 7.487 s, after BLE internal free 223415 B (largest 147456), PSRAM free 7679536 B. Rendering still untested in 6.5. User confirmed publication.


## Stage 7 effective decisions

On 3 December 2026 the user built/flashed combined 6.6/6.7 (ELF `09565f0e5`), confirmed the EEZ Main screen visible, and published `5a81bc4`. Startup barrier 2.212 s, display awake 2.852 s at 40%, MeshCore ready 3.302 s (LoRa/BLE/SD, 157 contacts, two channels), BHI ready 7.782 s with virtual IDs 67 and 52. After BLE: internal free 199107 B, largest 126976 B; PSRAM free 7676328 B. Stage 6 accepted for development; physical input/wake, VBUS hold, GNSS, current and extended stability checks deferred.

- User approved 1A Main-owned PowerService; 2B freeze new MeshCore admission and drain accepted work for up to 30 s; 3A refuse graceful shutdown on external power; 4A retain current CPU/automatic light-sleep strategy and measure before tuning. No extra permanent task, no persistent settings or wire-format changes.
- Use PMU 2 s long IRQ and independent 10 s off (not restart), preserve existing power-on timing and protection bits. Confirmation sequence is a cached UI hint; only explicit confirmed local UI action or authenticated local shutdown CLI admits software shutdown. Do not treat request admission or PMU ACK as completion.
- Reuse MeshCore lifecycle preflight, preserve pending response/time/contact stream work, stop new companion frames and application commands; restore only previously active radio and companion on failure. Do not cut unknown/shared resources. Suspend both named GPS consumers and the UI owner, then quiesce motion and verify rails; retain ALDO2. PMU fresh check includes VBUS good and VINDPM.
- Routine implementation parameters: separate 15 s cleanup and 15 s recovery deadlines, 1 s wait after PMU request (including ambiguous errors), no automatic shutdown retries. Interrupted one-shot IMU requests are cancelled, not reissued; persistent motion features restored. No new UI screen or app hooks required. Haptic is disabled as an unused output; no change to unrelated rail voltages. Diagnostics are on demand and do not claim sleep residency or current. Physical validation and any further tuning remain separate.

### Display inactivity regression correction

Restore Stage 6 normal charger detection for display and charger events. Separate `external_power_possible` for the existing conservative CPU USB guard and coordinated shutdown eligibility. Final fresh PMU rail/battery interlock, key timing, UI timeout and all other policies remain unchanged. Log input-bit transitions without new polling; physical cause and resolution remain unconfirmed until ordinary target use.
