#pragma once
#include "CompanionData.h"
#include "AdvancedCompanion.h"
#include <cstring>
#include <cmath>
#include <algorithm>
namespace meshcore::engine {
    inline int8_t data_signal(float v){return std::isfinite(v)?int8_t(std::max(-128.f,std::min(127.f,v))):0;}
    inline bool data_path_bytes(uint8_t encoded,size_t &bytes){bytes=size_t((encoded>>6)+1)*(encoded&63);return (encoded>>6)<3&&bytes<=64;}
    // Strict bounds before calling upstream packet parser or path copy.
    inline bool data_envelope(const uint8_t *raw,size_t n){
        if(!raw||n<3||n>255||(raw[0]>>6)!=0)return false;
        const unsigned route=raw[0]&3;const size_t off=(route==0||route==3)?5:1;
        size_t path=0;if(n<=off||!data_path_bytes(raw[off],path)||n<=off+1+path)return false;
        return n-off-1-path<=184;
    }
    struct DataCommand {
        uint8_t cmd=0,channel=0,path_len=0,priority=0;
        uint16_t type=0;const uint8_t *path=nullptr,*payload=nullptr;size_t length=0;
    };
    inline bool parse_data_command(const uint8_t *p,size_t n,DataCommand &out){
        out={};if(!p||!n||n>258)return false;
        out.cmd=p[0];size_t pos=0,bytes=0;
        switch(p[0]){
            case 25:
                if(n<6||!data_path_bytes(p[1],bytes)||n<2+bytes+4)return false;
                out.path_len=p[1];out.path=p+2;pos=2+bytes;if(n-pos>184)return false;break;
            case 55:
                if(n<2||n>185||!(p[1]&0x80))return false;
                pos=1;break;
            case 62:
                if(n<5)return false;
                out.channel=p[1];out.path_len=p[2];out.path=p+3;
                if(out.path_len!=0xff&&!data_path_bytes(out.path_len,bytes))return false;
                pos=3+bytes;if(n<pos+2)return false;
                out.type=uint16_t(p[pos])|(uint16_t(p[pos+1])<<8);pos+=2;
                if(!out.type||n-pos>binary_payload_max)return false;
                break;
            case 65:
                if(n<5||!data_envelope(p+2,n-2))return false;
                out.priority=p[1];pos=2;break;
            default:return false;
        }
        out.payload=p+pos;out.length=n-pos;return true;
    }
    inline bool valid_binary_plain(const uint8_t *data,size_t len){
        return data && len>=3 && len<=184 && (data[0]||data[1]) && data[2]<=binary_payload_max && size_t(data[2])<=len-3;
    }
    inline bool encode_data_push(uint8_t code,uint32_t session,float snr,float rssi,uint8_t path,const uint8_t *data,size_t n,AdvancedFrame &out){
        out={};const size_t header=code==0x88?3:4;
        if((code!=0x88&&code!=0x84&&code!=0x8e)||!data||!n||n+header>sizeof(out.bytes))return false;
        out.session=session;out.length=uint16_t(header+n);out.bytes[0]=code;
        out.bytes[1]=uint8_t(data_signal(snr*4));out.bytes[2]=uint8_t(data_signal(rssi));
        if(header==4)out.bytes[3]=code==0x84?0xff:path;
        std::memcpy(out.bytes+header,data,n);return true;
    }
    // Eight best-effort frames total, discard raw logs before semantic pushes.
    // Session-local; no retention while disconnected.
    class DataPushQueue {
    public:
        static constexpr size_t capacity=8;
        void session(bool ready,uint32_t generation){
            if(!ready||!ready_||generation!=generation_){for(size_t i=0;i<count_;++i)frames_[i]={};dropped_+=uint32_t(count_);count_=0;}
            ready_=ready;generation_=generation;
        }
        void push(uint8_t code,float snr,float rssi,uint8_t path,const uint8_t *data,size_t n){
            if(!ready_)return;
            AdvancedFrame f{};if(!encode_data_push(code,generation_,snr,rssi,path,data,n,f)){++dropped_;return;}
            enqueue(f);
        }
        void push_response(const uint8_t *data,size_t n){
            if(!ready_)return;
            AdvancedFrame f{};
            if(!data||n<=4||n>184){++dropped_;return;}
            f.session=generation_;f.length=uint16_t(n+2);f.bytes[0]=0x8c;f.bytes[1]=0;
            std::memcpy(f.bytes+2,data,n);enqueue(f);
        }
        bool pop(uint32_t generation,AdvancedFrame &out){
            if(!ready_||generation!=generation_||!count_)return false;
            size_t i=0;while(i<count_&&frames_[i].bytes[0]==0x88)++i;
            if(i==count_)i=0;
            out=frames_[i];erase(i);return true;
        }
        size_t size()const{return count_;}uint32_t dropped()const{return dropped_;}
    private:
        void enqueue(const AdvancedFrame &f){
            if(count_==capacity){
                size_t i=0;while(i<count_&&frames_[i].bytes[0]!=0x88)++i;
                if(f.bytes[0]==0x88||i==count_){++dropped_;return;}
                erase(i);++dropped_;
            }
            frames_[count_++]=f;
        }
        void erase(size_t i){for(;i+1<count_;++i)frames_[i]=frames_[i+1];frames_[--count_]={};}
        AdvancedFrame frames_[capacity]{};size_t count_=0;bool ready_=false;uint32_t generation_=0,dropped_=0;
    };
}
