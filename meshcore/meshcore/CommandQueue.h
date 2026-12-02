#pragma once
#include <stddef.h>
#include <type_traits>

namespace meshcore::detail {
    // Bounded value-copy FIFO. Caller holds the task's short state lock for every operation.
    template<typename T, size_t Capacity> class CommandQueue {
        static_assert(Capacity > 0);
        static_assert(std::is_trivially_copyable_v<T>);
        T entries_[Capacity]{};
        size_t head_ = 0, tail_ = 0, count_ = 0;
    public:
        bool push(const T &command){
            if(count_ == Capacity) return false;
            entries_[tail_] = command;
            tail_ = (tail_ + 1) % Capacity;
            ++count_;
            return true;
        }
        bool pop(T &command){
            if(count_ == 0) return false;
            command = entries_[head_];
            // Remove all previous bytes, including padding. Restore valid defaults
            // (some command fields have nonzero default values) after the wipe.
            auto *p=reinterpret_cast<volatile unsigned char *>(&entries_[head_]);
            for(size_t i=0;i<sizeof(T);++i)p[i]=0;
            entries_[head_] = T{};
            head_ = (head_ + 1) % Capacity;
            --count_;
            return true;
        }
        size_t size() const { return count_; }
    };
}
