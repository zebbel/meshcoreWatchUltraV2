#include "EngineInternal.h"
#include "ScopeTransportCode.h"
namespace meshcore::engine {
    using namespace internal;
    void NativeEngine::Chat::sendFloodScoped(const ContactInfo &,mesh::Packet *p,uint32_t delay){owner_.scoped_flood(p,delay);}
    void NativeEngine::Chat::sendFloodScoped(const mesh::GroupChannel &,mesh::Packet *p,uint32_t delay){owner_.scoped_flood(p,delay);}
    void NativeEngine::scoped_flood(mesh::Packet *pkt,uint32_t delay,bool default_only){
        const auto *key=scope_selection_.effective(store_.scope().key,default_only||local_text_scope_);
        const uint8_t hash_size=store_.settings().path_hash_mode+1;
        if(key){uint16_t codes[2]={scope_transport_code(key,pkt->getPayloadType(),pkt->payload,pkt->payload_len),0};chat_->sendFlood(pkt,codes,delay,hash_size);}
        else chat_->sendFlood(pkt,delay,hash_size);
    }
}
