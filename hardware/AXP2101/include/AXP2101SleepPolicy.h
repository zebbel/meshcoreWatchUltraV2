#pragma once
#include <stdint.h>
namespace hardware::axp2101::detail {
    // Empirical absent-input evidence, not a cable detector specification.
    constexpr uint16_t absent_vbus_max_mv = 1000;
    constexpr uint16_t unavailable_adc_min = 0x3fff - 32;
    constexpr bool vbus_unavailable_code(uint8_t high, uint8_t low){
        return (high & 0xc0) == 0 &&
               ((static_cast<uint16_t>(high) << 8) | low) >= unavailable_adc_min;
    }
    constexpr uint8_t vbus_irq_mask = 0xc0;
    constexpr uint8_t key_irq_mask = 0x0f;
    constexpr uint8_t owned_irq_mask = vbus_irq_mask | key_irq_mask;
    constexpr uint8_t irq_enable_register = 0x41;
    constexpr uint8_t irq_status_register = 0x49;

    // Main-only boot-local evidence. IRQ flags are acknowledged observations,
    // not an ordered edge queue. Never let a stale removal override insertion.
    enum class VbusEvidence : uint8_t { unknown, removal_pending, removed, inserted, ambiguous };
    struct VbusSleepPolicy {
        VbusEvidence evidence = VbusEvidence::unknown;
        bool host_connected = false;
        constexpr void observe_host(bool connected){
            // Host presence is an independent veto. A new positive observation
            // revokes earlier removal evidence; a negative one proves nothing.
            if(connected && !host_connected &&
               (evidence == VbusEvidence::removed || evidence == VbusEvidence::removal_pending))
                evidence = VbusEvidence::ambiguous;
            host_connected = connected;
        }
        constexpr void observe_irq(uint8_t flags){
            switch(flags & vbus_irq_mask){
                case 0x40: evidence = VbusEvidence::removal_pending; break;
                case 0x80: evidence = VbusEvidence::inserted; break;
                case 0xc0: evidence = VbusEvidence::ambiguous; break;
                default: break;
            }
        }
        constexpr void irq_uncertain(){ evidence = VbusEvidence::ambiguous; }
        constexpr bool require_guard(bool valid, uint8_t status0, uint8_t status1,
                                     bool adc_read, bool adc_valid, uint16_t mv,
                                     bool unavailable){
            if(!valid) return true;
            const bool good = (status0 & 0x20) != 0;
            const unsigned direction = (status1 >> 5) & 3;
            const bool battery_discharge = (status0 & 0x08) && (status1 & 0x10) && direction == 2;
            const bool absent = adc_read && (adc_valid ? mv <= absent_vbus_max_mv :
                unavailable && mv >= unavailable_adc_min && mv <= 0x3fff);
            // Positive power evidence after corroborated removal invalidates it.
            // During initial settling, an old ADC value may linger; it vetoes
            // release but does not erase the removal IRQ before ADC settles.
            if((evidence == VbusEvidence::removed || evidence == VbusEvidence::removal_pending) &&
               (good || direction == 1 || (evidence == VbusEvidence::removed &&
                adc_read && adc_valid && mv > absent_vbus_max_mv)))
                evidence = VbusEvidence::ambiguous;
            if(host_connected || good || !battery_discharge || !absent) return true;
            if(evidence == VbusEvidence::inserted || evidence == VbusEvidence::ambiguous) return true;
            if(evidence == VbusEvidence::removal_pending) evidence = VbusEvidence::removed;
            // Cold battery boot / no retained edge: require both input flags clear.
            // Only a corroborated, acknowledged removal may override VINDPM.
            return (status1 & 0x08) && evidence != VbusEvidence::removed;
        }
    };
}
