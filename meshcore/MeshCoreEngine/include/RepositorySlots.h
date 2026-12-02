#pragma once
#include <stddef.h>
#include <stdint.h>
namespace meshcore::engine {
    // Policy-free mechanics only; record validation, ID namespaces, resolver
    // callbacks and chronological merge remain in each owning repository.
    template<class Record,size_t Capacity>
    Record &retain_slot(Record (&records)[Capacity],size_t &count,uint32_t &evictions){
        static_assert(Capacity>0);
        Record *oldest=nullptr;
        for(auto &r:records){
            if(!r.id){++count;return r;}
            if(!oldest||r.id<oldest->id)oldest=&r;
        }
        ++evictions;return *oldest;
    }
    template<class Record,size_t Capacity>
    bool complete_slot(Record (&records)[Capacity],size_t &count,uint64_t id){
        for(auto &r:records)if(r.id==id){r={};--count;return true;}
        return false;
    }
}
