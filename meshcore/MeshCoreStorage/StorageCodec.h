#pragma once
#include "StorageInternal.h"
#include <cstdio>
#include <cerrno>
#include <sys/stat.h>
#include <unistd.h>
namespace meshcore::storage::internal {
        class File {
        public:
            File(const char *path, bool write): writing_(write){
                handle_=std::fopen(path,write?"wb":"rb");
                if(!handle_) error_=!write && errno==ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
            }
            ~File(){ if(handle_) std::fclose(handle_); }
            File(const File &)=delete;
            File &operator=(const File &)=delete;
            esp_err_t error() const { return error_; }
            bool bytes(void *p,size_t n){
                if(error_!=ESP_OK) return false;
                if(std::fread(p,1,n,handle_)!=n) error_=std::ferror(handle_)?ESP_FAIL:ESP_ERR_INVALID_SIZE;
                return error_==ESP_OK;
            }
            bool put(const void *p,size_t n){
                if(error_!=ESP_OK) return false;
                if(std::fwrite(p,1,n,handle_)!=n) error_=ESP_FAIL;
                return error_==ESP_OK;
            }
            bool u8(uint8_t &v){ return bytes(&v,1); }
            bool u16(uint16_t &v){ uint8_t b[2]{}; if(!bytes(b,2)) return false; v=uint16_t(b[0])|(uint16_t(b[1])<<8); return true; }
            bool u32(uint32_t &v){ uint8_t b[4]{}; if(!bytes(b,4)) return false; v=uint32_t(b[0])|(uint32_t(b[1])<<8)|(uint32_t(b[2])<<16)|(uint32_t(b[3])<<24); return true; }
            bool i32(int32_t &v){ uint32_t raw=0; if(!u32(raw)) return false; std::memcpy(&v,&raw,4); return true; }
            bool p8(uint8_t v){ return put(&v,1); }
            bool p16(uint16_t v){ const uint8_t b[]={uint8_t(v),uint8_t(v>>8)}; return put(b,2); }
            bool p32(uint32_t v){ const uint8_t b[]={uint8_t(v),uint8_t(v>>8),uint8_t(v>>16),uint8_t(v>>24)}; return put(b,4); }
            bool header(){ uint8_t version=0; if(!u8(version)) return false; if(version!=format_version) error_=ESP_ERR_NOT_SUPPORTED; return error_==ESP_OK; }
            esp_err_t finish(){
                if(!handle_) return error_;
                if(error_==ESP_OK && writing_){
                    if(std::fflush(handle_)!=0 || fsync(fileno(handle_))!=0) error_=ESP_FAIL;
                }else if(error_==ESP_OK){
                    if(std::fgetc(handle_)!=EOF) error_=ESP_ERR_INVALID_SIZE;
                    else if(std::ferror(handle_)) error_=ESP_FAIL;
                }
                if(std::fclose(handle_)!=0 && error_==ESP_OK) error_=ESP_FAIL;
                handle_=nullptr;
                return error_;
            }
        private:
            FILE *handle_=nullptr;
            esp_err_t error_=ESP_OK;
            bool writing_;
        };
        inline esp_err_t ensure_directory(){
            if(mkdir(directory,0777)==0) return ESP_OK;
            if(errno!=EEXIST) return ESP_FAIL;
            struct stat st{};
            return stat(directory,&st)==0 && S_ISDIR(st.st_mode)?ESP_OK:ESP_FAIL;
        }
        inline bool read_contact(File &f,ContactRecord &c){
            return f.bytes(c.public_key,32) && f.bytes(c.name,32) && f.u8(c.type) && f.u8(c.flags) && f.u8(c.out_path_len) &&
                f.bytes(c.out_path,64) && f.u32(c.last_advert_timestamp) && f.u32(c.lastmod) && f.i32(c.gps_lat) &&
                f.i32(c.gps_lon) && f.u32(c.sync_since);
        }
        inline bool write_contact(File &f,const ContactRecord &c){
            return f.put(c.public_key,32) && f.put(c.name,32) && f.p8(c.type) && f.p8(c.flags) && f.p8(c.out_path_len) &&
                f.put(c.out_path,64) && f.p32(c.last_advert_timestamp) && f.p32(c.lastmod) && f.p32(uint32_t(c.gps_lat)) &&
                f.p32(uint32_t(c.gps_lon)) && f.p32(c.sync_since);
        }
}
