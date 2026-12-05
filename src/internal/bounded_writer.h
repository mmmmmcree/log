#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <string_view>

namespace lcf::log::details {

class BoundedWriter
{
public:
    BoundedWriter() noexcept = default;
    explicit BoundedWriter(std::span<char> storage) noexcept :
        m_data_p(storage.data()), m_capacity(storage.size()) {}
    BoundedWriter(char * data_p, std::size_t capacity) noexcept :
        m_data_p(data_p), m_capacity(capacity) {}
public:
    void reset() noexcept
    {
        m_size = 0;
        m_truncated = false;
    }

    void push_back(char ch) noexcept
    {
        if (m_size < m_capacity) {
            m_data_p[m_size++] = ch;
        } else {
            m_truncated = true;
        }
    }

    void append(std::string_view sv) noexcept
    {
        if (sv.empty()) { return; }
        const std::size_t avail = m_capacity - m_size;
        if (sv.size() <= avail) {
            std::memcpy(m_data_p + m_size, sv.data(), sv.size());
            m_size += sv.size();
        } else {
            if (avail > 0) {
                std::memcpy(m_data_p + m_size, sv.data(), avail);
                m_size += avail;
            }
            m_truncated = true;
        }
    }

    void appendRepeat(char ch, std::size_t count) noexcept
    {
        for (std::size_t i = 0; i < count; ++i) { this->push_back(ch); }
    }

    void appendUint(std::uint64_t value, std::size_t min_width = 0, char pad = '0') noexcept
    {
        char digits[24];
        std::size_t n = 0;
        do {
            digits[n++] = static_cast<char>('0' + (value % 10u));
            value /= 10u;
        } while (value != 0 and n < sizeof(digits));

        if (n < min_width) { this->appendRepeat(pad, min_width - n); }
        while (n > 0) { this->push_back(digits[--n]); }
    }

    // If truncated mid-UTF-8 codepoint, walk back to the start of the incomplete sequence.
    void trimToUtf8Boundary() noexcept
    {
        if (not m_truncated or m_size == 0) { return; }
        std::size_t pos = m_size;
        std::size_t cont = 0;
        while (pos > 0 and cont < 4) {
            const auto byte = static_cast<unsigned char>(m_data_p[pos - 1]);
            if ((byte & 0xC0u) == 0x80u) {
                --pos;
                ++cont;
                continue;
            }
            std::size_t expected = 1;
            if ((byte & 0x80u) == 0u) { expected = 1; }
            else if ((byte & 0xE0u) == 0xC0u) { expected = 2; }
            else if ((byte & 0xF0u) == 0xE0u) { expected = 3; }
            else if ((byte & 0xF8u) == 0xF0u) { expected = 4; }
            if (cont + 1 < expected) {
                m_size = pos - 1;
            }
            return;
        }
        if (cont > 0 and pos == 0) { m_size = 0; }
    }
public:
    std::string_view view() const noexcept { return {m_data_p, m_size}; }
    char * data() noexcept { return m_data_p; }
    std::size_t size() const noexcept { return m_size; }
    std::size_t capacity() const noexcept { return m_capacity; }
    std::size_t remaining() const noexcept { return m_capacity - m_size; }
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
