#include "MeshCoreEngine.h"
#include "MessageValidation.h"
#include "CryptoSupport.h"
#include <SHA256.h>
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
#ifdef MESHCORE_VERIFY_LIVE_SYNC
#include <cstdio>
#endif

namespace meshcore::engine {
    namespace {
        constexpr char tag[]="MeshEngine";
        constexpr int64_t pending_service_us=20000;
        constexpr size_t receive_budget=4;
        static_assert(MAX_CONTACTS==storage_config::max_contacts);
        static_assert(MAX_GROUP_CHANNELS==storage_config::max_channels);
        constexpr size_t advert_prefix=PUB_KEY_SIZE+4+SIGNATURE_SIZE;
        static_assert(MAX_TEXT_LEN==message_text_max);
        static_assert(MessageTracker::tx_capacity==PacketPool::capacity);
        bool supported_type(uint8_t type){
            switch(type){
                case PAYLOAD_TYPE_ADVERT:case PAYLOAD_TYPE_TXT_MSG:case PAYLOAD_TYPE_GRP_TXT:
                case PAYLOAD_TYPE_PATH:case PAYLOAD_TYPE_ACK:case PAYLOAD_TYPE_MULTIPART:return true;
                default:return false;
            }
        }
        void copy_text(char *dst,size_t cap,const char *src){
            const size_t n=std::min(cap-1,std::strlen(src));std::memcpy(dst,src,n);dst[n]=0;
        }
        bool valid_envelope(const uint8_t *raw,int len){
            if(!raw || len<2 || len>MAX_TRANS_UNIT)return false;
            const uint8_t route=raw[0]&PH_ROUTE_MASK;
            const int path_offset=(route==ROUTE_TYPE_TRANSPORT_FLOOD || route==ROUTE_TYPE_TRANSPORT_DIRECT)?5:1;
            if(len<=path_offset || (raw[0]>>PH_VER_SHIFT)>PAYLOAD_VER_1)return false;
            const uint8_t path=raw[path_offset];
            if(!mesh::Packet::isValidPathLen(path))return false;
            const int path_bytes=(path&63)*((path>>6)+1);
            const int payload_bytes=len-path_offset-1-path_bytes;
            return payload_bytes>0 && payload_bytes<=MAX_PACKET_PAYLOAD;
        }
        void apply_contact(ContactInfo &out,const ContactRecord &in){
            std::memcpy(out.id.pub_key,in.public_key,32);std::memcpy(out.name,in.name,32);
            out.type=in.type;out.flags=in.flags;out.out_path_len=in.out_path_len;
            std::memcpy(out.out_path,in.out_path,64);out.last_advert_timestamp=in.last_advert_timestamp;
            out.lastmod=in.lastmod;out.gps_lat=in.gps_lat;out.gps_lon=in.gps_lon;out.sync_since=in.sync_since;
        }
        ContactRecord value_contact(const ContactInfo &in){
            ContactRecord out{};
            std::memcpy(out.public_key,in.id.pub_key,32);std::memcpy(out.name,in.name,32);
            out.type=in.type;out.flags=in.flags;out.out_path_len=in.out_path_len;
            std::memcpy(out.out_path,in.out_path,64);out.last_advert_timestamp=in.last_advert_timestamp;
            out.lastmod=in.lastmod;out.gps_lat=in.gps_lat;out.gps_lon=in.gps_lon;out.sync_since=in.sync_since;
            // BaseChatMesh string updates may leave old bytes after the NUL.
            if(auto *end=static_cast<char *>(std::memchr(out.name,0,sizeof(out.name))))
                std::memset(end,0,sizeof(out.name)-size_t(end-out.name));
            if(out.out_path_len==0xff)std::memset(out.out_path,0,sizeof(out.out_path));
            else if(mesh::Packet::isValidPathLen(out.out_path_len)){
                const size_t n=size_t((out.out_path_len>>6)+1)*(out.out_path_len&63);
                std::memset(out.out_path+n,0,sizeof(out.out_path)-n);
            }
            return out;
        }
        bool advert_data_valid(const uint8_t *data,size_t len){
            // Guard parser's optional-field reads before calling unchanged upstream.
            if(!data || !len || len>MAX_ADVERT_DATA_SIZE)return false;
            const uint8_t flags=data[0],type=flags&0x0f;
            const size_t fixed=1+((flags&ADV_LATLON_MASK)?8:0)+((flags&ADV_FEAT1_MASK)?2:0)+((flags&ADV_FEAT2_MASK)?2:0);
            if(type<ADV_TYPE_CHAT || type>ADV_TYPE_SENSOR || !(flags&ADV_NAME_MASK) || len<=fixed)return false;
            if(std::memchr(data+fixed,0,len-fixed))return false;
            AdvertDataParser parser(data,static_cast<uint8_t>(len));
            return parser.isValid() && parser.hasName() && (!parser.hasLatLon() ||
                (parser.getIntLat()>=-90000000 && parser.getIntLat()<=90000000 && parser.getIntLon()>=-180000000 && parser.getIntLon()<=180000000));
        }
        // Upstream TransportKeyStore includes Arduino filesystem APIs; this small
        // native adapter uses the same pinned HMAC operation and reserved codes.
        uint16_t scope_code(const uint8_t key[16],const mesh::Packet &packet){
            uint16_t code=0;SHA256 sha;sha.resetHMAC(key,16);
            const uint8_t type=packet.getPayloadType();sha.update(&type,1);sha.update(packet.payload,packet.payload_len);
            sha.finalizeHMAC(key,16,reinterpret_cast<uint8_t *>(&code),sizeof(code));
            return code==0?1:code==0xffff?0xfffe:code;
        }
    }
    NativeEngine::NativeEngine(RadioAdapter &radio,RandomAdapter &rng,storage::Store &store)
        :radio_(radio),rng_(rng),store_(store),radio_view_(radio,status_){status_.psram_bytes=sizeof(NativeEngine);}
    NativeEngine::~NativeEngine(){destroy_chat();meshcore_port::crypto::wipe(channel_id_key_,sizeof(channel_id_key_));}
    unsigned long NativeEngine::Millis::getMillis(){return static_cast<uint32_t>(esp_timer_get_time()/1000);}
    uint32_t NativeEngine::Clock::getCurrentTime(){
        if(use_fixed_time)return fixed_time;
        uint32_t value=0;return read && read(value)==ESP_OK?value:0;
    }
    int NativeEngine::RadioView::recvRaw(uint8_t *bytes,int size){
        int length=0;
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        if(fixture_active){
            if(fixture_length<=0 || fixture_length>size)return 0;
            length=fixture_length;std::memcpy(bytes,fixture_raw,length);fixture_length=0;
        }else
#endif
        length=radio_.recvRaw(bytes,size);
        if(length<=0)return 0;
        if(!valid_envelope(bytes,length)){++status_.malformed_rx;return 0;}
        return length;
    }
    bool NativeEngine::RadioView::startSendRaw(const uint8_t *bytes,int size){
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        // The isolated RX pass must never start a physical transmission.
        if(fixture_active){++status_.blocked_tx;return false;}
#endif
        // Defense in depth: only the implemented protocol families may transmit.
        if(!valid_envelope(bytes,size) || !supported_type((bytes[0]>>PH_TYPE_SHIFT)&0x0f)){++status_.blocked_tx;return false;}
        const uint8_t type=(bytes[0]>>PH_TYPE_SHIFT)&0x0f;
        if(type!=PAYLOAD_TYPE_ADVERT && !status_.messaging_ready){++status_.blocked_tx;return false;}
        return radio_.startSendRaw(bytes,size); // native final CAD gate remains mandatory
    }
    float NativeEngine::RadioView::getLastSNR() const {
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        if(fixture_active)return 5.f;
#endif
        const float snr=radio_.getLastSNR();
        return std::isfinite(snr)?std::max(-32.f,std::min(31.75f,snr)):0.f;
    }
    void NativeEngine::prepare(const mesh::LocalIdentity &identity,ReadUtc read,SnapshotLock lock,SnapshotLock publish_unlock){
        identity_=&identity;clock_.read=read;lock_=lock;publish_unlock_=publish_unlock;store_.bind(*this);
    }
    void NativeEngine::destroy_chat(){
        if(chat_){chat_->~Chat();chat_=nullptr;meshcore_port::crypto::wipe(chat_memory_,sizeof(chat_memory_));}
        status_.initialized=false;status_.advertisements_ready=false;status_.messaging_ready=false;next_service_us_=-1;
        sync_contacts_valid_=sync_channels_valid_=sync_selection_valid_=false;
    }
    bool NativeEngine::reset_dataset(){
        if(!identity_ || status_.initialized || busy())return false;
        destroy_chat();
        chat_=new(chat_memory_) Chat(radio_view_,millis_,rng_,clock_,pool_,tables_,*this);
        chat_->self_id=*identity_;
        return true;
    }
    void NativeEngine::activate(){
        if(status_.initialized || !chat_ || !store_.status().loaded)return;
        if(!channel_id_key_ready_){rng_.random(channel_id_key_,sizeof(channel_id_key_));channel_id_key_ready_=true;}
        if(lock_)lock_();
        inbox_.set_retention(store_.settings().message_retention_seconds);
        if(publish_unlock_)publish_unlock_();
        chat_->begin();status_.initialized=true;status_.advertisements_ready=true;status_.messaging_ready=true;
        ESP_LOGI(tag,"Native BaseChatMesh ready (advertisements and messaging): contacts=%u channels=%u pool=%u PSRAM=%u bytes",
            unsigned(contact_count()),unsigned(store_.status().channel_count),unsigned(PacketPool::capacity),unsigned(sizeof(NativeEngine)));
    }
    size_t NativeEngine::contact_count() const {return chat_?static_cast<size_t>(chat_->getNumContacts()):0;}
    bool NativeEngine::read_contact(size_t index,ContactRecord &out) const {
        if(!chat_ || index>=contact_count())return false;
        ContactInfo native{};
        if(!chat_->getContactByIdx(static_cast<uint32_t>(index+MAX_ANON_CONTACTS),native))return false;
        out=value_contact(native);meshcore_port::crypto::wipe(&native,sizeof(native));return true;
    }
    bool NativeEngine::write_contact(const ContactRecord &value){
        if(!chat_ || !storage::Store::valid_contact(value))return false;
        auto *existing=chat_->lookupContactByPubKey(value.public_key,32);
        if(existing && existing->type!=ADV_TYPE_NONE){apply_contact(*existing,value);return true;}
        if(contact_count()>=storage_config::max_contacts)return false;
        ContactInfo native{};apply_contact(native,value);native.shared_secret_valid=false;
        const bool ok=chat_->addContact(native);meshcore_port::crypto::wipe(&native,sizeof(native));return ok;
    }
    bool NativeEngine::erase_contact(const uint8_t key[32]){
        if(!chat_ || !key)return false;
        auto *c=chat_->lookupContactByPubKey(key,32);
        if(!c || c->type==ADV_TYPE_NONE)return false;
        // Keep identity for upstream remove lookup; wipe the departing secret.
        uint8_t pub[32];std::memcpy(pub,c->id.pub_key,32);
        meshcore_port::crypto::wipe(c,sizeof(*c));std::memcpy(c->id.pub_key,pub,32);
        return chat_->removeContact(*c);
    }
    bool NativeEngine::read_channel(size_t index,ChannelConfig &out) const {
        if(!chat_ || index>=storage_config::max_channels)return false;
        ChannelDetails channel{};
        const bool ok=chat_->getChannel(static_cast<int>(index),channel) && channel.name[0];
        if(ok){out={};std::memcpy(out.name,channel.name,32);std::memcpy(out.secret,channel.channel.secret,32);
            out.key_length=16;for(size_t i=16;i<32;++i)if(out.secret[i]){out.key_length=32;break;}}
        meshcore_port::crypto::wipe(&channel,sizeof(channel));return ok;
    }
    bool NativeEngine::write_channel(size_t index,const ChannelConfig *value){
        if(!chat_ || index>=storage_config::max_channels)return false;
        ChannelDetails channel{};
        if(value){std::memcpy(channel.name,value->name,32);std::memcpy(channel.channel.secret,value->secret,32);}
        const bool ok=chat_->setChannel(static_cast<int>(index),channel);
        meshcore_port::crypto::wipe(&channel,sizeof(channel));return ok;
    }
    float NativeEngine::Chat::getAirtimeBudgetFactor() const {
        return owner_.store_.settings().airtime_factor_milli/1000.f;
    }
    bool NativeEngine::Chat::shouldAutoAddContactType(uint8_t type) const {
        if(type<ADV_TYPE_CHAT || type>ADV_TYPE_SENSOR)return false;
        return isAutoAddEnabled() || (owner_.store_.settings().autoadd_config&(1u<<type));
    }
    mesh::DispatcherAction NativeEngine::Chat::onRecvPacket(mesh::Packet *packet){
        ++owner_.status_.valid_rx;
        const auto type=packet->getPayloadType();
        if(!supported_type(type)){
            if(getTables()->wasSeen(packet))++owner_.status_.duplicate_rx;
            else getTables()->markSeen(packet);
            return ACTION_RELEASE;
        }
        if(type==PAYLOAD_TYPE_ADVERT){
            if(packet->payload_len<=advert_prefix || packet->payload_len>advert_prefix+MAX_ADVERT_DATA_SIZE ||
                !advert_data_valid(packet->payload+advert_prefix,packet->payload_len-advert_prefix)){
                ++owner_.status_.malformed_rx;return ACTION_RELEASE;
            }
        }else{
            if(!owner_.status_.messaging_ready)return ACTION_RELEASE;
            // Check encrypted lengths before the upstream decoder sees them.
            if(type==PAYLOAD_TYPE_TXT_MSG || type==PAYLOAD_TYPE_PATH || type==PAYLOAD_TYPE_GRP_TXT){
                const size_t prefix=type==PAYLOAD_TYPE_GRP_TXT?1+CIPHER_MAC_SIZE:2+CIPHER_MAC_SIZE;
                if(packet->payload_len<=prefix || (packet->payload_len-prefix)%CIPHER_BLOCK_SIZE){
                    ++owner_.status_.malformed_rx;return ACTION_RELEASE;
                }
            }else if(type==PAYLOAD_TYPE_ACK && packet->payload_len<4){++owner_.status_.malformed_rx;return ACTION_RELEASE;}
            else if(type==PAYLOAD_TYPE_MULTIPART && (packet->payload_len<5 || (packet->payload[0]&0x0f)!=PAYLOAD_TYPE_ACK)){
                ++owner_.status_.messages_rejected;return ACTION_RELEASE;
            }
            // PATH's pinned upstream decoder reads its extra type before it
            // checks decrypted length. Authenticate and bound that layout first.
            if(type==PAYLOAD_TYPE_PATH && (!packet->isRouteDirect() || packet->getPathHashCount()==0) && !validate_encrypted_path(packet)){
                ++owner_.status_.messages_rejected;return ACTION_RELEASE;
            }
            owner_.received_utc_=owner_.clock_.getCurrentTime();
        }
        const auto before=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        const auto accepted=owner_.status_.adverts_accepted;
        const auto result=mesh::Mesh::onRecvPacket(packet);
        const auto after=owner_.tables_.getNumDirectDups()+owner_.tables_.getNumFloodDups();
        if(after!=before)++owner_.status_.duplicate_rx;
        else if(type==PAYLOAD_TYPE_ADVERT && accepted==owner_.status_.adverts_accepted)++owner_.status_.adverts_rejected;
        return result;
    }
    int NativeEngine::Chat::searchPeersByHash(const uint8_t *hash){
        const int count=BaseChatMesh::searchPeersByHash(hash);
        std::memset(peer_valid_,0,sizeof(peer_valid_));std::memset(peer_keys_,0,sizeof(peer_keys_));
        // Mirror only the upstream search ordering, not its crypto or storage.
        // Reserved anonymous contacts are not valid senders in this milestone.
        ContactInfo c{};int match=0;
        for(int i=0;i<getTotalContactSlots() && match<count && match<MAX_SEARCH_RESULTS;++i){
            if(getContactByIdx(i,c) && c.id.isHashMatch(hash)){
                peer_valid_[match]=c.type>=ADV_TYPE_CHAT && c.type<=ADV_TYPE_SENSOR && !self_id.matches(c.id.pub_key);
                std::memcpy(peer_keys_[match],c.id.pub_key,32);++match;
            }
        }
        meshcore_port::crypto::wipe(&c,sizeof(c));return count;
    }
    void NativeEngine::Chat::getPeerSharedSecret(uint8_t *dest,int i){
        // Keep reserved-slot keys out of the real ECDH operation. The callback
        // checks valid_peer again, even if a zero-secret MAC happened to match.
        if(!valid_peer(i)){std::memset(dest,0,PUB_KEY_SIZE);return;}
        if(owner_.lock_)owner_.lock_();
        BaseChatMesh::getPeerSharedSecret(dest,i);
        if(owner_.publish_unlock_)owner_.publish_unlock_();
    }
    bool NativeEngine::Chat::validate_encrypted_path(mesh::Packet *p){
        if(!self_id.isHashMatch(p->payload))return false;
        const int n=searchPeersByHash(p->payload+1);
        for(int i=0;i<n;++i){
            uint8_t secret[PUB_KEY_SIZE]{},data[MAX_PACKET_PAYLOAD]{};
            getPeerSharedSecret(secret,i);
            const int len=mesh::Utils::MACThenDecrypt(secret,data,p->payload+2,p->payload_len-2);
            meshcore_port::crypto::wipe(secret,sizeof(secret));
            const bool valid=len>0 && valid_peer(i) && valid_encrypted_path_data(data,size_t(len),PAYLOAD_TYPE_ACK);
            meshcore_port::crypto::wipe(data,sizeof(data));
            if(len>0)return valid; // same first successful MAC policy as upstream
        }
        return false;
    }
    void NativeEngine::Chat::begin_contact_mutation(uint32_t utc,const uint8_t *key){
        owner_.clock_.fixed_time=utc;
        owner_.clock_.use_fixed_time=true;
        if(owner_.lock_)owner_.lock_();
        // Never regress a contact's local revision time on invalid UTC or a
        // backwards clock correction. The inbox retains the actual UTC separately.
        if(key){if(auto *c=lookupContactByPubKey(key,32))owner_.clock_.fixed_time=std::max(utc,c->lastmod);}
    }
    void NativeEngine::Chat::end_contact_mutation(){
        if(owner_.publish_unlock_)owner_.publish_unlock_();
        owner_.clock_.use_fixed_time=false;
    }
    void NativeEngine::Chat::onPeerDataRecv(mesh::Packet *p,uint8_t type,int sender,const uint8_t *secret,uint8_t *data,size_t len){
        if(type!=PAYLOAD_TYPE_TXT_MSG || !valid_peer(sender) || len<=5 || len>MAX_PACKET_PAYLOAD){++owner_.status_.messages_rejected;return;}
        const auto flags=data[4]>>2;
        const size_t prefix=flags==TXT_TYPE_PLAIN?5:flags==TXT_TYPE_SIGNED_PLAIN?9:0;
        if(!prefix || !valid_message_text(data,len,prefix) || !owner_.safe_tuning()){++owner_.status_.messages_rejected;return;}
        // Pinned BaseChatMesh terminates text and accesses the optional extended
        // attempt byte. Supply zeroed tail storage even for exactly full blocks.
        uint8_t checked[MAX_PACKET_PAYLOAD+2]{};std::memcpy(checked,data,len);
        begin_contact_mutation(owner_.received_utc_,peer_keys_[sender]);
        // The callback retains into the preallocated ring unconditionally,
        // including deduplicated retries, BEFORE upstream creates any ACK/PATH.
        BaseChatMesh::onPeerDataRecv(p,type,sender,secret,checked,len);
        end_contact_mutation();meshcore_port::crypto::wipe(checked,sizeof(checked));
    }
    void NativeEngine::Chat::onGroupDataRecv(mesh::Packet *p,uint8_t type,const mesh::GroupChannel &ch,uint8_t *data,size_t len){
        if(type!=PAYLOAD_TYPE_GRP_TXT || len<=5 || len>MAX_PACKET_PAYLOAD || (data[4]>>2)!=0 || !valid_message_text(data,len,5)){
            ++owner_.status_.messages_rejected;return;
        }
        uint8_t checked[MAX_PACKET_PAYLOAD+2]{};std::memcpy(checked,data,len);
        BaseChatMesh::onGroupDataRecv(p,type,ch,checked,len);
        meshcore_port::crypto::wipe(checked,sizeof(checked));
    }
    bool NativeEngine::Chat::onPeerPathRecv(mesh::Packet *p,int sender,const uint8_t *secret,uint8_t *path,uint8_t len,uint8_t extra_type,uint8_t *extra,uint8_t extra_len){
        if(!valid_peer(sender) || !mesh::Packet::isValidPathLen(len) || (extra_type!=0 && extra_type!=PAYLOAD_TYPE_ACK) ||
            (extra_type==PAYLOAD_TYPE_ACK && extra_len<4) || !owner_.safe_tuning()){++owner_.status_.messages_rejected;return false;}
        return BaseChatMesh::onPeerPathRecv(p,sender,secret,path,len,extra_type,extra,extra_len);
    }
    bool NativeEngine::Chat::onContactPathRecv(ContactInfo &from,uint8_t *in_path,uint8_t in_len,uint8_t *out_path,uint8_t out_len,uint8_t extra_type,uint8_t *extra,uint8_t extra_len){
        begin_contact_mutation(owner_.received_utc_,from.id.pub_key);
        ack_peer_=from.id.pub_key;
        const bool ok=BaseChatMesh::onContactPathRecv(from,in_path,in_len,out_path,out_len,extra_type,extra,extra_len);
        ack_peer_=nullptr;end_contact_mutation();return ok;
    }
    void NativeEngine::Chat::onAckRecv(mesh::Packet *p,uint32_t crc){
        begin_contact_mutation(owner_.received_utc_);
        BaseChatMesh::onAckRecv(p,crc);
        end_contact_mutation();
    }
    ContactInfo *NativeEngine::Chat::processAck(const uint8_t *data){
        uint32_t token=0;std::memcpy(&token,data,4);uint8_t key[32]{};
        if(!owner_.tracker_.acknowledge(token,ack_peer_,esp_timer_get_time(),owner_.inbox_,key))return nullptr;
        ++owner_.status_.acks_matched;
        auto *contact=lookupContactByPubKey(key,32);
        return contact && contact->type!=ADV_TYPE_NONE?contact:nullptr;
    }
    void NativeEngine::Chat::onContactPathUpdated(const ContactInfo &c){
        owner_.store_.contacts_changed(esp_timer_get_time());
        owner_.push_discovery({DiscoveryKind::path_updated,value_contact(c)});
    }
    void NativeEngine::Chat::onMessageRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_receive(c,p,stamp,text,nullptr);}
    void NativeEngine::Chat::onSignedMessageRecv(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const uint8_t *prefix,const char *text){owner_.record_receive(c,p,stamp,text,prefix);}
    void NativeEngine::Chat::onChannelMessageRecv(const mesh::GroupChannel &c,mesh::Packet *p,uint32_t stamp,const char *text){owner_.record_channel(c,p,stamp,text);}
    void NativeEngine::Chat::sendFloodScoped(const ContactInfo &,mesh::Packet *p,uint32_t delay){owner_.scoped_flood(p,delay);}
    void NativeEngine::Chat::sendFloodScoped(const mesh::GroupChannel &,mesh::Packet *p,uint32_t delay){owner_.scoped_flood(p,delay);}
    void NativeEngine::channel_id(const mesh::GroupChannel &channel,uint8_t out[32]){
        SHA256 sha;sha.resetHMAC(channel_id_key_,sizeof(channel_id_key_));
        constexpr char domain[]="MeshCore channel conversation v1";
        sha.update(domain,sizeof(domain)-1);sha.update(channel.secret,sizeof(channel.secret));
        sha.finalizeHMAC(channel_id_key_,sizeof(channel_id_key_),out,32);
    }
    bool NativeEngine::next_companion_message(MessageSyncCandidate &out){
        out={};out.latest_received_id=inbox_.latest_received_id();
        if(!status_.messaging_ready || !inbox_.status().unsynced_count)return false;
        const auto dataset=store_.status();
        if(!sync_contacts_valid_ || sync_contacts_revision_!=dataset.contact_revision){
            sync_index_.clear_contacts();
            const auto n=contact_count();
            for(size_t i=0;i<n;++i){
                ContactRecord c{};
                if(!read_contact(i,c) || !sync_index_.add_contact(c.public_key)){
                    sync_index_.clear_contacts();break; // fail closed on partial table
                }
            }
            sync_index_.sort_contacts();sync_contacts_revision_=dataset.contact_revision;
            sync_contacts_valid_=true;sync_selection_valid_=false;
        }
        if(!sync_channels_valid_ || sync_channels_revision_!=dataset.channel_revision){
            sync_index_.clear_channels();
            for(size_t i=0;i<storage_config::max_channels;++i){
                ChannelDetails c{};
                if(chat_->getChannel(int(i),c) && c.name[0]){
                    uint8_t id[32];channel_id(c.channel,id);sync_index_.set_channel(i,id);
                }
                meshcore_port::crypto::wipe(&c,sizeof(c));
            }
            sync_channels_revision_=dataset.channel_revision;
            sync_channels_valid_=true;sync_selection_valid_=false;
        }
        if(!sync_selection_valid_ || sync_inbox_revision_!=inbox_.revision()){
            const bool found=inbox_.next_unsynced([this](const MessageInfo &r,uint8_t &slot){return sync_index_.resolve(r,slot);},out);
            sync_selected_id_=found?out.message.id:0;sync_selected_slot_=out.channel_slot;
            sync_inbox_revision_=inbox_.revision();sync_selection_valid_=true;return found;
        }
        out.channel_slot=sync_selected_slot_;
        return sync_selected_id_ && inbox_.read(sync_selected_id_,out.message);
    }
    void NativeEngine::set_receive_metadata(MessageRecord &r,const mesh::Packet *p){
        r.local_us=esp_timer_get_time();r.local_utc=received_utc_;r.snr_db=p->getSNR();r.rssi_dbm=radio_view_.getLastRSSI();
        r.path_len=p->isRouteFlood()?p->path_len:0xff;
        if(r.path_len!=0xff && mesh::Packet::isValidPathLen(r.path_len))std::memcpy(r.path,p->path,p->getPathByteLen());
    }
    void NativeEngine::retain_receive(const MessageRecord &r){
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
#ifdef MESHCORE_VERIFY_LIVE_SYNC
        if(radio_view_.fixture_active && inserted)fixture_received_id_=record.id;
#else
        (void)record;
#endif
        if(inserted)++status_.messages_received;else ++status_.message_duplicates;
    }
    void NativeEngine::record_receive(const ContactInfo &c,mesh::Packet *p,uint32_t stamp,const char *text,const uint8_t *prefix){
        MessageRecord r{};r.kind=prefix?MessageKind::signed_direct:MessageKind::direct;
        std::memcpy(r.conversation,c.id.pub_key,32);if(prefix)std::memcpy(r.signed_sender_prefix,prefix,4);
        copy_text(r.conversation_name,sizeof(r.conversation_name),c.name);copy_text(r.sender_name,sizeof(r.sender_name),c.name);
        copy_text(r.text,sizeof(r.text),text);r.sender_timestamp=stamp;set_receive_metadata(r,p);
        retain_receive(r);store_.contacts_changed(esp_timer_get_time());
    }
    void NativeEngine::record_channel(const mesh::GroupChannel &c,mesh::Packet *p,uint32_t stamp,const char *text){
        MessageRecord r{};r.kind=MessageKind::channel;channel_id(c,r.conversation);
        // Use the first configured slot with this PSK, as upstream does.
        ChannelDetails details{};const int idx=chat_->findChannelIdx(c);
        if(idx>=0 && chat_->getChannel(idx,details))copy_text(r.conversation_name,sizeof(r.conversation_name),details.name);
        meshcore_port::crypto::wipe(&details,sizeof(details));
        copy_text(r.text,sizeof(r.text),text);if(const char *sep=std::strstr(text,": "))std::memcpy(r.sender_name,text,std::min<size_t>(31,sep-text));
        r.sender_timestamp=stamp;set_receive_metadata(r,p);
        if(lock_)lock_();
        retain_receive(r);
        if(publish_unlock_)publish_unlock_();
    }
    void NativeEngine::Chat::onAdvertRecv(mesh::Packet *pkt,const mesh::Identity &id,uint32_t timestamp,const uint8_t *data,size_t len){
        // Upstream calls this only after signature verification. Unknown replay
        // suppression also uses the volatile path cache; known contacts use upstream.
        AdvertPath previous{};
        if(owner_.paths_.get(id.pub_key,previous) && timestamp<=previous.advert_timestamp)return;
        // Capture UTC before entering the snapshot lock. The callback path
        // only performs bounded native DB mutations and value copies.
        owner_.clock_.fixed_time=owner_.clock_.getCurrentTime();
        owner_.clock_.use_fixed_time=true;
        if(owner_.lock_)owner_.lock_();
        BaseChatMesh::onAdvertRecv(pkt,id,timestamp,data,len);
        if(owner_.publish_unlock_)owner_.publish_unlock_();
        owner_.clock_.use_fixed_time=false;
    }
    void NativeEngine::Chat::onDiscoveredContact(ContactInfo &c,bool is_new,uint8_t len,const uint8_t *path){owner_.record_discovery(c,is_new,len,path);}
    void NativeEngine::record_discovery(ContactInfo &c,bool is_new,uint8_t len,const uint8_t *path){
        ++status_.adverts_accepted;
        auto record=value_contact(c);
        // Upstream is_new distinguishes un-stored discoveries (including hop
        // limit and full table) from saved contacts, not first-ever observation.
        if(!is_new){store_.contacts_changed(esp_timer_get_time());}
        push_discovery({is_new?DiscoveryKind::discovered:DiscoveryKind::stored,record});
        if(!mesh::Packet::isValidPathLen(len) || !path)return;
        AdvertPath p{};std::memcpy(p.public_key,c.id.pub_key,32);p.path_len=len;
        const size_t n=size_t((len>>6)+1)*(len&63);std::memcpy(p.path,path,n);
        p.received_us=esp_timer_get_time();p.received_utc=c.lastmod;p.advert_timestamp=c.last_advert_timestamp;
        p.rssi_dbm=radio_.getLastRSSI();p.snr_db=radio_view_.getLastSNR();paths_.put(p);
    }
    void NativeEngine::Chat::onContactOverwrite(const uint8_t *key){
        DiscoveryEvent e{};e.kind=DiscoveryKind::removed;std::memcpy(e.contact.public_key,key,32);owner_.push_discovery(e);
    }
    void NativeEngine::Chat::onContactsFull(){DiscoveryEvent e{};e.kind=DiscoveryKind::full;owner_.push_discovery(e);}
    void NativeEngine::push_discovery(const DiscoveryEvent &e){
        if(discovery_size_==discovery_capacity){++status_.discovery_dropped;return;}
        discoveries_[(discovery_head_+discovery_size_)%discovery_capacity]=e;++discovery_size_;
    }
    bool NativeEngine::pop_discovery(DiscoveryEvent &out){
        if(!discovery_size_)return false;
        out=discoveries_[discovery_head_];discoveries_[discovery_head_]={};
        discovery_head_=(discovery_head_+1)%discovery_capacity;--discovery_size_;return true;
    }
    void NativeEngine::discard_discovery(){status_.discovery_dropped+=static_cast<uint32_t>(discovery_size_);discovery_size_=0;discovery_head_=0;}
    void NativeEngine::Chat::logTx(mesh::Packet *p,int){owner_.terminal(p,true);}
    void NativeEngine::Chat::logTxFail(mesh::Packet *p,int){owner_.terminal(p,false);}
    void NativeEngine::terminal(mesh::Packet *p,bool success){
        if(p->getPayloadType()==PAYLOAD_TYPE_ADVERT){if(success)++status_.adverts_sent;else ++status_.adverts_failed;}
        if(lock_)lock_();
        if(tracker_.terminal(p,success,esp_timer_get_time(),inbox_)){
            if(success)++status_.messages_sent;else ++status_.messages_failed;
        }
        if(publish_unlock_)publish_unlock_();
    }
    bool NativeEngine::safe_tuning(){
        const uint64_t max_delay=uint64_t(radio_.getEstAirtimeFor(MAX_TRANS_UNIT))*(1000ULL+store_.settings().airtime_factor_milli)/1000ULL;
        return max_delay<INT32_MAX;
    }
    void NativeEngine::scoped_flood(mesh::Packet *pkt,uint32_t delay){
        const auto &scope=store_.scope();bool scoped=false;for(auto b:scope.key)if(b){scoped=true;break;}
        const uint8_t hash_size=store_.settings().path_hash_mode+1;
        if(scoped){uint16_t codes[2]={scope_code(scope.key,*pkt),0};chat_->sendFlood(pkt,codes,delay,hash_size);}
        else chat_->sendFlood(pkt,delay,hash_size);
    }
    void NativeEngine::cancel_new_outbound(int prior_count){
        while(pool_.getOutboundTotal()>prior_count){
            auto *packet=pool_.removeOutboundByIdx(prior_count);if(!packet)break;
            chat_->releasePacket(packet);
        }
    }
    esp_err_t NativeEngine::send_private(const uint8_t prefix[6],uint32_t timestamp,uint8_t attempt,const char *text,size_t len,uint32_t session,MessageSendResult &out){
        out={};if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        if(!prefix || !timestamp || !valid_outgoing_text(text,len,attempt>3?message_text_max-2:message_text_max) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        const int64_t now=esp_timer_get_time();expire_messages(now);
        if(!tracker_.can_queue(true) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        // Companion uses a six-byte prefix. Reject ambiguous prefixes instead
        // of silently sending private text to the first matching contact.
        ContactRecord c{},matched{};unsigned matches=0;
        for(size_t i=0;i<contact_count();++i)if(read_contact(i,c) && !std::memcmp(c.public_key,prefix,6)){matched=c;++matches;}
        if(matches!=1)return matches?ESP_ERR_INVALID_ARG:ESP_ERR_NOT_FOUND;
        if(chat_->self_id.matches(matched.public_key))return ESP_ERR_INVALID_ARG;
        auto *peer=chat_->lookupContactByPubKey(matched.public_key,32);
        if(!peer || peer->type==ADV_TYPE_NONE)return ESP_ERR_NOT_FOUND;
        MessageRecord r{};r.outgoing=true;r.watch_read=true;r.companion_synced=true;
        std::memcpy(r.conversation,matched.public_key,32);copy_text(r.conversation_name,sizeof(r.conversation_name),matched.name);
        copy_text(r.sender_name,sizeof(r.sender_name),store_.settings().node_name);std::memcpy(r.text,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=now;
        r.path_len=matched.out_path_len;if(r.path_len!=0xff)std::memcpy(r.path,matched.out_path,64);
        const auto *existing=inbox_.equivalent(r);const uint64_t same=existing?existing->id:0;
        // Upstream appends one new outbound packet synchronously, with no
        // dispatcher pass or I/O between composition and binding its stable ID.
        const int before=pool_.getOutboundTotal();uint32_t token=0,timeout=0;
        if(lock_)lock_();
        const int sent=chat_->sendMessage(*peer,timestamp,attempt,r.text,token,timeout);
        if(publish_unlock_)publish_unlock_();
        if(sent==MSG_SEND_FAILED || pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);return ESP_ERR_NO_MEM;}
        auto *packet=pool_.getOutboundByIdx(before);
        if(!packet)return ESP_ERR_INVALID_STATE;
        if(!token || packet->getRawLength()>MAX_TRANS_UNIT || tracker_.token_conflict(token,same)){
            chat_->releasePacket(pool_.removeOutboundByIdx(before));return ESP_ERR_INVALID_STATE;
        }
        if(lock_)lock_();
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
        if(!tracker_.queued(record,packet,true,token,timeout,session,now)){
            cancel_new_outbound(before);if(record.delivery!=MessageDelivery::acknowledged)record.delivery=MessageDelivery::failed;
            inbox_.changed();if(publish_unlock_)publish_unlock_();return ESP_ERR_INVALID_STATE;
        }
        out={sent==MSG_SEND_SENT_FLOOD,token,timeout,record.id};inbox_.changed();
        if(publish_unlock_)publish_unlock_();
        ++status_.messages_queued;next_service_us_=now;return ESP_OK;
    }
    esp_err_t NativeEngine::send_channel(size_t index,uint32_t timestamp,const char *text,size_t len,uint32_t session){
        if(!status_.messaging_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        const auto &s=store_.settings();const size_t prefix=std::strlen(s.node_name)+2;
        if(index>=storage_config::max_channels || !timestamp || prefix>=message_text_max || !valid_outgoing_text(text,len,message_text_max-prefix) || !safe_tuning())return ESP_ERR_INVALID_ARG;
        if(!tracker_.can_queue(false) || !pool_.getFreeCount())return ESP_ERR_NO_MEM;
        ChannelDetails ch{};if(!chat_->getChannel(int(index),ch) || !ch.name[0]){meshcore_port::crypto::wipe(&ch,sizeof(ch));return ESP_ERR_NOT_FOUND;}
        MessageRecord r{};r.kind=MessageKind::channel;r.outgoing=true;r.watch_read=true;r.companion_synced=true;
        channel_id(ch.channel,r.conversation);copy_text(r.conversation_name,sizeof(r.conversation_name),ch.name);copy_text(r.sender_name,sizeof(r.sender_name),s.node_name);
        std::memcpy(r.text,s.node_name,prefix-2);std::memcpy(r.text+prefix-2,": ",2);std::memcpy(r.text+prefix,text,len);
        r.sender_timestamp=timestamp;r.local_utc=clock_.getCurrentTime();r.local_us=esp_timer_get_time();
        const int before=pool_.getOutboundTotal();
        const bool ok=chat_->sendGroupMessage(timestamp,ch.channel,s.node_name,text,int(len));
        meshcore_port::crypto::wipe(&ch,sizeof(ch));
        if(!ok || pool_.getOutboundTotal()!=before+1){cancel_new_outbound(before);return ESP_ERR_NO_MEM;}
        auto *packet=pool_.getOutboundByIdx(before);if(!packet)return ESP_ERR_INVALID_STATE;
        if(packet->getRawLength()>MAX_TRANS_UNIT){chat_->releasePacket(pool_.removeOutboundByIdx(before));return ESP_ERR_INVALID_SIZE;}
        if(lock_)lock_();
        bool inserted=false;auto &record=inbox_.retain(r,inserted);
        if(!tracker_.queued(record,packet,false,0,0,session,r.local_us)){
            cancel_new_outbound(before);if(record.delivery!=MessageDelivery::acknowledged)record.delivery=MessageDelivery::failed;
            inbox_.changed();if(publish_unlock_)publish_unlock_();return ESP_ERR_INVALID_STATE;
        }
        inbox_.changed();if(publish_unlock_)publish_unlock_();
        ++status_.messages_queued;next_service_us_=r.local_us;return ESP_OK;
    }
    esp_err_t NativeEngine::advertise(bool flood,bool position_valid,int32_t lat,int32_t lon){
        if(!status_.advertisements_ready || !radio_.status().available)return ESP_ERR_INVALID_STATE;
        uint32_t utc=0;if(!clock_.read || clock_.read(utc)!=ESP_OK || !utc)return ESP_ERR_INVALID_STATE;
        // No duplicate timestamp after rapid repeat or RTC rollback; require a
        // real newer UTC rather than inventing time or future-dating packets.
        if(utc<=last_advert_time_)return ESP_ERR_INVALID_STATE;
        const auto &s=store_.settings();
        if(s.share_position && position_valid && (lat<-90000000 || lat>90000000 || lon<-180000000 || lon>180000000))return ESP_ERR_INVALID_ARG;
        // Upstream retry arithmetic uses signed 32-bit millisecond delays.
        // Reject extreme stored tuning only when it would exceed that range;
        // never increase the user's configured duty cycle to make it fit.
        if(!safe_tuning())return ESP_ERR_INVALID_ARG;
        clock_.fixed_time=utc;clock_.use_fixed_time=true;
        auto *pkt=s.share_position && position_valid?chat_->createSelfAdvert(s.node_name,lat/1e6,lon/1e6):chat_->createSelfAdvert(s.node_name);
        clock_.use_fixed_time=false;
        if(!pkt)return ESP_ERR_NO_MEM;
        if(flood)scoped_flood(pkt,0);else chat_->sendZeroHop(pkt);
        last_advert_time_=utc;++status_.adverts_queued;next_service_us_=esp_timer_get_time();return ESP_OK;
    }
    void NativeEngine::expire_messages(int64_t now){
        const auto ack=tracker_.deadline(), expiry=inbox_.deadline();
        if((ack<0 || now<ack) && (expiry<0 || now<expiry))return;
        if(lock_)lock_();
        status_.ack_timeouts+=tracker_.expire(now,inbox_);
        inbox_.expire(now);
        if(publish_unlock_)publish_unlock_();
    }
#ifdef MESHCORE_VERIFY_LIVE_SYNC
    esp_err_t NativeEngine::inject_live_sync_test(uint8_t step,uint64_t &id){
        id=0;
        if(step<1 || step>3)return ESP_ERR_INVALID_ARG;
        if(!status_.messaging_ready || !chat_ || busy() || !radio_.status().available ||
            !radio_.isInRecvMode() || radio_.irq_pending())return ESP_ERR_INVALID_STATE;
        // Never change a channel or use a private PSK. Match the official Public key
        // in an existing configured slot (including a renamed Public channel).
        constexpr uint8_t public_key[32]={0x8b,0x33,0x87,0xe9,0xc5,0xcd,0xea,0x6a,0xc9,0xe5,0xed,0xba,0xa1,0x15,0xcd,0x72};
        ChannelDetails channel{};bool found=false;
        for(size_t i=0;i<storage_config::max_channels;++i){
            if(chat_->getChannel(int(i),channel) && channel.name[0] &&
                !std::memcmp(channel.channel.secret,public_key,sizeof(public_key))){found=true;break;}
        }
        if(!found){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_NOT_FOUND;}
        uint32_t timestamp=clock_.getCurrentTime(),nonce=0;
        if(!timestamp){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_INVALID_STATE;}
        rng_.random(reinterpret_cast<uint8_t *>(&nonce),sizeof(nonce));
        uint8_t plain[5+message_text_max+1]{};
        std::memcpy(plain,&timestamp,4); // ESP32 little endian, TXT_TYPE_PLAIN=0
        const int n=std::snprintf(reinterpret_cast<char *>(plain+5),sizeof(plain)-5,
            "MC465-Test: %s %08lx",step==1?"Connected 1":step==2?"Offline 2":"Offline 3",static_cast<unsigned long>(nonce));
        if(n<=0 || n>int(message_text_max)){meshcore_port::crypto::wipe(&channel,sizeof(channel));return ESP_ERR_INVALID_SIZE;}
        // Use the actual upstream encryption/MAC builder. Do not sendFlood(),
        // sendZeroHop() or mark the packet seen as a locally transmitted packet.
        auto *packet=chat_->createGroupDatagram(PAYLOAD_TYPE_GRP_TXT,channel.channel,plain,size_t(n)+5);
        meshcore_port::crypto::wipe(&channel,sizeof(channel));meshcore_port::crypto::wipe(plain,sizeof(plain));
        if(!packet)return ESP_ERR_NO_MEM;
        packet->header=uint8_t((PAYLOAD_TYPE_GRP_TXT<<PH_TYPE_SHIFT)|ROUTE_TYPE_FLOOD);
        packet->path_len=0;
        radio_view_.fixture_length=packet->writeTo(radio_view_.fixture_raw);
        pool_.free(packet);
        if(!valid_envelope(radio_view_.fixture_raw,radio_view_.fixture_length)){
            radio_view_.fixture_length=0;return ESP_ERR_INVALID_SIZE;
        }
        // Owner is idle and owns every packet. Run exactly one Dispatcher pass
        // with synthetic RX and TX disabled; normal RF resumes immediately.
        fixture_received_id_=0;radio_view_.fixture_active=true;
        const auto blocked=status_.blocked_tx;
        chat_->loop();
        const bool clean=!busy() && status_.blocked_tx==blocked;
        // Precondition was an entirely free pool and this pass consumed only
        // fixture RX. Fail closed if unexpected group processing queued TX.
        for(size_t i=0;i<PacketPool::capacity && pool_.getOutboundTotal()>0;++i){
            auto *unexpected=pool_.removeOutboundByIdx(0);if(!unexpected)break;
            pool_.free(unexpected);
        }
        radio_view_.fixture_active=false;radio_view_.fixture_length=0;
        meshcore_port::crypto::wipe(radio_view_.fixture_raw,sizeof(radio_view_.fixture_raw));
        id=fixture_received_id_;fixture_received_id_=0;
        return id && clean?ESP_OK:ESP_FAIL;
    }
#endif
    void NativeEngine::service(int64_t now_us){
        if(!status_.initialized || !chat_){next_service_us_=-1;return;}
        expire_messages(now_us);
        if(!radio_.status().available && !busy()){next_service_us_=tracker_.deadline();return;}
        // Dispatcher alone owns held TX until real completion or its timeout.
        // A held packet is pending even after it has left the outbound queue.
        for(size_t i=0;i<receive_budget;++i){
            chat_->loop();if(!radio_.isInRecvMode() || !radio_.irq_pending())break;
        }
        const int64_t now=std::max(now_us,esp_timer_get_time());
        expire_messages(now);
        next_service_us_=tracker_.deadline();
        if(busy() && (next_service_us_<0 || next_service_us_>now+pending_service_us))next_service_us_=now+pending_service_us;
    }
    EngineStatus NativeEngine::status() const {
        auto copy=status_;const auto dataset=store_.status();
        copy.contact_count=contact_count();copy.channel_count=dataset.channel_count;
        copy.dataset_revision=dataset.contact_revision+dataset.channel_revision;
        copy.advert_paths=paths_.size();copy.pool_capacity=PacketPool::capacity;
        copy.pool_free=static_cast<size_t>(pool_.getFreeCount());copy.pool_high_water=pool_.high_water();
        copy.pool_exhaustions=pool_.exhaustions();copy.pool_invalid_operations=pool_.invalid_operations();
        copy.inbox_count=inbox_.size();copy.inbox_capacity=MessageInbox::capacity;copy.inbox_evictions=inbox_.evictions();
        copy.inbox_unsynced_evictions=inbox_.unsynced_evictions();copy.confirmation_dropped=tracker_.confirmation_dropped();return copy;
    }
}
