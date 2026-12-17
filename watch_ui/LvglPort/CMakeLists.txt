idf_component_register(
    SRCS "LvglPort.cpp" "LvglMemory.c"
    INCLUDE_DIRS "include"
    PRIV_REQUIRES PowerLockDiagnostics CO5300 esp_timer heap log esp_pm esp_hw_support
)
# The allocator is referenced by the managed LVGL archive. Force its project-owned
# object into the link even when static archives are visited in another order.
target_link_libraries(${COMPONENT_LIB} INTERFACE "-u lv_malloc_core")
