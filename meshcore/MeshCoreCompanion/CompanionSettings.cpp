#include "CompanionWire.h"
namespace meshcore {
    using namespace companion::wire;
    void CompanionProtocol::handle_settings(CompanionHost &h,[[maybe_unused]] int64_t now){
        [[maybe_unused]] const auto *p=input_.data;[[maybe_unused]] const size_t n=input_.length;
        [[maybe_unused]] auto settings=h.store.settings();[[maybe_unused]] auto *o=output_.data;
        switch(p[0]){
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
            case 40: { // New apps must not mistake source selection for GPS power state.
                code(21);
                const char *v=app_target_version_>=14?(settings.gps_source?"gps:0,gps_source:1":"gps:0,gps_source:0"):
                    (settings.gps_source?"gps:1":"gps:0"); // legacy source-selection alias
                const size_t len=std::strlen(v);std::memcpy(o+1,v,len);output_.length=uint16_t(1+len);break;
            }
            case 41: {
                // Explicit source selection is always available. Physical GPS
                // enable/interval remains Stage 5. Preserve pre-v14 app behavior.
                const size_t len=n-1-(p[n-1]==0?1:0);
                const bool legacy=len==5&&std::memcmp(p+1,"gps:",4)==0;
                const bool source=len==12&&std::memcmp(p+1,"gps_source:",11)==0;
                if(!legacy&&!source){error(illegal_arg);break;}
                const uint8_t value=p[len];if(value!='0'&&value!='1'){error(illegal_arg);break;}
                if(legacy&&app_target_version_>=14){if(value=='1')error(unsupported);else code(0);break;}
                settings.gps_source=value=='1';result(h.set_settings(settings));break;
            }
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
            case 60: // GET_ALLOWED_REPEAT_FREQ: no enabled ranges
                if(n!=1)error(illegal_arg);else code(26);break;
            default:error(unsupported);break;
        }
    }
}
