#include "CompanionProtocol.h"
#include "MessageSyncFrame.h"
#include "CryptoSupport.h"
#include "esp_log.h"
#include <cstring>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace meshcore {
    namespace {
        // Pinned upstream companion protocol (75b04ef0). Use the v7 field
        // layout, not a claim of full upstream v14 messaging support.
        constexpr uint8_t protocol_version=7;
        constexpr int64_t response_timeout_us=5000000;
        constexpr size_t budget=4;
        static_assert(storage_config::max_contacts%2==0 && storage_config::max_contacts<=510);
        static_assert(storage_config::max_channels<=255);
        static_assert(sizeof(BleTransportAdapter::Frame::data)>=148);
        enum Error : uint8_t { unsupported=1, not_found=2, table_full=3, bad_state=4, io_error=5, illegal_arg=6 };
        void put16(uint8_t *p,uint16_t v){p[0]=uint8_t(v);p[1]=uint8_t(v>>8);}
        void put_be16(uint8_t *p,uint16_t v){p[0]=uint8_t(v>>8);p[1]=uint8_t(v);}
        void put_be24(uint8_t *p,int32_t v){const auto u=uint32_t(v);p[0]=uint8_t(u>>16);p[1]=uint8_t(u>>8);p[2]=uint8_t(u);}
        uint32_t seconds_from_ms(uint64_t ms){return uint32_t(std::min<uint64_t>(ms/1000,UINT32_MAX));}
        int8_t signed_signal(float v){return std::isfinite(v)?int8_t(std::max(-128.f,std::min(127.f,v))):0;}
        CompanionPosition selected_position(const NodeSettings &s,const CompanionPlatform &p){
            // Configured manual coordinates are available to the authenticated
            // local app even when advert sharing is disabled. Never use a stale GPS fix.
            if(s.gps_source&&s.share_position){return p.position?p.position():CompanionPosition{};}
            return {s.manual_position_valid,false,s.latitude_e6,s.longitude_e6,0};
        }
        void put32(uint8_t *p,uint32_t v){ for(unsigned i=0;i<4;++i) p[i]=uint8_t(v>>(8*i)); }
        uint32_t get32(const uint8_t *p){ return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24); }
        int32_t get_i32(const uint8_t *p){const auto v=get32(p);int32_t out;std::memcpy(&out,&v,4);return out;}
        void fixed_text(uint8_t *p,size_t n,const char *s){std::memset(p,0,n);std::memcpy(p,s,std::min(n-1,std::strlen(s)));}
        bool lookup(storage::Store &store,const uint8_t *key,ContactRecord &out){
            const auto count=store.status().contact_count;
            for(size_t i=0;i<count;++i) if(store.contact_at(i,out)&&std::memcmp(out.public_key,key,32)==0)return true;
            return false;
        }
    }
    esp_err_t CompanionProtocol::start(const IdentityInfo &identity,BleTransportAdapter::Wake wake){
        if(!identity.valid)return ESP_ERR_INVALID_STATE;
        const auto err=transport_.start(identity.public_key,wake);
        refresh();status_.last_error=err;return err;
    }
    esp_err_t CompanionProtocol::stop(){
        const auto err=transport_.stop();refresh();if(err==ESP_OK||!status_.ready)reset_session();status_.last_error=err;return err;
    }
    void CompanionProtocol::reset_session(){
        using meshcore_port::crypto::wipe;
        wipe(&input_,sizeof(input_)); wipe(&output_,sizeof(output_));
        output_due_=time_due_=submission_due_=-1; time_pending_=false; time_ticket_=0;
        awaiting_submission_=blocked_session_=push_output_=false;
        contacts_active_=false; contact_index_=contact_count_=0;
        have_session_=false;
        abandon_sync();waiting_latch_.reset();waiting_response_=false;
        app_target_version_=0;app_started_=app_start_response_=false;
    }
    void CompanionProtocol::refresh(){
        const auto link=transport_.snapshot();
        status_.active=link.active;status_.advertising=link.advertising;status_.connected=link.connected;
        status_.authenticated=link.authenticated;status_.ready=link.ready;status_.hardware_fault=link.fault;
        status_.mtu=link.mtu;status_.connection_generation=link.connection_generation;
        status_.session_generation=link.session_generation;
        status_.transport_tx_failed=link.tx_failed;status_.transport_tx_submitted=link.tx_submitted;
        if(!link.ready||!have_session_||session_!=link.session_generation){
            reset_session();
            if(link.ready){session_=link.session_generation;have_session_=true;}
        }
    }
    void CompanionProtocol::code(uint8_t value){output_.data[0]=value;output_.length=1;}
    void CompanionProtocol::error(uint8_t value){code(1);output_.data[1]=value;output_.length=2;}
    void CompanionProtocol::result(esp_err_t value){
        if(value==ESP_OK)code(0);
        else if(value==ESP_ERR_INVALID_ARG||value==ESP_ERR_INVALID_SIZE)error(illegal_arg);
        else if(value==ESP_ERR_NOT_FOUND)error(not_found);
        else if(value==ESP_ERR_NO_MEM)error(table_full);
        else if(value==ESP_ERR_NOT_SUPPORTED)error(unsupported);
        else if(value==ESP_ERR_INVALID_STATE||value==ESP_ERR_TIMEOUT)error(bad_state);
        else error(io_error);
    }
    void CompanionProtocol::contact_frame(const ContactRecord &c){
        auto *p=output_.data; p[0]=3;std::memcpy(p+1,c.public_key,32);
        p[33]=c.type;p[34]=c.flags;p[35]=c.out_path_len;std::memcpy(p+36,c.out_path,64);
        fixed_text(p+100,32,c.name);put32(p+132,c.last_advert_timestamp);
        put32(p+136,uint32_t(c.gps_lat));put32(p+140,uint32_t(c.gps_lon));put32(p+144,c.lastmod);
        output_.length=148;
    }
    bool CompanionProtocol::discovery_frame(CompanionHost &host){
        if(!host.pop_discovery)return false;
        DiscoveryEvent event{};
        // A best-effort push must not block a command on a small MTU. Return
        // work=true even on drop so the remaining bounded queue gets drained.
        if(!host.pop_discovery(event))return false;
        const uint8_t kind=static_cast<uint8_t>(event.kind);
        if(event.kind==DiscoveryKind::discovered){contact_frame(event.contact);output_.data[0]=kind;}
        else {code(kind);if(event.kind!=DiscoveryKind::full){std::memcpy(output_.data+1,event.contact.public_key,32);output_.length=33;}}
        if(output_.length+3<=status_.mtu)push_output_=true;
        else {meshcore_port::crypto::wipe(&output_,sizeof(output_));++status_.responses_failed;}
        return true;
    }
    bool CompanionProtocol::confirmation_frame(CompanionHost &host){
        if(!host.pop_confirmation)return false;
        MessageConfirmation c{};if(!host.pop_confirmation(c))return false;
        // Never leak a confirmation for a previous authenticated session.
        if(c.session!=session_)return true;
        code(0x82);put32(output_.data+1,c.ack);put32(output_.data+5,c.trip_ms);output_.length=9;
        if(output_.length+3<=status_.mtu)push_output_=true;
        else{meshcore_port::crypto::wipe(&output_,sizeof(output_));++status_.responses_failed;}
        return true;
    }
    void CompanionProtocol::sync_frame(CompanionHost &host){
        abandon_sync();
        MessageSyncCandidate candidate{};
        if(!host.next_sync_message || !host.complete_sync_message || !host.next_sync_message(candidate)){code(10);return;}
        const size_t n=companion::encode_message(candidate,app_target_version_,output_.data,sizeof(output_.data));
        if(!n){error(bad_state);return;}
        output_.length=uint16_t(n);sync_transfer_.prepare(candidate.message.id,session_);
        // A request already demonstrates the app knows this backlog exists.
        waiting_latch_.requested(candidate.message.id,candidate.latest_received_id);
    }
    bool CompanionProtocol::waiting_frame(CompanionHost &host){
        if(!app_started_ || !host.next_sync_message || !host.complete_sync_message)return false;
        MessageSyncCandidate candidate{};
        if(!host.next_sync_message(candidate)){waiting_latch_.reset();return false;}
        // Edge-triggered best-effort tickle. No retry loop on failure: another
        // arrival, a new eligible head, an explicit request or reconnect wakes it.
        if(!waiting_latch_.should_notify(candidate.message.id,candidate.latest_received_id))return false;
        code(0x83);push_output_=true;waiting_response_=true;return true;
    }
    void CompanionProtocol::next_contact(CompanionHost &host){
        if(host.store.status().contact_revision!=contact_revision_){contacts_active_=false;error(bad_state);return;}
        ContactRecord c{};
        while(contact_index_<contact_count_){
            if(!host.store.contact_at(contact_index_++,c)){contacts_active_=false;error(bad_state);return;}
            if(since_&&c.lastmod<=since_)continue;
            most_recent_=std::max(most_recent_,c.lastmod);contact_frame(c);return;
        }
        contacts_active_=false;code(4);put32(output_.data+1,most_recent_);output_.length=5;
    }
    void CompanionProtocol::handle(CompanionHost &h,int64_t now){
        const auto *p=input_.data;const size_t n=input_.length;
        if(!n||n>sizeof(input_.data)){error(illegal_arg);return;}
        if(!h.store.status().loaded||!h.identity.valid){error(bad_state);return;}
        auto settings=h.store.settings();auto *o=output_.data;
        switch(p[0]){
            case 1: { // APP_START, v7 SELF_INFO layout
                if(n<8){error(illegal_arg);break;}
                app_started_=false;app_start_response_=true;waiting_latch_.reset();
                code(5);o[1]=1;o[2]=uint8_t(settings.radio.tx_power_dbm);o[3]=22;
                std::memcpy(o+4,h.identity.public_key,32);
                const auto pos=selected_position(settings,h.platform);
                put32(o+36,pos.valid?uint32_t(pos.latitude_e6):0);put32(o+40,pos.valid?uint32_t(pos.longitude_e6):0);
                o[44]=settings.multi_acks;o[45]=settings.share_position?1:0;
                o[46]=settings.telemetry_modes;o[47]=settings.manual_add_contacts;
                put32(o+48,settings.radio.frequency_hz/1000);put32(o+52,settings.radio.bandwidth_hz);
                o[56]=settings.radio.spreading_factor;o[57]=settings.radio.coding_rate;
                const size_t len=std::strlen(settings.node_name);std::memcpy(o+58,settings.node_name,len);
                output_.length=uint16_t(58+len);break;
            }
            case 22: // DEVICE_QUERY
                if(n<2){error(illegal_arg);break;}
                app_target_version_=p[1];
                code(13);o[1]=protocol_version;o[2]=uint8_t(storage_config::max_contacts/2);o[3]=uint8_t(storage_config::max_channels);
                put32(o+4,0); // fixed PIN not owned by MeshCore
                fixed_text(o+8,12,__DATE__);fixed_text(o+20,40,"LilyGO T-Watch Ultra");fixed_text(o+60,20,"native-v2/4.6.5");
                output_.length=80;break;
            case 2: { // SEND_TXT_MSG: type, retry, timestamp, 6-byte prefix, text
                if(n<14){error(illegal_arg);break;}
                if(p[1]!=0 || !h.send_private){error(unsupported);break;}
                MessageSendResult sent{};
                const auto e=h.send_private(p+7,get32(p+3),p[2],reinterpret_cast<const char *>(p+13),n-13,session_,sent);
                if(e!=ESP_OK){result(e);break;}
                code(6);o[1]=sent.flood?1:0;put32(o+2,sent.expected_ack);put32(o+6,sent.timeout_ms);output_.length=10;
                break;
            }
            case 3: { // SEND_CHANNEL_TXT_MSG: type, channel slot, timestamp, text
                if(n<8){error(illegal_arg);break;}
                if(p[1]!=0 || !h.send_channel){error(unsupported);break;}
                result(h.send_channel(p[2],get32(p+3),reinterpret_cast<const char *>(p+7),n-7,session_));break;
            }
            case 4: // GET_CONTACTS (optional since)
                if(n!=1&&n!=5){error(illegal_arg);break;}
                contact_index_=0;contact_count_=h.store.status().contact_count;contact_revision_=h.store.status().contact_revision;
                since_=n==5?get32(p+1):0;most_recent_=since_;contacts_active_=true;
                code(2);put32(o+1,uint32_t(contact_count_));output_.length=5;break;
            case 30: { // GET_CONTACT_BY_KEY
                ContactRecord c{};if(n!=33)error(illegal_arg);else if(!lookup(h.store,p+1,c))error(not_found);else contact_frame(c);break;
            }
            case 9: { // ADD_UPDATE_CONTACT, optional position/lastmod
                if(n!=136&&n!=144&&n!=148){error(illegal_arg);break;}
                ContactRecord c{};if(!lookup(h.store,p+1,c))c=ContactRecord{};
                std::memcpy(c.public_key,p+1,32);c.type=p[33];c.flags=p[34];c.out_path_len=p[35];
                std::memcpy(c.out_path,p+36,64);std::memcpy(c.name,p+100,32);c.name[31]=0;
                c.last_advert_timestamp=get32(p+132);
                if(n>=144){c.gps_lat=get_i32(p+136);c.gps_lon=get_i32(p+140);}
                uint32_t utc=0;if(h.platform.read_utc)h.platform.read_utc(utc);
                c.lastmod=n==148?get32(p+144):utc;
                result(h.upsert_contact(c));break;
            }
            case 15: // REMOVE_CONTACT
                if(n!=33)error(illegal_arg);else result(h.delete_contact(p+1));break;
            case 13: { // RESET_PATH
                ContactRecord c{};if(n!=33){error(illegal_arg);break;}
                if(!lookup(h.store,p+1,c)){error(not_found);break;}
                c.out_path_len=0xff;std::memset(c.out_path,0,sizeof(c.out_path));
                uint32_t utc=0;if(h.platform.read_utc&&h.platform.read_utc(utc)==ESP_OK)c.lastmod=utc;
                result(h.upsert_contact(c));break;
            }
            case 31: { // GET_CHANNEL: stable empty slots are valid responses
                if(n!=2||p[1]>=storage_config::max_channels){error(illegal_arg);break;}
                ChannelConfig c{};const bool used=h.store.channel_at(p[1],c);
                if(used&&c.key_length!=16)error(unsupported);
                else{code(18);o[1]=p[1];std::memset(o+2,0,48);
                    if(used){fixed_text(o+2,32,c.name);std::memcpy(o+34,c.secret,16);}output_.length=50;}
                meshcore_port::crypto::wipe(&c,sizeof(c));break;
            }
            case 32: { // SET_CHANNEL: pinned upstream accepts only 128-bit keys
                if(n==66){error(unsupported);break;}
                if(n!=50||p[1]>=storage_config::max_channels){error(illegal_arg);break;}
                ChannelConfig c{};std::memcpy(c.name,p+2,32);c.name[31]=0;std::memcpy(c.secret,p+34,16);
                if(!c.name[0]){
                    const auto e=h.delete_channel(p[1]);result(e==ESP_ERR_NOT_FOUND?ESP_OK:e);
                }else result(h.set_channel(p[1],c));
                meshcore_port::crypto::wipe(&c,sizeof(c));break;
            }
            case 5: { // GET_DEVICE_TIME
                uint32_t utc=0;if(n!=1){error(illegal_arg);break;}
                if(!h.platform.read_utc||h.platform.read_utc(utc)!=ESP_OK){error(bad_state);break;}
                code(9);put32(o+1,utc);output_.length=5;break;
            }
            case 6: { // SET_DEVICE_TIME: Main owns the asynchronous application
                if(n!=5){error(illegal_arg);break;}
                if(!h.platform.request_time||!h.platform.time_result){error(unsupported);break;}
                uint32_t ticket=0;const auto err=h.platform.request_time(get32(p+1),ticket);
                if(err!=ESP_OK){result(err);break;}
                time_pending_=true;time_ticket_=ticket;time_due_=now+response_timeout_us;break;
            }
            case 7: // SEND_SELF_ADVERT: accepted for queueing, not delivery confirmation
                if((n!=1&&n!=2)||(n==2&&p[1]>1)){error(illegal_arg);break;}
                if(!h.advertise){error(unsupported);break;}
                result(h.advertise(n==2&&p[1]==1));break;
            case 42: { // GET_ADVERT_PATH, reserved byte then complete public key
                if(n!=34){error(illegal_arg);break;}
                if(!h.advert_path){error(unsupported);break;}
                AdvertPath path{};
                if(!h.advert_path(p+2,path)){error(not_found);break;}
                const size_t len=size_t((path.path_len>>6)+1)*(path.path_len&63);
                if((path.path_len>>6)==3||len>sizeof(path.path)){error(bad_state);break;}
                code(22);put32(o+1,path.received_utc);o[5]=path.path_len;std::memcpy(o+6,path.path,len);
                output_.length=uint16_t(6+len);break;
            }
            case 8: // SET_ADVERT_NAME
                if(n<2||n>32||std::memchr(p+1,0,n-1)){error(illegal_arg);break;}
                std::memset(settings.node_name,0,32);std::memcpy(settings.node_name,p+1,n-1);result(h.set_settings(settings));break;
            case 11: { // SET_RADIO_PARAMS: frequency kHz, bandwidth Hz
                if((n!=11&&n!=12)||get32(p+1)>UINT32_MAX/1000){error(illegal_arg);break;}
                if(n==12&&p[11]){error(unsupported);break;} // repeating remains disabled
                settings.radio.frequency_hz=get32(p+1)*1000;settings.radio.bandwidth_hz=get32(p+5);
                settings.radio.spreading_factor=p[9];settings.radio.coding_rate=p[10];result(h.set_settings(settings));break;
            }
            case 12: // SET_RADIO_TX_POWER
                if(n!=2){error(illegal_arg);break;}std::memcpy(&settings.radio.tx_power_dbm,p+1,1);result(h.set_settings(settings));break;
            case 14: // SET_ADVERT_LATLON; optional upstream reserved altitude ignored
                if(n!=9&&n!=13){error(illegal_arg);break;}
                settings.latitude_e6=get_i32(p+1);settings.longitude_e6=get_i32(p+5);settings.manual_position_valid=true;
                result(h.set_settings(settings));break;
            case 21: // SET_TUNING_PARAMS, upstream fixed-point values *1000
                if(n!=9){error(illegal_arg);break;}
                settings.rx_delay_milli=get32(p+1);settings.airtime_factor_milli=get32(p+5);
                result(h.set_settings(settings));break;
            case 43: // GET_TUNING_PARAMS
                if(n!=1){error(illegal_arg);break;}
                code(23);put32(o+1,settings.rx_delay_milli);put32(o+5,settings.airtime_factor_milli);output_.length=9;break;
            case 38: // SET_OTHER_PARAMS, optional trailing fields
                if(n<2||n>5||(n>=4&&p[3]>1)){error(illegal_arg);break;}
                settings.manual_add_contacts=p[1];if(n>=3)settings.telemetry_modes=p[2];
                if(n>=4)settings.share_position=p[3]!=0;
                if(n>=5)settings.multi_acks=p[4];
                result(h.set_settings(settings));break;
            case 40: { // GET_CUSTOM_VARS: supported settings only
                if(n!=1){error(illegal_arg);break;}
                code(21);const char *v=settings.gps_source?"gps:1":"gps:0";
                std::memcpy(o+1,v,5);output_.length=6;break;
            }
            case 41: // SET_CUSTOM_VAR: exact bounded name/value, no GPS activation
                if((n==6||(n==7&&p[6]==0))&&std::memcmp(p+1,"gps:",4)==0&&(p[5]=='0'||p[5]=='1')){
                    settings.gps_source=p[5]=='1';result(h.set_settings(settings));
                }else error(illegal_arg);
                break;
            case 58: // SET_AUTOADD_CONFIG
                if(n!=2&&n!=3){error(illegal_arg);break;}
                settings.autoadd_config=p[1];if(n==3)settings.autoadd_max_hops=std::min<uint8_t>(p[2],64);
                result(h.set_settings(settings));break;
            case 59: // GET_AUTOADD_CONFIG
                if(n!=1){error(illegal_arg);break;}
                code(25);o[1]=settings.autoadd_config;o[2]=settings.autoadd_max_hops;output_.length=3;break;
            case 61: // SET_PATH_HASH_MODE, reserved byte then enum 0..2
                if(n!=3||p[1]!=0){error(illegal_arg);break;}
                settings.path_hash_mode=p[2];result(h.set_settings(settings));break;
            case 63: { // SET_DEFAULT_FLOOD_SCOPE, owner-only secret
                if(n!=1&&n!=48){error(illegal_arg);break;}
                if(!h.set_scope){error(unsupported);break;}
                storage::ScopeConfig scope{};
                if(n==48){
                    if(!p[1]||!std::memchr(p+1,0,31)){error(illegal_arg);break;}
                    std::memcpy(scope.name,p+1,31);std::memcpy(scope.key,p+32,16);
                }
                result(h.set_scope(scope));meshcore_port::crypto::wipe(&scope,sizeof(scope));break;
            }
            case 64: { // GET_DEFAULT_FLOOD_SCOPE
                if(n!=1){error(illegal_arg);break;}
                code(28);const auto &scope=h.store.scope();
                if(scope.name[0]){fixed_text(o+1,31,scope.name);std::memcpy(o+32,scope.key,16);output_.length=48;}
                break;
            }
            case 39: { // local telemetry (remote requests remain deferred)
                if(n!=4){error(n>=36?unsupported:illegal_arg);break;}
                code(0x8b);o[1]=0;std::memcpy(o+2,h.identity.public_key,6);size_t i=8;
                const uint16_t mv=h.platform.battery_mv?h.platform.battery_mv():0;
                // Cayenne LPP channel 1: voltage unsigned 0.01 V, temperature signed 0.1 C,
                // GPS signed 24-bit values at 1e-4 deg / 0.01 m, all big endian.
                if(mv){o[i++]=1;o[i++]=116;put_be16(o+i,uint16_t(mv/10));i+=2;}
                float temp=0;
                if(h.platform.temperature_c&&h.platform.temperature_c(temp)&&std::isfinite(temp)&&temp>=-3276.8f&&temp<=3276.7f){
                    o[i++]=1;o[i++]=103;put_be16(o+i,uint16_t(int16_t(std::lround(temp*10))));i+=2;
                }
                if(settings.share_position){
                    const auto pos=selected_position(settings,h.platform);
                    // GPS LPP requires all three values; never invent altitude for a manual or 2D position.
                    if(pos.valid&&pos.altitude_valid&&pos.latitude_e6>=-90000000&&pos.latitude_e6<=90000000&&
                        pos.longitude_e6>=-180000000&&pos.longitude_e6<=180000000&&
                        pos.altitude_mm/10>=-8388608&&pos.altitude_mm/10<=8388607){
                        o[i++]=1;o[i++]=136;put_be24(o+i,pos.latitude_e6/100);i+=3;
                        put_be24(o+i,pos.longitude_e6/100);i+=3;put_be24(o+i,pos.altitude_mm/10);i+=3;
                    }
                }
                output_.length=uint16_t(i);break;
            }
            case 56: { // GET_STATS: core and raw radio data, full mesh stats deferred
                if(n!=2||p[1]>2){error(illegal_arg);break;}
                if(!h.radio_status){error(unsupported);break;}
                const auto r=h.radio_status();code(24);o[1]=p[1];
                if(p[1]==0){
                    put16(o+2,h.platform.battery_mv?h.platform.battery_mv():0);
                    put32(o+4,uint32_t(std::min<int64_t>(std::max<int64_t>(now,0)/1000000,UINT32_MAX)));
                    // Engine-specific flags/queue fields are deferred until full stats integration.
                    put16(o+8,0);o[10]=0;output_.length=11;
                }else if(p[1]==1){
                    if(!r.signal_valid){error(bad_state);break;}
                    put16(o+2,0); // upstream Radio::getNoiseFloor() default: unsupported/unknown
                    o[4]=uint8_t(signed_signal(r.last_rssi_dbm));o[5]=uint8_t(signed_signal(r.last_snr_db*4));
                    put32(o+6,seconds_from_ms(r.tx_airtime_ms));put32(o+10,seconds_from_ms(r.rx_airtime_ms));output_.length=14;
                }else{
                    put32(o+2,r.packets_received);put32(o+6,r.packets_transmitted);
                    std::memset(o+10,0,16); // full flood/direct statistics deferred
                    put32(o+26,r.receive_errors);output_.length=30;
                }
                break;
            }
            case 60: // GET_ALLOWED_REPEAT_FREQ: no enabled ranges
                if(n!=1)error(illegal_arg);else code(26);break;
            case 20: { // BATT_AND_STORAGE, cached; never mount SD just for this query
                if(n!=1){error(illegal_arg);break;}const uint16_t mv=h.platform.battery_mv?h.platform.battery_mv():0;
                const auto s=h.store.status();code(12);o[1]=uint8_t(mv);o[2]=uint8_t(mv>>8);
                put32(o+3,s.storage_space_valid?s.storage_used_kib:0);put32(o+7,s.storage_space_valid?s.storage_total_kib:0);output_.length=11;break;
            }
            case 10: // SYNC_NEXT_MESSAGE: oldest eligible incoming message
                if(n!=1)error(illegal_arg);else sync_frame(h);break;
            case 19: case 23: case 24: case 37: case 51: code(15);break; // reboot, identity import/export, PIN, factory reset
            default:error(unsupported);break;
        }
    }
    void CompanionProtocol::queue_output(int64_t now){if(output_.length)output_due_=now+response_timeout_us;}
    bool CompanionProtocol::send_output(CompanionHost &host,int64_t now){
        if(!output_.length)return true;
        if(sync_transfer_.id()){
            // While waiting for MTU/capacity, a local owner command may move
            // a channel, delete a contact or evict the selected record.
            MessageSyncCandidate candidate{};
            if(!host.next_sync_message || !host.next_sync_message(candidate) || candidate.message.id!=sync_transfer_.id()){
                meshcore_port::crypto::wipe(&output_,sizeof(output_));abandon_sync();error(bad_state);output_due_=now+response_timeout_us;
            }else{
                const size_t n=companion::encode_message(candidate,app_target_version_,output_.data,sizeof(output_.data));
                if(!n){meshcore_port::crypto::wipe(&output_,sizeof(output_));abandon_sync();error(bad_state);output_due_=now+response_timeout_us;}
                else output_.length=uint16_t(n);
            }
        }
        if(now>=output_due_){
            if(push_output_){
                // A best-effort discovery push must not poison the command session.
                ++status_.responses_failed;meshcore_port::crypto::wipe(&output_,sizeof(output_));
                push_output_=false;waiting_response_=false;output_due_=-1;return true;
            }
            // No fragmentation: an MTU too small for a protocol response must
            // never result in a truncated frame. Abandon after a bounded wait.
            if(output_.length+3>status_.mtu&&status_.mtu>=5){
                meshcore_port::crypto::wipe(&output_,sizeof(output_));abandon_sync();app_start_response_=false;
                error(bad_state);contacts_active_=false;output_due_=now+response_timeout_us;
            }else{
                ++status_.responses_failed;status_.last_error=ESP_ERR_TIMEOUT;
                reset_session();have_session_=true;blocked_session_=true;return false;
            }
        }
        if(output_.length+3>status_.mtu)return false;
        const auto err=transport_.send(session_,output_.data,output_.length);
        if(err==ESP_OK){
            ++status_.responses_queued;
            // Exactly one outstanding frame per companion session. This lets a
            // failed host submission abort a contact stream before its end
            // marker, instead of incorrectly advancing the phone's sync cursor.
            submitted_before_=status_.transport_tx_submitted;failed_before_=status_.transport_tx_failed;
            sync_transfer_.queued(submitted_before_,failed_before_);
            awaiting_submission_=true;submission_due_=now+response_timeout_us;
            meshcore_port::crypto::wipe(&output_,sizeof(output_));output_due_=-1;push_output_=false;return false;
        }
        // Driver notifies on capacity/session/MTU changes. Preserve response;
        // deadline is also a bounded escape from an unexpected lost wake.
        if(err!=ESP_ERR_NO_MEM&&err!=ESP_ERR_INVALID_STATE&&err!=ESP_ERR_INVALID_SIZE&&err!=ESP_ERR_TIMEOUT)status_.last_error=err;
        return false;
    }
    bool CompanionProtocol::service(CompanionHost &host,int64_t now){
        const bool previous_ready=have_session_;const uint32_t previous_session=session_;
        refresh();
        if(!status_.ready||blocked_session_||!previous_ready||previous_session!=session_){if(host.discard_discovery)host.discard_discovery();}
        if(!status_.ready||blocked_session_)return false;
        if(awaiting_submission_){
            if(status_.transport_tx_failed!=failed_before_){
                ++status_.responses_failed;status_.last_error=ESP_FAIL;awaiting_submission_=false;submission_due_=-1;
                abandon_sync();app_start_response_=false;waiting_response_=false;
                // A failed ordinary response is not a success. The app must
                // retry it. For a contact stream, explicitly abort the stream.
                if(contacts_active_){contacts_active_=false;error(bad_state);queue_output(now);}
            }else if(status_.transport_tx_submitted!=submitted_before_){
                awaiting_submission_=false;submission_due_=-1;
                if(const auto id=sync_transfer_.finish(session_,status_.transport_tx_submitted,status_.transport_tx_failed)){
                    ++status_.sync_submitted;
                    if(host.complete_sync_message && host.complete_sync_message(id))++status_.sync_marked;
                    else ++status_.sync_missing; // evicted while the driver owned the frame
                }else abandon_sync();
                if(waiting_response_){++status_.waiting_submitted;waiting_response_=false;}
                if(app_start_response_){app_started_=true;app_start_response_=false;}
            }
            else if(now>=submission_due_){
                ++status_.responses_failed;status_.last_error=ESP_ERR_TIMEOUT;
                // The driver still owns a frame; do not interleave new replies
                // until a different authenticated session has been established.
                reset_session();have_session_=true;blocked_session_=true;return false;
            }else return false;
        }
        for(size_t i=0;i<budget;++i){
            if(!send_output(host,now))return false;
            if(time_pending_){
                esp_err_t e=ESP_OK;
                if(host.platform.time_result(time_ticket_,e)){time_pending_=false;time_due_=-1;result(e);}
                else if(now>=time_due_){time_pending_=false;time_due_=-1;error(bad_state);}
                else return false;
            }else if(contacts_active_)next_contact(host);
            else{
                if(transport_.receive(session_,input_)){
                    ++status_.frames_received;handle(host,now);meshcore_port::crypto::wipe(&input_,sizeof(input_));
                }else if(!confirmation_frame(host) && !discovery_frame(host) && !waiting_frame(host))return false;
            }
            queue_output(now);
        }
        // More work may be available; yield one tick for radio/other tasks.
        // The next service call stops immediately on empty or congested queues.
        return true;
    }
    int64_t CompanionProtocol::deadline_us() const{
        int64_t next=-1;
        for(const auto due:{output_due_,time_due_,submission_due_})if(due>=0&&(next<0||due<next))next=due;
        return next;
    }
}
