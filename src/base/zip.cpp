// ORION App Tester - Unpacking ZIP files.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later

#include "base/zip.hpp"

#include "base/text.hpp"

#include <algorithm>
#include <array>
#include <cstring>

namespace tester
{
namespace
{

template <typename T> T value_at(std::string_view bytes, std::uint64_t offset)
{
    T value{};
    if (offset <= bytes.size() && bytes.size() - offset >= sizeof(T))
        std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

bool safe_name(const std::string &name)
{
    if (name.empty() || name.front() == '/' || contains(name, ":") ||
        name.find('\0') != std::string::npos)
        return false;
    for (const std::string &part : split(name, '/'))
        // Windows leaves out dots and spaces at a name's end, so ".. " would lead up as well.
        if (part.size() > 1 && part.find_first_not_of(". ") == std::string::npos)
            return false;
    return true;
}

std::uint32_t crc_of(std::uint32_t crc, const char *bytes, std::size_t size)
{
    static const std::array<std::uint32_t, 256> kTable = []
    {
        std::array<std::uint32_t, 256> table{};
        for (std::uint32_t i = 0; i < 256; ++i)
        {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit)
                value = (value & 1) != 0 ? (value >> 1) ^ 0xEDB88320u : value >> 1;
            table[i] = value;
        }
        return table;
    }();
    crc = ~crc;
    for (std::size_t i = 0; i < size; ++i)
        crc = kTable[(crc ^ static_cast<std::uint8_t>(bytes[i])) & 0xFF] ^ (crc >> 8);
    return ~crc;
}

// Deflate (RFC 1951), read and written in pieces.
class Inflate
{
  public:
    using More = std::function<std::size_t(char *bytes, std::size_t size)>; // 0: no more

    Inflate(More more, const Zip::Take &take, std::uint64_t most)
        : more_(std::move(more)), take_(take), most_(most)
    {
    }

    bool run()
    {
        while (true)
        {
            const bool last = bits(1) != 0;
            const std::uint32_t kind = bits(2);
            if (!good_ || (kind == 0   ? !stored()
                           : kind == 1 ? !fixed()
                           : kind == 2 ? !dynamic()
                                       : true))
                return false;
            if (last)
                return flush();
        }
    }

  private:
    static constexpr std::size_t kWindow = 65536; // twice as far as a copy reaches back
    static constexpr int kFast = 10;

    struct Codes
    {
        std::array<std::uint16_t, 16> count{};
        std::array<std::uint16_t, 288> symbol{};
        std::array<std::uint16_t, 1u << kFast> fast{}; // symbol and, above it, its length
    };

    void fill()
    {
        while (held_ <= 56)
        {
            if (in_at_ == in_size_)
            {
                in_size_ = ended_ ? 0 : more_(in_.data(), in_.size());
                in_at_ = 0;
                ended_ = in_size_ == 0;
                if (ended_)
                    return;
            }
            hold_ |= std::uint64_t{static_cast<std::uint8_t>(in_[in_at_++])} << held_;
            held_ += 8;
        }
    }

    void drop(int count)
    {
        good_ = good_ && count <= held_;
        hold_ >>= count;
        held_ = std::max(held_ - count, 0);
    }

    std::uint32_t bits(int count)
    {
        if (held_ < count)
            fill();
        const auto value = static_cast<std::uint32_t>(hold_ & ((std::uint64_t{1} << count) - 1));
        drop(count);
        return value;
    }

    // False for lengths that are more than there can be.
    static bool build(const std::uint8_t *lengths, std::size_t size, Codes *codes)
    {
        *codes = {};
        for (std::size_t i = 0; i < size; ++i)
            ++codes->count[lengths[i]];
        codes->count[0] = 0;
        int left = 1;
        std::array<std::uint16_t, 16> place{};
        std::array<std::uint32_t, 16> next{};
        for (std::size_t length = 1; length < 16; ++length)
        {
            left = left * 2 - codes->count[length];
            if (left < 0)
                return false;
            place[length] =
                static_cast<std::uint16_t>(place[length - 1] + codes->count[length - 1]);
            next[length] = (next[length - 1] + codes->count[length - 1]) << 1;
        }
        for (std::size_t i = 0; i < size; ++i)
        {
            const std::size_t length = lengths[i];
            if (length == 0)
                continue;
            codes->symbol[place[length]++] = static_cast<std::uint16_t>(i);
            const std::uint32_t code = next[length]++;
            if (length > kFast)
                continue;
            std::uint32_t turned = 0; // codes come with their first bit lowest
            for (std::size_t bit = 0; bit < length; ++bit)
                turned |= ((code >> bit) & 1) << (length - 1 - bit);
            for (std::uint32_t at = turned; at < codes->fast.size(); at += 1u << length)
                codes->fast[at] = static_cast<std::uint16_t>(i | (length << 9));
        }
        return true;
    }

    // A symbol, or -1.
    int decode(const Codes &codes)
    {
        if (held_ < 15)
            fill();
        if (const std::uint16_t fast = codes.fast[hold_ & ((1u << kFast) - 1)]; fast != 0)
        {
            drop(fast >> 9);
            return good_ ? fast & 511 : -1;
        }
        int code = 0;
        int first = 0;
        int index = 0;
        for (int length = 1; length < 16; ++length)
        {
            code |= static_cast<int>((hold_ >> (length - 1)) & 1);
            const int count = codes.count[static_cast<std::size_t>(length)];
            if (code - count < first)
            {
                drop(length);
                return good_ ? codes.symbol[static_cast<std::size_t>(index + code - first)] : -1;
            }
            index += count;
            first = (first + count) << 1;
            code <<= 1;
        }
        return -1;
    }

    bool put(char byte)
    {
        if (written_ == most_)
            return false; // more than the file said
        out_[written_ % kWindow] = byte;
        ++written_;
        return written_ % kWindow != 0 || take_(out_.data(), kWindow);
    }

    bool flush()
    {
        const std::size_t rest = written_ % kWindow;
        return rest == 0 || take_(out_.data(), rest);
    }

    bool stored()
    {
        drop(held_ % 8);
        const std::uint32_t size = bits(16);
        if (bits(16) != (size ^ 0xFFFF) || !good_)
            return false;
        for (std::uint32_t i = 0; i < size; ++i)
            if (const auto byte = static_cast<char>(bits(8)); !good_ || !put(byte))
                return false;
        return true;
    }

    bool fixed()
    {
        std::array<std::uint8_t, 288> lengths{};
        for (std::size_t i = 0; i < lengths.size(); ++i)
            lengths[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
        std::array<std::uint8_t, 30> distances{};
        distances.fill(5);
        return build(lengths.data(), lengths.size(), &letters_) &&
               build(distances.data(), distances.size(), &distances_) && content();
    }

    bool dynamic()
    {
        static constexpr std::array<std::uint8_t, 19> kOrder = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                                                11, 4,  12, 3, 13, 2, 14, 1, 15};
        const std::size_t letters = bits(5) + 257;
        const std::size_t distances = bits(5) + 1;
        const std::size_t count = bits(4) + 4;
        if (!good_ || letters > 286 || distances > 30)
            return false;
        std::array<std::uint8_t, 320> lengths{};
        for (std::size_t i = 0; i < count; ++i)
            lengths[kOrder[i]] = static_cast<std::uint8_t>(bits(3));
        if (!good_ || !build(lengths.data(), 19, &letters_))
            return false;
        lengths.fill(0);
        for (std::size_t at = 0; at < letters + distances;)
        {
            const int symbol = decode(letters_);
            if (symbol < 0)
                return false;
            if (symbol < 16)
            {
                lengths[at++] = static_cast<std::uint8_t>(symbol);
                continue;
            }
            if (symbol == 16 && at == 0)
                return false;
            const std::uint8_t again = symbol == 16 ? lengths[at - 1] : std::uint8_t{0};
            const std::size_t times = symbol == 16   ? 3 + bits(2)
                                      : symbol == 17 ? 3 + bits(3)
                                                     : 11 + bits(7);
            if (!good_ || at + times > letters + distances)
                return false;
            for (std::size_t i = 0; i < times; ++i)
                lengths[at++] = again;
        }
        return build(lengths.data(), letters, &letters_) &&
               build(lengths.data() + letters, distances, &distances_) && content();
    }

    bool content()
    {
        static constexpr std::array<std::uint16_t, 29> kLength = {
            3,  4,  5,  6,  7,  8,  9,  10, 11,  13,  15,  17,  19,  23, 27,
            31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
        static constexpr std::array<std::uint8_t, 29> kLengthBits = {
            0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
        static constexpr std::array<std::uint16_t, 30> kDistance = {
            1,   2,   3,   4,   5,   7,    9,    13,   17,   25,   33,   49,   65,    97,    129,
            193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
        while (true)
        {
            const int symbol = decode(letters_);
            if (symbol < 0)
                return false;
            if (symbol == 256)
                return true;
            if (symbol < 256)
            {
                if (!put(static_cast<char>(symbol)))
                    return false;
                continue;
            }
            const auto kind = static_cast<std::size_t>(symbol - 257);
            if (kind >= kLength.size())
                return false;
            const std::uint32_t length = kLength[kind] + bits(kLengthBits[kind]);
            const int far = decode(distances_);
            if (far < 0 || far >= 30)
                return false;
            const std::uint32_t distance =
                kDistance[static_cast<std::size_t>(far)] + bits(far < 4 ? 0 : far / 2 - 1);
            if (!good_ || distance > written_)
                return false;
            for (std::uint32_t i = 0; i < length; ++i)
                if (!put(out_[(written_ - distance) % kWindow]))
                    return false;
        }
    }

    More more_;
    const Zip::Take &take_;
    std::uint64_t most_;
    std::uint64_t written_ = 0;
    std::uint64_t hold_ = 0;
    int held_ = 0; // bits in hold_
    bool good_ = true;
    bool ended_ = false;
    std::size_t in_at_ = 0;
    std::size_t in_size_ = 0;
    std::vector<char> in_ = std::vector<char>(kWindow);
    std::vector<char> out_ = std::vector<char>(kWindow);
    Codes letters_;
    Codes distances_;
};

} // namespace

bool Zip::open(const fs::path &file, std::string *error)
{
    file_ = std::ifstream(file, std::ios::binary);
    std::error_code code;
    size_ = fs::file_size(file, code);
    if (!file_ || code)
    {
        *error = "cannot read " + text_of(file);
        return false;
    }
    return list(error);
}

bool Zip::open_bytes(std::string_view bytes, std::string *error)
{
    memory_ = bytes;
    size_ = bytes.size();
    return list(error);
}

bool Zip::bytes_at(std::uint64_t at, char *out, std::size_t size)
{
    if (at > size_ || size > size_ - at)
        return false;
    if (!file_.is_open())
    {
        std::copy_n(memory_.data() + at, size, out);
        return true;
    }
    file_.clear();
    file_.seekg(static_cast<std::streamoff>(at));
    file_.read(out, static_cast<std::streamsize>(size));
    return static_cast<std::size_t>(file_.gcount()) == size;
}

bool Zip::list(std::string *error)
{
    const auto fail = [&](std::string why)
    {
        *error = std::move(why);
        return false;
    };
    entries_.clear();
    // The list of contents is found from the end, after which only a comment may follow.
    std::string tail(static_cast<std::size_t>(std::min<std::uint64_t>(size_, 65536 + 22)), '\0');
    const std::uint64_t tail_at = size_ - tail.size();
    const std::size_t end =
        bytes_at(tail_at, tail.data(), tail.size()) ? tail.rfind("PK\x05\x06") : std::string::npos;
    if (end == std::string::npos || tail.size() - end < 22)
        return fail("this is not a ZIP file, or it is cut short");
    std::uint64_t count = value_at<std::uint16_t>(tail, end + 10);
    std::uint64_t list_size = value_at<std::uint32_t>(tail, end + 12);
    std::uint64_t list_at = value_at<std::uint32_t>(tail, end + 16);
    // One over 4 GB, or with very many files, has the real numbers in a second place.
    if (end >= 20 && value_at<std::uint32_t>(tail, end - 20) == 0x07064b50)
    {
        std::string large(56, '\0');
        if (!bytes_at(value_at<std::uint64_t>(tail, end - 12), large.data(), large.size()) ||
            value_at<std::uint32_t>(large, 0) != 0x06064b50)
            return fail("the ZIP file's list of contents is damaged");
        count = value_at<std::uint64_t>(large, 32);
        list_size = value_at<std::uint64_t>(large, 40);
        list_at = value_at<std::uint64_t>(large, 48);
    }
    constexpr std::uint64_t kMostList = 256u << 20;
    if (list_at > size_ || list_size > size_ - list_at || list_size > kMostList ||
        count > list_size / 46)
        return fail("the ZIP file's list of contents is damaged");
    std::string list(static_cast<std::size_t>(list_size), '\0');
    if (!bytes_at(list_at, list.data(), list.size()))
        return fail("the ZIP file cannot be read");
    std::uint64_t at = 0;
    for (std::uint64_t i = 0; i < count; ++i)
    {
        const std::uint64_t name_size = value_at<std::uint16_t>(list, at + 28);
        const std::uint64_t extra_size = value_at<std::uint16_t>(list, at + 30);
        if (value_at<std::uint32_t>(list, at) != 0x02014b50 ||
            at + 46 + name_size + extra_size > list.size())
            return fail("the ZIP file's list of contents is damaged");
        ZipEntry entry;
        entry.secret = (value_at<std::uint16_t>(list, at + 8) & 1) != 0;
        entry.method = value_at<std::uint16_t>(list, at + 10);
        entry.crc = value_at<std::uint32_t>(list, at + 16);
        entry.packed = value_at<std::uint32_t>(list, at + 20);
        entry.size = value_at<std::uint32_t>(list, at + 24);
        entry.header = value_at<std::uint32_t>(list, at + 42);
        // Some programs on Windows write names with its own separator.
        entry.name = replace_all(list.substr(at + 46, name_size), "\\", "/");
        if (!safe_name(entry.name))
            return fail("the ZIP file holds a name that leads out of its folder: " + entry.name);
        const std::uint64_t extra_end = at + 46 + name_size + extra_size;
        for (std::uint64_t part = at + 46 + name_size; part + 4 <= extra_end;)
        {
            const std::uint64_t part_end = part + 4 + value_at<std::uint16_t>(list, part + 2);
            if (value_at<std::uint16_t>(list, part) == 1 && part_end <= extra_end)
            {
                std::uint64_t next = part + 4;
                for (std::uint64_t *value : {&entry.size, &entry.packed, &entry.header})
                    if (*value == 0xFFFFFFFF && next + 8 <= part_end)
                    {
                        *value = value_at<std::uint64_t>(list, next);
                        next += 8;
                    }
            }
            part = part_end;
        }
        if (entry.header > size_ || entry.packed > size_ - entry.header)
            return fail("the ZIP file is cut short at " + entry.name);
        at = extra_end + value_at<std::uint16_t>(list, at + 32);
        entries_.push_back(std::move(entry));
    }
    return true;
}

bool Zip::read(const ZipEntry &entry, const Take &take, std::string *error)
{
    const auto fail = [&](const char *why)
    {
        if (error->empty())
            *error = entry.name + why;
        return false;
    };
    error->clear();
    if (entry.secret)
        return fail(" needs a password");
    std::string header(30, '\0');
    if (!bytes_at(entry.header, header.data(), header.size()) ||
        value_at<std::uint32_t>(header, 0) != 0x04034b50)
        return fail(" is damaged in the ZIP file");
    std::uint64_t at = entry.header + 30 + value_at<std::uint16_t>(header, 26) +
                       value_at<std::uint16_t>(header, 28);
    std::uint64_t left = entry.packed;
    const auto more = [&](char *bytes, std::size_t size) -> std::size_t
    {
        const auto now = static_cast<std::size_t>(std::min<std::uint64_t>(left, size));
        if (now == 0 || !bytes_at(at, bytes, now))
            return 0;
        at += now;
        left -= now;
        return now;
    };
    std::uint32_t crc = 0;
    std::uint64_t size = 0;
    const Take counted = [&](const char *bytes, std::size_t count)
    {
        crc = crc_of(crc, bytes, count);
        size += count;
        return take(bytes, count);
    };
    if (entry.method == 0)
    {
        std::vector<char> piece(65536);
        while (const std::size_t now = more(piece.data(), piece.size()))
            if (!counted(piece.data(), now))
                return fail(" cannot be unpacked");
    }
    else if (entry.method == 8)
    {
        if (!Inflate(more, counted, entry.size).run())
            return fail(" is damaged in the ZIP file");
    }
    else
        return fail(" is packed in a way this program does not know");
    return (size == entry.size && crc == entry.crc) || fail(" is damaged in the ZIP file");
}

bool Zip::read(const ZipEntry &entry, std::size_t most, std::string *out, std::string *error)
{
    out->clear();
    if (entry.size > most)
    {
        *error = entry.name + " is larger than it should be";
        return false;
    }
    return read(
        entry,
        [&](const char *bytes, std::size_t size)
        {
            out->append(bytes, size);
            return true;
        },
        error);
}

bool unpack_zip(Zip &zip, const std::string &below, const fs::path &folder,
                const std::function<void(double)> &progress, Copied *unpacked, std::string *error)
{
    std::uint64_t all = 0;
    std::uint64_t done = 0;
    for (const ZipEntry &entry : zip.entries())
        if (entry.name.starts_with(below))
            all += std::min(entry.size, ~std::uint64_t{0} - all);
    for (const ZipEntry &entry : zip.entries())
    {
        if (!entry.name.starts_with(below) || entry.name.size() == below.size())
            continue;
        const fs::path target = folder / path_of(entry.name.substr(below.size()));
        std::error_code code;
        fs::create_directories(entry.name.back() == '/' ? target : target.parent_path(), code);
        if (entry.name.back() == '/')
            continue;
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        const auto write = [&](const char *bytes, std::size_t size)
        {
            out.write(bytes, static_cast<std::streamsize>(size));
            done += size;
            if (progress)
                progress(static_cast<double>(done) / static_cast<double>(std::max(all, done)));
            return out.good();
        };
        const bool good = zip.read(entry, write, error);
        out.close();
        if (!out)
        {
            *error = "cannot write " + text_of(target);
            return false;
        }
        if (!good)
            return false;
        if (unpacked != nullptr)
        {
            ++unpacked->files;
            unpacked->bytes += entry.size;
        }
    }
    return true;
}

bool unpack_zip(std::string_view bytes, const fs::path &folder, Copied *unpacked,
                std::string *error)
{
    Zip zip;
    return zip.open_bytes(bytes, error) && unpack_zip(zip, "", folder, nullptr, unpacked, error);
}

} // namespace tester
