#include "CompanionWire.h"
#include "DevicePreferences.h"
#include <cstdlib>
#include "esp_heap_caps.h"
#include "ProtocolInfo.h"
#include "NativeCli.h"
#include "CryptoSupport.h"
namespace meshcore {
    using namespace companion::wire;
    void CompanionProtocol::handle_identity(CompanionHost &h,int64_t now){
        const auto *p=input_.data;const size_t n=input_.length;
        const auto &settings=h.store.settings();auto *o=output_.data;
        switch(p[0]){
            case 1: { // APP_START, compatible SELF_INFO layout
                if(n<8){error(illegal_arg);break;}
                signing_.clear();app_started_=false;app_start_response_=true;waiting_latch_.reset();
                if(h.advanced_session)h.advanced_session(false,session_);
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
                output_.length=uint16_t(companion::device_info(settings,h.configured_pin?h.configured_pin():0,
                    __DATE__,board_identification,companion::firmware_identification,o,sizeof(output_.data)));
                if(!output_.length)error(bad_state);
                break;
            case 19: // controlled reboot; acknowledge before teardown
                if(n!=7||std::memcmp(p+1,"reboot",6)){error(illegal_arg);break;}
                result(h.reboot?h.reboot():ESP_ERR_NOT_SUPPORTED);break;
            case 23: // authenticated identity backup
                if(n!=1){error(illegal_arg);break;}
                if(!h.export_identity){code(15);break;}
                if(!h.export_identity(o+1)){meshcore_port::crypto::wipe(o,sizeof(output_.data));error(io_error);break;}
                code(14);output_.length=65;break;
            case 24:
                if(n!=65){error(illegal_arg);break;}
                if(!h.import_identity){code(15);break;}
                signing_.clear();result(h.import_identity(p+1));break;
            case 33: {
                if(n!=1){error(illegal_arg);break;}
                if(!h.sign_data){error(unsupported);break;}
                const auto e=signing_.start(session_,now,[](size_t len)->uint8_t*{return static_cast<uint8_t*>(heap_caps_malloc(len,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT));},[](uint8_t *data){std::free(data);});
                if(e!=companion::SigningSession::Result::ok){error(table_full);break;}
                signing_response_=true;code(19);o[1]=0;put32(o+2,companion::SigningSession::capacity);output_.length=6;break;
            }
            case 34: {
                if(n<=1){error(illegal_arg);break;}
                const auto e=signing_.append(session_,now,p+1,n-1);
                if(e==companion::SigningSession::Result::ok){signing_response_=true;code(0);}
                else error(e==companion::SigningSession::Result::full?table_full:bad_state);
                break;
            }
            case 35: {
                if(n!=1){error(illegal_arg);break;}
                const auto e=signing_.finish(session_,now,h.sign_data,o+1);
                if(e!=companion::SigningSession::Result::ok){meshcore_port::crypto::wipe(o,sizeof(output_.data));error(bad_state);break;}
                code(20);output_.length=65;break;
            }
            case 37:
                if(n!=5||!storage::valid_pin(get32(p+1))){error(illegal_arg);break;}
                result(h.set_pin?h.set_pin(get32(p+1)):ESP_ERR_NOT_SUPPORTED);break;
            case 51:
                if(n!=6||std::memcmp(p+1,"reset",5)){error(illegal_arg);break;}
                if(!h.factory_reset){code(15);break;}
                signing_.clear();result(h.factory_reset());break;
            case 66: {
                // Local BLE CLI permits one optional trailing NUL. Keep the
                // strict remote CLI validator unchanged and reject embedded NULs.
                size_t text_len=n-1;
                if(text_len && p[n-1]==0)--text_len;
                if(!cli::safe_input(reinterpret_cast<const char*>(p+1),text_len)){
                    error(illegal_arg);break;
                }
                if(!h.run_cli){error(unsupported);break;}
                char command[sizeof(input_.data)]{};std::memcpy(command,p+1,text_len);
                const auto len=h.run_cli(command,reinterpret_cast<char*>(o+1),sizeof(output_.data)-1);
                meshcore_port::crypto::wipe(command,sizeof(command));
                if(len>=sizeof(output_.data)-1){error(bad_state);break;}
                code(29);output_.length=uint16_t(1+len);break;
            }
            default:error(unsupported);break;
        }
    }
}
