# Board

LilyGO T-Watch Ultra shared resources. Board owns pin definitions, I2C0 (SDA 3, SCL 2), SPI2 (MOSI 34, MISO 33, SCK 35; DMA, 4096-byte max transfer), and the shared non-IRAM GPIO ISR service. LoRa CS GPIO36, NFC CS GPIO4 and SD CS GPIO21 are assigned centrally. Display uses its separate interface; future display/input integration must not reinitialize shared buses.

Drivers register and remove their own device handles and IRQ handlers. Acquire the Board compound-SPI gate before the SDK bus lock, release in reverse. No recursive entry or calling another SPI driver while inside an SD session. I2C uses the shared master handle; driver-local mutexes protect compound register transactions. Board foundation initialization is mandatory. Do not change pin mapping, bus configuration or ISR ownership as part of application changes. See [SD](SD.md), [SX1262](SX1262.md) and [ARCHITECTURE](ARCHITECTURE.md).
