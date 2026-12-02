#pragma once
#include <cstddef>
namespace meshcore_port::crypto {
inline void wipe(void *data,size_t size){auto *p=static_cast<volatile unsigned char*>(data);while(size--)*p++=0;}
}
