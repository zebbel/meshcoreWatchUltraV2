#pragma once
#include "esp_err.h"
#include <cstddef>
#include <cstdint>

namespace meshcore::storage {
// Marker is committed BEFORE acknowledging reset. Card binding is checked
// before any file deletion. No keys, arbitrary paths or pointers in the journal.
struct ResetJournal { uint32_t card_serial=0; };
constexpr size_t reset_journal_size=5;
inline bool encode_reset_journal(const ResetJournal &j,uint8_t *raw,size_t n){
    if(!raw||n!=reset_journal_size)return false;
    raw[0]=1;for(unsigned i=0;i<4;++i)raw[1+i]=uint8_t(j.card_serial>>(8*i));return true;
}
inline bool decode_reset_journal(const uint8_t *raw,size_t n,ResetJournal &j){
    if(!raw||n!=reset_journal_size||raw[0]!=1)return false;
    uint32_t v=0;for(unsigned i=0;i<4;++i)v|=uint32_t(raw[1+i])<<(8*i);j.card_serial=v;return true;
}
esp_err_t read_reset_journal(ResetJournal &j,bool &pending);
esp_err_t begin_reset(const ResetJournal &j);
esp_err_t finish_reset();
esp_err_t check_reset_sd(uint32_t expected_serial);
esp_err_t reset_owned_sd(uint32_t expected_serial);
// All steps are repeatable before normal runtime becomes visible. The marker
// must not be cleared if even one step or resource cleanup fails. A new random
// identity may be generated on an interrupted retry, but is never used on air
// until the entire reset succeeds and the marker is cleared.
template<class CheckCard,class Bonds,class SD,class Preferences,class Identity,class Finish>
esp_err_t recover_reset(const ResetJournal &j,CheckCard check_card,Bonds bonds,SD sd,Preferences prefs,Identity identity,Finish finish){
    auto e=check_card(j.card_serial);
    if(e==ESP_OK)e=bonds();
    if(e==ESP_OK)e=sd(j.card_serial);
    if(e==ESP_OK)e=prefs();
    if(e==ESP_OK)e=identity();
    if(e==ESP_OK)e=finish();
    return e;
}
// Caller supplies only the exact owned paths; no traversal or wildcard erase.
template<class Remove,class... Paths>
esp_err_t erase_owned_files(Remove remove,Paths... paths){
    esp_err_t e=ESP_OK;
    ((e=e==ESP_OK?remove(paths):e),...);
    return e;
}
}
