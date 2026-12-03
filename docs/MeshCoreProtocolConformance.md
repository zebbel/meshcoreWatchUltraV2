# Native companion protocol v14

Reference: pinned upstream MeshCore `75b04ef06def54b348400cb1b138afb6749ffd4f`, companion firmware v1.18.0 / protocol 14, `examples/companion_radio/MyMesh.cpp` and native helpers. The watch advertises **14 unconditionally**; response 13 is always 82 bytes. The independent app-target byte still determines legacy (<3) or modern text sync frames, and modern GPS variable reporting (>=14). Native identification `native-v2/4.6.7c` remains unchanged; not a new release. No forwarding role. This is the current implemented contract, not certification of every remote hardware feature.

## Commands

`ProtocolInfo.h` is authoritative for 59 defined IDs and lengths including the command byte. Ranges are inclusive envelopes; content checks remain in handlers. Reject unknown ID with error 1 and recognized malformed length with error 6 before owner mutation. OK=0, ERR=1, DISABLED=15. All commands are subject to session/owner state and transport limits.

| ID | Name | Accepted bytes | Normal operation / response |
|---:|---|---|---|
| 1 | APP_START | 8..258 | 5 self info; reset session-local state |
| 2 | SEND_TXT_MSG | 14..173 | 6 text/CLI; CLI no private ACK |
| 3 | SEND_CHANNEL_TXT_MSG | 8..167 | OK; sender prefix included in text limit |
| 4 | GET_CONTACTS | 1/5 | 2, zero or more 3, then 4; optional since |
| 5 | GET_DEVICE_TIME | 1 | 9 UTC |
| 6 | SET_DEVICE_TIME | 5 | OK after time result |
| 7 | SEND_SELF_ADVERT | 1/2 | OK queued zero hop/flood, saved scope |
| 8 | SET_ADVERT_NAME | 2..32 | OK validated name |
| 9 | ADD_UPDATE_CONTACT | 136/144/148 | OK complete key/path/optional fields |
| 10 | SYNC_NEXT_MESSAGE | 1 | 7/8/16/17/27 or 10; merged oldest eligible |
| 11 | SET_RADIO_PARAMS | 11/12 | OK for supported radio; repeat rejected |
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
| 22 | DEVICE_QUERY | 2..258 | 13; 82-byte v14 info |
| 23 | EXPORT_PRIVATE_KEY | 1 | 14 authenticated local export |
| 24 | IMPORT_PRIVATE_KEY | 65 | OK validated persistence and reboot |
| 25 | SEND_RAW_DATA | 6..250 | OK direct queued |
| 26 | SEND_LOGIN | 33..48 | 6 then 0x85/86 |
| 27 | SEND_STATUS_REQ | 33 | 6 then 0x87 |
| 28 | HAS_CONNECTION | 33 | OK or not found |
| 29 | LOGOUT | 33 | OK close connection |
| 30 | GET_CONTACT_BY_KEY | 33 | 3 or not found |
| 31 | GET_CHANNEL | 2 | 18, 128-bit wire key |
| 32 | SET_CHANNEL | 50/66 | OK supported 128-bit; 256-bit wire rejected |
| 33 | SIGN_START | 1 | 19; bounded 8192-byte session |
| 34 | SIGN_DATA | 2..258 | OK append |
| 35 | SIGN_FINISH | 1 | 20 64-byte signature |
| 36 | SEND_TRACE_PATH | 11..185 | 6 then 0x89, validated path sizes |
| 37 | SET_DEVICE_PIN | 5 | OK persists, activation on reboot |
| 38 | SET_OTHER_PARAMS | 2..5 | OK validated optional permission/location/ACK fields |
| 39 | SEND_TELEMETRY_REQ | 4/36 | 0x8b self or 6 then 0x8b peer |
| 40 | GET_CUSTOM_VARS | 1 | 21 supported variables |
| 41 | SET_CUSTOM_VAR | 6/7/13/14/15..20 | OK configured GPS enable/interval and source (legacy `gps` alias preserved); strict value validation |
| 42 | GET_ADVERT_PATH | 34 | 22 full-key path cache |
| 43 | GET_TUNING_PARAMS | 1 | 23 fixed-point RX/airtime |
| 50 | SEND_BINARY_REQ | 34..201 | 6 then 0x8c |
| 51 | FACTORY_RESET | 6 | guarded reset journal and recovery |
| 52 | SEND_PATH_DISCOVERY_REQ | 34 | 6 then 0x8d |
| 54 | SET_FLOOD_SCOPE_KEY | 2/18 | OK session override/reset/unscoped |
| 55 | SEND_CONTROL_DATA | 2..185 | OK queued, high-bit type |
| 56 | GET_STATS | 2 | 24 core/radio/packet subtype |
| 57 | SEND_ANON_REQ | 34..165 | 6 then 0x8c; reserved temporary contact for unknown peer |
| 58 | SET_AUTOADD_CONFIG | 2/3 | OK flags and optional hop limit |
| 59 | GET_AUTOADD_CONFIG | 1 | 25 |
| 60 | GET_ALLOWED_REPEAT_FREQ | 1 | 26 only, empty ranges |
| 61 | SET_PATH_HASH_MODE | 3 | OK mode 0..2 |
| 62 | SEND_CHANNEL_DATA | 5..234 | OK binary with validated route/type/length |
| 63 | SET_DEFAULT_FLOOD_SCOPE | 1/48 | OK clear or name31/key16 |
| 64 | GET_DEFAULT_FLOOD_SCOPE | 1 | 28, empty or name31/key16 |
| 65 | SEND_RAW_PACKET | 5..257 | OK parsed complete raw envelope |
| 66 | RUN_CLI_COMMAND | 3..258 | 29 textual result |

## Replies

Integers little endian except LPP. Length includes code. Response 13 fixed layout: code/version/max_contacts divided by 2/max_channels, configured PIN LE32, build date[12], manufacturer[40], firmware[20], repeat flag 0 and path hash mode. APP_START uses 58-byte prefix plus name, including packed policy byte and independent max/current power.

| Code | Length / layout |
|---:|---|
| 0 | 1 OK |
| 1 | 2 error code |
| 2 | 5 contact count |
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
| 13 | 82 device info |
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
| 24 | 11/14/30 core/radio/packet stats |
| 25 | 3 auto-add flags/hops |
| 26 | 1 no allowed repeating frequencies |
| 27 | 9+binary bytes: modern prefix, slot, path, type LE16, length |
| 28 | 1 or 48 default scope |
| 29 | code + CLI reply text |

| Push | Layout |
|---|---|
| 0x80 | 33 updated contact key |
| 0x81 | 33 updated path key |
| 0x82 | 9 ACK token/trip time |
| 0x83 | 1 message waiting |
| 0x84 | 4+raw data, SNR Q4, RSSI, ff |
| 0x85 | 8 legacy or 14 modern login result, peer prefix/permissions |
| 0x86 | 8 login failure |
| 0x87 | 8+status bytes; reserved/peer prefix |
| 0x88 | 3+raw packet, SNR Q4/RSSI |
| 0x89 | 13+path bytes+hop SNRs; tag/auth/flags/final SNR |
| 0x8a | 148 discovered contact |
| 0x8b | 8+telemetry bytes; reserved/peer prefix |
| 0x8c | 6+binary result; reserved/tag |
| 0x8d | 10+out/in path bytes; peer prefix and encoded lengths |
| 0x8e | 4+control data, SNR Q4/RSSI/path length |
| 0x8f | 33 deleted contact key |
| 0x90 | 1 contacts full |

Errors: 1 unsupported, 2 not found, 3 table full, 4 bad state, 5 I/O, 6 illegal argument. Map native errors; do not leak arbitrary ESP-IDF numbers. No truncation to fit MTU. Queue/submission is not remote or phone delivery.

## Telemetry and intentional limits

`TelemetryFrames.h` implements native local and incoming encrypted permanent-peer request. Type 3 with inverse permission mask required for incoming request. Per 2-bit policy: deny 0, contact flag 1, allow known 2; flags shifted right one, permission bits 1/2/4. Apply inverse mask; base permission mandatory and location additionally needs sharing enabled. Authorize before sensor read. Battery and valid MCU temperature; no invented environment sensors. Location requires selected GNSS, eligible live/cached GPSService position AND valid altitude. The applied acquisition policy must match current owner settings. Re-evaluate age at selection; stale/unavailable or mismatched policy omits GPS, never manual fallback. No GPS power request or manual-position fabricated altitude. LPP channel1 big-endian: voltage 116 (10 mV), temperature 103 (signed tenth C), GPS 136 (signed 24-bit lat/lon 0.0001 degree and altitude 0.01 m). Reply original tag LE32 plus up to 19 LPP bytes; denied/empty request yields no response. Native BaseChatMesh creates direct or flood PATH reply. No unsolicited inbound anonymous service.

Companion only: repeat flag zero, repeat-frequency list empty; forwarding-only txdelay/direct.txdelay unsupported. No RX gain, interference threshold, calibrated noise floor or AGC reset. Final CAD always mandatory. Target >=14 custom vars `gps:0/1,gps_interval:0..86400,gps_source:0/1` (decimal seconds, not literal ranges in the frame); older target `gps` source-selection alias and legacy short response. Explicit `gps_interval`/`gps_source` accepted for all targets. `gps` is configured enable for modern apps, not proof of receiver power. Authenticated local CLI `get gps`, `get gps.interval`, `set gps.interval N`, `gps on`, `gps off` controls the same persistent acquisition settings; remote commands restricted. See [GPSService](GPSService.md). Preserve manual-position privacy, GPSService age/validity and no fake altitude. Explicit self-advert and signed self-advert export require sharing and a valid selected source; APP_START may read configured manual coordinates with sharing disabled only when manual source is selected. GPS-source self-information requires sharing. No automatic advertisements. Session-local flood overrides clear on disconnect. Full-key/unique-prefix validation, strict optional lengths, contact revision checks, bounded signed/binary/CLI repositories and one pending advanced request. Authorized remote CLI reads/name only. Local lifecycle and identity operations restricted as in [MeshCoreResetLifecycle](MeshCoreResetLifecycle.md).

Historical parser and native integration evidence is summarized in [MeshCoreProductionBaseline](MeshCoreProductionBaseline.md). Actual remote repeater/physical RF interoperability remains deferred. No separate protocol downgrade or development-only build mode.
