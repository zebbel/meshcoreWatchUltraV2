# Native protocol engine and port

[Manual home](../README.md) · [Section index](README.md)

[MeshCore](README.md) · [Engine source](../../meshcore/MeshCoreEngine/) · [Port source](../../meshcore/MeshCorePort/) · [Radio](../hardware/SX1262.md)

One NativeEngine owns BaseChatMesh, packet pool, native contact/channel dataset and volatile repositories inside PSRAM Runtime. No repeating/forwarding. All explicit TX through upstream packet builders/Dispatcher and native final CAD, not a duplicate protocol or direct driver send. RX validates native envelope, content and signatures before dispatch. Bounded native receive budget four, pending-only 20 ms service; no idle fast poll.

```mermaid
flowchart TD
R["SX1262 IRQ"] --> A["RadioAdapter"]
A --> V["Native RX validation"]
V --> E["BaseChatMesh / Dispatcher"]
E --> D["Dataset and volatile repositories"]
E --> P["Native packet pool"]
P --> C["Final native CAD / TX"]
C --> A
```

| Capacity | Count |
| --- | ---: |
| Contacts | 510 |
| Channels | 40 |
| Native packet pool | 32 |
| Advertisement paths / signed advertisement caches | 128 each |
| Discovery events | 32 |
| Text records | 1000 |
| Binary / CLI records | 64 / 32 |
| Connection entries | 16 |
| Outstanding advanced request/result | 1 |

Owner validates current recipient, identity, path, payload, clock and state. Full public key is authoritative; ambiguous phone prefixes rejected. Native Dispatcher retains packet ownership until terminal result. Delayed packets count as busy. Advertisements update native contacts/paths and dirty flags; original signed cache, not reconstructed signature, used for peer export. Shared valid position only when explicitly selected and permitted. Native origin flood scope remains saved/default or authenticated session policy.

Port selects explicit pinned MeshCore sources, native compatibility headers, PSA AES/SHA/HMAC and Monocypher verification; native identity operations and hardware-entropy-seeded DRBG. Never weaken crypto checks or log secrets. [Pin/build guide](../DEVELOPMENT.md).

Implementation references: [Engine](../../meshcore/MeshCoreEngine/), [RadioAdapter](../../meshcore/MeshCorePort/adapters/RadioAdapter.cpp), [Port](../../meshcore/MeshCorePort/), [advanced requests](../../meshcore/MeshCoreEngine/EngineAdvanced.cpp), [data plane](../../meshcore/MeshCoreEngine/EngineData.cpp) and [CLI](../../meshcore/MeshCoreStorage/include/NativeCli.h). These lower-level interfaces are not the watch application API.
