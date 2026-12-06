#pragma once
#include <bolt/Arena.hpp>
#include <bolt/Unicode.hpp>
#include <bolt/native/ABI.hpp>
#include <bolt/detail/TextHash.hpp>
#include <algorithm>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string_view>
#include <type_traits>

namespace bolt::native_abi {

// Heap and arena strings share their record with Bolt-generated code. The public
// data/size prefix also describes borrowed literals, which have no ownership fields.
struct NativeText {
    BrTextHeader header;
    std::uint64_t capacity;
    mutable std::uint64_t flags;

    static constexpr std::uint64_t exposed = 1;
    static constexpr std::uint64_t arena_owned = 2;

private:
    static constexpr std::size_t maximum() noexcept {
        return std::numeric_limits<std::size_t>::max() - sizeof(NativeText) - 1;
    }
    static std::size_t sum(std::size_t left, std::size_t right) {
        if (right > maximum() - left) throw std::length_error("string is too long");
        return left + right;
    }
    static NativeText* allocate(memory::Arena* owner, std::size_t size, std::size_t room) {
        auto* allocation = memory::allocate_bytes(owner, sizeof(NativeText) + room + 1, alignof(NativeText));
        auto* data = static_cast<char*>(allocation) + sizeof(NativeText);
        data[size] = '\0';
        return ::new(allocation) NativeText{{data, size}, room, owner ? arena_owned : 0};
    }
    static void append_bytes(char*& cursor, std::string_view bytes) noexcept {
        if (!bytes.empty()) {
            std::memcpy(cursor, bytes.data(), bytes.size());
            cursor += bytes.size();
        }
    }
    std::uint64_t state() const noexcept {
        return std::atomic_ref(flags).load(std::memory_order_acquire);
    }

public:
    std::string_view view() const noexcept { return {header.data, header.size}; }
    static NativeText* create(memory::Arena* owner, std::string_view a, std::string_view b = {}, std::string_view c = {}) {
        const std::string_view parts[] = {a, b, c};
        std::size_t size = 0;
        for (auto part : parts) size = sum(size, part.size());
        auto* text = allocate(owner, size, owner ? size : std::max<std::size_t>(32, size));
        auto* cursor = const_cast<char*>(text->header.data);
        for (auto part : parts) append_bytes(cursor, part);
        return text;
    }
    static NativeText* join(memory::Arena* owner, const BrTextHeader* const* parts, std::size_t count) {
        std::size_t size = 0;
        for (std::size_t i = 0; i < count; ++i)
            if (parts[i]) size = sum(size, parts[i]->size);
        auto* text = allocate(owner, size, owner ? size : std::max<std::size_t>(32, size));
        auto* cursor = const_cast<char*>(text->header.data);
        for (std::size_t i = 0; i < count; ++i)
            if (parts[i] && parts[i]->size) append_bytes(cursor, {parts[i]->data, parts[i]->size});
        return text;
    }
    NativeText* clone(memory::Arena* owner) const { return create(owner, view()); }
    static void destroy(NativeText* value) noexcept {
        if (value && !(value->state() & arena_owned))
            memory::deallocate_bytes(value, alignof(NativeText));
    }

    std::size_t append_capacity() const noexcept {
        return state() & (exposed | arena_owned) ? 0 : capacity;
    }
    bool append_in_place(std::string_view suffix) noexcept {
        const auto room = append_capacity();
        if (!room || room < header.size || suffix.size() > room - header.size) return false;
        if (!suffix.empty()) {
            std::atomic_ref(flags).fetch_and(exposed | arena_owned, std::memory_order_relaxed);
            auto* data = const_cast<char*>(header.data);
            std::memmove(data + header.size, suffix.data(), suffix.size());
            header.size += suffix.size();
            data[header.size] = '\0';
        }
        return true;
    }
    NativeText* grow_for_append(std::string_view suffix) const {
        // Use spare room for repeated heap appends. The caller retries with the
        // exact size if rounding overflows or the larger allocation fails.
        constexpr auto largest_power = std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);
        if (!append_capacity() || header.size > largest_power || suffix.size() > largest_power - header.size) return nullptr;
        const auto size = header.size + suffix.size(), room = std::bit_ceil(size);
        if (room == size) return nullptr;
        NativeText* text;
        try { text = allocate(nullptr, size, room); }
        catch (const std::bad_alloc&) { return nullptr; }
        auto* cursor = const_cast<char*>(text->header.data);
        append_bytes(cursor, view());
        append_bytes(cursor, suffix);
        return text;
    }
    const char* expose() noexcept {
        std::atomic_ref(flags).fetch_or(exposed, std::memory_order_release);
        return header.data;
    }

    // Legacy ABI entry points still see the exact bytes, scalar counts and
    // checked errors of the original value. Their optional acceleration hints
    // can decline a fast path, including for a value created by Bolt itself.
    std::size_t length() const { return unicode::length(view()); }
    char32_t at(std::size_t index) const { return unicode::at(view(), index); }
    static constexpr std::uint64_t empty_hash = native::detail::text_hash({});
    std::uint64_t hash() const noexcept { return native::detail::text_hash(view()); }
    BrTextView scalar_view() const noexcept { return {}; }
    bool ascii_c_string() const noexcept { return false; }
    void remember_validated_length(std::size_t) noexcept {}
    bool replace_ascii_byte(std::size_t, unsigned char) noexcept { return false; }
    static NativeText* from_utf8(memory::Arena* owner, NativeText*, std::string_view bytes,
                                 std::size_t = 0, std::size_t = std::string_view::npos) {
        (void)unicode::length(bytes);
        return create(owner, bytes);
    }
};
static_assert(std::is_standard_layout_v<NativeText> && std::is_trivially_copyable_v<NativeText>);
static_assert(sizeof(NativeText) == 32 && alignof(NativeText) >= std::atomic_ref<std::uint64_t>::required_alignment);
static_assert(offsetof(NativeText, header) == 0 && offsetof(BrTextHeader, data) == 0 && offsetof(BrTextHeader, size) == 8);
static_assert(offsetof(NativeText, capacity) == 16 && offsetof(NativeText, flags) == 24);

} // namespace bolt::native_abi
