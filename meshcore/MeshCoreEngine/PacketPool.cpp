#include "PacketPool.h"
#include <cstring>

namespace meshcore::engine {
    size_t PacketPool::index_of(const mesh::Packet *packet) const {
        // Equality checks avoid subtracting or ordering pointers from other arrays.
        for(size_t i = 0; i < capacity; ++i) if(packet == &packets_[i]) return i;
        return capacity;
    }
    void PacketPool::record_signal(mesh::Packet *packet,float rssi,float snr){
        const auto i=index_of(packet);if(i<capacity&&slots_[i]==Slot::held)signals_[i]={rssi,snr,true};
    }
    PacketPool::ReceiveSignal PacketPool::receive_signal(const mesh::Packet *packet) const {
        const auto i=index_of(packet);return i<capacity&&slots_[i]!=Slot::free?signals_[i]:ReceiveSignal{};
    }
    bool PacketPool::due(uint32_t when, uint32_t now){
        // Upstream schedules within the signed 32-bit half range, including wrap.
        return static_cast<uint32_t>(now - when) < UINT32_C(0x80000000);
    }
    void PacketPool::reset_packet(mesh::Packet &packet){
        packet.header = 0; packet.payload_len = 0; packet.path_len = 0; packet._snr = 0;
        std::memset(packet.transport_codes, 0, sizeof(packet.transport_codes));
        std::memset(packet.path, 0, sizeof(packet.path));
        std::memset(packet.payload, 0, sizeof(packet.payload));
    }
    mesh::Packet *PacketPool::allocNew(){
        for(size_t i = 0; i < capacity; ++i){
            if(slots_[i] != Slot::free) continue;
            slots_[i] = Slot::held;
            ++used_; if(used_ > high_water_) high_water_ = used_;
            reset_packet(packets_[i]);
            signals_[i]={};
            return &packets_[i];
        }
        ++exhaustions_;
        return nullptr;
    }
    void PacketPool::free(mesh::Packet *packet){
        if(!packet) return;
        const auto i = index_of(packet);
        if(i == capacity || slots_[i] != Slot::held){ ++invalid_operations_; return; }
        reset_packet(packets_[i]);
        signals_[i]={};
        slots_[i] = Slot::free;
        --used_;
    }
    void PacketPool::enqueue(Queue &queue, Slot state, mesh::Packet *packet, uint8_t priority, uint32_t when){
        if(!packet) return;
        const auto i = index_of(packet);
        if(i == capacity || slots_[i] != Slot::held){ ++invalid_operations_; return; }
        if(queue.count == capacity){ ++invalid_operations_; free(packet); return; }
        queue.entries[queue.count++] = {static_cast<uint8_t>(i), priority, when};
        slots_[i] = state;
    }
    mesh::Packet *PacketPool::remove(Queue &queue, size_t i){
        if(i >= queue.count) return nullptr;
        const auto index = queue.entries[i].index;
        for(size_t j = i + 1; j < queue.count; ++j) queue.entries[j-1] = queue.entries[j];
        --queue.count;
        slots_[index] = Slot::held;
        return &packets_[index];
    }
    mesh::Packet *PacketPool::next(Queue &queue, uint32_t now){
        size_t best = queue.count;
        for(size_t i = 0; i < queue.count; ++i){
            const auto &entry = queue.entries[i];
            if(!due(entry.due, now)) continue;
            if(best == queue.count || entry.priority < queue.entries[best].priority) best = i;
        }
        return remove(queue, best);
    }
    void PacketPool::queueOutbound(mesh::Packet *packet, uint8_t priority, uint32_t when){ enqueue(outbound_, Slot::outbound, packet, priority, when); }
    void PacketPool::queueInbound(mesh::Packet *packet, uint32_t when){ enqueue(inbound_, Slot::inbound, packet, 0, when); }
    mesh::Packet *PacketPool::getNextOutbound(uint32_t now){ return next(outbound_, now); }
    mesh::Packet *PacketPool::getNextInbound(uint32_t now){ return next(inbound_, now); }
    int PacketPool::getOutboundCount(uint32_t now) const {
        if(now == UINT32_MAX) return getOutboundTotal(); // upstream sentinel
        int n = 0;
        for(size_t i = 0; i < outbound_.count; ++i) if(due(outbound_.entries[i].due, now)) ++n;
        return n;
    }
    int PacketPool::getOutboundTotal() const { return static_cast<int>(outbound_.count); }
    int PacketPool::getFreeCount() const { return static_cast<int>(capacity - used_); }
    mesh::Packet *PacketPool::getOutboundByIdx(int i){
        return i >= 0 && static_cast<size_t>(i) < outbound_.count ? &packets_[outbound_.entries[i].index] : nullptr;
    }
    mesh::Packet *PacketPool::removeOutboundByIdx(int i){ return i < 0 ? nullptr : remove(outbound_, static_cast<size_t>(i)); }
}
