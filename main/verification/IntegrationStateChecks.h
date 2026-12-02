#pragma once
// Verification-only composition of existing, production state-machine helpers.
// This header also permits a host build without ESP-IDF or upstream radio.
#include "../../meshcore/meshcore/CommandQueue.h"
#include "MessageSyncSession.h"
#include "SigningSession.h"
#include "ScopeSelection.h"
#include "LifecyclePreparation.h"
#include <cstring>

namespace watch_verification::integration {
    struct CommandProbe { uint32_t sequence=0; uint8_t bytes[24]{}; };
    struct SigningProbe {
        // Only used by the single existing verification worker, never production.
        inline static uint8_t *scratch=nullptr;
        inline static bool in_use=false, wiped=true;
        inline static unsigned releases=0, signs=0;
        static uint8_t *allocate(size_t n){
            if(!scratch||in_use||n!=meshcore::companion::SigningSession::capacity)return nullptr;
            in_use=true;std::memset(scratch,0xa5,n);return scratch;
        }
        static void release(uint8_t *p){
            if(p!=scratch||!in_use){wiped=false;return;}
            for(size_t i=0;i<meshcore::companion::SigningSession::capacity;++i)if(p[i])wiped=false;
            ++releases;in_use=false;
        }
        // Callback invocation is the assertion, not a cryptographic signature.
        static bool sign(const uint8_t *p,size_t n,uint8_t *out){
            ++signs;if(!p||n!=3||std::memcmp(p,"abc",3))return false;
            std::memset(out,0x42,64);return true;
        }
    };
    template<class Expect> void verify_state_checks(Expect expect,uint8_t *scratch){
        using namespace meshcore;
        detail::CommandQueue<CommandProbe,16> queue;
        CommandProbe command{};bool ordered=true,full=true;
        // Multiple ring wraparounds, including rejection while full.
        for(uint32_t round=0;round<32;++round){
            for(uint32_t i=0;i<16;++i){command.sequence=round*16+i;std::memset(command.bytes,0xa7,sizeof(command.bytes));full=queue.push(command)&&full;}
            full=queue.size()==16&&!queue.push(command)&&full;
            for(uint32_t i=0;i<16;++i){CommandProbe read{};const bool ok=queue.pop(read);ordered=ok&&read.sequence==round*16+i&&read.bytes[0]==0xa7&&read.bytes[23]==0xa7&&ordered;}
            ordered=queue.size()==0&&!queue.pop(command)&&ordered;
        }
        expect(full,"bounded 16-slot command FIFO rejects overflow across 32 rounds");
        expect(ordered,"accepted commands remain FIFO through repeated wraparound");
        uint8_t pattern[24];std::memset(pattern,0xa7,sizeof(pattern));
        const auto *raw=reinterpret_cast<const unsigned char*>(&queue);bool cleared=true;
        for(size_t i=0;i+sizeof(pattern)<=sizeof(queue);++i)if(!std::memcmp(raw+i,pattern,sizeof(pattern)))cleared=false;
        expect(cleared,"drained FIFO no longer contains test command payloads");

        // The real lifecycle preparation helper shares the admission queue.
        // All side effects are simulated, and the same FIFO is reused above.
        bool frozen=false,irq_pending=false;esp_err_t flush_result=ESP_OK,stop_result=ESP_OK;
        unsigned trace=0;
        auto run=[&](bool safe){return lifecycle::prepare(safe,
            [&](){trace=trace*10+1;if(frozen||queue.size())return false;frozen=true;return true;},
            [&](){trace=trace*10+2;return flush_result;},
            [&](){trace=trace*10+3;return irq_pending;},
            [&](){trace=trace*10+4;return stop_result;},
            [&](){trace=trace*10+5;frozen=false;});};
        expect(run(false)==ESP_ERR_INVALID_STATE&&trace==0&&!frozen,"unsafe lifecycle request does not touch admission or storage");
        trace=0;const bool queued=queue.push(command);const auto busy=run(true);CommandProbe removed{};const bool popped=queue.pop(removed);
        expect(queued&&busy==ESP_ERR_INVALID_STATE&&trace==1&&!frozen&&popped&&removed.sequence==command.sequence,"queued work blocks lifecycle without consuming command");
        trace=0;flush_result=ESP_FAIL;
        expect(run(true)==ESP_FAIL&&trace==125&&!frozen,"flush failure restores admission before IRQ or radio stop");
        trace=0;flush_result=ESP_OK;irq_pending=true;
        expect(run(true)==ESP_ERR_INVALID_STATE&&trace==1235&&!frozen,"IRQ arriving after flush prevents radio stop and restores admission");
        trace=0;irq_pending=false;stop_result=ESP_FAIL;
        expect(run(true)==ESP_FAIL&&trace==12345&&!frozen,"radio stop failure propagates and restores admission");
        trace=0;stop_result=ESP_OK;
        const auto success=run(true);const auto first_trace=trace;trace=0;const auto repeat=run(true);
        expect(success==ESP_OK&&first_trace==1234&&frozen&&repeat==ESP_ERR_INVALID_STATE&&trace==1,"successful preparation stays frozen and rejects repeat lifecycle operation");
        frozen=false;

        companion::SyncTransfer transfer;companion::WaitingLatch latch;engine::ScopeSelection scope;
        uint8_t saved[16]{1},override_frame[18]{54,0,9};
        scope.session(true,7);const bool selected=scope.select(override_frame,sizeof(override_frame),7)==ESP_OK;
        transfer.prepare(41,7);const bool first=latch.should_notify(41,42);
        expect(selected&&scope.effective(saved)&&scope.effective(saved)[0]==9&&first&&!latch.should_notify(41,42)&&!transfer.finish(7,11,0),"same session shares scope and pending notification but cannot commit unqueued transfer");
        transfer.queued(10,0);
        expect(!transfer.finish(7,10,0)&&!transfer.finish(7,11,1)&&transfer.id()==41,"queued or failed notification cannot commit pending record");
        scope.session(false,7);scope.session(true,8);latch.reset();
        expect(!transfer.finish(8,11,0)&&transfer.cancel()&&scope.effective(saved)==saved&&scope.select(override_frame,sizeof(override_frame),7)==ESP_ERR_INVALID_STATE&&latch.should_notify(41,42),"reconnect invalidates old sync, scope and waiting state");
        transfer.prepare(41,8);transfer.queued(20,1);
        expect(transfer.finish(8,21,1)==41&&!transfer.finish(8,21,1),"fresh generation completes exactly once");

        using Signing=companion::SigningSession;using Result=Signing::Result;
        SigningProbe::scratch=scratch;SigningProbe::in_use=false;SigningProbe::wiped=true;SigningProbe::releases=SigningProbe::signs=0;
        Signing signing;uint8_t sig[64]{};const uint8_t abc[]{'a','b','c'};
        auto start=[&](uint32_t gen,int64_t now){return signing.start(gen,now,SigningProbe::allocate,SigningProbe::release)==Result::ok;};
        const bool prefix=start(8,100)&&signing.append(8,101,abc,3)==Result::ok;
        expect(prefix&&signing.append(8,102,abc,Signing::capacity)==Result::full&&SigningProbe::wiped&&!SigningProbe::in_use&&SigningProbe::releases==1&&signing.finish(8,103,SigningProbe::sign,sig)==Result::inactive&&SigningProbe::signs==0,"oversized append wipes full buffer and never signs accepted prefix");
        const bool malformed=start(8,200)&&signing.append(8,201,abc,3)==Result::ok;
        expect(malformed&&signing.append(8,202,nullptr,1)==Result::invalid&&SigningProbe::wiped&&SigningProbe::releases==2&&signing.finish(8,203,SigningProbe::sign,sig)==Result::inactive,"malformed append cancels signing session and wipes data");
        const bool old=start(8,300)&&signing.append(8,301,abc,3)==Result::ok;scope.session(true,9);
        signing.expire(9,302);
        expect(old&&SigningProbe::wiped&&SigningProbe::releases==3&&!SigningProbe::in_use&&signing.finish(9,303,SigningProbe::sign,sig)==Result::inactive,"generation change wipes signing alongside scope reset");
        const bool timed=start(9,400)&&signing.append(9,401,abc,3)==Result::ok;
        const auto deadline=signing.deadline();signing.expire(9,deadline-1);const bool before=SigningProbe::in_use;signing.expire(9,deadline);
        expect(timed&&before&&SigningProbe::wiped&&SigningProbe::releases==4&&!SigningProbe::in_use&&signing.deadline()==-1,"signing timeout uses exact monotonic deadline and wipes storage");
        const bool fresh=start(9,500)&&signing.append(9,501,abc,3)==Result::ok;
        expect(fresh&&signing.finish(9,502,SigningProbe::sign,sig)==Result::ok&&sig[0]==0x42&&SigningProbe::signs==1&&SigningProbe::releases==5&&SigningProbe::wiped&&!SigningProbe::in_use,"fresh signing succeeds once after aborts with full wipe (mock signer)");
        signing.clear();SigningProbe::scratch=nullptr;
    }
}
