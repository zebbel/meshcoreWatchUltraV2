# EventBus

[Core](README.md) · [Header](../../core/EventBus/include/EventBus.h) · [Event variant](../../core/EventBus/include/Events.h)

Namespace `events`. Bounded typed queue, copied events, Main-only registry/dispatch. Publication is task-safe but never ISR-safe. Events are occurrence hints, not RPC or authoritative data; query snapshots after missed/coalesced events. `queue_capacity=64`, `subscription_capacity=32`, `dispatch_budget=16`, `Subscription=uint64_t`, `invalid_subscription=0`.

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main once. |
| `bool publish(const Event &event)` | Task-safe copy/queue; false on rejection; no synchronous subscriber call. |
| `Stats stats()` | Task-safe counters and occupancy. |
| `template<class T> Subscription subscribe(void (*callback)(const T &))` | Main only outside callbacks; invalid subscription for null/failure. |
| `bool unsubscribe(Subscription subscription)` | Main only outside callbacks. |
| `size_t loop()` | Main dispatches bounded batch; subscribers selected at dispatch time. |

`Stats`: uint64_t accepted, dispatched, rejected_full; size_t pending, high_watermark. `Event` is the std::variant of the following public types:

| Event | Payload / interpretation |
| --- | --- |
| ButtonPressed, ButtonReleased, ButtonLongPressed | ButtonId button (boot/power); long classified by PMU |
| TouchPressed, TouchMoved, TouchReleased | uint16_t x,y; primary pointer hints |
| WristTilt | empty, observed detection |
| ChargerConnected, ChargerDisconnected | empty, observed VBUS transition |
| PowerKeyShortPressed | empty, legacy PMU classification |
| MotionStatusChanged | uint32_t revision |
| MessageReceived | uint64_t message_id |
| MessageInboxChanged | uint32_t revision |
| MeshCoreReady | empty, startup attempts finished, not network proof |
| MeshCoreStateChanged, MeshCoreDataChanged | uint32_t revision |
| MeshCoreCommandCompleted | uint64_t command_id (tracked result, not RF receipt) |
| GpsFixAcquired, GpsFixLost | empty, usable-position transition |
| GpsStatusChanged | uint32_t revision |
| SystemReady | empty, startup barrier hint |

`events::ButtonId : uint8_t` = boot, power. UIEvents.h currently declares no alternatives. Detail handler templates are internal. See [HardwareEvents](../../core/EventBus/include/events/HardwareEvents.h), [MeshCoreEvents](../../core/EventBus/include/events/MeshCoreEvents.h), [ServiceEvents](../../core/EventBus/include/events/ServiceEvents.h), [SystemEvents](../../core/EventBus/include/events/SystemEvents.h).

Callbacks run in Main; keep them bounded, no LVGL, no blocking last GPS release, no subscription mutation from callback. WatchUI is not an EventBus registry owner; it reads snapshots on wake/tick. Event payload has no borrowed pointers or secrets. For overflow use counters/revisions and current getters, not a spin/replay loop. [Historical contract](../EVENTBUS.md).
