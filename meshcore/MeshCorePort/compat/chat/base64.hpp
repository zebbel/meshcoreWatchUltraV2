#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Narrow compatibility for BaseChatMesh::addChannel. This upstream API has no
// destination capacity argument; its only caller supplies a 32-byte channel key.
// Validate the full input before copying, and reject larger/noncanonical keys.
inline int meshcore_port_base64_value(unsigned char c){
    if(c >= 'A' && c <= 'Z') return c - 'A';
    if(c >= 'a' && c <= 'z') return c - 'a' + 26;
    if(c >= '0' && c <= '9') return c - '0' + 52;
    if(c == '+') return 62;
    if(c == '/') return 63;
    return -1;
}
inline int decode_base64(const unsigned char *src, size_t len, unsigned char *dest){
    if(!src || !dest || !len || len > 44 || len % 4) return 0;
    unsigned char tmp[32]{};
    size_t n = 0;
    bool valid = true;
    for(size_t i = 0; i < len && valid; i += 4){
        const int a = meshcore_port_base64_value(src[i]);
        const int b = meshcore_port_base64_value(src[i+1]);
        const bool pad2 = src[i+2] == '=';
        const bool pad3 = src[i+3] == '=';
        const int c = pad2 ? 0 : meshcore_port_base64_value(src[i+2]);
        const int d = pad3 ? 0 : meshcore_port_base64_value(src[i+3]);
        const size_t count = pad2 ? 1 : pad3 ? 2 : 3;
        valid = a >= 0 && b >= 0 && c >= 0 && d >= 0 &&
            (!pad2 || pad3) && (!(pad2 || pad3) || i+4 == len) &&
            (!pad2 || (b & 15) == 0) && (!pad3 || pad2 || (c & 3) == 0) && n+count <= sizeof(tmp);
        if(!valid) break;
        tmp[n++] = static_cast<unsigned char>((a << 2) | (b >> 4));
        if(count >= 2) tmp[n++] = static_cast<unsigned char>((b << 4) | (c >> 2));
        if(count == 3) tmp[n++] = static_cast<unsigned char>((c << 6) | d);
    }
    if(valid) memcpy(dest, tmp, n);
    volatile unsigned char *wipe = tmp;
    for(size_t i = 0; i < sizeof(tmp); ++i) wipe[i] = 0;
    return valid ? static_cast<int>(n) : 0;
}
