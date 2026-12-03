#pragma once
#include <bolt/Unicode.hpp>
#include <bolt/Arena.hpp>
#include <bolt/native/ABI.hpp>
#include <atomic>
#include <bit>
#include <limits>
#include <functional>
#include <memory>
#include <memory_resource>
#include <cstring>
#include <utility>

namespace bolt::native_abi {

// Each Bolt string owns its bytes. This optional read accelerator belongs to
// that same value, so moves transfer it, while String copies stay independent.
class NativeText {
    BrTextHeader header_;
    static constexpr std::size_t unknown = std::numeric_limits<std::size_t>::max();
    static constexpr std::size_t stride = 32;
    struct Index {
        std::vector<char32_t> scalars;
        std::vector<std::size_t> checkpoints;
        std::size_t count = 0;

        explicit Index(std::string_view input, std::size_t known) {
            // Dense scalar indexing is useful for normal text fields. For large
            // documents a byte checkpoint per 32 characters bounds extra storage.
            const bool dense = input.size() <= 65536;
            if (dense) scalars.reserve(known == unknown ? input.size() : known);
            else if (known != unknown) checkpoints.reserve((known - 1) / stride + 1);
            for (std::size_t pos = 0; pos < input.size(); ++count) {
                if (!dense && count % stride == 0) checkpoints.push_back(pos);
                const auto value = unicode::decode(input, pos);
                if (dense) scalars.push_back(value);
            }
        }
        char32_t at(std::string_view input, std::size_t i) const {
            if (i >= count) throw std::out_of_range(i == count ?
                "character index out of range" : "string index out of range");
            if (!scalars.empty()) return scalars[i];
            auto pos = checkpoints[i / stride];
            for (auto left = i % stride; left; --left) unicode::decode(input, pos);
            return unicode::decode(input, pos);
        }
    };

    std::atomic<bool> exposed_{false};
    mutable std::atomic<unsigned char> visits_{0};
    enum class SearchText : unsigned char { first, unchecked, ascii, general };
    mutable std::atomic<SearchText> search_text_{SearchText::first};
    const bool arena_owned_;
    const std::size_t capacity_; // Inline payload capacity. Zero for a separately allocated payload.
    bool owns_separate_bytes_ = false;
    mutable std::atomic<std::size_t> length_{unknown};
    mutable std::atomic<std::size_t> hash_{0};
    mutable std::atomic<Index*> index_{nullptr};

    // Keep a few small blocks and one bounded block for repeated document reads.
    // A live string always has independent storage, including across threads.
    static constexpr std::size_t short_capacity = 32;
    static constexpr std::size_t reuse_min = 64 * 1024, reuse_max = 1024 * 1024;
    inline static thread_local bool cache_closed_ = false;
    struct HeapBlocks {
        void* blocks[4]{};
        std::size_t count = 0;
        void* large = nullptr;
        std::size_t large_capacity = 0;
        void release_large() noexcept {
            ::operator delete(large, std::align_val_t(alignof(std::max_align_t)));
        }
        ~HeapBlocks() {
            cache_closed_ = true;
            while (count) ::operator delete(blocks[--count]);
            release_large();
        }
    };
    static HeapBlocks& heap_blocks() {
        static thread_local HeapBlocks cache;
        return cache;
    }

    // Exactly one reader wins the visits_ transition to 2. Other readers
    // retain the regular UTF-8 scan until the fully built index is published.
    Index* build_index(std::size_t known, bool keep_ascii) const {
        const auto bytes = view();
        std::unique_ptr<Index> table;
        try {
            table = std::make_unique<Index>(bytes, known);
        } catch (const std::invalid_argument&) {
            // A malformed suffix must not make a valid earlier character throw.
            return nullptr;
        } catch (const std::bad_alloc&) {
            return nullptr;
        } catch (const std::length_error&) {
            return nullptr;
        }
        length_.store(table->count, std::memory_order_relaxed);
        if (!keep_ascii && table->count == bytes.size()) return nullptr;
        auto* ready = table.release();
        index_.store(ready, std::memory_order_release);
        return ready;
    }

    // Short strings commonly consist of several small pieces. Two overlapping
    // word copies cover the range without reading or writing past its ends.
    template<class Word> static void copy_ends(char* dst, const char* src, std::size_t n) noexcept {
        Word first, last;
        std::memcpy(&first, src, sizeof(Word));
        std::memcpy(&last, src + n - sizeof(Word), sizeof(Word));
        std::memcpy(dst, &first, sizeof(Word));
        std::memcpy(dst + n - sizeof(Word), &last, sizeof(Word));
    }
    static void copy_piece(char* dst, std::string_view piece) noexcept {
        const auto n = piece.size();
        if (n > 16) std::memmove(dst, piece.data(), n);
        else if (n >= 8) copy_ends<std::uint64_t>(dst, piece.data(), n);
        else if (n >= 4) copy_ends<std::uint32_t>(dst, piece.data(), n);
        else if (n >= 2) copy_ends<std::uint16_t>(dst, piece.data(), n);
        else if (n) *dst = piece[0];
    }

    NativeText(bool arena_owned, std::string_view storage, std::size_t capacity) noexcept
        : header_{storage.data(),storage.size()}, arena_owned_(arena_owned), capacity_(capacity) {}

    static NativeText* fill(void* allocation, bool arena_owned, std::size_t capacity, std::string_view a, std::string_view b, std::string_view c = {}) {
        auto* data = reinterpret_cast<char*>(allocation) + sizeof(NativeText);
        copy_piece(data, a);
        copy_piece(data + a.size(), b);
        copy_piece(data + a.size() + b.size(), c);
        const auto size = a.size() + b.size() + c.size();
        data[size] = 0;
        return ::new(allocation) NativeText(arena_owned, {data, size}, capacity);
    }

    static void* allocate(memory::Arena* owner, std::size_t size, std::size_t& capacity) {
        capacity = size;
        if (!owner && size <= short_capacity) {
            capacity = short_capacity;
            static_assert(alignof(NativeText) <= alignof(std::max_align_t));
            auto* cache = cache_closed_ ? nullptr : &heap_blocks();
            return cache && cache->count ? cache->blocks[--cache->count] :
                ::operator new(sizeof(NativeText) + short_capacity + 1);
        }
        if (!owner && !cache_closed_ && size >= reuse_min && size <= reuse_max) {
            auto& cache = heap_blocks();
            if (cache.large && cache.large_capacity >= size) {
                capacity = cache.large_capacity;
                return std::exchange(cache.large, nullptr);
            }
        }
        return memory::allocate_bytes(owner, sizeof(NativeText) + size + 1, alignof(NativeText));
    }

public:
    std::string_view view() const noexcept { return {header_.data,header_.size}; }

    // The header and immutable UTF-8 payload share one allocation. Allocate
    // and fill it before dropping the destination, which may own either input.
    static NativeText* create(memory::Arena* owner, std::string_view a, std::string_view b = {}, std::string_view c = {}) {
        constexpr auto max_bytes = std::numeric_limits<std::size_t>::max() - sizeof(NativeText) - 1;
        if (a.size() > max_bytes || b.size() > max_bytes - a.size() || c.size() > max_bytes - a.size() - b.size())
            throw std::length_error("string is too long");
        std::size_t capacity;
        auto* allocation = allocate(owner,a.size()+b.size()+c.size(),capacity);
        return fill(allocation,owner != nullptr,capacity,a,b,c);
    }
    static NativeText* join(memory::Arena* owner,const BrTextHeader* const* parts,std::size_t count) {
        constexpr auto max_bytes = std::numeric_limits<std::size_t>::max() - sizeof(NativeText) - 1;
        std::size_t size = 0;
        for (std::size_t i = 0; i < count; ++i) {
            if (!parts[i]) continue;
            if (parts[i]->size > max_bytes - size) throw std::length_error("string is too long");
            size += parts[i]->size;
        }
        std::size_t capacity;
        auto* allocation = allocate(owner,size,capacity);
        auto* data = static_cast<char*>(allocation) + sizeof(NativeText);
        auto* cursor = data;
        for (std::size_t i = 0; i < count; ++i) {
            const auto* part = parts[i];
            if (!part || !part->size) continue;
            copy_piece(cursor,{part->data,part->size});
            cursor += part->size;
        }
        *cursor = 0;
        return ::new(allocation) NativeText(owner != nullptr,{data,size},capacity);
    }
    NativeText* clone(memory::Arena* owner) const {
        const auto bytes = view();
        auto* result = create(owner, bytes);
        if (!exposed_.load(std::memory_order_acquire)) {
            result->length_.store(length_.load(std::memory_order_relaxed), std::memory_order_relaxed);
            result->hash_.store(hash_.load(std::memory_order_relaxed), std::memory_order_relaxed);
        }
        return result;
    }
    ~NativeText() {
        delete index_.load(std::memory_order_relaxed);
        if (owns_separate_bytes_) delete[] header_.data;
    }
    static void destroy(NativeText* value) noexcept {
        if (!value) return;
        if (value->arena_owned_ || value->view().size() > short_capacity) {
            if (!cache_closed_ && !value->arena_owned_ && value->capacity_ >= reuse_min &&
                value->capacity_ <= reuse_max) {
                auto& cache = heap_blocks();
                cache.release_large();
                cache.large_capacity = value->capacity_;
                value->~NativeText();
                cache.large = value;
                return;
            }
            memory::destroy(value);
            return;
        }
        value->~NativeText();
        if (!cache_closed_) {
            auto& cache = heap_blocks();
            if (cache.count < std::size(cache.blocks)) {
                cache.blocks[cache.count++] = value;
                return;
            }
        }
        ::operator delete(value);
    }
    // The caller owns the destination and has excluded live iterators. Grow
    // heap strings geometrically so a series of appends copies O(n) bytes.
    std::size_t append_capacity() const noexcept {
        if (arena_owned_ || owns_separate_bytes_ || exposed_.load(std::memory_order_acquire)) return 0;
        return capacity_;
    }
    bool append_in_place(std::string_view suffix) noexcept {
        const auto size = header_.size, capacity = append_capacity();
        if (!capacity || suffix.size() > capacity - size) return false;
        if (!suffix.empty()) {
            auto* data = const_cast<char*>(header_.data);
            copy_piece(data+size, suffix);
            header_.size += suffix.size();
            data[header_.size] = 0;
            delete index_.load(std::memory_order_relaxed);
            index_.store(nullptr, std::memory_order_relaxed);
            visits_.store(0, std::memory_order_relaxed);
            length_.store(unknown, std::memory_order_relaxed);
            hash_.store(0, std::memory_order_relaxed);
            search_text_.store(SearchText::first, std::memory_order_relaxed);
        }
        return true;
    }

    NativeText* grow_for_append(std::string_view suffix) const {
        constexpr auto largest_power = std::size_t{1} << (std::numeric_limits<std::size_t>::digits - 1);
        const auto size = header_.size;
        if (arena_owned_ || exposed_.load(std::memory_order_acquire) || size > largest_power ||
            suffix.size() > largest_power - size) return nullptr;
        const auto joined = size + suffix.size();
        const auto capacity = std::bit_ceil(joined);
        if (capacity == joined) return nullptr;
        void* allocation;
        try {
            allocation = memory::allocate_bytes(nullptr, sizeof(NativeText) + capacity + 1, alignof(NativeText));
        } catch (const std::bad_alloc&) {
            return nullptr; // The exact-size allocation can still succeed.
        }
        return fill(allocation, false, capacity, view(), suffix);
    }

    const char* expose() noexcept {
        // NativeString.Bytes returns a mutable raw pointer for the remaining
        // lifetime. Further writes through it are invisible to the runtime.
        exposed_.store(true, std::memory_order_release);
        return header_.data;
    }
    // A validated ASCII string without embedded NUL has identical byte and
    // scalar offsets, so repeated searches can use the platform's strstr.
    bool ascii_c_string() const noexcept {
        const auto bytes = view();
        if (bytes.size() < 128 || exposed_.load(std::memory_order_acquire)) return false;
        const auto state = search_text_.load(std::memory_order_relaxed);
        if (state == SearchText::ascii || state == SearchText::general) return state == SearchText::ascii;
        if (state == SearchText::first) {
            search_text_.store(SearchText::unchecked,std::memory_order_relaxed);
            return false;
        }
        std::size_t i = 0;
        while (bytes.size()-i >= 8 && unicode::eight_ascii(bytes.data()+i)) i += 8;
        while (i < bytes.size() && static_cast<unsigned char>(bytes[i]) < 128) ++i;
        const bool ascii = i == bytes.size() && !std::memchr(bytes.data(),0,bytes.size());
        search_text_.store(ascii ? SearchText::ascii : SearchText::general,std::memory_order_relaxed);
        return ascii;
    }
    std::size_t hash() const noexcept {
        const auto bytes = view();
        if (exposed_.load(std::memory_order_acquire)) return std::hash<std::string_view>{}(bytes);
        if (const auto cached = hash_.load(std::memory_order_relaxed)) return cached;
        const auto value = std::hash<std::string_view>{}(bytes);
        // Zero is a valid hash. Recomputing it keeps every hash bit intact.
        hash_.store(value, std::memory_order_relaxed);
        return value;
    }
    void remember_validated_length(std::size_t count) noexcept {
        length_.store(count, std::memory_order_relaxed);
    }
    // Substituting one ASCII byte for another preserves UTF-8 validity and
    // scalar count. An exposed string can be modified outside the runtime.
private:
    static bool equal_block(const char* a, const char* b) noexcept {
#if BOLT_HAS_UTF8_BLOCKS
        auto difference = [&](std::size_t offset) {
            return bolt_utf8_different(bolt_utf8_load_block(a+offset), bolt_utf8_load_block(b+offset));
        };
        const auto first = bolt_utf8_either(difference(0), difference(16));
        const auto last = bolt_utf8_either(difference(32), difference(48));
        const auto combined = bolt_utf8_either(first,last);
#if defined(__SSE2__) || defined(_M_X64)
        return _mm_movemask_epi8(_mm_cmpeq_epi8(combined, _mm_setzero_si128())) == 0xffff;
#else
        return vmaxvq_u8(combined) == 0;
#endif
#else
        return std::memcmp(a,b,64) == 0;
#endif
    }
    bool validated_length_after_ascii_edits(std::string_view bytes, std::size_t& count,
                                            std::size_t& first, std::size_t& end) const noexcept {
        const auto old = view();
        if (old.size() != bytes.size() || exposed_.load(std::memory_order_acquire) ||
            (bytes.size() < 64 && first == 0 && end == bytes.size()))
            return false;
        count = length_.load(std::memory_order_relaxed);
        if (count == unknown) return false;
        // Equal outer blocks preserve both the bytes and their UTF-8 boundaries.
        // Only the intervening span needs validation and, on reuse, a copy.
        constexpr std::size_t block = 64;
        while (end - first >= block && equal_block(old.data()+first, bytes.data()+first))
            first += block;
        while (end - first >= block && equal_block(old.data()+end-block, bytes.data()+end-block))
            end -= block;
        std::size_t i = first;
#if BOLT_HAS_UTF8_BLOCKS
        for (; end - i >= 16; i += 16) {
            const auto a = bolt_utf8_load_block(old.data() + i);
            const auto b = bolt_utf8_load_block(bytes.data() + i);
            const auto same = bolt_utf8_eq(bolt_utf8_different(a,b), 0);
            if (bolt_utf8_high_bit(bolt_utf8_without(bolt_utf8_either(a,b), same))) return false;
        }
#endif
        for (; i < end; ++i) {
            const auto a = static_cast<unsigned char>(old[i]);
            const auto b = static_cast<unsigned char>(bytes[i]);
            if (a != b && (a | b) >= 128) return false;
        }
        return true;
    }
public:
    // The caller owns this heap value and has excluded outstanding iterators.
    // A compiler-proven one-byte update to a validated string preserves its
    // scalar count when both bytes are ASCII. Copies own separate payloads.
    bool replace_ascii_byte(std::size_t first, unsigned char next) noexcept {
        if (arena_owned_ || first >= header_.size || exposed_.load(std::memory_order_acquire) ||
            length_.load(std::memory_order_relaxed) == unknown) return false;
        const auto old = static_cast<unsigned char>(header_.data[first]);
        if ((old | next) >= 128) return false;
        if (old != next) {
            const_cast<char*>(header_.data)[first] = static_cast<char>(next);
            if (!old || !next) search_text_.store(SearchText::unchecked,std::memory_order_relaxed);
            hash_.store(0,std::memory_order_relaxed);
            delete index_.exchange(nullptr,std::memory_order_relaxed);
            visits_.store(0,std::memory_order_relaxed);
        }
        return true;
    }

    // Repeated large heap-string replacements can transfer the payload to a
    // fresh header. Iterators observe a new identity and caches start empty.
    // Arena accounting and borrowed native pointers retain the normal copy path.
    static NativeText* from_utf8(memory::Arena* owner, NativeText* previous, std::string_view bytes,
                                 std::size_t first = 0, std::size_t end = std::string_view::npos) {
        // With no proven snapshot/write interval, compare the complete input.
        if (end > bytes.size() || first > end) { first = 0; end = bytes.size(); }
        std::size_t count = 0;
        const bool ascii_edits = previous && previous->validated_length_after_ascii_edits(bytes, count, first, end);
        if (!ascii_edits) count = unicode::length(bytes);
        NativeText* result;
        if (!owner && ascii_edits && !previous->arena_owned_ && bytes.size() >= 4096) {
            std::unique_ptr<char[]> fresh;
            char* data;
            if (previous->owns_separate_bytes_) {
                data = const_cast<char*>(previous->header_.data);
            } else {
                fresh = std::make_unique_for_overwrite<char[]>(bytes.size()+1);
                data = fresh.get();
                first = 0;
                end = bytes.size();
                data[end] = 0;
            }
            // Finish every fallible operation before touching the old value.
            auto* header = memory::allocate_bytes(nullptr, sizeof(NativeText), alignof(NativeText));
            result = ::new(header) NativeText(false, {data,bytes.size()},0);
            if (end != first) std::memcpy(data+first, bytes.data()+first, end-first);
            previous->owns_separate_bytes_ = false;
            result->owns_separate_bytes_ = true;
            fresh.release();
        } else {
            result = create(owner, bytes);
        }
        result->remember_validated_length(count);
        return result;
    }
    std::size_t length() const {
        const auto bytes = view();
        if (exposed_.load(std::memory_order_acquire)) return unicode::length(bytes);
        const auto cached = length_.load(std::memory_order_relaxed);
        if (cached != unknown) return cached;
        const auto n = unicode::length(bytes);
        length_.store(n, std::memory_order_relaxed);
        return n;
    }
    BrTextView scalar_view() const {
        const auto bytes = view();
        if (arena_owned_ || bytes.size() < 96 || bytes.size() > 65536 || exposed_.load(std::memory_order_acquire)) return {};
        auto* table = index_.load(std::memory_order_acquire);
        if (!table && visits_.exchange(2, std::memory_order_relaxed) < 2)
            table = build_index(length_.load(std::memory_order_relaxed), true);
        if (!table || table->scalars.empty()) return {};
        return {table->scalars.data(), table->count};
    }
    char32_t at(std::size_t i) const {
        const auto bytes = view();
        if (exposed_.load(std::memory_order_acquire)) return unicode::at(bytes, i);
        const auto n = length_.load(std::memory_order_relaxed);
        if (n == bytes.size() && i < n) return static_cast<unsigned char>(bytes[i]);
        if (auto* table = index_.load(std::memory_order_acquire)) return table->at(bytes, i);
        // A single lookup, short prefix, or arena-bound string should not pay
        // for a heap index. The arena's explicitly specified budget remains in control.
        if (bytes.size() >= 96 && i >= 32 && i >= bytes.size() / 64 && i < bytes.size() &&
            !arena_owned_) {
            auto prior = visits_.load(std::memory_order_relaxed);
            if (prior < 2 && visits_.compare_exchange_strong(prior, prior + 1, std::memory_order_relaxed) && prior == 1) {
                if (const auto* ready = build_index(n, false)) return ready->at(bytes, i);
            }
        }
        return unicode::at(bytes, i);
    }
};
// A standard-layout object and its first member are pointer-interconvertible.
static_assert(std::is_standard_layout_v<NativeText>);
}
