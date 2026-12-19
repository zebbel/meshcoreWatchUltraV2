#include "CompanionWire.h"
#include <algorithm>
#include "TelemetryFrames.h"
#include "CompanionDataFrames.h"
namespace meshcore {
    using namespace companion::wire;
    void CompanionProtocol::handle_advanced(CompanionHost &h){
        if(!h.advanced_command){error(unsupported);return;}
        const auto pos=input_.data[0]==17?select_position(h.store.settings(),h.platform):CompanionPosition{};
        AdvancedFrame reply{};
        const auto e=h.advanced_command(input_.data,input_.length,session_,pos.valid,pos.latitude_e6,pos.longitude_e6,reply);
        if(e!=ESP_OK){result(e);return;}
        if(!reply.length || reply.length>sizeof(output_.data)){error(bad_state);return;}
        std::memcpy(output_.data,reply.bytes,reply.length);output_.length=reply.length;
    }
    bool CompanionProtocol::copy_push_frame(const AdvancedFrame &frame){
        if(frame.session!=session_||!frame.length||frame.length>sizeof(output_.data)||frame.length+3>status_.mtu) return false;
        std::memcpy(output_.data,frame.bytes,frame.length);
        output_.length=frame.length;
        push_output_=true;
        return true;
    }
    bool CompanionProtocol::advanced_frame(CompanionHost &host){
        AdvancedFrame frame{};
        if(!host.pop_advanced||!host.pop_advanced(session_,frame)) return false;
        if(!copy_push_frame(frame)) ++status_.responses_failed;
        return true;
    }
    bool CompanionProtocol::data_push_frame(CompanionHost &host){
        AdvancedFrame frame{};
        if(!host.pop_data_push||!host.pop_data_push(session_,frame)) return false;
        if(copy_push_frame(frame)) data_push_output_=true;
        else ++status_.data_push_dropped;
        return true;
    }
    void CompanionProtocol::handle_advanced(CompanionHost &h,int64_t now){
        const auto *p=input_.data;const size_t n=input_.length;
        const auto &settings=h.store.settings();auto *o=output_.data;
        switch(p[0]){
            case 25: case 55: case 62: case 65: // data plane
            case 54: // session-local scope selection; use the same owner dispatch
            case 16: case 17: case 18: case 26: case 27: case 28: case 29: case 36: case 50: case 52: case 57:
                handle_advanced(h);break;
            case 39: { // local or remote telemetry
                if(n!=4){handle_advanced(h);break;}
                code(0x8b);o[1]=0;std::memcpy(o+2,h.identity.public_key,6);size_t i=8;
                // Authenticated self-telemetry is private to this BLE session.
                // RF telemetry still uses its own authorization and callback.
                const auto data=telemetry::sample_local(h.platform,settings);
                i+=telemetry::encode(data,telemetry::self_allowed,o+i,sizeof(output_.data)-i);
                output_.length=uint16_t(i);break;
            }
            case 56: { // GET_STATS: real owner snapshot and radio data
                if(n!=2||p[1]>2){error(illegal_arg);break;}
                if(!h.radio_status){error(unsupported);break;}
                const auto r=h.radio_status();CompanionDataStats stats{};
                if(!h.data_stats||!h.data_stats(stats)){error(bad_state);break;}
                const auto uptime=uint32_t(std::min<int64_t>(std::max<int64_t>(now,0)/1000000,UINT32_MAX));
                const size_t length=companion::encode_stats(p[1],stats,r,h.platform.battery_mv?h.platform.battery_mv():0,uptime,o,sizeof(output_.data));
                if(length)output_.length=uint16_t(length);else error(bad_state);
                break;
            }
            case 20: { // BATT_AND_STORAGE, cached; never mount SD just for this query
                if(n!=1){error(illegal_arg);break;}const uint16_t mv=h.platform.battery_mv?h.platform.battery_mv():0;
                const auto s=h.store.status();code(12);o[1]=uint8_t(mv);o[2]=uint8_t(mv>>8);
                put32(o+3,s.storage_space_valid?s.storage_used_kib:0);put32(o+7,s.storage_space_valid?s.storage_total_kib:0);output_.length=11;break;
            }
            default:error(unsupported);break;
        }
    }
}
