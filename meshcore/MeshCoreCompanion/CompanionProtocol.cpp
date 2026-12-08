#include "CompanionWire.h"
#include "ProtocolInfo.h"
#include "CryptoSupport.h"
#include "MessageSyncFrame.h"
namespace meshcore {
    using namespace companion::wire;
    esp_err_t CompanionProtocol::start(const IdentityInfo &identity,BleTransportAdapter::Wake wake,uint32_t pin,const char *configured_name){
        if(!identity.valid)return ESP_ERR_INVALID_STATE;
        const auto err=transport_.start(identity.public_key,wake,pin,configured_name);
        refresh();status_.last_error=err;return err;
    }
    esp_err_t CompanionProtocol::stop(){
        const auto err=transport_.stop();refresh();if(err==ESP_OK||!status_.ready)reset_session();status_.last_error=err;return err;
    }
    void CompanionProtocol::reset_session(){
        signing_.clear();signing_response_=false;
        using meshcore_port::crypto::wipe;
        wipe(&input_,sizeof(input_)); wipe(&output_,sizeof(output_));
        output_due_=time_due_=submission_due_=-1; time_pending_=false; time_ticket_=0;
        if(data_push_output_)++status_.data_push_dropped;
        awaiting_submission_=blocked_session_=push_output_=data_push_output_=false;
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
    void CompanionProtocol::handle(CompanionHost &h,int64_t now){
        const auto *p=input_.data;const size_t n=input_.length;
        if(!n||n>sizeof(input_.data)){signing_.clear();error(illegal_arg);return;}
        if(!companion::known_command(p[0])){error(unsupported);return;}
        if(!companion::valid_command_length(p[0],n)){
            if(p[0]>=33&&p[0]<=35)signing_.clear();
            error(illegal_arg);return;
        }
        if(!h.store.status().loaded||!h.identity.valid){error(bad_state);return;}
        switch(p[0]){
            case 1: case 22: case 19: case 23: case 24: case 33: case 34: case 35: case 37: case 51: case 66:
                handle_identity(h,now);break;
            case 4: case 9: case 13: case 15: case 30: case 42:
                handle_contacts(h);break;
            case 5: case 6: case 8: case 11: case 12: case 14: case 21: case 38: case 40: case 41: case 43: case 58: case 59: case 60: case 61: case 63: case 64:
                handle_settings(h,now);break;
            case 2: case 3: case 7: case 10: case 31: case 32:
                handle_messaging(h);break;
            case 16: case 17: case 18: case 20: case 25: case 26: case 27: case 28: case 29: case 36: case 39: case 50: case 52: case 54: case 55: case 56: case 57: case 62: case 65:
                handle_advanced(h,now);break;
            default:error(unsupported);break;
        }
    }
    void CompanionProtocol::queue_output(int64_t now){if(output_.length)output_due_=now+response_timeout_us;}
    void CompanionProtocol::drop_data_push(){
        ++status_.data_push_dropped;
        meshcore_port::crypto::wipe(&output_,sizeof(output_));
        data_push_output_=push_output_=false;
        output_due_=-1;
    }
    bool CompanionProtocol::send_output(CompanionHost &host,int64_t now){
        if(!output_.length)return true;
        if(sync_transfer_.id()){
            // While waiting for MTU/capacity, a local owner command may move
            // a channel, delete a contact or evict the selected record.
            MessageSyncCandidate candidate{};
            if(!host.next_sync_message || !host.next_sync_message(candidate) || companion::sync_id(candidate)!=sync_transfer_.id()){
                meshcore_port::crypto::wipe(&output_,sizeof(output_));abandon_sync();error(bad_state);output_due_=now+response_timeout_us;
            }else{
                const size_t n=companion::encode_message(candidate,app_target_version_,output_.data,sizeof(output_.data));
                if(!n){meshcore_port::crypto::wipe(&output_,sizeof(output_));abandon_sync();error(bad_state);output_due_=now+response_timeout_us;}
                else output_.length=uint16_t(n);
            }
        }
        // Best-effort data/log pushes cannot wait on congestion or MTU and
        // delay a subsequent command. An accepted in-flight frame still uses
        // the existing single-outstanding-frame submission accounting.
        if(data_push_output_ && (now>=output_due_||output_.length+3>status_.mtu)){
            drop_data_push();
            return true;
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
                if(signing_response_){signing_.clear();signing_response_=false;}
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
        if(data_push_output_){
            drop_data_push();
            return true;
        }
        // Driver notifies on capacity/session/MTU changes. Preserve response;
        // deadline is also a bounded escape from an unexpected lost wake.
        if(err!=ESP_ERR_NO_MEM&&err!=ESP_ERR_INVALID_STATE&&err!=ESP_ERR_INVALID_SIZE&&err!=ESP_ERR_TIMEOUT)status_.last_error=err;
        return false;
    }
    void CompanionProtocol::check_advanced_session(CompanionHost &host){
        if(!host.advanced_session)return;
        const auto link=transport_.snapshot();
        host.advanced_session(link.ready&&!(blocked_session_&&link.session_generation==session_),link.session_generation);
    }
    bool CompanionProtocol::service(CompanionHost &host,int64_t now){
        const bool previous_ready=have_session_;const uint32_t previous_session=session_;
        refresh();
        signing_.expire(session_,now);
        if(!status_.ready||blocked_session_||!previous_ready||previous_session!=session_){if(host.discard_discovery)host.discard_discovery();}
        if(host.advanced_session)host.advanced_session(status_.ready&&!blocked_session_,session_);
        if(!status_.ready||blocked_session_)return false;
        if(awaiting_submission_){
            if(status_.transport_tx_failed!=failed_before_){
                ++status_.responses_failed;status_.last_error=ESP_FAIL;awaiting_submission_=false;submission_due_=-1;
                abandon_sync();app_start_response_=false;waiting_response_=false;
                if(signing_response_){signing_.clear();signing_response_=false;}
                if(data_push_output_){++status_.data_push_dropped;data_push_output_=false;}
                // A failed ordinary response is not a success. The app must
                // retry it. For a contact stream, explicitly abort the stream.
                if(contacts_active_){contacts_active_=false;error(bad_state);queue_output(now);}
            }else if(status_.transport_tx_submitted!=submitted_before_){
                awaiting_submission_=false;submission_due_=-1;data_push_output_=false;signing_response_=false;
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
            if(host.lifecycle_pending&&host.lifecycle_pending())return false;
            if(time_pending_){
                esp_err_t e=ESP_OK;
                if(host.platform.time_result(time_ticket_,e)){time_pending_=false;time_due_=-1;result(e);}
                else if(now>=time_due_){time_pending_=false;time_due_=-1;error(bad_state);}
                else return false;
            }else if(contacts_active_)next_contact(host);
            else{
                // Finish already accepted response/time/contact work, but do
                // not accept new frames or unsolicited pushes during drain.
                if(host.shutdown_draining&&host.shutdown_draining())return false;
                if(transport_.receive(session_,input_)){
                    ++status_.frames_received;handle(host,now);meshcore_port::crypto::wipe(&input_,sizeof(input_));
                }else if(!confirmation_frame(host) && !advanced_frame(host) && !discovery_frame(host) && !waiting_frame(host) && !data_push_frame(host))return false;
            }
            queue_output(now);
        }
        // More work may be available; yield one tick for radio/other tasks.
        // The next service call stops immediately on empty or congested queues.
        return true;
    }
    int64_t CompanionProtocol::deadline_us() const{
        int64_t next=-1;
        for(const auto due:{output_due_,time_due_,submission_due_,signing_.deadline()})if(due>=0&&(next<0||due<next))next=due;
        return next;
    }
}
