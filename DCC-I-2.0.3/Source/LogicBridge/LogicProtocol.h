#pragma once

// Control messages only. No part of the Logic bridge runs on the audio thread.
// The profile supplies native fader positions AND Logic's own dB strings. A
// guessed MIDI/OSC fader-to-dB law would produce incorrect gain and is not used.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <optional>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace DCCILogic
{
inline constexpr int stripCount = 256;
inline constexpr int receivePort = 17830;
inline constexpr std::string_view prefix = "/dcci/logic/v1/";
inline constexpr const char* serviceName = "PoiseAudioDCCILogicLink";

struct Message
{
    std::string path, text;
    float number = 0;
    bool stringValue = false;
};

inline void append32 (std::vector<std::uint8_t>& bytes, std::uint32_t value)
{
    for (int shift : { 24, 16, 8, 0 }) bytes.push_back (static_cast<std::uint8_t> (value >> shift));
}
inline void appendString (std::vector<std::uint8_t>& bytes, std::string_view value)
{
    bytes.insert (bytes.end(), value.begin(), value.end()); bytes.push_back (0);
    while (bytes.size() % 4 != 0) bytes.push_back (0);
}
inline std::vector<std::uint8_t> encode (std::string_view path, float value)
{
    std::vector<std::uint8_t> bytes;
    appendString (bytes, path); appendString (bytes, ",f");
    std::uint32_t bits; std::memcpy (&bits, &value, sizeof (bits)); append32 (bytes, bits);
    return bytes;
}
inline std::vector<std::uint8_t> encodeText (std::string_view path, std::string_view value)
{
    std::vector<std::uint8_t> bytes;
    appendString (bytes, path); appendString (bytes, ",s"); appendString (bytes, value);
    return bytes;
}

// Strict bounded OSC 1.0 decoding. Bundles are atomic: a malformed element
// cannot partially change the mapping before another element is rejected.
inline bool decode (const std::uint8_t* data, std::size_t size, std::vector<Message>& result, int depth = 0)
{
    if (data == nullptr || size < 8 || size > 65507 || size % 4 != 0 || depth > 4) return false;
    std::size_t cursor = 0;
    const auto readString = [&] (std::string& value)
    {
        const auto begin = cursor;
        while (cursor < size && data[cursor] != 0) ++cursor;
        if (cursor == size || cursor - begin > 8192) return false;
        value.assign (reinterpret_cast<const char*> (data + begin), cursor - begin);
        ++cursor;
        while (cursor % 4 != 0) { if (cursor >= size || data[cursor++] != 0) return false; }
        return true;
    };
    const auto read32 = [&] (std::uint32_t& value)
    {
        if (size - cursor < 4) return false;
        value = 0;
        for (int i = 0; i < 4; ++i) value = (value << 8) | data[cursor++];
        return true;
    };
    std::vector<Message> decoded;
    if (std::memcmp (data, "#bundle\0", 8) == 0)
    {
        if (size < 16) return false;
        cursor = 16; // The local control surface uses immediate bundles.
        while (cursor < size)
        {
            std::uint32_t length = 0;
            if (! read32 (length) || length == 0 || length > size - cursor) return false;
            if (! decode (data + cursor, length, decoded, depth + 1)) return false;
            cursor += length;
            if (decoded.size() > 2048) return false;
        }
    }
    else
    {
        Message message;
        std::string types;
        if (! readString (message.path) || message.path.empty() || message.path.front() != '/'
            || ! readString (types)) return false;
        if (types == ",s")
        {
            message.stringValue = true;
            if (! readString (message.text)) return false;
        }
        else if (types == ",f" || types == ",i")
        {
            std::uint32_t bits;
            if (! read32 (bits)) return false;
            if (types == ",f") std::memcpy (&message.number, &bits, sizeof (bits));
            else message.number = static_cast<float> (static_cast<std::int32_t> (bits));
            if (! std::isfinite (message.number)) return false;
        }
        else return false;
        if (cursor != size) return false;
        decoded.push_back (std::move (message));
    }
    if (result.size() + decoded.size() > 2048) return false;
    result.insert (result.end(), std::make_move_iterator (decoded.begin()), std::make_move_iterator (decoded.end()));
    return true;
}

inline std::optional<float> parseDb (std::string value)
{
    const auto replace = [&value] (std::string_view from, std::string_view to)
    {
        std::size_t pos = 0;
        while ((pos = value.find (from, pos)) != std::string::npos)
        { value.replace (pos, from.size(), to); pos += to.size(); }
    };
    replace ("\xe2\x88\x92", "-"); // Unicode minus
    replace ("\xc2\xa0", " ");
    replace ("\xe2\x80\xaf", " ");
    replace (",", ".");
    std::string compact;
    for (const unsigned char c : value)
        if (c != ' ' && c != '\t' && c != '\r' && c != '\n')
            compact += static_cast<char> (c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    if (compact.size() >= 2 && compact.substr (compact.size() - 2) == "db") compact.resize (compact.size() - 2);
    if (compact == "-inf" || compact == "-infinity" || compact == "-\xe2\x88\x9e") return -100.0f;
    // Locale-independent decimal parser: reject partial strings and NaN/Inf.
    std::size_t position = 0;
    const bool negative = position < compact.size() && compact[position] == '-';
    if (position < compact.size() && (compact[position] == '+' || compact[position] == '-')) ++position;
    double number = 0, place = .1;
    bool decimal = false, digit = false;
    for (; position < compact.size(); ++position)
    {
        const char c = compact[position];
        if (c == '.' && ! decimal) { decimal = true; continue; }
        if (c < '0' || c > '9') return {};
        digit = true;
        if (! decimal) number = number * 10 + (c - '0');
        else { number += (c - '0') * place; place *= .1; }
        if (number > 200) return {};
    }
    if (! digit) return {};
    if (negative) number = -number;
    if (number < -100 || number > 12) return {};
    return static_cast<float> (number);
}

struct Strip
{
    std::string name;
    float position = 0, db = 0, pan = 0;
    bool solo = false, mute = false;
    unsigned received = 0;
    bool ready() const noexcept { return ! name.empty() && received == 31; }
};

class Model
{
public:
    void reset (std::uint64_t now)
    {
        strips = {}; bankIsZero = false; lastStructureChange = now; ++generation;
    }
    // A nonzero bank invalidates ALL bindings. Position is never inferred from
    // a cached bank count or an abbreviated hardware LCD label.
    bool receive (const Message& message, std::uint64_t now)
    {
        if (! message.stringValue && ! std::isfinite (message.number)) return false;
        if (message.path == std::string (prefix) + "bank")
        {
            if (message.stringValue || message.number < 0 || message.number > 16384 || std::floor (message.number) < message.number) return false;
            const bool zero = message.number <= 0;
            if (bankIsZero != zero)
            {
                for (auto& strip : strips) strip = {};
                bankIsZero = zero; lastStructureChange = now; ++generation;
            }
            return true;
        }
        const std::string beginning = std::string (prefix) + "strip/";
        if (message.path.compare (0, beginning.size(), beginning) != 0 || ! bankIsZero) return false;
        const auto start = beginning.size(), slash = message.path.find ('/', start);
        if (slash == std::string::npos || slash == start || slash - start > 3) return false;
        int index = 0;
        for (auto p = start; p < slash; ++p)
        {
            const char c = message.path[p];
            if (c < '0' || c > '9') return false;
            index = index * 10 + (c - '0');
        }
        if (index < 1 || index > stripCount) return false;
        auto& strip = strips[static_cast<std::size_t> (index - 1)];
        const auto field = message.path.substr (slash + 1);
        if (field == "name")
        {
            if (! message.stringValue || message.text.size() > 2048) return false;
            if (strip.name != message.text)
            {
                strip = {}; strip.name = message.text;
                lastStructureChange = now; ++generation;
            }
            return true;
        }
        if (field == "volume/value")
        {
            const auto db = message.stringValue ? parseDb (message.text) : std::nullopt;
            if (! db) return false;
            strip.db = *db; strip.received |= 2; return true;
        }
        if (message.stringValue || message.number < 0 || message.number > 1) return false;
        if (field == "volume") { strip.position = message.number; strip.received |= 1; }
        else if (field == "pan") { strip.pan = message.number * 2 - 1; strip.received |= 4; }
        else if (field == "solo" || field == "mute")
        {
            if (message.number > 0 && message.number < 1) return false;
            if (field == "solo") { strip.solo = message.number >= 1; strip.received |= 8; }
            else { strip.mute = message.number >= 1; strip.received |= 16; }
        }
        else return false;
        return true;
    }
    std::optional<int> find (std::string_view name, std::uint64_t now) const
    {
        if (name.empty() || ! bankIsZero || now < lastStructureChange || now - lastStructureChange < 200) return {};
        std::optional<int> found;
        for (int i = 0; i < stripCount; ++i)
            if (strips[static_cast<std::size_t> (i)].name == name)
            {
                if (found || ! strips[static_cast<std::size_t> (i)].ready()) return {};
                found = i + 1;
            }
        return found;
    }
    const Strip& at (int index) const { return strips.at (static_cast<std::size_t> (index - 1)); }
    int nameCount (std::string_view name) const
    {
        return static_cast<int> (std::count_if (strips.begin(), strips.end(), [name] (const auto& strip) { return ! name.empty() && strip.name == name; }));
    }
    std::uint64_t revision() const noexcept { return generation; }
    bool zeroBank() const noexcept { return bankIsZero; }
private:
    std::array<Strip, stripCount> strips;
    bool bankIsZero = false;
    std::uint64_t generation = 1, lastStructureChange = 0;
};
}
