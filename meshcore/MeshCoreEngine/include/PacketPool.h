#pragma once
#include <Dispatcher.h>
#include <stddef.h>
#include <stdint.h>

namespace meshcore::engine {
    // Embed in the owner's PSRAM allocation. No secondary heap allocations.
    class PacketPool final : public mesh::PacketManager {
    public:
        static constexpr size_t capacity = 32;
        PacketPool() = default;
        PacketPool(const PacketPool &) = delete;
        PacketPool &operator=(const PacketPool &) = delete;
        mesh::Packet *allocNew() override;
        void free(mesh::Packet *packet) override;
        void queueOutbound(mesh::Packet *packet, uint8_t priority, uint32_t scheduled_for) override;
        mesh::Packet *getNextOutbound(uint32_t now) override;
        int getOutboundCount(uint32_t now) const override;
        int getOutboundTotal() const override;
        int getFreeCount() const override;
        mesh::Packet *getOutboundByIdx(int i) override;
        mesh::Packet *removeOutboundByIdx(int i) override;
        void queueInbound(mesh::Packet *packet, uint32_t scheduled_for) override;
        mesh::Packet *getNextInbound(uint32_t now) override;
        struct ReceiveSignal { float rssi=0,snr=0; bool valid=false; };
        void record_signal(mesh::Packet *packet,float rssi,float snr);
        ReceiveSignal receive_signal(const mesh::Packet *packet) const;
        size_t inbound_count() const { return inbound_.count; }
        size_t high_water() const { return high_water_; }
        uint32_t exhaustions() const { return exhaustions_; }
        uint32_t invalid_operations() const { return invalid_operations_; }
    private:
        enum class Slot : uint8_t { free, held, outbound, inbound };
        struct Entry { uint8_t index = 0, priority = 0; uint32_t due = 0; };
        struct Queue { Entry entries[capacity]{}; size_t count = 0; };
        mesh::Packet packets_[capacity]{};
        Slot slots_[capacity]{};
        ReceiveSignal signals_[capacity]{};
        Queue outbound_{}, inbound_{};
        size_t used_ = 0, high_water_ = 0;
        uint32_t exhaustions_ = 0, invalid_operations_ = 0;
        size_t index_of(const mesh::Packet *packet) const;
        static bool due(uint32_t when, uint32_t now);
        static void reset_packet(mesh::Packet &packet);
        void enqueue(Queue &queue, Slot state, mesh::Packet *packet, uint8_t priority, uint32_t when);
        mesh::Packet *remove(Queue &queue, size_t index);
        mesh::Packet *next(Queue &queue, uint32_t now);
    };
}
