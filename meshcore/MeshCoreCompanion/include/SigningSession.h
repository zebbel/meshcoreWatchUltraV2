#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace meshcore::companion {
// Single owner, session-bound buffer. All release paths wipe the entire buffer.
class SigningSession {
public:
    static constexpr size_t capacity=8192;
    static constexpr int64_t timeout_us=60000000;
    using Allocate=uint8_t *(*)(size_t);
    using Release=void (*)(uint8_t *);
    using Sign=bool (*)(const uint8_t *,size_t,uint8_t *);
    enum class Result { ok, inactive, full, invalid, failed };
    SigningSession()=default;
    SigningSession(const SigningSession&)=delete;
    SigningSession& operator=(const SigningSession&)=delete;
    ~SigningSession(){clear();}
    void clear(){if(data_){auto *p=static_cast<volatile uint8_t*>(data_);for(size_t i=0;i<capacity;++i)p[i]=0;release_(data_);}data_=nullptr;release_=nullptr;size_=0;due_=-1;generation_=0;}
    Result start(uint32_t generation,int64_t now,Allocate alloc,Release release){
        clear();if(!alloc||!release)return Result::invalid;
        data_=alloc(capacity);if(!data_)return Result::full;
        release_=release;generation_=generation;due_=now+timeout_us;return Result::ok;
    }
    void expire(uint32_t generation,int64_t now){if(data_&&(generation!=generation_||now>=due_))clear();}
    Result append(uint32_t generation,int64_t now,const uint8_t *p,size_t n){
        expire(generation,now);if(!data_)return Result::inactive;
        if(!p||!n){clear();return Result::invalid;}
        if(n>capacity-size_){clear();return Result::full;}
        std::memcpy(data_+size_,p,n);size_+=n;due_=now+timeout_us;return Result::ok;
    }
    Result finish(uint32_t generation,int64_t now,Sign sign,uint8_t *out){
        expire(generation,now);if(!data_)return Result::inactive;
        const bool ok=sign&&out&&sign(data_,size_,out);clear();return ok?Result::ok:Result::failed;
    }
    int64_t deadline() const{return due_;}
private:
    uint8_t *data_=nullptr;Release release_=nullptr;size_t size_=0;uint32_t generation_=0;int64_t due_=-1;
};
}
