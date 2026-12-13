#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <span>
#include <string_view>

namespace lcf::log::details {

inline constexpr std::uint8_t k_utf8_cont_mask = 0xC0u;
inline constexpr std::uint8_t k_utf8_cont_prefix = 0x80u;
inline constexpr std::size_t k_utf8_max_sequence_bytes = 4u;

constexpr bool is_utf8_continuation(std::uint8_t byte) noexcept
{
    return (byte & k_utf8_cont_mask) == k_utf8_cont_prefix;
}

// UTF-8 leading-ones bit-hack: countl_one(b0) directly gives sequence length (2..4) for multi-byte lead bytes,
// and (0x7Fu >> len) yields the lead byte's payload mask (0x1F, 0x0F, 0x07). ASCII and invalid/continuation bytes return 1.
constexpr std::size_t utf8_lead_length(std::uint8_t b0) noexcept
{
    const int ones = std::countl_one(b0);
    return (ones >= 2 and ones <= static_cast<int>(k_utf8_max_sequence_bytes)) ? static_cast<std::size_t>(ones) : 1u;
}

class BoundedWriter
{
public:
    BoundedWriter() noexcept = default;
    explicit BoundedWriter(std::span<char> storage) noexcept : m_data_p(storage.data()), m_capacity(storage.size()) {}
    BoundedWriter(char * data_p, std::size_t capacity) noexcept : m_data_p(data_p), m_capacity(capacity) {}
public:
    void reset() noexcept
    {
        m_size = 0;
        m_truncated = false;
    }
    void push_back(char ch) noexcept
    {
        if (m_size < m_capacity) { m_data_p[m_size++] = ch; }
        else { m_truncated = true; }
    }
    void append(std::string_view sv) noexcept
    {
        if (sv.empty()) { return; }
        const std::size_t avail = m_capacity - m_size;
        if (sv.size() <= avail) {
            std::ranges::copy(sv, m_data_p + m_size);
            m_size += sv.size();
            return;
        }
        if (avail > 0u) {
            std::ranges::copy_n(sv.data(), avail, m_data_p + m_size);
            m_size += avail;
        }
        m_truncated = true;
    }
    void appendRepeat(char ch, std::size_t count) noexcept
    {
        const std::size_t avail = m_capacity - m_size;
        const std::size_t to_write = std::min(count, avail);
        std::ranges::fill_n(m_data_p + m_size, to_write, ch);
        m_size += to_write;
        m_truncated = m_truncated or (count > avail);
    }
    void appendUint(std::uint64_t value, std::size_t min_width = 0, char pad = '0') noexcept
    {
        constexpr std::size_t k_max_uint64_digits = 24u;
        constexpr std::uint64_t k_decimal_base = 10u;
        std::array<char, k_max_uint64_digits> digits {};
        std::size_t n = 0u;
        do {
            digits[n++] = static_cast<char>('0' + (value % k_decimal_base));
            value /= k_decimal_base;
        } while (value != 0u and n < digits.size());
        if (n < min_width) { this->appendRepeat(pad, min_width - n); }
        while (n > 0u) { this->push_back(digits[--n]); }
    }
    // Walk back past any incomplete trailing UTF-8 sequence after truncation.
    void trimToUtf8Boundary() noexcept
    {
        if (not m_truncated or m_size == 0u) { return; }
        std::size_t pos = m_size;
        std::size_t cont = 0u;
        while (pos > 0u and cont < k_utf8_max_sequence_bytes) {
            const auto byte = static_cast<std::uint8_t>(m_data_p[pos - 1u]);
            if (is_utf8_continuation(byte)) {
                --pos;
                ++cont;
                continue;
            }
            if (cont + 1u < utf8_lead_length(byte)) { m_size = pos - 1u; }
            return;
        }
        if (cont > 0u and pos == 0u) { m_size = 0u; }
    }
public:
    std::string_view view() const noexcept { return {m_data_p, m_size}; }
    std::size_t size() const noexcept { return m_size; }
    bool isEmpty() const noexcept { return m_size == 0u; }
    bool isTruncated() const noexcept { return m_truncated; }
private:
    char * m_data_p = nullptr;
    std::size_t m_capacity = 0;
    std::size_t m_size = 0;
    bool m_truncated = false;
};

class BoundedWriterIter
{
public:
    using difference_type = std::ptrdiff_t;
    using value_type = void;
    using pointer = void;
    using reference = void;
    using iterator_category = std::output_iterator_tag;
public:
    BoundedWriterIter() noexcept = default;
    explicit BoundedWriterIter(BoundedWriter * writer_p) noexcept : m_writer_p(writer_p) {}
public:
    BoundedWriterIter & operator*() noexcept { return *this; }
    BoundedWriterIter & operator++() noexcept { return *this; }
    BoundedWriterIter operator++(int) noexcept { return *this; }
    BoundedWriterIter & operator=(char ch) noexcept
    {
        if (m_writer_p) { m_writer_p->push_back(ch); }
        return *this;
    }
private:
    BoundedWriter * m_writer_p = nullptr;
};

static_assert(std::output_iterator<BoundedWriterIter, char>);

} // namespace lcf::log::details
