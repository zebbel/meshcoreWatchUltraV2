#include "CompanionWire.h"
namespace meshcore {
    using namespace companion::wire;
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
        output_.length=uint16_t(n);sync_transfer_.prepare(companion::sync_id(candidate),session_);
        // A request already demonstrates the app knows this backlog exists.
        waiting_latch_.requested(companion::sync_id(candidate),candidate.latest_received_id);
    }
    bool CompanionProtocol::waiting_frame(CompanionHost &host){
        if(!app_started_ || !host.next_sync_message || !host.complete_sync_message)return false;
        MessageSyncCandidate candidate{};
        if(!host.next_sync_message(candidate)){waiting_latch_.reset();return false;}
        // Edge-triggered best-effort tickle. No retry loop on failure: another
        // arrival, a new eligible head, an explicit request or reconnect wakes it.
        if(!waiting_latch_.should_notify(companion::sync_id(candidate),candidate.latest_received_id))return false;
        code(0x83);push_output_=true;waiting_response_=true;return true;
    }
    void CompanionProtocol::handle_messaging(CompanionHost &h,[[maybe_unused]] int64_t now){
        [[maybe_unused]] const auto *p=input_.data;[[maybe_unused]] const size_t n=input_.length;
        [[maybe_unused]] auto settings=h.store.settings();[[maybe_unused]] auto *o=output_.data;
        switch(p[0]){
            case 2: { // SEND_TXT_MSG: type, retry, timestamp, 6-byte prefix, text
                if(n<14){error(illegal_arg);break;}
                MessageSendResult sent{};esp_err_t e=ESP_ERR_NOT_SUPPORTED;
                const auto *text=reinterpret_cast<const char *>(p+13);
                if(p[1]==0&&h.send_private)e=h.send_private(p+7,get32(p+3),p[2],text,n-13,session_,sent);
                else if((p[1]==1||p[1]==3)&&h.send_cli)e=h.send_cli(p+7,p[1],p[2],text,n-13,session_,sent);
                if(e!=ESP_OK){result(e);break;}
                code(6);o[1]=sent.flood?1:0;put32(o+2,sent.expected_ack);put32(o+6,sent.timeout_ms);output_.length=10;
                break;
            }
            case 3: { // SEND_CHANNEL_TXT_MSG: type, channel slot, timestamp, text
                if(n<8){error(illegal_arg);break;}
                if(p[1]!=0 || !h.send_channel){error(unsupported);break;}
                result(h.send_channel(p[2],get32(p+3),reinterpret_cast<const char *>(p+7),n-7,session_));break;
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
            case 7: // SEND_SELF_ADVERT: accepted for queueing, not delivery confirmation
                if((n!=1&&n!=2)||(n==2&&p[1]>1)){error(illegal_arg);break;}
                if(!h.advertise){error(unsupported);break;}
                result(h.advertise(n==2&&p[1]==1));break;
            case 10: // SYNC_NEXT_MESSAGE: oldest eligible incoming message
                if(n!=1)error(illegal_arg);else sync_frame(h);break;
            default:error(unsupported);break;
        }
    }
}
