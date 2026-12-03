# MeshCore reference

[Documentation home](../README.md) · [Task architecture](../TASKS.md)

The native MeshCore companion node uses the pinned upstream protocol engine and one authoritative dataset. The watch application is a local consumer of the same owner, not a second MeshCore implementation.

| Document | Scope |
| --- | --- |
| [Architecture](Architecture.md) | Owner, queues, engine and power handshake |
| [Application API](ApplicationAPI.md) | All application-facing functions in MeshCoreApp.h |
| [Public types](Types.md) | Settings, radio, inbox, contact, command and status structures |
| [Engine](Engine.md) | Native engine, packet ownership and port |
| [Messaging](Messaging.md) | Local text, ACK, inbox and companion sync |
| [Storage](Storage.md) | Dataset, persistence, SD/NVS and reset boundaries |
| [Companion](Companion.md) | Protocol v14, BLE session, configuration and security |

Detailed wire command tables, advanced protocol contracts and historical evidence remain available in the linked legacy references. Smartphone administration remains the intended configuration interface. The full local watch application is not yet implemented.
