# MIA-M10Q GNSS driver

On-demand consumer-owned UART worker (priority 4, 5120-byte stack, core 1 so UART IRQ allocation/free share affinity). Up to 8 named owners, names max 31 bytes. UART1 38400 8N1, TX GPIO43/RX GPIO44, PPS GPIO13 unused. BLDO1 main rail; retain backup domain. Active UART work holds its own no-light-sleep guard. First owner powers/configures and last releases UART/power/guard; cleanup errors are observable and ownership is not falsely cleared.

UBX CFG-VALSET (06 8A) RAM-layer configuration; require ACK, at most three attempts with 2 s deadline. Parse bounded UBX frames (max payload 256, checksum checked) including 92-byte NAV-PVT. 3 s freshness/watchdog. No NMEA-based duplicate state, periodic application polling or unsolicited permanent GPS request.

Position and time validity are independent. Require valid 2D/3D/combined fix, gnssFixOK, valid LLH and bounds; altitude only for valid 3D. Latitude/longitude 1e-7 degrees, altitude/accuracy mm, speed mm/s, course 1e-5 degrees. UTC uses valid date/time, fully resolved, valid calendar 2000–2099 and normalized nanoseconds; ignore leap second. Expose confirmation, time accuracy and sample age. Cached values from a released/expired session are not current. Never fabricate a position or time.

TimeService is a current consumer; watch/application GPS scheduling and sharing are Stage 5. Native MeshCore telemetry can read eligible cached data, but cannot independently power on GPS through an unsupported companion command. See [TimeService](TimeService.md) and [ROADMAP](ROADMAP.md).
