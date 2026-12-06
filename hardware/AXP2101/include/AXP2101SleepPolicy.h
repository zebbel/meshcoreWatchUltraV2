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
    enum class VbusEvidence : uint8_t { unknown, removal_pending, removed, inserted, ambiguous, cold_battery };
    struct VbusSleepPolicy {
        VbusEvidence evidence = VbusEvidence::unknown;
        bool host_connected = false;
        bool boot_candidate = true;
        int64_t first_absent_us = -1;
        static constexpr int64_t boot_probe_spacing_us = 250000;
        static constexpr bool absent_input(bool valid, uint8_t s0, uint8_t s1,
                bool adc_read, bool adc_valid, uint16_t mv, bool unavailable){
            return valid && (s0 & 0x08) && !(s0 & 0x20) && (s1 & 0x10) &&
                ((s1 >> 5) & 3) == 2 && adc_read &&
                (adc_valid ? mv <= absent_vbus_max_mv :
                 unavailable && mv >= unavailable_adc_min && mv <= 0x3fff);
        }
        // Bounded cold-start exception: two corroborating samples spaced in
        // time, no positive power evidence and no VBUS edge since startup.
        // The native USB monitor may initially assume a host is connected.
        constexpr void observe_boot_sample(int64_t now, bool valid, uint8_t s0, uint8_t s1,
                bool adc_read, bool adc_valid, uint16_t mv, bool unavailable){
            if(!boot_candidate || evidence != VbusEvidence::unknown) return;
            if(valid && ((s0 & 0x20) || ((s1 >> 5) & 3) == 1 ||
                        (adc_read && adc_valid && mv > absent_vbus_max_mv))){
                boot_candidate = false; first_absent_us = -1; return;
            }
            if(host_connected || !absent_input(valid,s0,s1,adc_read,adc_valid,mv,unavailable)){
                first_absent_us = -1; return;
            }
            if(first_absent_us < 0) first_absent_us = now;
            else if(now - first_absent_us >= boot_probe_spacing_us){
                evidence = VbusEvidence::cold_battery;
                boot_candidate = false;
            }
        }
        constexpr bool boot_probe_pending() const {
            return boot_candidate && first_absent_us >= 0 && evidence == VbusEvidence::unknown;
        }
        // Shutdown requires fresh absent-input evidence. Stale VINDPM is
        // tolerated only after corroborated removal or bounded cold boot.
        // An unavailable ADC alone never establishes cold-battery evidence.
        constexpr bool shutdown_allowed(bool valid, uint8_t s0, uint8_t s1,
                bool adc_read, bool adc_valid, uint16_t mv, bool unavailable) const {
            if(host_connected || !absent_input(valid,s0,s1,adc_read,adc_valid,mv,unavailable)) return false;
            if(evidence == VbusEvidence::inserted || evidence == VbusEvidence::ambiguous ||
               evidence == VbusEvidence::removal_pending) return false;
            return !(s1 & 0x08) || evidence == VbusEvidence::removed ||
                evidence == VbusEvidence::cold_battery;
        }
        constexpr void observe_host(bool connected){
            // Host presence is an independent veto. A new positive observation
            // revokes earlier removal evidence; a negative one proves nothing.
            if(connected && !host_connected &&
               (evidence == VbusEvidence::removed || evidence == VbusEvidence::removal_pending || evidence == VbusEvidence::cold_battery))
                evidence = VbusEvidence::ambiguous;
            if(connected) first_absent_us = -1;
            host_connected = connected;
        }
        constexpr void observe_irq(uint8_t flags){
            if(flags & vbus_irq_mask){ boot_candidate = false; first_absent_us = -1; }
            switch(flags & vbus_irq_mask){
                case 0x40: evidence = VbusEvidence::removal_pending; break;
                case 0x80: evidence = VbusEvidence::inserted; break;
                case 0xc0: evidence = VbusEvidence::ambiguous; break;
                default: break;
            }
        }
        constexpr void irq_uncertain(){ evidence = VbusEvidence::ambiguous; boot_candidate = false; first_absent_us = -1; }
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
            if((evidence == VbusEvidence::removed || evidence == VbusEvidence::removal_pending || evidence == VbusEvidence::cold_battery) &&
               (good || direction == 1 || ((evidence == VbusEvidence::removed || evidence == VbusEvidence::cold_battery) &&
                adc_read && adc_valid && mv > absent_vbus_max_mv)))
                evidence = VbusEvidence::ambiguous;
            if(host_connected || good || !battery_discharge || !absent) return true;
            if(evidence == VbusEvidence::inserted || evidence == VbusEvidence::ambiguous) return true;
            if(evidence == VbusEvidence::removal_pending) evidence = VbusEvidence::removed;
            return (status1 & 0x08) && evidence != VbusEvidence::removed &&
                evidence != VbusEvidence::cold_battery;
        }
    };
}
