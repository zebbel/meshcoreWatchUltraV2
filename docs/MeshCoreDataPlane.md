# Companion data plane and statistics

Raw/control/group binary TX uses native PacketPool and Dispatcher; owner checks authenticated session, radio availability, tuning, path/payload content and ownership. No direct driver bypass; final CAD is mandatory.

| Command | Native operation |
|---|---|
| 25 | Raw direct: encoded path and 4–184 bytes custom data |
| 55 | Control zero hop: 1–184 bytes, high-bit control type |
| 62 | Group data: slot, path (0xff flood), type LE16 nonzero, 0–165 payload bytes; native encryption/MAC |
| 65 | Complete raw v1 envelope with priority; preserve supplied route, transport codes and payload |
| 56 | Core/radio/packet statistics |
| 10 | Oldest eligible combined sync, binary response 27 |

Path length is encoded hash size/count (hash 1–3, <=64 path bytes). Raw v1 envelope <=255 bytes, nonempty payload <=184, validate route/optional transport header/path before native use. Explicit raw packet can have reserved type numbers if structurally valid, but that is not semantic validation of every payload. Control/raw are not automatically encrypted by the application; group binary uses upstream encryption and duplicate table. No invented ACKs.

64-entry volatile binary repository: stable separate ID, opaque channel identity, uint16 type, exact bytes and length, path and Q4 SNR, chronology anchor. Do not invent sender/time. No offline age expiry, text unread events or durable storage. On capacity evict oldest and count loss; on successful same-session host submission remove exact record. Retain pending on failed transfer/unresolved channel. See [MeshCoreSync](MeshCoreSync.md).

Eight session-local best-effort data push slots: 0x84 raw custom (code, SNR Q4, RSSI, ff, data), 0x88 entire actual received raw frame including rejected/duplicates (code, SNR Q4, RSSI, raw <=255), 0x8e control (code, SNR Q4, RSSI, encoded path, data). Semantic raw/control can evict oldest diagnostic log; logs cannot evict semantic frame. Full semantic queue drops new semantic frame. No offline backlog; clear on session reset. Response/confirmation/advanced/discovery/waiting take precedence. Unable to accept push drops without blocking normal responses; actual drop counters retained.

Response 24 subtypes 0/1/2 lengths 11/14/30. Core: battery mV, uptime, native error flags and queued outbound count. Radio: noise-floor unavailable sentinel 0, cached last valid signed RSSI/SNR Q4, TX then RX completed airtime in whole seconds. Packets: real RX/TX, native sent/received direct/flood and RX errors. No fictitious physical measurements.
