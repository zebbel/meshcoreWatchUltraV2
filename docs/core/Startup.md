# Startup

[Manual home](../README.md) · [Section index](README.md)

[Core](README.md) · [Header](../../core/Startup/include/Startup.h)

Namespace `startup`. Persistent barrier: workers must not use dependent resources before Main has finished initialization. EventBus `SystemReady` is informational, not the synchronization mechanism.

| Signature | Contract / calling context |
| --- | --- |
| `void init()` | Main before creating workers. |
| `void wait()` | Worker before release; blocks without consuming CPU. |
| `void release()` | Main after all required initialization returns; first Core loop. |
| `bool is_ready()` | Task-safe readiness query; false before init. |

```mermaid
sequenceDiagram
    participant M as Main
    participant W as Worker
    M->>M: init and create worker
    W->>W: wait
    M->>M: finish all layer initialization
    M->>W: release barrier
    W->>W: start owner resources
```

No public custom structures/constants. Do not replace with delay or event-only readiness. Main cannot wait for an unreleased worker.
