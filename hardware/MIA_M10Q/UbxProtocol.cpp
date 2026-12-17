#include "UbxProtocol.h"
#include <limits.h>

namespace hardware::gps::detail {
namespace {
    uint16_t u16(const uint8_t *p) { return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8)); }
    uint32_t u32(const uint8_t *p) {
        return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
               (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
    }
    int32_t i32(const uint8_t *p) {
        const uint32_t value = u32(p);
        return static_cast<int32_t>(value <= INT32_MAX ? static_cast<int64_t>(value)
                                                       : static_cast<int64_t>(value) - 0x100000000LL);
    }
    bool leap(unsigned year) { return year%4 == 0 && (year%100 != 0 || year%400 == 0); }
    unsigned month_days(unsigned year, unsigned month) {
        constexpr unsigned lengths[] = {31,28,31,30,31,30,31,31,30,31,30,31};
        return lengths[month-1] + (month == 2 && leap(year) ? 1u : 0u);
    }
    bool decode_utc(const uint8_t *p, Utc &utc) {
        const unsigned year=u16(p+4), month=p[6], day=p[7], hour=p[8], minute=p[9], second=p[10];
        // All three validity bits required. Confirmation bits are exposed separately
        // so TimeService can impose source-quality policy without a position fix.
        if ((p[11] & 0x07) != 0x07 || year < 2000 || year > 2099 ||
            month < 1 || month > 12 || day < 1 || day > month_days(year,month) ||
            hour > 23 || minute > 59 || second > 59) return false;
        // POSIX does not represent a distinct leap second. Skip second=60, wait for next PVT.
        int64_t days=0;
        for (unsigned y=1970; y<year; ++y) days += leap(y) ? 366 : 365;
        for (unsigned m=1; m<month; ++m) days += month_days(year,m);
        days += day-1;
        int64_t sec=days*86400 + hour*3600 + minute*60 + second;
        int64_t nano=i32(p+16);
        if (nano < -1000000000LL || nano > 1000000000LL) return false;
        if (nano < 0) { --sec; nano += 1000000000LL; }
        if (nano == 1000000000LL) { ++sec; nano=0; }
        if (sec < 946684800LL || sec > 4102444799LL) return false;
        utc.unix_seconds=static_cast<uint32_t>(sec);
        utc.nanoseconds=static_cast<uint32_t>(nano);
        utc.accuracy_ns=u32(p+12);
        utc.confirmation_available=(p[22]&0x20)!=0;
        utc.confirmed_date=utc.confirmation_available && (p[22]&0x40)!=0;
        utc.confirmed_time=utc.confirmation_available && (p[22]&0x80)!=0;
        return true;
    }
    void put_u32(uint8_t *p, uint32_t value) {
        for (unsigned i=0; i<4; ++i) p[i]=static_cast<uint8_t>(value>>(8*i));
    }
}

void Parser::reset() { step_=Step::sync1; index_=0; a_=b_=0; }
void Parser::resync(uint8_t byte) { reset(); if (byte==0xb5) step_=Step::sync2; }
void Parser::add_checksum(uint8_t byte) { a_=static_cast<uint8_t>(a_+byte); b_=static_cast<uint8_t>(b_+a_); }
ParseResult Parser::feed(uint8_t byte) {
    switch (step_) {
        case Step::sync1: if (byte==0xb5) step_=Step::sync2; break;
        case Step::sync2:
            if (byte==0x62) { index_=0; a_=b_=0; step_=Step::cls; }
            else resync(byte);
            break;
        case Step::cls: frame_.cls=byte; add_checksum(byte); step_=Step::id; break;
        case Step::id: frame_.id=byte; add_checksum(byte); step_=Step::len_lo; break;
        case Step::len_lo: frame_.size=byte; add_checksum(byte); step_=Step::len_hi; break;
        case Step::len_hi:
            frame_.size=static_cast<uint16_t>(frame_.size|(static_cast<uint16_t>(byte)<<8));
            add_checksum(byte);
            if (frame_.size>max_payload) { resync(byte); return ParseResult::oversize; }
            step_=frame_.size ? Step::payload : Step::check_a;
            break;
        case Step::payload:
            frame_.payload[index_++]=byte; add_checksum(byte);
            if (index_==frame_.size) step_=Step::check_a;
            break;
        case Step::check_a:
            if (byte!=a_) { resync(byte); return ParseResult::checksum_error; }
            step_=Step::check_b; break;
        case Step::check_b:
            if (byte!=b_) { resync(byte); return ParseResult::checksum_error; }
            reset(); return ParseResult::frame;
    }
    return ParseResult::none;
}

bool decode_pvt(const Frame &frame, int64_t received_at_us, Pvt &out) {
    if (frame.cls!=nav_class || frame.id!=pvt_id || frame.size!=pvt_size) return false;
    const auto *p=frame.payload;
    out=Pvt{};
    out.epoch_ms=u32(p);
    out.fix=p[20]<=5 ? static_cast<FixType>(p[20]) : FixType::unknown;
    out.satellites=p[23];
    const int32_t lon=i32(p+24), lat=i32(p+28);
    const bool position_fix=out.fix==FixType::fix_2d || out.fix==FixType::fix_3d || out.fix==FixType::combined;
    // gnssFixOK, !invalidLlh, and coordinate bounds. Zero coordinates are valid.
    if (position_fix && (p[21]&1) && !(p[78]&1) &&
        lat>=-900000000 && lat<=900000000 && lon>=-1800000000 && lon<=1800000000) {
        auto &v=out.position;
        v.available=v.current=true;
        v.altitude_valid=out.fix==FixType::fix_3d || out.fix==FixType::combined;
        v.fix=out.fix; v.satellites=out.satellites;
        v.longitude_e7=lon; v.latitude_e7=lat; v.altitude_msl_mm=i32(p+36);
        v.horizontal_accuracy_mm=u32(p+40); v.vertical_accuracy_mm=u32(p+44);
        v.ground_speed_mm_s=i32(p+60); v.heading_e5=i32(p+64);
        v.speed_accuracy_mm_s=u32(p+68); v.heading_accuracy_e5=u32(p+72);
        v.received_at_us=received_at_us;
    }
    if (decode_utc(p,out.utc)) {
        out.utc.available=out.utc.current=true;
        out.utc.received_at_us=received_at_us;
    }
    return true;
}

bool decode_sat(const Frame &frame, int64_t received_at_us, SatelliteStatus &out) {
    if (frame.cls!=nav_class || frame.id!=sat_id || frame.size<sat_header_size) return false;
    const auto *p=frame.payload;
    const uint8_t count=p[5];
    if (p[4]!=1 || frame.size!=sat_header_size+size_t(count)*sat_record_size) return false;
    out=SatelliteStatus{};
    out.valid=true;
    out.epoch_ms=u32(p);
    out.received_at_us=received_at_us;
    out.visible=count; // Receiver-reported entries, including searching satellites.
    for (size_t i=0;i<count;++i) {
        const auto *v=p+sat_header_size+i*sat_record_size;
        const uint32_t flags=u32(v+8);
        const Satellite sat{v[0],v[1],v[2],static_cast<uint8_t>(flags&7),bool(flags&8)};
        if (sat.quality>=2 && sat.cn0_dbhz>0) ++out.received;
        if (sat.quality>=4) ++out.tracked;
        if (sat.used) ++out.used;
        if (out.count<max_satellites) out.entries[out.count++]=sat;
    }
    return true;
}

namespace {
    struct Key { uint32_t id; uint16_t value; uint8_t width; };
    size_t build_valset(uint8_t *out, size_t capacity, const Key *keys, size_t count) {
        size_t payload_size=4;
        for (size_t i=0;i<count;++i) payload_size+=4+keys[i].width;
        if (!out || capacity<payload_size+8) return 0;
        out[0]=0xb5; out[1]=0x62; out[2]=cfg_class; out[3]=valset_id;
        out[4]=static_cast<uint8_t>(payload_size); out[5]=static_cast<uint8_t>(payload_size>>8);
        out[6]=0; out[7]=1; out[8]=0; out[9]=0; // version 0, RAM only
        size_t offset=10;
        for (size_t i=0;i<count;++i) {
            const auto &key=keys[i];
            put_u32(out+offset,key.id); offset+=4;
            out[offset++]=static_cast<uint8_t>(key.value);
            if (key.width==2) out[offset++]=static_cast<uint8_t>(key.value>>8);
        }
        uint8_t a=0,b=0;
        for (size_t i=2;i<offset;++i) { a=static_cast<uint8_t>(a+out[i]); b=static_cast<uint8_t>(b+a); }
        out[offset++]=a; out[offset++]=b;
        return offset;
    }
}

size_t build_configuration(uint8_t *out, size_t capacity, bool streaming) {
    // Keep acquisition and navigation running at 1 Hz; only change UART output.
    const uint16_t rate=streaming ? 1 : 0;
    const Key keys[] = {
        {0x10740001u,1,1},    // UART1OUTPROT-UBX
        {0x10740002u,0,1},    // UART1OUTPROT-NMEA
        {0x30210001u,1000,2}, // RATE-MEAS, ms
        {0x30210002u,1,2},    // RATE-NAV
        {0x20910007u,rate,1}, // MSGOUT-UBX_NAV_PVT_UART1
        {0x20910016u,rate,1}, // MSGOUT-UBX_NAV_SAT_UART1
    };
    return build_valset(out,capacity,keys,sizeof keys/sizeof keys[0]);
}

size_t build_pvt_output_configuration(uint8_t *out, size_t capacity, bool enabled) {
    const Key key{0x20910007u,static_cast<uint16_t>(enabled ? 1 : 0),1};
    return build_valset(out,capacity,&key,1);
}

size_t build_poll(uint8_t *out, size_t capacity, uint8_t cls, uint8_t id) {
    if (!out || capacity<poll_size) return 0;
    out[0]=0xb5; out[1]=0x62; out[2]=cls; out[3]=id;
    out[4]=0; out[5]=0;
    out[6]=static_cast<uint8_t>(cls+id);
    out[7]=static_cast<uint8_t>(4*cls+3*id);
    return poll_size;
}
}
