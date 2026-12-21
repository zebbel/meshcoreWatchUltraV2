# WatchUI and application

[Manual home](../README.md)

[Manual home](../README.md)

WatchUI owns LVGL, EEZ, screen lifecycle, input and rendering. The application supplies ordinary navigation, wake/sleep and screen-local behavior through owner-only APIs.

| Page | Contents |
| --- | --- |
| [Application flow](ApplicationFlow.md) | Current screens, wake, charging, pairing and navigation |
| [Application development](ApplicationDevelopment.md) | Where to implement application behavior |
| [Application settings](ApplicationSettings.md) | SD INI schema, load/save and validation |
| [Daily steps](DailySteps.md) | Boot-local step accumulator and local date rollover |
| [Main menu carousel](MainMenuCarousel.md) | Circular scrolling and selection |
| [Status overlay](StatusBar.md) | Shared battery, BLE and GPS indicators and global Back |
| [Shutdown workflow](ShutdownWorkflow.md) | Confirmation page and PowerService handoff |
| [WatchUI framework](WatchUI.md) | Display requests, state and application hooks |
| [Screens](Screens.md) | Registry, navigation and lifecycle |
| [Events](Events.md) | Global and screen delivery, overflow and routing |
| [Bluetooth events](BluetoothEvents.md) | Sanitized link hints |
| [Input](Input.md) | Raw touch, gestures and wake arbitration |
| [Timers](Timers.md) | Global and screen timers |
| [EEZ Studio](EEZ.md) | Designer/export workflow and generated assets |
| [LvglPort](LvglPort.md) | Rendering, DMA and buffer ownership |
