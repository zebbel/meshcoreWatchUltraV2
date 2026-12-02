# 4.6.6f — Companion protocol v14 verification candidate

## Scope and status

Baseline: 4.6.6e Part 2, ESP-IDF 6.1.1 target log ELF `3c06c3ba1...`, 228 successful checks including aggregate checks. Reference: `meshcore-dev/MeshCore` commit `75b04ef06def54b348400cb1b138afb6749ffd4f`, companion firmware v1.18.0 / protocol 14. The pinned `examples/companion_radio/MyMesh.cpp`, `MyMesh.h`, `NodePrefs.h`, `src/helpers/BaseChatMesh.cpp`, `SensorManager.h`, `CommonRadioPrefs.cpp`, `src/Mesh.cpp` and `Dispatcher.cpp` define the reviewed behavior. The user approved companion-only operation, Stage 5 GPS acquisition, extra location-sharing protection and explicit rejection of unavailable radio settings.

This is a **verification candidate, not full v14 certification**. The production/default build advertises v7. `MESHCORE_VERIFY_PROTOCOL_V14=ON` exposes protocol 14 and the complete 82-byte query response only with the alternative hardware verification entry point. The component CMake rejects that flag in an ordinary build. The separate app-target byte still determines legacy (<3) or modern text sync frames, and modern GPS variable reporting (>=14). No release increment, GitHub write, upstream patch, SDK change, persistent format change or additional permanent task.

## Implementation

`ProtocolInfo.h` centralizes command IDs and accepted wire lengths (including the command byte), rejects incomplete optional fields, and encodes the device query. Unknown command IDs produce error 1; recognized IDs with invalid length produce error 6 before owner mutation. Content, state, authentication, MTU and hardware validation remain in their corresponding handlers. A strict length is deliberate, not a promise to accept ignored trailing garbage tolerated by upstream.

`TelemetryFrames.h` is shared by the local telemetry command and the native encrypted request callback. Only authenticated permanent peers can reach the incoming request service. Type 3 with an inverse permission mask is required. Each 2-bit policy is deny (0), contact flag (1) or allow known peers (2), where flags are shifted right by one and the three permission bits are 1/2/4. The requested inverse mask is applied, base permission is mandatory, and location additionally requires enabled sharing. Authorization precedes sensor reads. Battery and valid MCU temperature are base fields; no environmental sensor is invented. Location needs selected GNSS, valid cached fix AND valid altitude. No GPS power request, manual-position altitude fabrication or new polling. LPP fields use channel 1, big-endian voltage type 116 (10 mV), temperature type 103 (signed 0.1 C), GPS type 136 (signed 24-bit latitude/longitude 0.0001 degree and altitude 0.01 m). Temperature rounds to nearest representable tenth, as in the previous local encoder. Reply is original 4-byte little-endian tag plus up to 19 LPP bytes; a denied or empty request generates no response. Upstream native BaseChatMesh creates direct responses or flood PATH responses. Cipher padding remains upstream behavior. No unsolicited server role or inbound anonymous service is enabled.

`ReceiveDelay.h` connects the previously stored but ignored RX-delay parameter to the pinned companion formula `(pow(base, 0.85-score)-1)*airtime`, clamped to 0..32000 ms before integer conversion. Zero setting preserves immediate processing. The existing packet pool keeps RSSI/SNR per slot from `logRx`, clearing on free/reuse, so delayed flood processing cannot use a later frame's signal. Inbox/advert timestamps still represent local processing time. Existing busy checks and pending-only service cover queued inbound packets, so nonzero delay can postpone SD writes and lifecycle operations. No extra permanent wake loop. This needs target integration testing.

## Command-by-command dispatch review

Lengths include the command byte; ranges are inclusive envelope bounds and not all contents are valid. `OK`=0, `ERR`=1, `DISABLED`=15. Native/advanced handlers can return the six standard errors where appropriate. This table describes the reviewed implementation and representative parser coverage, not a successful end-to-end test of every variant.

| ID | Name | Accepted length | Normal response / operation |
|---:|---|---|---|
| 1 | APP_START | 8..258 | 5 self info, reset session-local signing/scope state |
| 2 | SEND_TXT_MSG | 14..173 | 6 plain/CLI_DATA/CLI_COMMAND; CLI no ACK |
| 3 | SEND_CHANNEL_TXT_MSG | 8..167 | OK, text limit includes sender prefix |
| 4 | GET_CONTACTS | 1 or 5 | 2, zero or more 3, then 4; optional since |
| 5 | GET_DEVICE_TIME | 1 | 9 UTC |
| 6 | SET_DEVICE_TIME | 5 | OK after asynchronous time result |
| 7 | SEND_SELF_ADVERT | 1 or 2 | OK queued zero hop/flood, saved scope |
| 8 | SET_ADVERT_NAME | 2..32 | OK validated name |
| 9 | ADD_UPDATE_CONTACT | 136/144/148 | OK complete key, path, optional coordinates and lastmod |
| 10 | SYNC_NEXT_MESSAGE | 1 | 7/8/16/17/27 or 10; merged oldest eligible |
| 11 | SET_RADIO_PARAMS | 11/12 | OK for supported radio, nonzero repeat rejected |
| 12 | SET_RADIO_TX_POWER | 2 | OK native hardware limits |
| 13 | RESET_PATH | 33 | OK unknown outgoing path |
| 14 | SET_ADVERT_LATLON | 9/13 | OK; optional altitude reserved |
| 15 | REMOVE_CONTACT | 33 | OK or not found |
| 16 | SHARE_CONTACT | 33 | OK queued signed advertisement |
| 17 | EXPORT_CONTACT | 1/33 | 11 self or signed cached peer packet |
| 18 | IMPORT_CONTACT | 104..256 | OK signature validated |
| 19 | REBOOT | 7 | controlled local lifecycle |
| 20 | GET_BATT_AND_STORAGE | 1 | 12 cached battery/SD statistics |
| 21 | SET_TUNING_PARAMS | 9 | OK fixed-point RX/airtime settings |
| 22 | DEVICE_QUERY | 2..258 | 13; v7=80, opt-in v14=82 |
| 23 | EXPORT_PRIVATE_KEY | 1 | 14 authenticated local export |
| 24 | IMPORT_PRIVATE_KEY | 65 | OK validated persistence and reboot |
| 25 | SEND_RAW_DATA | 6..250 | OK direct queued |
| 26 | SEND_LOGIN | 33..48 | 6 then 0x85/86 |
| 27 | SEND_STATUS_REQ | 33 | 6 then 0x87 |
| 28 | HAS_CONNECTION | 33 | OK or not found |
| 29 | LOGOUT | 33 | OK, close connection |
| 30 | GET_CONTACT_BY_KEY | 33 | 3 or not found |
| 31 | GET_CHANNEL | 2 | 18, 128-bit wire key |
| 32 | SET_CHANNEL | 50/66 | OK 128-bit; 256-bit wire rejected as upstream |
| 33 | SIGN_START | 1 | 19; bounded 8192-byte session |
| 34 | SIGN_DATA | 2..258 | OK append |
| 35 | SIGN_FINISH | 1 | 20 64-byte signature |
| 36 | SEND_TRACE_PATH | 11..185 | 6 then 0x89, validated path sizes |
| 37 | SET_DEVICE_PIN | 5 | OK persists, activation on reboot |
| 38 | SET_OTHER_PARAMS | 2..5 | OK validated optional permission/location/ACK fields |
| 39 | SEND_TELEMETRY_REQ | 4/36 | 0x8b self or 6 then 0x8b peer |
| 40 | GET_CUSTOM_VARS | 1 | 21 supported variables |
| 41 | SET_CUSTOM_VAR | 6/7/13/14 | OK source selection, Stage 5 power scheduling unavailable |
| 42 | GET_ADVERT_PATH | 34 | 22 full-key path cache |
| 43 | GET_TUNING_PARAMS | 1 | 23 fixed-point RX/airtime |
| 50 | SEND_BINARY_REQ | 34..201 | 6 then 0x8c |
| 51 | FACTORY_RESET | 6 | guarded reset journal and recovery |
| 52 | SEND_PATH_DISCOVERY_REQ | 34 | 6 then 0x8d |
| 54 | SET_FLOOD_SCOPE_KEY | 2/18 | OK session override/reset/unscoped |
| 55 | SEND_CONTROL_DATA | 2..185 | OK queued, high-bit type |
| 56 | GET_STATS | 2 | 24 core/radio/packet subtype |
| 57 | SEND_ANON_REQ | 34..165 | 6 then 0x8c, reserved temporary contact |
| 58 | SET_AUTOADD_CONFIG | 2/3 | OK flags and optional hop limit |
| 59 | GET_AUTOADD_CONFIG | 1 | 25 |
| 60 | GET_ALLOWED_REPEAT_FREQ | 1 | 26 only, empty ranges |
| 61 | SET_PATH_HASH_MODE | 3 | OK mode 0..2 |
| 62 | SEND_CHANNEL_DATA | 5..234 | OK binary with validated route/type/length |
| 63 | SET_DEFAULT_FLOOD_SCOPE | 1/48 | OK clear or name31/key16 |
| 64 | GET_DEFAULT_FLOOD_SCOPE | 1 | 28, empty or name31/key16 |
| 65 | SEND_RAW_PACKET | 5..257 | OK parsed complete raw envelope |
| 66 | RUN_CLI_COMMAND | 3..258 | 29 textual result |

## Reply and push review

Integers little endian except LPP. `ProtocolInfo`, `MessageSyncFrame`, `AdvancedFrames`, `CompanionDataFrames` and the existing parser provide the layouts. Lengths include code. Response 13 fixed fields: code/version/max_contacts/2/max_channels, PIN LE32, build date[12], manufacturer[40], firmware[20], repeat flag and hash mode (last two v14 candidate only). APP_START uses 58-byte fixed prefix plus name, including packed policy byte and independent max/current power. No impersonation of upstream firmware.

| Response | Length / layout |
|---:|---|
| 0 | 1 OK |
| 1 | 2 error code |
| 2 | 5 total contact count |
| 3 | 148 key32/type/flags/path length/path64/name32/advert time/lat/lon/lastmod |
| 4 | 5 most recent lastmod |
| 5 | 58+name self information |
| 6 | 10 flood flag, ACK/tag, timeout |
| 7 | legacy private 13+text (signed prefix adds 4) |
| 8 | legacy channel 8+text |
| 9 | 5 UTC |
| 10 | 1 no more messages |
| 11 | code + normalized signed packet |
| 12 | 11 battery mV, used/total KiB |
| 13 | 80/82 device info |
| 14 | 65 private key |
| 15 | 1 disabled |
| 16 | modern private 16+text (signed prefix adds 4) |
| 17 | modern channel 11+text |
| 18 | 50 channel index/name32/key16 |
| 19 | 6 reserved/maximum signing bytes |
| 20 | 65 signature |
| 21 | code + comma-separated name:value |
| 22 | 6+encoded path bytes, UTC and path length |
| 23 | 9 RX delay/airtime factor |
| 24 | 11/14/30 core/radio/packet statistics; subtype byte |
| 25 | 3 auto-add flags/hops |
| 26 | 1 no allowed repeating frequencies |
| 27 | 9+binary bytes: modern prefix, slot, path, type LE16, length |
| 28 | 1 or 48 default scope |
| 29 | code + CLI reply text |

| Push | Layout |
|---:|---|
| 0x80 | 33 updated contact key |
| 0x81 | 33 updated path key |
| 0x82 | 9 ACK token/trip time |
| 0x83 | 1 message waiting |
| 0x84 | 4+raw data, SNR Q4, RSSI, ff |
| 0x85 | 8 legacy or 14 modern login result, peer prefix and permissions |
| 0x86 | 8 login failure |
| 0x87 | 8+status bytes; reserved/peer prefix |
| 0x88 | 3+raw packet, SNR Q4/RSSI |
| 0x89 | 13+path bytes+hop SNRs; tag/auth/flags/final SNR |
| 0x8a | 148 discovered contact |
| 0x8b | 8+telemetry bytes; reserved/peer prefix |
| 0x8c | 6+binary result; reserved/tag |
| 0x8d | 10+out/in path bytes; peer prefix and encoded lengths |
| 0x8e | 4+control data; SNR Q4/RSSI/path length |
| 0x8f | 33 deleted contact key |
| 0x90 | 1 contacts full |

Errors: 1 unsupported, 2 not found, 3 table full, 4 bad state, 5 file I/O, 6 illegal argument. Native driver and storage errors are mapped to these, not leaked as arbitrary ESP-IDF numbers. Representative parser checks reach all response codes and route all pushes; actual advanced-owner payloads and physical RF paths are not all exercised by that harness.

## Intentional differences / capability limits

- Companion only. Repeat flag always zero in device info, command 60 returns an empty list, command 11 cannot enable forwarding. Flood/direct retransmit delay controls in upstream apply to forwarding, so `txdelay` and `direct.txdelay` return unsupported instead of falsely applying origin delays.
- The current native SX1262 interface provides packet signal readings, not an RX gain setting, calibrated noise floor, interference-threshold operation or AGC-reset control. Those additional CLI settings remain unsupported. Radio stats transmit airtime precedes receive airtime; noise-floor zero is an unavailable/default sentinel, not a measurement. Native radio counters count actual driver events; route counts come from Dispatcher. Mandatory final CAD is never disabled.
- Protocol target >=14 custom variables explicitly report `gps:0,gps_source:0/1`; physical GPS enable is unsupported, `gps:0` is an already-off no-op, `gps_source` changes source preference. Older targets keep the historical `gps` source-selection alias; it is not an indication of physical GPS power. GPS interval and activation remain Stage 5. This is a deliberate native extension and needs app review.
- Manual coordinates/advert sharing, time service, PIN application on reboot and privacy constraints remain native. No fake LPP altitude or sensor data.
- Exact shape checks reject truncated fields, unsupported modes and extra lengths rather than reading beyond frames. Native contact/advert/cache validation uses complete keys; ambiguous six-byte message prefixes are rejected. Contact stream is serialized ahead of subsequent commands, aborts on dataset revision change, starts lastmod cursor at the requested since value rather than regressing it. Transport success is Bluetooth host submission, not app receipt. MTU limitations are not bypassed by truncating a message.
- Signed-advert cache, binary/CLI queues and text inbox are bounded volatile stores; retain unresolved records until eligible or evicted. No arbitrary anonymous responder, room/server role, repeated forwarding or fabricated unknown replies. One pending advanced request with full-key/tag/expiry checks; delayed or conflicting responses never complete unrelated work.
- Remote CLI allows authorized read-only queries and node-name change only. Local lifecycle operations require authenticated BLE, idle owner and flush; identity import reboots, factory reset never formats SD and refuses unknown/shared bonds. User's reset identity policy generates a new identity. No physical lifecycle operation tested here.
- Unsupported board-specific CLI operations remain explicit errors. Native setting validation and asynchronous lifecycle/SD behavior intentionally differ from Arduino examples. This is not a claim that every optional upstream hardware feature is available.

## Verification evidence and remaining work

Host builds used C++17 `-Wall -Wextra -Werror`, ASan and UBSan. Both ordinary v7 and opt-in v14 actual companion parser builds passed 36 delayed-transport checks and 135 audit assertions (76 representative dispatch assertions, all 59 IDs, every response code 0..29, all 17 push routing codes). Each build exercised 63,059 invalid ID/length combinations with no owner mutation. The malformed-case enumeration uses the new length table as its oracle; content fuzzing and independent semantic verification remain incomplete. The owner callbacks, transport, identity, platform and storage in these host harnesses are simulated; no claim that real advanced packet responses or native lifecycle were all executed. Shared telemetry/device-info helpers passed 19 assertions and 13,824 independent permission combinations. Actual PacketPool and delay helper passed 13 assertions with simulated Packet declarations. Fresh host regression: inbox 15, sync 20, data helpers 22, CLI helpers 13, scope 10 (80 total). No ESP-IDF SDK or complete native upstream checkout in this runtime.

Target fixture adds 20 `PROTOCOL_TEST` checks, including isolated upstream encrypted request/reply and flood path discovery, denied request and bad MAC, LPP fields, device-info and delayed slot metadata. It tests the shared helper with isolated upstream engines rather than exercising the live NativeEngine sensor callback. Expected `STORAGE_TEST` 36/36. Existing 228 reported checks must remain successful (new aggregate total 249). Test count does not constitute certification. Full native compile, encrypted target fixture, live smartphone negotiation, actual incoming RF telemetry and physical lifecycle regressions remain pending. A real GPS 3D fix and physical repeaters are not currently available. Do not trigger reset, import or shutdown during read-only verification.

```
idf.py fullclean
idf.py -D MESHCORE_HARDWARE_VERIFICATION=ON -D MESHCORE_VERIFY_PROTOCOL_V14=ON -D MESHCORE_VERIFY_LIVE_SYNC=OFF -D MESHCORE_VERIFY_STORAGE_WRITES=OFF -D MESHCORE_VERIFY_BLE_RESTART=OFF -D MESHCORE_STORAGE_WRITE_INTERVAL_SECONDS=1800 reconfigure
idf.py build
idf.py flash monitor
```

Expected `PROTOCOL_TEST: FINISHED passed=20 failed=0 (... advertised=14)` and `STORAGE_TEST: FINISHED passed=36 failed=0`. Reconnect phone and check normal initialization, contact/channel list, displayed capabilities and ordinary local operations. To revert the advertised version use `-D MESHCORE_VERIFY_PROTOCOL_V14=OFF`. For ordinary production build set hardware verification and all verification flags OFF. Do not promote the advertised version in the ordinary build until the v14 verification candidate and outstanding conformance review are accepted. 4.6.7 integrated regression remains separate.
