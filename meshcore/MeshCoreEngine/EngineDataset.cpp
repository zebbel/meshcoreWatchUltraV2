#include "EngineInternal.h"
namespace meshcore::engine {
    using namespace internal;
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
        const bool ok=chat_->addContact(native);
        // Explicit import/upsert may promote a temporary peer. Wipe only the
        // old reserved slot, after a permanent slot was successfully added.
        if(ok&&existing&&existing->type==ADV_TYPE_NONE)meshcore_port::crypto::wipe(existing,sizeof(*existing));
        meshcore_port::crypto::wipe(&native,sizeof(native));return ok;
    }
    bool NativeEngine::erase_contact(const uint8_t key[32]){
        if(!chat_ || !key)return false;
        auto *c=chat_->lookupContactByPubKey(key,32);
        if(!c || c->type==ADV_TYPE_NONE)return false;
        if(auto *conn=connection(key))close_connection(*conn);
        if(advanced_.active()&&!std::memcmp(advanced_.key,key,32))cancel_advanced();
        // Keep identity for upstream remove lookup; wipe the departing secret.
        uint8_t pub[32];std::memcpy(pub,c->id.pub_key,32);
        meshcore_port::crypto::wipe(c,sizeof(*c));std::memcpy(c->id.pub_key,pub,32);
        return chat_->removeContact(*c);
    }
    size_t NativeEngine::prune_expired_repeaters_locked(uint32_t utc,int64_t now_us,size_t &failed){
        failed=0;
        const auto retention=store_.settings().repeater_retention_seconds;
        if(!status_.initialized || !store_.status().loaded || !retention || !utc)return 0;
        size_t removed=0;
        // Dense contact list: traverse backwards so a deletion never skips a record.
        // Reuse local lastmod, not the advertising node's clock.
        for(size_t i=store_.status().contact_count;i>0;){
            ContactRecord c{};
            if(!store_.contact_at(--i,c)){++failed;continue;}
            if(c.type!=ADV_TYPE_REPEATER || !c.lastmod || utc<=c.lastmod || utc-c.lastmod<=retention)continue;
            if(store_.delete_contact(c.public_key,now_us)!=ESP_OK){++failed;continue;}
            ++removed;
            // Same best-effort full-key notification as upstream contact overwrite.
            DiscoveryEvent event{};event.kind=DiscoveryKind::removed;
            std::memcpy(event.contact.public_key,c.public_key,32);push_discovery(event);
        }
        return removed;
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
    bool NativeEngine::Chat::shouldAutoAddContactType(uint8_t type) const {
        if(type<ADV_TYPE_CHAT || type>ADV_TYPE_SENSOR)return false;
        return isAutoAddEnabled() || (owner_.store_.settings().autoadd_config&(1u<<type));
    }
    void NativeEngine::Chat::onContactPathUpdated(const ContactInfo &c){
        owner_.store_.contacts_changed(esp_timer_get_time());
        owner_.push_discovery({DiscoveryKind::path_updated,value_contact(c)});
    }
    void NativeEngine::Chat::onAdvertRecv(mesh::Packet *pkt,const mesh::Identity &id,uint32_t timestamp,const uint8_t *data,size_t len){
        // Upstream calls this only after signature verification. Unknown replay
        // suppression also uses the volatile path cache; known contacts use upstream.
        const auto *known=lookupContactByPubKey(id.pub_key,32);
        if(!known||timestamp>=known->last_advert_timestamp)owner_.cache_signed_advert(*pkt,id.pub_key,timestamp);
        AdvertPath previous{};
        if(owner_.paths_.get(id.pub_key,previous) && timestamp<=previous.advert_timestamp)return;
        // Capture UTC before entering the snapshot lock. The callback path
        // only performs bounded native DB mutations and value copies.
        owner_.clock_.fixed_time=owner_.clock_.getCurrentTime();
        owner_.clock_.use_fixed_time=true;
        if(owner_.lock_)owner_.lock_();
        BaseChatMesh::onAdvertRecv(pkt,id,timestamp,data,len);
        if(owner_.transient_.matches(id.pub_key)&&owner_.advanced_.active()&&
            !owner_.transient_.restore_if_missing(*this,owner_.clock_.fixed_time))owner_.cancel_advanced();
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
        const size_t n=native_wire::path_size(len);std::memcpy(p.path,path,n);
        p.received_us=esp_timer_get_time();p.received_utc=c.lastmod;p.advert_timestamp=c.last_advert_timestamp;
        p.rssi_dbm=received_rssi_;p.snr_db=received_snr_;paths_.put(p);
    }
    void NativeEngine::Chat::onContactOverwrite(const uint8_t *key){
        if(auto *c=owner_.connection(key))owner_.close_connection(*c);
        if(owner_.advanced_.active()&&!std::memcmp(owner_.advanced_.key,key,32))owner_.cancel_advanced();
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
        if(flood)scoped_flood(pkt,0,true);else chat_->sendZeroHop(pkt);
        last_advert_time_=utc;++status_.adverts_queued;next_service_us_=esp_timer_get_time();return ESP_OK;
    }
    void NativeEngine::cache_signed_advert(const mesh::Packet &packet,const uint8_t *key,uint32_t stamp){
        // Signature covers key, timestamp and app data, not the route envelope.
        // Save the original signed payload in a normalized zero-hop flood blob.
        if(packet.payload_len+2>200)return;
        uint8_t raw[200]{};raw[0]=uint8_t((PAYLOAD_TYPE_ADVERT<<PH_TYPE_SHIFT)|ROUTE_TYPE_FLOOD);
        std::memcpy(raw+2,packet.payload,packet.payload_len);
        signed_adverts_.put(key,stamp,raw,size_t(packet.payload_len)+2);
    }
    esp_err_t NativeEngine::import_signed_advert(const uint8_t *raw,size_t n){
        if(n>255 || !valid_envelope(raw,int(n)) || ((raw[0]>>PH_TYPE_SHIFT)&15)!=PAYLOAD_TYPE_ADVERT)return ESP_ERR_INVALID_ARG;
        mesh::Packet pkt{};if(!pkt.readFrom(raw,uint8_t(n)) || pkt.payload_len<=advert_prefix || pkt.payload_len>advert_prefix+MAX_ADVERT_DATA_SIZE)return ESP_ERR_INVALID_ARG;
        const auto *app=pkt.payload+advert_prefix;const size_t app_len=pkt.payload_len-advert_prefix;
        if(!advert_data_valid(app,app_len))return ESP_ERR_INVALID_ARG;
        mesh::Identity id;std::memcpy(id.pub_key,pkt.payload,32);
        if(chat_->self_id.matches(id.pub_key))return ESP_ERR_INVALID_ARG;
        const auto stamp=native_wire::get32(pkt.payload+32);if(!stamp)return ESP_ERR_INVALID_ARG;
        uint8_t signed_data[36+MAX_ADVERT_DATA_SIZE]{};std::memcpy(signed_data,pkt.payload,36);std::memcpy(signed_data+36,app,app_len);
        if(!id.verify(pkt.payload+36,signed_data,36+app_len))return ESP_ERR_INVALID_ARG;
        const auto utc=clock_.getCurrentTime();
        ContactRecord record{};auto *old=chat_->lookupContactByPubKey(id.pub_key,32);
        if(old && old->type!=ADV_TYPE_NONE){
            record=value_contact(*old);
            if(stamp<record.last_advert_timestamp)return ESP_ERR_INVALID_STATE;
            if(stamp==record.last_advert_timestamp){cache_signed_advert(pkt,id.pub_key,stamp);return ESP_OK;}
        }else std::memcpy(record.public_key,id.pub_key,32);
        AdvertDataParser parser(app,uint8_t(app_len));
        copy_text(record.name,sizeof(record.name),parser.getName());record.type=parser.getType();
        if(parser.hasLatLon()){record.gps_lat=parser.getIntLat();record.gps_lon=parser.getIntLon();}
        record.lastmod=std::max(record.lastmod,utc);record.last_advert_timestamp=stamp;
        if(lock_)lock_();
        const auto e=store_.upsert_contact(record,esp_timer_get_time());
        if(e==ESP_OK){cache_signed_advert(pkt,id.pub_key,stamp);push_discovery({DiscoveryKind::stored,record});}
        if(publish_unlock_)publish_unlock_();
        return e;
    }
}
