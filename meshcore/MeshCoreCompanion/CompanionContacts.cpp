#include "CompanionWire.h"
namespace meshcore {
    using namespace companion::wire;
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
    void CompanionProtocol::handle_contacts(CompanionHost &h,[[maybe_unused]] int64_t now){
        [[maybe_unused]] const auto *p=input_.data;[[maybe_unused]] const size_t n=input_.length;
        [[maybe_unused]] auto settings=h.store.settings();[[maybe_unused]] auto *o=output_.data;
        switch(p[0]){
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
            default:error(unsupported);break;
        }
    }
}
