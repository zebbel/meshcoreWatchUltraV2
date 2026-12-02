#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
#include <cstring>

namespace meshcore::engine {
    // Owner-only, never serialized. A zero override means use the saved default.
    class ScopeSelection {
    public:
        ~ScopeSelection(){clear();}
        void session(bool ready,uint32_t generation){
            if(!ready || !ready_ || generation_!=generation)clear();
            ready_=ready;generation_=generation;
        }
        esp_err_t select(const uint8_t *frame,size_t length,uint32_t generation){
            if(!frame || length<2 || frame[0]!=54)return ESP_ERR_INVALID_ARG;
            if(frame[1]==0){if(length!=2 && length!=18)return ESP_ERR_INVALID_ARG;}
            else if(frame[1]==1){if(length!=2)return ESP_ERR_INVALID_ARG;}
            else return ESP_ERR_INVALID_ARG;
            if(!ready_ || generation_!=generation)return ESP_ERR_INVALID_STATE;
            clear();
            if(frame[1]==1)unscoped_=true;
            else if(length==18)std::memcpy(key_,frame+2,sizeof(key_));
            return ESP_OK;
        }
        // Self adverts always use saved default, even with a live override.
        const uint8_t *effective(const uint8_t saved[16],bool default_only=false)const{
            if(!default_only && ready_){
                if(unscoped_)return nullptr;
                if(nonzero(key_))return key_;
            }
            return nonzero(saved)?saved:nullptr;
        }
    private:
        static bool nonzero(const uint8_t *key){if(!key)return false;for(size_t i=0;i<16;++i)if(key[i])return true;return false;}
        void clear(){auto *p=static_cast<volatile uint8_t *>(key_);for(size_t i=0;i<sizeof(key_);++i)p[i]=0;unscoped_=false;}
        uint8_t key_[16]{};
        uint32_t generation_=0;
        bool ready_=false,unscoped_=false;
    };
}
