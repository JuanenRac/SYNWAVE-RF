// =============================================================================
// SYNWAVE - include/synwave/dabmod/eti.hpp
// Copyright (C) 2026 JuanenRac (Electro Hobby 3D) <electrohobby3d@gmail.com>
// GPL-3.0-or-later - see LICENSE
// =============================================================================
// Reader of the frames of ETI(NI), 6 144 bytes each (ETSI ETS 300 799): what a modulator takes from them. A damaged frame
// is refused; this is not an analyzer of the stream.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "synwave/dabmod/coding.hpp"

namespace synwave::rf::dabmod {

constexpr std::size_t kEtiFrameBytes = 6144;

// x^16 + x^12 + x^5 + 1, preset to ones, inverted: the CRC of ETI and of the FIBs.
inline std::uint16_t crc16(const std::uint8_t* data, std::size_t count) {
    static const std::array<std::uint16_t, 256> table = [] {
        std::array<std::uint16_t, 256> out{};
        for (unsigned v = 0; v < 256; ++v) {
            std::uint16_t crc = static_cast<std::uint16_t>(v << 8);
            for (int b = 0; b < 8; ++b) crc = static_cast<std::uint16_t>((crc & 0x8000U) != 0 ? (crc << 1) ^ 0x1021 : crc << 1);
            out[v] = crc;
        }
        return out;
    }();
    std::uint16_t crc = 0xFFFF;
    for (std::size_t i = 0; i < count; ++i) crc = static_cast<std::uint16_t>((crc << 8) ^ table[(crc >> 8) ^ data[i]]);
    return static_cast<std::uint16_t>(crc ^ 0xFFFFU);
}

struct Stream {
    unsigned scid = 0;
    unsigned sad = 0;  // start address in capacity units
    unsigned tpl = 0;  // type and protection level
    Bytes data;        // one logical frame
    unsigned cus = 0;  // capacity units occupied when more than the data needs (reconfiguration); 0 none. Not in ETI.
};

struct EtiFrame {
    unsigned error = 0xFF;  // ERR field; 0xFF is no error
    unsigned count = 0;     // FCT, 0 to 249
    unsigned phase = 0;     // FP, 0 to 7: the CIF count modulo 8
    unsigned mode = 1;      // transmission mode from MID, 1 to 4
    std::optional<std::uint32_t> tsta;  // time stamp (TIST) in units of 1/16.384 MHz inside the second; none when not sent
    Bytes fic;
    std::vector<Stream> streams;
    // Sub-channels that are going away: no data, only what their time interleaving still holds, in `cus` units from `sad`.
    // ETI does not carry them; a program that multiplexes and modulates by itself fills them.
    std::vector<Stream> draining{};
};

// Fills `out` from the 6 144 bytes of `data`. On failure returns false and says why in `error`.
inline bool read_eti_frame(const std::uint8_t* data, EtiFrame& out, std::string& error) {
    const auto fail = [&error](const char* why) {
        error = why;
        return false;
    };
    const std::uint32_t sync = (std::uint32_t{data[1]} << 16) | (std::uint32_t{data[2]} << 8) | data[3];
    if (sync != 0x073AB6U && sync != 0xF8C549U) return fail("the frame synchronisation word is wrong");
    const unsigned streams = data[5] & 0x7FU;
    if ((data[5] & 0x80U) == 0) return fail("a frame without FIC cannot be modulated");
    if (streams > 64) return fail("more than 64 streams");
    out.error = data[0];
    out.count = data[4];
    out.phase = data[6] >> 5;
    const unsigned mid = (data[6] >> 3) & 0x03U;
    out.mode = mid == 0 ? 4U : mid;
    const std::size_t header_end = 8 + 4 * std::size_t{streams};  // MNSC and CRC follow
    const std::uint16_t header_crc = static_cast<std::uint16_t>((data[header_end + 2] << 8) | data[header_end + 3]);
    if (crc16(data + 4, header_end + 2 - 4) != header_crc) return fail("the CRC of the header is wrong");

    const std::size_t start = header_end + 4;
    const std::size_t fic_bytes = mode(out.mode).fic_bytes;
    std::size_t size = fic_bytes;
    out.streams.assign(streams, Stream{});
    out.draining.clear();
    for (unsigned s = 0; s < streams; ++s) {
        const std::uint8_t* word = data + 8 + 4 * std::size_t{s};
        Stream& stream = out.streams[s];
        stream.scid = word[0] >> 2;
        stream.sad = ((word[0] & 0x03U) << 8) | word[1];
        stream.tpl = word[2] >> 2;
        const std::size_t bytes = std::size_t{((word[2] & 0x03U) << 8) | word[3]} * 8;
        stream.data.resize(bytes);
        size += bytes;
    }
    if (start + size + 2 > kEtiFrameBytes) return fail("the streams do not fit in the frame");
    const std::uint16_t main_crc = static_cast<std::uint16_t>((data[start + size] << 8) | data[start + size + 1]);
    if (crc16(data + start, size) != main_crc) return fail("the CRC of the main stream data is wrong");
    // ETS 300 799: after the CRC and two reserved bytes, one reserved byte and the 24 bits of the stamp.
    out.tsta.reset();
    const std::size_t stamp = start + size + 4;
    if (stamp + 4 <= kEtiFrameBytes) {
        const std::uint32_t value = (std::uint32_t{data[stamp + 1]} << 16) | (std::uint32_t{data[stamp + 2]} << 8) | data[stamp + 3];
        if (value < 16384000U) out.tsta = value;  // 0xFFFFFF and anything past one second is no time
    }
    std::size_t at = start;
    out.fic.assign(data + at, data + at + fic_bytes);
    at += fic_bytes;
    for (Stream& stream : out.streams) {
        stream.data.assign(data + at, data + at + stream.data.size());
        at += stream.data.size();
    }
    return true;
}

}  // namespace synwave::rf::dabmod
