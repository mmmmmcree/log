#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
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

// UTF-8 leading-ones bit-hack: countl_one(lead_byte) directly gives sequence length (2..4) for multi-byte lead bytes,
// and (0x7Fu >> len) yields the lead byte's payload mask (0x1F, 0x0F, 0x07). ASCII and invalid/continuation bytes return 1.
constexpr std::size_t utf8_lead_length(std::uint8_t lead_byte) noexcept
{
    const int leading_ones = std::countl_one(lead_byte);
    if (leading_ones >= 2 and leading_ones <= static_cast<int>(k_utf8_max_sequence_bytes)) {
        return static_cast<std::size_t>(leading_ones);
    }
    return 1u;
}

// Return the longest prefix length of text that does not end with a truncated trailing UTF-8 sequence.
constexpr std::size_t utf8_trimmed_length(std::string_view text) noexcept
{
    std::size_t pos = text.size();
    std::size_t continuation_count = 0u;
    while (pos > 0u and continuation_count < k_utf8_max_sequence_bytes) {
        const auto byte = static_cast<std::uint8_t>(text[pos - 1u]);
        if (is_utf8_continuation(byte)) {
            --pos;
            ++continuation_count;
            continue;
        }
        if (continuation_count + 1u < utf8_lead_length(byte)) { return pos - 1u; }
        return text.size();
    }
    if (continuation_count > 0u and pos == 0u) { return 0u; }
    return text.size();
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
    void pushBack(char ch) noexcept
    {
        if (m_size < m_capacity) { m_data_p[m_size++] = ch; }
        else { m_truncated = true; }
    }
    void append(std::string_view text) noexcept
    {
        if (text.empty()) { return; }
        const std::size_t available = m_capacity - m_size;
        if (text.size() <= available) {
            std::ranges::copy(text, m_data_p + m_size);
            m_size += text.size();
            return;
        }
        if (available > 0u) {
            std::ranges::copy_n(text.data(), available, m_data_p + m_size);
            m_size += available;
        }
        m_truncated = true;
    }
    void appendRepeat(char ch, std::size_t count) noexcept
    {
        const std::size_t available = m_capacity - m_size;
        const std::size_t write_count = std::min(count, available);
        std::ranges::fill_n(m_data_p + m_size, write_count, ch);
        m_size += write_count;
        m_truncated = m_truncated or (count > available);
    }
    void appendUint(std::uint64_t value, std::size_t min_width = 0, char pad_char = '0') noexcept
    {
        constexpr std::size_t k_max_uint64_digits = 24u;
        constexpr std::uint64_t k_decimal_base = 10u;
        std::array<char, k_max_uint64_digits> digits {};
        std::size_t digit_count = 0u;
        do {
            digits[digit_count++] = static_cast<char>('0' + (value % k_decimal_base));
            value /= k_decimal_base;
        } while (value != 0u and digit_count < digits.size());
        if (digit_count < min_width) { this->appendRepeat(pad_char, min_width - digit_count); }
        while (digit_count > 0u) { this->pushBack(digits[--digit_count]); }
    }
    // Walk back past any incomplete trailing UTF-8 sequence after truncation.
    void trimToUtf8Boundary() noexcept
    {
        if (not m_truncated or m_size == 0u) { return; }
        m_size = utf8_trimmed_length(this->view());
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

class BoundedWriterIterator
{
public:
    using difference_type = std::ptrdiff_t;
    using value_type = void;
    using pointer = void;
    using reference = void;
    using iterator_category = std::output_iterator_tag;
public:
    explicit BoundedWriterIterator(BoundedWriter & writer) noexcept : m_writer_p(std::addressof(writer)) {}
public:
    BoundedWriterIterator & operator*() noexcept { return *this; }
    BoundedWriterIterator & operator++() noexcept { return *this; }
    BoundedWriterIterator operator++(int) noexcept { return *this; }
    BoundedWriterIterator & operator=(char ch) noexcept
    {
        m_writer_p->pushBack(ch);
        return *this;
    }
private:
    BoundedWriter * m_writer_p;
};

static_assert(std::output_iterator<BoundedWriterIterator, char>);

} // namespace lcf::log::details
