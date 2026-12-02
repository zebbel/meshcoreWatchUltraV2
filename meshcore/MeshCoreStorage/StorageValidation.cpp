#include "StorageInternal.h"
#include "RadioAdapter.h"
namespace meshcore::storage {
    using namespace internal;
    bool Store::valid_contact(const ContactRecord &c){
        const unsigned hash_size=(c.out_path_len>>6)+1,count=c.out_path_len&63;
        return std::memchr(c.name,0,sizeof(c.name)) && nonzero(c.public_key,sizeof(c.public_key)) && c.type>=1 && c.type<=4 &&
            (c.out_path_len==0xff || (hash_size<=3 && hash_size*count<=sizeof(c.out_path)));
    }
    bool Store::valid_settings(const NodeSettings &v){
        return valid_target_policy(v) && text_valid(v.node_name) && RadioAdapter::valid_config(v.radio) &&
            v.latitude_e6>=-90000000 && v.latitude_e6<=90000000 &&
            v.longitude_e6>=-180000000 && v.longitude_e6<=180000000 &&
            v.manual_add_contacts<=1 && !(v.telemetry_modes&0xc0) &&
            (v.telemetry_modes&3)<=2 && ((v.telemetry_modes>>2)&3)<=2 && ((v.telemetry_modes>>4)&3)<=2 &&
            !(v.autoadd_config&~0x1f) && v.autoadd_max_hops<=64 && v.path_hash_mode<=2 && v.message_retention_seconds>0 && v.message_retention_seconds<=max_message_retention_seconds;
    }
}
