#pragma once
// The pinned BaseChatMesh helpers only need C library declarations and ltoa.
// This is not the Arduino framework. Keep this compatibility header narrow.
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

inline char *meshcore_port_ltoa(long value, char *out, int radix){
    if(!out) return nullptr;
    if(radix < 2 || radix > 36){ *out = 0; return out; }
    char digits[sizeof(unsigned long) * 8 + 1];
    size_t n = 0;
    const bool negative = value < 0 && radix == 10;
    unsigned long magnitude = static_cast<unsigned long>(value);
    if(negative) magnitude = 0UL - magnitude;
    do {
        const auto digit = magnitude % static_cast<unsigned long>(radix);
        digits[n++] = static_cast<char>(digit < 10 ? '0' + digit : 'a' + digit - 10);
        magnitude /= static_cast<unsigned long>(radix);
    } while(magnitude);
    char *p = out;
    if(negative) *p++ = '-';
    while(n) *p++ = digits[--n];
    *p = 0;
    return out;
}
// Do not redefine a libc symbol; the upstream helper calls this spelling.
#ifndef ltoa
#define ltoa meshcore_port_ltoa
#endif
