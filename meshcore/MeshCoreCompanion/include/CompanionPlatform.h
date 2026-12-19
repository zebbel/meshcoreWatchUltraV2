#pragma once
#include "esp_err.h"
#include "MeshCoreData.h"
#include "GpsCliStatus.h"
#include <stdint.h>

namespace meshcore {
    struct CompanionPosition {
        bool valid=false, altitude_valid=false;
        int32_t latitude_e6=0, longitude_e6=0, altitude_mm=0;
    };
    // Services binds these callbacks before Startup release. No dependency from
    // MeshCore on Services; no callback calls back into the owner synchronously.
    struct CompanionPlatform {
        esp_err_t (*read_utc)(uint32_t &seconds) = nullptr;
        esp_err_t (*request_time)(uint32_t seconds, uint32_t &ticket) = nullptr;
        bool (*time_result)(uint32_t ticket, esp_err_t &result) = nullptr;
        uint16_t (*battery_mv)() = nullptr;
        // The current owner settings are passed by const reference for this call
        // only; Services must return a value without calling back into the owner.
        CompanionPosition (*position)(const NodeSettings &settings) = nullptr;
        bool (*temperature_c)(float &) = nullptr;
        esp_err_t (*request_shutdown)() = nullptr; // confirmed local command; asynchronous admission
        // Authenticated local CLI only. Status is a cached copy; requests enqueue
        // work in the existing Main-owned services and never access hardware here.
        esp_err_t (*gps_status)(GpsCliStatus &) = nullptr;
        esp_err_t (*request_gps_position)() = nullptr;
        esp_err_t (*request_gps_sync)() = nullptr;
        // Authenticated Bluetooth self-info and self-telemetry only. Reads the
        // actual GNSS cache independently of advert source/sharing; never use
        // for RF/export. Self-info applies the configured source separately.
        CompanionPosition (*local_gps_position)(const NodeSettings &settings) = nullptr;
    };
    // For ordinary adverts and export, require sharing for both sources. The
    // authenticated local APP_START reply alone may read configured manual
    // coordinates with sharing disabled (existing local configuration behavior).
    // GPS selection never falls back to manual coordinates.
    inline CompanionPosition select_position(const NodeSettings &s,const CompanionPlatform &p,
                                             bool local_manual=false){
        if(s.gps_source){
            if(!s.share_position||!p.position)return {};
            const auto fix=p.position(s);
            if(!fix.valid||fix.latitude_e6<-90000000||fix.latitude_e6>90000000||
               fix.longitude_e6<-180000000||fix.longitude_e6>180000000)return {};
            return fix;
        }
        if((!s.share_position&&!local_manual)||!s.manual_position_valid)return {};
        return {true,false,s.latitude_e6,s.longitude_e6,0};
    }
}
