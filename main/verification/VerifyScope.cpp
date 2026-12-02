#include "PacketFixtures.h"
namespace watch_verification {
    AdvertResult verify_scope(){
        AdvertResult r{};constexpr char t[]="SCOPE_TEST";
        auto expect=[&](bool ok,const char *label){if(ok){++r.passed;ESP_LOGI(t,"PASS: %s",label);}else{++r.failed;ESP_LOGE(t,"FAIL: %s",label);}};
        engine::ScopeSelection scope;uint8_t saved[16]{1},empty[16]{};
        uint8_t override_frame[18]{54,0,9};const uint8_t reset[]{54,0},unscoped[]{54,1};
        expect(scope.effective(saved)==saved && !scope.effective(empty),"saved default and absent default");
        expect(scope.select(override_frame,sizeof(override_frame),9)==ESP_ERR_INVALID_STATE,"disconnected override rejected");
        scope.session(true,9);
        expect(scope.select(override_frame,sizeof(override_frame),9)==ESP_OK && scope.effective(saved) && scope.effective(saved)[0]==9 && scope.effective(saved,true)==saved,"override selection; self advert still uses default");
        const uint8_t invalid[]{54,2};
        expect(scope.select(invalid,sizeof(invalid),9)==ESP_ERR_INVALID_ARG && scope.select(override_frame,17,9)==ESP_ERR_INVALID_ARG && scope.select(override_frame,18,8)==ESP_ERR_INVALID_STATE && scope.effective(saved)[0]==9,"invalid length/mode/generation leave selection intact");
        expect(scope.select(unscoped,sizeof(unscoped),9)==ESP_OK && !scope.effective(saved) && scope.effective(saved,true)==saved,"explicit unscoped flood; default unchanged");
        expect(scope.select(reset,sizeof(reset),9)==ESP_OK && scope.effective(saved)==saved,"reset to default");
        uint8_t zero[18]{54,0};scope.select(override_frame,18,9);
        expect(scope.select(zero,18,9)==ESP_OK && scope.effective(saved)==saved,"zero key resets override");
        scope.select(override_frame,18,9);scope.session(true,9);
        const bool retained=scope.effective(saved)[0]==9;scope.session(false,9);scope.session(true,10);
        expect(retained && scope.effective(saved)==saved && scope.select(override_frame,18,9)==ESP_ERR_INVALID_STATE,"same session retains; reconnect resets");
        scope.select(unscoped,2,10);scope.session(true,11);
        expect(scope.effective(saved)==saved,"generation change resets unscoped mode");
        const uint8_t key[16]{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
        const uint8_t payload[]{0x12,0x34,0x56,0x78},zero_code[]{0x1c,0x0a,0x01,0},max_code[]{0xc0,0x00,0x01,0};
        expect(engine::scope_transport_code(key,5,payload,4)==0x9120 && engine::scope_transport_code(key,5,zero_code,4)==1 && engine::scope_transport_code(key,5,max_code,4)==0xfffe,"upstream HMAC known-answer and reserved transport codes");
        return r;
    }

}
