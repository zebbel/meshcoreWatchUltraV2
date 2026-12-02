# Main Scheduler

Main owns deadline collection and waiting. `scheduler::now_us()` is monotonic. Each layer submits its absolute next deadline every pass using `request_deadline`; earliest wins. Core dispatches EventBus then waits. A binary semaphore coalesces wakes: `wake()` for task context and `wake_from_isr()` for designated ISR context. Wake is a hint, not a counted work item. Check authoritative work/deadlines again after waking. Tick conversion rounds up, reserves indefinite wait, handles expired deadlines and uses bounded fairness when immediate work remains. No periodic fallback timer is required.

The MeshCore worker has a separate notification-based wait and combines owner command, radio, BLE, expiry and storage deadlines. Do not call Main wait from that worker or use the global Scheduler as its mailbox. RTC/system time changes never shift monotonic intervals. No sleep lock is implied by a deadline. See [STARTUP](STARTUP.md) and [MeshCoreTask](MeshCoreTask.md).
