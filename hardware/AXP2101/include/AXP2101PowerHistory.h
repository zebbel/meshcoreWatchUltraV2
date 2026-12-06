#pragma once
#include <cstddef>
#include <cstdint>

namespace hardware::axp2101::detail {
    enum class HistoryEvent : uint8_t { sample, host_edge, irq_read, irq_failure, irq_rearm, forced_hold, guard_applied };
    struct PowerHistoryEntry {
        int64_t at_us = 0;
        uint16_t vbus_mv = 0;
        HistoryEvent event = HistoryEvent::sample;
        uint8_t reason = 0, status0 = 0, status1 = 0, adc_high = 0, adc_low = 0;
        // Sample flags: status valid, ADC read success, ADC voltage valid,
        // charger indication, charging, requested guard, shutdown veto.
        uint8_t sample_flags = 0;
        // Context flags: IRQ flags valid, armed, pending, retry, GPIO known,
        // GPIO high, host state known, host connected.
        uint8_t context_flags = 0;
        // Applied application guard known/held. Independent of SDK USB lock.
        uint8_t applied_flags = 0;
        uint8_t raw48 = 0, raw49 = 0, raw4a = 0, settle_left = 0, vbus_evidence = 0;
    };
    static_assert(sizeof(PowerHistoryEntry) <= 32, "Keep the PMU history compact");

    // Main-only fixed memory. Keep the latest records, never block, allocate,
    // log, or add polling. A boot-local sequence discloses overwritten entries.
    template<std::size_t Capacity> struct PowerHistory {
        static_assert(Capacity > 0);
        PowerHistoryEntry entries[Capacity]{};
        uint64_t total = 0;
        void push(const PowerHistoryEntry &entry){ entries[total % Capacity] = entry; ++total; }
        std::size_t size() const { return total < Capacity ? static_cast<std::size_t>(total) : Capacity; }
        uint64_t dropped() const { return total - size(); }
        const PowerHistoryEntry &at(std::size_t i) const { return entries[(dropped() + i) % Capacity]; }
    };
}
