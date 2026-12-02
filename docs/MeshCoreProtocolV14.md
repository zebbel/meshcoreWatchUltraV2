# Complete companion protocol v14 — implementation and verification plan

**Current checkpoint:** 4.6.6f verification candidate. See [MeshCoreProtocolConformance.md](MeshCoreProtocolConformance.md) for the updated per-command wire review, restrictions, tests and opt-in v14 build. The inventory and sequence below retain historical milestone context; earlier pending statuses are superseded by the latest target evidence in MeshCoreCheckpoint.md.

## Reference and scope

User decision (2026-12-01): implement the newest official companion firmware protocol fully, not just the previously selected advanced-command subset. This expands 4.6.6 before 4.6.7 integration. Reference: upstream `meshcore-dev/MeshCore` main, pinned commit `75b04ef06def54b348400cb1b138afb6749ffd4f`, commit date 2026-11-14; `examples/companion_radio/MyMesh.h` defines `FIRMWARE_VER_CODE 14`, `FIRMWARE_VERSION "v1.18.0"`. References: [upstream command implementation](https://github.com/meshcore-dev/MeshCore/blob/75b04ef06def54b348400cb1b138afb6749ffd4f/examples/companion_radio/MyMesh.cpp), [version declaration](https://github.com/meshcore-dev/MeshCore/blob/75b04ef06def54b348400cb1b138afb6749ffd4f/examples/companion_radio/MyMesh.h), [protocol notes](https://github.com/meshcore-dev/MeshCore/blob/75b04ef06def54b348400cb1b138afb6749ffd4f/docs/companion_protocol.md). Use pinned code as authority where the documentation lags it. No upstream change required for this reference version. Recheck upstream before final acceptance; do not silently move the pin.

Full protocol compatibility means all defined command IDs, subtypes, responses, pushes, version-dependent layouts, error/disabled semantics and state transitions for the BLE companion. It is not a request to replace the native ESP-IDF architecture with the Arduino example, add another transport, or implement an unrelated user interface. Preserve the authoritative dataset, single owner, mandatory final CAD, bounded allocations, storage ownership, secure BLE sessions and existing watch message repository. Previously disabled optional features must be reviewed explicitly; do not claim a capability that the watch cannot perform. Private-key operations are conditional on upstream compile-time feature flags; use explicit supported security policies instead of silent success or automatic credential exposure. Reboot/reset/identity replacement and PIN change require coordinated lifecycle design before activation. Never format the user's general-purpose SD card as a side effect of matching an upstream filesystem operation.

## Dispatcher inventory

Current inventory updated through 4.6.6e Part 2 against the 59 pinned upstream command definitions. All 59 IDs have handlers; known limitations and conditional errors remain. A recognized ID is not a conformance claim. “Present” means an implementation exists, with previous tests as documented; all layouts and variants still require the final audit. “Partial” identifies known missing semantics, not an exhaustive audit of every branch.

| ID | Upstream command | State after 4.6.6d increment |
|---:|---|---|
| 1 | APP_START | Present; verify all policy fields and initialization |
| 2 | SEND_TXT_MSG | CLI_DATA/CLI_COMMAND and plain send implemented; 4.6.6d target pending |
| 3 | SEND_CHANNEL_TXT_MSG | Present |
| 4 | GET_CONTACTS | Present; verify full and incremental stream, changes during stream |
| 5 | GET_DEVICE_TIME | Present |
| 6 | SET_DEVICE_TIME | Present |
| 7 | SEND_SELF_ADVERT | Present; saved default scope only |
| 8 | SET_ADVERT_NAME | Present |
| 9 | ADD_UPDATE_CONTACT | Present |
| 10 | SYNC_NEXT_MESSAGE | Plain/signed text, binary response 27 and CLI types 1/3 implemented; 4.6.6d target pending |
| 11 | SET_RADIO_PARAMS | Partial: repeat-enable byte intentionally rejected |
| 12 | SET_RADIO_TX_POWER | Present |
| 13 | RESET_PATH | Present |
| 14 | SET_ADVERT_LATLON | Present; optional altitude ignored per existing behavior |
| 15 | REMOVE_CONTACT | Present |
| 16 | SHARE_CONTACT | Present; volatile original signed-advertisement cache |
| 17 | EXPORT_CONTACT | Present |
| 18 | IMPORT_CONTACT | Present |
| 19 | REBOOT | Controlled reboot implemented; target pending |
| 20 | GET_BATT_AND_STORAGE | Present; cached SD data |
| 21 | SET_TUNING_PARAMS | Present; audit applied behavior rather than stored values |
| 22 | DEVICE_QUERY | Partial: advertises v7 and 80-byte frame, missing v9 repeat and v10 path-hash bytes |
| 23 | EXPORT_PRIVATE_KEY | Authenticated BLE export implemented; target pending |
| 24 | IMPORT_PRIVATE_KEY | Validated NVS import with controlled reboot; target pending |
| 25 | SEND_RAW_DATA | 4.6.6c isolated target passed |
| 26 | SEND_LOGIN | Present; actual server test deferred |
| 27 | SEND_STATUS_REQ | Present; actual server test deferred |
| 28 | HAS_CONNECTION | Present |
| 29 | LOGOUT | Present |
| 30 | GET_CONTACT_BY_KEY | Present |
| 31 | GET_CHANNEL | Present for upstream 128-bit wire key |
| 32 | SET_CHANNEL | Present for upstream 128-bit wire key |
| 33 | SIGN_START | Bounded session-owned PSRAM signing start implemented; target pending |
| 34 | SIGN_DATA | Bounded append implemented; target pending |
| 35 | SIGN_FINISH | Native identity signature implemented; target pending |
| 36 | SEND_TRACE_PATH | Present; verify all valid path modes and RF return |
| 37 | SET_DEVICE_PIN | Persistent NVS PIN; activate next reboot; target pending |
| 38 | SET_OTHER_PARAMS | Partial; audit position, telemetry, multi-ACK and runtime policy variants |
| 39 | SEND_TELEMETRY_REQ | Local and remote present; audit inbound telemetry service |
| 40 | GET_CUSTOM_VARS | Partial: only current GPS variable |
| 41 | SET_CUSTOM_VAR | Partial: only current GPS variable |
| 42 | GET_ADVERT_PATH | Present |
| 43 | GET_TUNING_PARAMS | Present |
| 50 | SEND_BINARY_REQ | Present; actual server test deferred |
| 51 | FACTORY_RESET | Guarded local reset, card-bound recovery journal, new identity and exclusive bond deletion implemented; Part 2 target pending |
| 52 | SEND_PATH_DISCOVERY_REQ | Present; actual server test deferred |
| 54 | SET_FLOOD_SCOPE_KEY | 4.6.6b isolated target checks passed; live scoped routing deferred |
| 55 | SEND_CONTROL_DATA | 4.6.6c isolated target passed |
| 56 | GET_STATS | Core/radio/packet fields implemented in 4.6.6c; noise floor unavailable, default zero |
| 57 | SEND_ANON_REQ | Known and unknown-peer anonymous requests implemented with reserved slots; 4.6.6d target pending |
| 58 | SET_AUTOADD_CONFIG | Present |
| 59 | GET_AUTOADD_CONFIG | Present |
| 60 | GET_ALLOWED_REPEAT_FREQ | Partial: returns no ranges because repeating is disabled |
| 61 | SET_PATH_HASH_MODE | Present; use v10 query layout at completion |
| 62 | SEND_CHANNEL_DATA | 4.6.6c isolated target passed including binary receive/sync |
| 63 | SET_DEFAULT_FLOOD_SCOPE | Present, existing SD format |
| 64 | GET_DEFAULT_FLOOD_SCOPE | Present |
| 65 | SEND_RAW_PACKET | 4.6.6c isolated target passed |
| 66 | RUN_CLI_COMMAND | Native CLI including controlled PMU shutdown; some radio controls open; Part 2 target pending |

Unassigned command IDs must remain unsupported. Audit all defined reply codes and pushes, including `0x84 RAW_DATA`, `0x88 LOG_RX_DATA`, `0x8e CONTROL_DATA`, response 27 `CHANNEL_DATA_RECV`, signing replies 19/20, CLI reply 29, and existing discovery, remote response, ACK and message-waiting formats. Do not equate transport submission with phone receipt. Audit unsolicited binary/telemetry replies and inbound authorized CLI/telemetry request policies; existing native engine deliberately drops several types. The complete upstream command tree and all wire length variants are the reference, not a feature count.

## Implementation sequence

1. Region scopes: 54 modes, persisted 63/64, self-advert default, session reset, actual HMAC and isolated tests (this increment). Keep v7 advertised until compatible feature set complete.
2. Data plane and statistics: 25/55/62/65, all associated raw/control/log/channel receive frames; validated headers and payloads, bounded queues, upstream packet creation and native CAD; full stats 56, no invented measurements. Review direct/flood/transport path constraints, reception-side parsing and protocol versions 8–12.
3. Remote administration completeness: CLI text subtypes of 2 and receive/sync, arbitrary supported remote binary/telemetry replies, unknown-peer anonymous request handling (revise previous known-peer-only constraint with bounded transient state, no unwanted permanent contacts), full login/trace/discovery behaviors. No extra permanent task.
4. Local v14 CLI, signing, supported variable/telemetry/radio options, explicit capability and security policy for identity export/import, PIN, reboot, reset and repeating. Implement framed CLI through native owner/service APIs, not a wholesale Arduino port or unrestricted shell. Signing uses bounded session-owned buffer and existing upstream identity; do not expose key material in logs. Review implications of changing identity or repeating policy before enabling them. Conditional upstream disabled behavior is allowed only as an explicit agreed target policy, not an excuse to omit required features.
5. Final protocol conformance: full 82-byte DEVICE_QUERY including repeat and path-hash fields and actual build identity, advertise v14 only when behavior is complete for agreed target capabilities. Test all valid and invalid frames, max MTU/boundaries, reply/push order, timeout/backpressure/reconnect, actual crypto, SD coexistence, ordinary messaging regression and official smartphone behavior. Physical repeater tests deferred until user returns to their repeaters, 300 km away at present; no substitute live simulator requested. Record deferred real-network coverage honestly. Then 4.6.7 integrated regression, 4.7 public app API and 4.8 headless regression.

## Scope increment implementation

`ScopeSelection.h` implements a generation-bound owner-only selection. `36 00` resets to saved default; `36 00` followed by exactly 16 key bytes selects an override (all-zero key also resets); `36 01` explicitly sends without scope. Bytes are hex, command ID 54. Strictly reject other modes, truncated or overlong frames and wrong/inactive generations without changing prior selection. Reset/wipe override on APP_START, session loss, generation change or engine destruction. This reset policy and strict validation are deliberate native safety differences from upstream's more permissive lengths and longer-lived override. No persistence of temporary state, no new SD fields, no key logging. Existing 63/64 semantics retained. Native scoped flood callback uses effective key at composition time for private/channel messages, advanced requests and upstream-generated flood replies, consistent with upstream callback policy; already queued packets keep their own transport codes. Direct packets are not affected. Self-advert flood explicitly uses saved default, not the current override. The scope HMAC includes payload type plus payload and truncates to little-endian 16 bits, maps 0 to 1 and 0xffff to 0xfffe, and second code is zero. `ScopeTransportCode.h` extracts this existing calculation for independent known-answer tests. No region database on the watch, because app supplies scope key. No protocol-version increase; the app may hide region selection until the full v14 upgrade. `DEVICE_QUERY` development label updated to native-v2/4.6.6; no firmware release version changed.

### Evidence and remaining gates

4.6.6 Fix1 target log (ESP-IDF 6.1.1, ELF `48d128837...`, 2026-12-01): 16/16 ADVERT, 15/15 MESSAGE, 15/15 INBOX, 20/20 SYNC, 17/17 ADVANCED, 30/30 enclosing general read-only verification; all three earlier failures resolved by fixture-only 600 ms anonymous response delay. 18 contacts, two channels, dirty 0x00, runtime PSRAM 616560 B, free internal after BLE 226487 B, worker 12752 B/Main 1632 B free stack; 49 commands/68 responses submitted, 0 reported failures. Physical repeater tests explicitly deferred by user; no simulated live repeater requested. These results precede this region increment.

This increment's fresh host tests: extracted actual `verify_scope` 10/10 with OpenSSL HMAC-SHA256 adapter (independently generated Python known-answer vectors, including both reserved codes); actual companion parser linked against simulated Store/BLE and real ScopeSelection logic verifies valid override/unscoped/reset, invalid length and reconnect, and prior 12 advanced command dispatch checks; existing extracted inbox 15/15, sync 20/20 and advanced state/cache/frame harness passed, all GCC C++17 `-Wall -Wextra -Werror` ASan/UBSan. Actual engine/parser syntax passed with simulated upstream headers, engine also with opt-in live-sync macro. No real ESP-IDF build or full production owner integration harness run here. Hardware HMAC adapter and actual scoped RF packet routing need target verification. The new isolated fixture adds ten scope state/known-answer checks and one aggregate general check. Expected `SCOPE_TEST: FINISHED passed=10 failed=0` and `STORAGE_TEST: FINISHED passed=31 failed=0`, previous suites unchanged. No scope setup on actual SD required. Use the same read-only verification build commands as MeshCoreAdvanced.md, live-sync OFF, writes OFF, restart OFF, normal 1800-second interval. Target and actual app scope visibility still pending. No temporary host harness in deliverable. No GitHub writes, release increments or changes to submodules, SDK, storage formats or production Main.


## 4.6.6b target acceptance and 4.6.6c delivery

4.6.6b user log ELF `7fdbf6286...` (ESP-IDF 6.1.1) passed 16/15/15/20/17/10/31 checks respectively, no failures or watchdog. User deferred live repeater tests; no new live simulator. Runtime 616584 B, native engine 609016 B, free internal after BLE request 226471 B. 4.6.6c approved 1:A, 2:A, 3:B and implemented all four missing data-plane commands, complete stats fields, raw/control/log pushes and binary command-10 synchronization. Recognition now 55/59 defined IDs (50 implemented or partially implemented, five explicitly disabled), four absent (33/34/35/66). Counts do not establish conformance: remote CLI, unknown-peer anonymous requests, inbound authorized requests, policy/lifecycle features and version-specific layouts remain open. See [MeshCoreDataPlane.md](MeshCoreDataPlane.md) for wire formats, architecture, test evidence, target build and exact expected DATA 38/38 and STORAGE 32/32. Keep v7 advertised; next 4.6.6d after target acceptance. No repository write.

## 4.6.6d update

4.6.6c Fix1 passed all supplied target suites (163 checks including general; ELF `4c2bf30b5...`). The approved remote CLI increment adds no command IDs; recognition remains 55/59 including five disabled, four missing (33/34/35/66). Command 2 types 1/3, command 10 CLI synchronization, command 57 unknown peers and generic 0x8c known-peer responses implemented; see [MeshCoreRemoteCLI.md](MeshCoreRemoteCLI.md). Host helper tests passed, full target compile/fixture and physical interoperability pending. Remote execution of commands targeting the watch remains intentionally disabled until local interpreter and permission design 4.6.6e. Protocol v7 advertised until complete v14 conformance.

## 4.6.6e partial implementation (2026-12-02)

4.6.6d target accepted (ELF `758597a39...`), all supplied suites passed. All 59 defined command IDs now have a handler, but command 51 remains disabled and numerous subtypes/semantics still require audit. See [MeshCoreLocalServices.md](MeshCoreLocalServices.md) for implemented identity import/export, signing, PIN, CLI and controlled reboot, exact tests and blockers. Factory reset and PMU shutdown remain open. No v14 advertisement or release increment.

## 4.6.6e Part 2 update

4.6.6e Part 1 target accepted (ELF `34ee430b8...`, ESP-IDF 6.1.1): LOCAL 17/17, enclosing STORAGE 34/34 and all previous suites passed. Runtime PSRAM 640656 B, native engine 633040 B, after BLE internal free 226331 B, PSRAM free 7729940 B; worker/Main stack free 12704/1424 B. 108 contacts/two channels restored, clean; 48 commands/157 responses submitted, no reported failures. Part 2 implements guarded factory reset with new identity, persistent card-bound recovery marker, exclusive BLE bond ledger, and real PMU shutdown. Target compilation and isolated RESET 17/17, STORAGE 35/35 pending. Unknown/shared bonds refuse reset; normal startup may persist ownership metadata. No actual destructive verification, SD formatting, version bump or GitHub writes. See [MeshCoreResetLifecycle.md](MeshCoreResetLifecycle.md) for precise policy, implementation and test limits. Protocol v7 remains advertised until 4.6.6f conformance audit.
