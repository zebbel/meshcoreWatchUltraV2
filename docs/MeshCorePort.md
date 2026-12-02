# Native MeshCore port

Pinned Git submodules (unchanged):

| Directory | Upstream | Commit |
|---|---|---|
| `third_party/MeshCore` | https://github.com/meshcore-dev/MeshCore | `75b04ef06def54b348400cb1b138afb6749ffd4f` |
| `third_party/Monocypher` | https://github.com/LoupVaillant/Monocypher | `0d85f98c9d9b0227e42cf795cb527dff372b40a4` |

Initialize registered submodules with `git submodule update --init --recursive`. Keep `.gitmodules`, pins, licenses, and upstream contents untouched. The production component CMake selects explicit native source files, including BaseChatMesh and dependencies. Compatibility headers supply only the required native surface; no Arduino framework, RadioLib or second mesh implementation.

PSA-backed AES-128 ECB, SHA-256 and HMAC provide upstream primitive operations, with Monocypher verification and native expanded-key identity signing/shared-secret operations. `RandomAdapter` uses HMAC-DRBG seeded with 48 bytes of hardware entropy before BLE/RF ADC consumers; no weak fallback. Clear temporary application-owned key/crypto buffers. Fail on actual crypto errors; never replace real cryptographic verification with success. RadioAdapter implements native radio methods using SX1262 and mandatory final CAD. The owner owns port lifetime; no autonomous port task.

Reference [MeshCoreEngine](MeshCoreEngine.md), [RadioAdapter](RadioAdapter.md) and [MeshCoreProtocolConformance](MeshCoreProtocolConformance.md).
