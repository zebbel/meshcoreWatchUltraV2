# Board — milestone 3.3

Source reference: original `zebbel/meshcoreWatchUltra`, `hardware/board/board.cpp`, `include/board_pins.h`, and SD/SX1262 drivers. The reference is not modified.

Board owns pin assignments and shared bus initialization. It does not own device addresses, drivers, peripheral power policy or UI.

| Bus | Host | Wiring |
|---|---|---|
| I2C | I2C0 | SDA 3, SCL 2 |
| Shared SPI | SPI2 | MOSI 34, MISO 33, SCK 35 |
| Display | Dedicated, deferred | See display pin constants |

I2C internal pull-ups and glitch filter 7 follow the reference; actual electrical timing and per-device clock rates remain driver integration work. SPI uses automatic DMA channel selection and 4096-byte maximum transfers. LoRa GPIO36 and NFC GPIO4 are driven high before bus initialization; SD GPIO21 remains released/pulled up for SDSPI. No peripheral is probed or powered by Board.

## API

`init()` is a Main-only startup operation, after System and NVS; failures abort. `i2c_bus()` and `spi_host()` provide the initialized infrastructure to drivers. Drivers must not free or reinitialize the shared buses. Device registration and I2C addresses belong to drivers. Native I2C transaction synchronization is used, not an additional global lock.

`spi_lock(timeout_ticks)` and `spi_unlock()` provide a static nonrecursive mutex for compound SPI operations. A driver must check lock success, acquire the gate before native SPI bus acquisition, and release in reverse order on every exit. All shared SPI users must honor this contract. Same task releases the gate; never call from ISR. SD mount/unmount and LoRa manual CS sequences motivated retaining this gate from the reference.

Board installs the shared non-IRAM GPIO ISR service once with flags 0; failure aborts startup. Drivers own their individual handler registration/removal and wake sources. The service remains installed throughout normal operation. No new task, loop, deadline, EventBus payload or wake source. Drivers must configure natural wake sources and any necessary PM locks during their integration. CS behavior during disconnected light sleep and post-wake restoration is not yet verified. Display QSPI initialization is deferred to CO5300.

## Verification

Initial Board build/boot, I2C communication with AXP2101 and XL9555, and SPI communication with SX1262 verified by user logs. Shared ISR service relocation prepared; regression build and boot pending. Expected new log: `Board: Shared I2C0, SPI2 and GPIO ISR service initialized` after `NVS: Initialized`. Verify POWER-key handling and radio RX again. Disconnected sleep and shared SPI access with SD remain pending.
