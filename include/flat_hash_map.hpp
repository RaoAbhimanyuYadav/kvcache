#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include <cstring>
#include <optional>

#include "global.hpp"

class FlatHashMap {
public:
    explicit FlatHashMap(std::size_t initial_capacity = 1024) {
        std::size_t cap = 16;
        while (cap < initial_capacity) cap <<= 1;
        allocate(cap);
    }

    std::optional<std::string_view> get(std::string_view key) const noexcept {
        const std::uint64_t h = hash_sv(key);
        const std::uint8_t tag = h2(h);
        std::size_t idx = h & mask_;

        while (true) {
            const std::uint8_t c = ctrl_[idx];
            if (c == kEmpty) return std::nullopt;
            if (c == tag && slots_[idx].key.view() == key) {
                return slots_[idx].value.view();
            }
            idx = (idx + 1) & mask_;
        }
    }

    bool contains(std::string_view key) const noexcept {
        return get(key).has_value();
    }

    bool set(std::string_view key, std::string_view value) {
        if ((size_ + tombstones_ + 1) * 10 >= capacity_ * 7) {
            // If mostly tombstones, rehash at same size to clear them; else double
            const std::size_t new_cap = (size_ * 2 >= capacity_) ? (capacity_ << 1) : capacity_;
            rehash(new_cap);
        }

        const std::uint64_t h = hash_sv(key);
        const std::uint8_t tag = h2(h);
        std::size_t idx = h & mask_;
        std::size_t first_tombstone = kNoIndex;

        while (true) {
            const std::uint8_t c = ctrl_[idx];
            if (c == kEmpty) {
                const std::size_t target = (first_tombstone != kNoIndex) ? first_tombstone : idx;
                if (first_tombstone != kNoIndex) --tombstones_;
                ctrl_[target] = tag;
                slots_[target].key.assign(key);
                slots_[target].value.assign(value);
                ++size_;
                return true;
            }
            if (c == kDeleted) {
                if (first_tombstone == kNoIndex) first_tombstone = idx;
            } else if (c == tag && slots_[idx].key.view() == key) {
                // Key exists: update value in place (reuses string capacity)
                slots_[idx].value.assign(value);
                return true;
            }
            idx = (idx + 1) & mask_;
        }
    }

    bool erase(std::string_view key) noexcept {
        const std::uint64_t h = hash_sv(key);
        const std::uint8_t tag = h2(h);
        std::size_t idx = h & mask_;

        while (true) {
            const std::uint8_t c = ctrl_[idx];
            if (c == kEmpty) return false;
            if (c == tag && slots_[idx].key.view() == key) {
                ctrl_[idx] = kDeleted;
                slots_[idx].key.clear();
                slots_[idx].value.clear();
                --size_;
                ++tombstones_;
                return true;
            }
            idx = (idx + 1) & mask_;
        }
    }

    std::size_t size() const noexcept { return size_; }

private:
    static constexpr std::uint8_t kEmpty   = 0x00;
    static constexpr std::uint8_t kDeleted = 0x01;
    static constexpr std::size_t  kNoIndex = static_cast<std::size_t>(-1);

    struct InlineString {

        union {
            char inline_buf[kMaxKeySize+1];
            char* heap_ptr;
        };
        std::size_t len = 0;

        InlineString() noexcept : heap_ptr(nullptr), len(0) {}
        ~InlineString() { clear(); }

        InlineString(const InlineString&) = delete;
        InlineString& operator=(const InlineString&) = delete;

        InlineString(InlineString&& other) noexcept : len(other.len) {
            if (len <= kMaxKeySize) {
                if (len > 0) std::memcpy(inline_buf, other.inline_buf, len);
            } else {
                heap_ptr = other.heap_ptr;
                other.heap_ptr = nullptr;
            }
            other.len = 0;
        }

        InlineString& operator=(InlineString&& other) noexcept {
            if (this != &other) {
                clear();
                len = other.len;
                if (len <= kMaxKeySize) {
                    if (len > 0) std::memcpy(inline_buf, other.inline_buf, len);
                } else {
                    heap_ptr = other.heap_ptr;
                    other.heap_ptr = nullptr;
                }
                other.len = 0;
            }
            return *this;
        }

        std::string_view view() const noexcept {
            return std::string_view(len <= kMaxKeySize ? inline_buf : heap_ptr, len);
        }

        void assign(std::string_view sv) {
            clear();
            len = sv.size();
            if (len <= kMaxKeySize) {
                if (len > 0) std::memcpy(inline_buf, sv.data(), len);
            } else {
                heap_ptr = new char[len];
                std::memcpy(heap_ptr, sv.data(), len);
            }
        }

        void clear() noexcept {
            if (len > kMaxKeySize && heap_ptr != nullptr) {
                delete[] heap_ptr;
                heap_ptr = nullptr;
            }
            len = 0;
        }
    };

    struct Slot {
        InlineString key;
        InlineString value;
    };

    std::vector<std::uint8_t> ctrl_; /*slot status: 0x0->Empty 0x1->tombstone 0x80-0xFF remaining 7 bit contain fingerprint h2*/
    std::vector<Slot> slots_; /*Stores the actual data.*/
    std::size_t capacity_   = 0;
    std::size_t mask_       = 0;
    std::size_t size_       = 0;
    std::size_t tombstones_ = 0;

    static constexpr std::uint8_t h2(std::uint64_t h) noexcept {
        return static_cast<std::uint8_t>((h >> 57) | 0x80);
    }

    // FNV-1a 64-bit + Murmur3 finalizer for strong avalanche in both low and high bits
    static std::uint64_t hash_sv(std::string_view sv) noexcept {
        std::uint64_t h = 14695981039346656037ULL;
        for (unsigned char c : sv) {
            h ^= c;
            h *= 1099511628211ULL;
        }
        h ^= h >> 33;
        h *= 0xff51afd7ed558ccdULL;
        h ^= h >> 33;
        h *= 0xc4ceb9fe1a85ec53ULL;
        h ^= h >> 33;
        return h;
    }

    void allocate(std::size_t cap) {
        capacity_ = cap;
        mask_ = cap - 1;
        size_ = 0;
        tombstones_ = 0;
        ctrl_.assign(cap, kEmpty);
        slots_.resize(cap);
    }

    void rehash(std::size_t new_cap) {
        std::vector<std::uint8_t> old_ctrl = std::move(ctrl_);
        std::vector<Slot> old_slots = std::move(slots_);

        allocate(new_cap);

        for (std::size_t i = 0; i < old_ctrl.size(); ++i) {
            if (old_ctrl[i] < 0x80) continue; // skip empty & tombstones
            const std::uint64_t h = hash_sv(old_slots[i].key.view());
            const std::uint8_t tag = h2(h);
            std::size_t idx = h & mask_;
            while (ctrl_[idx] != kEmpty) {
                idx = (idx + 1) & mask_;
            }
            ctrl_[idx] = tag;
            slots_[idx] = std::move(old_slots[i]);
            ++size_;
        }
    }

    
};