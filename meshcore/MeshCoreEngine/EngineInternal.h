#pragma once
#include "ReceiveDelay.h"
#include "NativeCli.h"
#include "MeshCoreEngine.h"
#include "MessageValidation.h"
#include "PacketDataQueue.h"
#include "CliPacket.h"
#include "AdvancedFrames.h"
#include "ScopeTransportCode.h"
#include "CryptoSupport.h"
#include <SHA256.h>
#include "esp_timer.h"
#include "esp_log.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <new>
namespace meshcore::engine::internal {
        inline constexpr char tag[]="MeshEngine";
        inline constexpr int64_t pending_service_us=20000;
        inline constexpr size_t receive_budget=4;
        static_assert(MAX_CONTACTS==storage_config::max_contacts);
        static_assert(MAX_GROUP_CHANNELS==storage_config::max_channels);
        inline constexpr size_t advert_prefix=PUB_KEY_SIZE+4+SIGNATURE_SIZE;
        static_assert(MAX_PACKET_PAYLOAD==184 && advert_prefix+MAX_ADVERT_DATA_SIZE+2<=200);
        static_assert(MAX_TEXT_LEN==message_text_max);
        static_assert(cli_command_text_max==MAX_TEXT_LEN);
        // Unicast encrypted payload: two address hashes, MAC, block-padded
        // five-byte CLI metadata plus full reflected reply. No wire expansion.
        static_assert(2+CIPHER_MAC_SIZE+((5+cli_text_max+CIPHER_BLOCK_SIZE-1)/CIPHER_BLOCK_SIZE)*CIPHER_BLOCK_SIZE<=MAX_PACKET_PAYLOAD);
        static_assert(MessageTracker::tx_capacity==PacketPool::capacity);
        inline bool supported_type(uint8_t type){
            switch(type){
                case PAYLOAD_TYPE_ADVERT:case PAYLOAD_TYPE_TXT_MSG:case PAYLOAD_TYPE_GRP_TXT:
                case PAYLOAD_TYPE_PATH:case PAYLOAD_TYPE_ACK:case PAYLOAD_TYPE_MULTIPART:
                case PAYLOAD_TYPE_REQ:case PAYLOAD_TYPE_ANON_REQ:case PAYLOAD_TYPE_RESPONSE:case PAYLOAD_TYPE_TRACE:
                case PAYLOAD_TYPE_RAW_CUSTOM:case PAYLOAD_TYPE_CONTROL:case PAYLOAD_TYPE_GRP_DATA:return true;
                default:return false;
            }
        }
        inline void copy_text(char *dst,size_t cap,const char *src){
            const size_t n=std::min(cap-1,std::strlen(src));std::memcpy(dst,src,n);dst[n]=0;
        }
        inline bool valid_envelope(const uint8_t *raw,int len){return len>0&&data_envelope(raw,size_t(len));}
        inline void apply_contact(ContactInfo &out,const ContactRecord &in){
            std::memcpy(out.id.pub_key,in.public_key,32);std::memcpy(out.name,in.name,32);
            out.type=in.type;out.flags=in.flags;out.out_path_len=in.out_path_len;
            std::memcpy(out.out_path,in.out_path,64);out.last_advert_timestamp=in.last_advert_timestamp;
            out.lastmod=in.lastmod;out.gps_lat=in.gps_lat;out.gps_lon=in.gps_lon;out.sync_since=in.sync_since;
        }
        inline ContactRecord value_contact(const ContactInfo &in){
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
        inline bool advert_data_valid(const uint8_t *data,size_t len){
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

}
