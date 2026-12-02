# TimeService

Main-owned UTC policy built on PCF85063A, MIA-M10Q and system clock. Restore valid RTC at startup; check every 900 s and correct difference greater than 2 s. No timezone conversion in hardware/system UTC. Expose synchronized time validity/status. All intervals are monotonic.

GNSS sync due after 23 h of valid time, immediately when invalid. Initial acquisition timeout 60 s; double on failure, cap at 300 s with valid UTC / 900 s invalid; hourly retry. Accept resolved valid UTC independent of position, confirmation when available, time accuracy <=100 ms. Opportunistic sync once per active GPS generation. Release only this service's named request; retry cleanup after 5 s if necessary. Retain pending RTC repair if a write fails. Phone time update is routed through Services' companion platform bridge, latest request wins, and applies the same UTC policy. TimeService does not store a durable synchronization history.

Earlier outdoor continuous acquisition reached valid UTC and 3D fix after about 526 s and exercised RTC set/read-back and final cleanup. That is historical evidence, not proof of normal 60 s timeout or actual sleep residency. Current boot shows valid RTC. Stage 5 adds application GPS integration; preserve separate service/driver ownership.
