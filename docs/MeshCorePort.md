# MeshCorePort — Stage 4.1

Status: native target build and all 28 manual target verification checks passed with Fix1; cleanup published by user (main `8dc9beb`). Original 4.1 V2 baseline inspected: `cd43444d3381c363832b5a0556c955c0ff2cf842`. No repository write by assistant.

## Dependencies and setup

Use the same pinned upstream source revisions as the original watch:

- `third_party/MeshCore`: https://github.com/meshcore-dev/MeshCore.git at `75b04ef06def54b348400cb1b138afb6749ffd4f`.
- `third_party/Monocypher`: https://github.com/LoupVaillant/Monocypher.git at `0d85f98c9d9b0227e42cf795cb527dff372b40a4`.

After extracting this package at the V2 project root, run these once to register the new submodules (if not already registered):

```sh
git submodule add https://github.com/meshcore-dev/MeshCore.git third_party/MeshCore
git -C third_party/MeshCore checkout --detach 75b04ef06def54b348400cb1b138afb6749ffd4f
git submodule add https://github.com/LoupVaillant/Monocypher.git third_party/Monocypher
git -C third_party/Monocypher checkout --detach 0d85f98c9d9b0227e42cf795cb527dff372b40a4
git add .gitmodules third_party/MeshCore third_party/Monocypher
git submodule status
```

`git add` stages the pinned gitlinks; it does not commit or publish. If already registered, initialize with `git submodule update --init --recursive` and verify the revisions before building. Subsequent clones use that same initialization command. No source download at build time. Keep all upstream licenses and notices, including MeshCore MIT, bundled Ed25519 license and Monocypher notices. No upstream source modifications. Do not copy upstream sources into the application ZIP.

## Architecture addendum to ARCHITECTURE.md

MeshCorePort is an ESP-IDF component in the MeshCore layer. Compile only the explicit source list: Mesh, Dispatcher, Packet, Identity, Utils, StaticPoolPacketManager, selected bundled Ed25519 C sources and Monocypher Ed25519 support. SimpleMeshTables is a header-only upstream dependency available to later milestones. `meshcore/meshcore` declares MeshCorePort as a dependency so it remains in the minimal build even if the manual verification file is removed. Whole-archive linking keeps protocol objects in the link check; section garbage collection may still discard unused code. 4.1 introduced no runtime engine instance, worker or hardware initialization. 4.2 introduces the task infrastructure separately; see MeshCoreTask.md. Keep Main entry point and layer direction unchanged. Hardware coordinator's verification-only dependency allows the existing source-presence test to exercise the port; the production hardware drivers never invoke the protocol. No Arduino, RadioLib, Arduino Crypto, filesystem, sensor or companion source in this milestone.

## Crypto adapter contract

`AES.h` uses PSA AES-128 ECB without padding, one 16-byte block at a time; the upstream wire-format padding stays in Utils. `SHA256.h` uses PSA SHA-256 and HMAC-SHA256 with full digests truncated only on output as required by the protocol. PSA key objects are volatile and destroyed after use; temporary digest/block buffers are wiped. The compatibility API is intentionally narrow. As upstream methods do not return backend errors, unexpected crypto backend failures abort rather than silently produce invalid crypto output; review application-level recovery before network activation. No secret values logged. `Ed25519.h` uses Monocypher signature verification; keep bundled Ed25519 for expanded private-key representation, public derivation, signing and shared-secret calculation. Do not compile the disabled upstream verification path. Minimal Stream interface supports Identity/Utils only. PSA configuration must support AES/ECB, SHA-256 and HMAC; the target build and runtime KATs are the configuration gate. Do not disable existing crypto features blindly. Production entropy generation is deferred to 4.4; test RNG uses public RFC 8032 seeds only. No live identity, persistence, SD request, radio or BLE activation.

## Historical 4.1 manual verification

The verification described below was replaced by the single 4.2 task verification source, subsequently simplified to public-status startup verification after 16/16 target checks passed. The 28/28 target results remain valid for the unchanged port.

Replace the previous TimeService verification with the single source `hardware/hardware/HardwareVerification.cpp`, automatically included under D027. After startup it executes once and prints a `MESH_TEST` summary; no periodic deadline, polling or new task. Tests: FIPS 197 AES encrypt/decrypt, SHA-256 single and fragmented input, RFC 4231 HMAC, independent MeshCore ciphertext and truncated MAC, tamper rejection, RFC 8032 public keys/signature and modified signature rejection, independently derived shared secret, full and private-only serialization, known packet bytes/hash/path check, packet pool exhaustion/priority/deadlines/free count. Shared-secret vector generated independently using X25519 scalars derived from SHA-512 of RFC 8032 seeds; MeshCore wire fixture calculated using Python cryptography AES and Python hashlib/HMAC. The upstream pool lacks a freeing destructor, so the four-packet verification pool is intentionally static for the lifetime of the test build. Heap before/after includes this retained pool and PSA initialization; not a leak measurement. No test keys persisted or logged. Production builds omit verification by moving the source out and reconfiguring as before.

Run `idf.py reconfigure`, `idf.py build`, `idf.py flash monitor`; record actual target logs and size report (`idf.py size`). Confirm foundation boot, TimeService RTC restoration and MESH_TEST failed=0. Hardware regression with actual radio/BLE/GPS is not part of this test. Test vectors validated independently in host Python; no ESP-IDF or actual upstream C/C++ compilation in the packaging environment (no SDK or direct GitHub network). The subsequent user target log confirms 28/28 passes; see Target verification below.

## Open decisions

4.2 worker scheduling/deadline design; 4.3 radio interface, CAD/TX error behavior and input validation (upstream Packet::readFrom assumes a sufficiently sized buffer; never hand it unchecked network bytes); 4.4 persistent data/entropy; 4.5 protocol and time injection; 4.6 companion and security; 4.7 public application API; 4.8 headless regression. Do not change hardware, TimeService or third-party source as part of this milestone. See ROADMAP.md and D030.

## Target verification — 2026-11-29

User supplied the successful target log for ESP-IDF v6.1.1, application `cd43444-dirty`, compiled 17:31:40, ELF SHA256 prefix `f9d04759d`. Fix1 resolved the `-Werror=reorder` diagnostic from upstream Dispatcher.h when included by HardwareVerification.cpp: mark the upstream `src` include path SYSTEM PUBLIC, retain the component-local C++ reorder exception, and leave all upstream files and application warnings unchanged.

| Test group | Result |
|---|---|
| AES-128 FIPS 197 | 2/2 |
| SHA-256 single and fragmented input | 2/2 |
| HMAC-SHA256 RFC 4231 | 1/1 |
| MeshCore ciphertext/MAC, decrypt, tamper rejection | 3/3 |
| Ed25519 public keys, signature, verification, tamper rejection, shared secret | 7/7 |
| Identity full/private-only serialization | 2/2 |
| Packet wire format, decode, hash and reserved path validation | 4/4 |
| Packet pool allocation, exhaustion, scheduling, priority and return | 7/7 |
| **Total** | **28/28, zero failures** |

Verification ran from 1134 to 1394 ms of boot time (260 ms elapsed, including output). Free internal 8-bit heap before/after: 350783/348419 B (2364 B retained); minimum free internal heap 318752/316388 B; free PSRAM 8385304 B both times. The retained four-packet pool and possible crypto backend initialization contribute to the delta; this is not evidence of a leak or long-term stability. Loaded application segment payloads sum to 478852 B; this is not the complete image size or an `idf.py size` report. The preceding supplied TimeService boot log sums to 311572 B (difference 167280 B); builds have different verification code and cannot isolate the production port footprint.

Foundation boot, PSRAM test, EventBus, power configuration, NVS, Board, AXP2101, XL9555, RTC access, valid TimeService startup and Startup release observed. No MeshCore engine instance, task, radio, BLE or SD exercised by this verification. Dependency revisions printed by the test are expected values, not runtime Git verification. Repeated crypto operations, stack headroom, production entropy, malformed network input, radio/network interoperability, storage, BLE and disconnected sleep remain open. No new target build is claimed for this documentation cleanup. The 4.1 cleanup retained Fix1 and the one-shot verification under D027. The 4.2 delivery leaves the port and Fix1 unchanged and replaces only the manual verification source.
