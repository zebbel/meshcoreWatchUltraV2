#pragma once
#include "MeshCoreStorage.h"
#include "NativeWire.h"
#include "SettingsPolicy.h"
#include "CryptoSupport.h"
#include <cstring>
#include <limits>
namespace meshcore::storage::internal {
        inline constexpr char tag[] = "MeshStorage", consumer[] = "MeshCoreStorage";
        inline constexpr char directory[] = "/sdcard/meshCore";
        inline constexpr char settings_path[] = "/sdcard/meshCore/settings.bin";
        inline constexpr char contacts_path[] = "/sdcard/meshCore/contacts.bin";
        inline constexpr char channels_path[] = "/sdcard/meshCore/channels.bin";
        inline constexpr uint8_t format_version = 1, previous_settings_version = 2, retention_settings_version = 3, gps_settings_version = 4, repeater_settings_version = 5, timeout_settings_version = 6, settings_version = 7;
        inline constexpr int64_t interval_us = int64_t(storage_config::write_interval_seconds) * 1000000;
        inline constexpr size_t max_contacts = storage_config::max_contacts, max_channels = storage_config::max_channels;
        static_assert(max_contacts <= 65535 && max_channels <= 255);
        inline int64_t next_deadline(int64_t now){
            return now > std::numeric_limits<int64_t>::max() - interval_us ? std::numeric_limits<int64_t>::max() : now + interval_us;
        }
        inline bool text_valid(const char (&name)[32]){ return name[0] != 0 && std::memchr(name, 0, sizeof(name)); }
        inline bool nonzero(const uint8_t *bytes, size_t count){
            for(size_t i=0; i<count; ++i) if(bytes[i]) return true;
            return false;
        }
        inline bool channel_valid(const ChannelConfig &c){
            return text_valid(c.name) && (c.key_length == 16 || c.key_length == 32) && nonzero(c.secret, c.key_length) &&
                (c.key_length == 32 ? nonzero(c.secret+16,16) : !nonzero(c.secret+16,16));
        }
        inline bool same_settings(const NodeSettings &a, const NodeSettings &b){
            return std::strcmp(a.node_name,b.node_name)==0 && same_radio(a.radio,b.radio) && a.cad_enabled==b.cad_enabled &&
                a.repeating==b.repeating && a.share_position==b.share_position &&
                a.gps_source==b.gps_source && a.manual_position_valid==b.manual_position_valid &&
                a.latitude_e6==b.latitude_e6 && a.longitude_e6==b.longitude_e6 &&
                a.rx_delay_milli==b.rx_delay_milli && a.airtime_factor_milli==b.airtime_factor_milli &&
                a.manual_add_contacts==b.manual_add_contacts && a.telemetry_modes==b.telemetry_modes &&
                a.multi_acks==b.multi_acks && a.autoadd_config==b.autoadd_config &&
                a.autoadd_max_hops==b.autoadd_max_hops && a.path_hash_mode==b.path_hash_mode && a.message_retention_seconds==b.message_retention_seconds &&
                a.gps_enabled==b.gps_enabled && a.gps_interval_seconds==b.gps_interval_seconds &&
                a.gps_timeout_seconds==b.gps_timeout_seconds && a.gps_on_demand==b.gps_on_demand &&
                a.repeater_retention_seconds==b.repeater_retention_seconds && a.repeater_cleanup_interval_seconds==b.repeater_cleanup_interval_seconds;
        }
        inline bool same_contact(const ContactRecord &a, const ContactRecord &b){
            return std::memcmp(a.public_key,b.public_key,32)==0 && std::strcmp(a.name,b.name)==0 && a.type==b.type &&
                a.flags==b.flags && a.out_path_len==b.out_path_len && std::memcmp(a.out_path,b.out_path,64)==0 &&
                a.last_advert_timestamp==b.last_advert_timestamp && a.lastmod==b.lastmod && a.gps_lat==b.gps_lat &&
                a.gps_lon==b.gps_lon && a.sync_since==b.sync_since;
        }
        inline void normalize_name(char (&name)[32]){ const size_t n=std::strlen(name); std::memset(name+n,0,sizeof(name)-n); }
        inline void normalize_contact(ContactRecord &c){
            normalize_name(c.name);
            const size_t n = c.out_path_len==0xff ? 0 : native_wire::path_size(c.out_path_len);
            std::memset(c.out_path+n,0,sizeof(c.out_path)-n);
        }
        struct SecretChannel {
            ChannelConfig value{};
            ~SecretChannel(){ meshcore_port::crypto::wipe(&value,sizeof(value)); }
        };
}
