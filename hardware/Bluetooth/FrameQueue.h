#pragma once
#include "BluetoothTransport.h"
namespace hardware::bluetooth::detail {
    inline void wipe_frame(Frame &frame){auto *p=static_cast<volatile uint8_t*>(frame.data);for(size_t i=0;i<sizeof(frame.data);++i)p[i]=0;frame.length=0;}
    // Stack copies include credentials and signing data; wipe on every return.
    struct WipedFrame : Frame {using Frame::operator=;~WipedFrame(){wipe_frame(*this);}};
    struct Ring {
        Frame frames[queue_capacity]{};
        size_t head=0,count=0;
        void clear(){for(auto &f:frames)wipe_frame(f);head=count=0;}
        bool push(const Frame &f){if(count==queue_capacity)return false;frames[(head+count)%queue_capacity]=f;++count;return true;}
        Frame &front(){return frames[head];}
        void pop(){if(count){wipe_frame(frames[head]);head=(head+1)%queue_capacity;--count;}}
    };
}
