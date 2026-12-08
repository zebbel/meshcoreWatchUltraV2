#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
namespace hardware::bluetooth {
// NimBLE peer identity address, never an RPA. No keys or PINs in this ledger.
struct BondPeer { uint8_t type=0;uint8_t address[6]{}; };
constexpr size_t bond_capacity=32;
inline bool valid_bond_peer(const BondPeer &p){
    if(p.type>1)return false;
    bool zero=true,ones=true;for(auto b:p.address){zero&=b==0;ones&=b==255;}
    return !zero&&!ones;
}
inline bool same_bond_peer(const BondPeer &a,const BondPeer &b){return a.type==b.type&&!std::memcmp(a.address,b.address,6);}
struct BondLedger {
    size_t count=0;BondPeer peers[bond_capacity]{};
    bool contains(const BondPeer &p)const{for(size_t i=0;i<count;++i)if(same_bond_peer(peers[i],p))return true;return false;}
    bool add(const BondPeer &p) {
        if(!valid_bond_peer(p))return false;
        if(contains(p))return true;
        if(count==bond_capacity)return false;
        peers[count++]=p;
        return true;
    }
};
constexpr size_t bond_ledger_size=2+7*bond_capacity;
inline bool encode_bond_ledger(const BondLedger &v,uint8_t *out,size_t n){
    if(!out||n!=bond_ledger_size||v.count>bond_capacity)return false;
    std::memset(out,0,n);out[0]=1;out[1]=uint8_t(v.count);
    for(size_t i=0;i<v.count;++i){if(!valid_bond_peer(v.peers[i]))return false;out[2+i*7]=v.peers[i].type;std::memcpy(out+3+i*7,v.peers[i].address,6);}return true;
}
inline bool decode_bond_ledger(const uint8_t *raw,size_t n,BondLedger &v){
    if(!raw||n!=bond_ledger_size||raw[0]!=1||raw[1]>bond_capacity)return false;
    BondLedger out;for(size_t i=0;i<raw[1];++i){BondPeer p; p.type=raw[2+i*7];std::memcpy(p.address,raw+3+i*7,6);if(out.contains(p)||!out.add(p))return false;}
    v=out;return true;
}
// Scope owner is the first registered service across boots. A different
// service permanently marks the scope shared. Legacy bonds without observed
// exclusive ownership are NOT added automatically.
constexpr const char *shared_scope="*shared*";
inline bool exclusive_scope(const char *owner,const char *consumer){return owner&&consumer&&*owner&&std::strcmp(owner,shared_scope)&&!std::strcmp(owner,consumer);}
inline const char *next_scope(const char *owner,const char *consumer){return !owner||!*owner?consumer:exclusive_scope(owner,consumer)?owner:shared_scope;}
}
