idf_component_register(SRCS "Bluetooth.cpp" "BluetoothTransport.cpp" "BondOwnership.cpp"
    INCLUDE_DIRS "include"
    REQUIRES esp_common
    PRIV_REQUIRES bt freertos log esp_hw_support esp_timer NVS EventBus)
