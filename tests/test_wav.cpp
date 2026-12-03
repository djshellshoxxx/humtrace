#include "humtrace/wav.hpp"

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

namespace {
void u16(std::string& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<char>(value & 0xff));
    bytes.push_back(static_cast<char>((value >> 8) & 0xff));
}
void u32(std::string& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<char>((value >> shift) & 0xff));
}
void tag(std::string& bytes, const char* value) { bytes.append(value, 4); }
std::string pcm16_wav() {
    std::string body;
    tag(body, "fmt "); u32(body, 16); u16(body, 1); u16(body, 1);
    u32(body, 8000); u32(body, 16000); u16(body, 2); u16(body, 16);
    tag(body, "data"); u32(body, 4); u16(body, 16384); u16(body, 0x8000);
    std::string result;
    tag(result, "RIFF"); u32(result, static_cast<std::uint32_t>(body.size() + 4));
    tag(result, "WAVE"); result += body;
    return result;
}
std::string pcm24_wav() {
    std::string body;
    tag(body, "fmt "); u32(body, 16); u16(body, 1); u16(body, 1);
    u32(body, 48000); u32(body, 144000); u16(body, 3); u16(body, 24);
    tag(body, "data"); u32(body, 3); body.append("\0\0\x80", 3); body.push_back('\0');
    std::string result;
    tag(result, "RIFF"); u32(result, static_cast<std::uint32_t>(body.size() + 4));
    tag(result, "WAVE"); result += body;
    return result;
}
std::string float32_wav() {
    std::string body;
    tag(body, "fmt "); u32(body, 16); u16(body, 3); u16(body, 1);
    u32(body, 48000); u32(body, 192000); u16(body, 4); u16(body, 32);
    tag(body, "data"); u32(body, 4); body.append("\0\0\x80\x3e", 4);
    std::string result;
    tag(result, "RIFF"); u32(result, static_cast<std::uint32_t>(body.size() + 4));
    tag(result, "WAVE"); result += body;
    return result;
}
std::string pcm16_multiple_data_chunks_wav() {
    std::string body;
    tag(body, "fmt "); u32(body, 16); u16(body, 1); u16(body, 1);
    u32(body, 8000); u32(body, 16000); u16(body, 2); u16(body, 16);
    tag(body, "data"); u32(body, 2); u16(body, 16384);
    tag(body, "data"); u32(body, 2); u16(body, 0x8000);
    std::string result;
    tag(result, "RIFF"); u32(result, static_cast<std::uint32_t>(body.size() + 4));
    tag(result, "WAVE"); result += body;
    return result;
}
void require(bool condition, const char* message) {
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

std::string riff_with_body(const std::string& body) {
    std::string bytes("RIFF");
    u32(bytes, static_cast<std::uint32_t>(body.size() + 4));
    bytes += "WAVE";
    return bytes + body;
}

void rejects_with_message(const std::string& bytes, const char* expected, const char* message) {
    std::istringstream stream(bytes, std::ios::binary);
    try { (void)humtrace::decode_wav(stream); }
    catch (const std::runtime_error& error) {
        require(std::string(error.what()).find(expected) != std::string::npos, message);
        return;
    }
    require(false, message);
}

void rejects_duplicate_format_chunks() {
    const auto fixture = pcm16_wav();
    const auto format = fixture.substr(12, 24);
    const auto data = fixture.substr(36);
    auto different_rate = format;
    std::string rate; u32(rate, 16000); u32(rate, 32000);
    different_rate.replace(12, rate.size(), rate);
    for (const auto& duplicate : {format, different_rate}) {
        rejects_with_message(riff_with_body(format + duplicate + data), "more than one format chunk",
                             "duplicate format before data must be rejected");
        rejects_with_message(riff_with_body(format + data + duplicate), "more than one format chunk",
                             "later format cannot reinterpret earlier audio samples");
    }
}

std::string wav_with_chunks(std::size_t chunk_count, const char* extra_tag) {
    const auto fixture = pcm16_wav();
    std::string body = fixture.substr(12, 24);
    // Count the format and final sample data chunks, too. Zero-length chunks
    // maximize retained metadata or scan work without a large audio payload.
    body.reserve(body.size() + (chunk_count - 2) * 8 + 12);
    for (std::size_t i = 2; i < chunk_count; ++i) {
        tag(body, extra_tag);
        u32(body, 0);
    }
    body += fixture.substr(36);
    return riff_with_body(body);
}

void bounds_chunk_index_and_scan_without_changing_samples() {
    constexpr std::size_t chunk_limit = 1000000;
    {
        std::istringstream stream(wav_with_chunks(chunk_limit, "data"), std::ios::binary);
        humtrace::WavStreamReader reader(stream);
        require(reader.metadata().frame_count == 2, "empty data chunks do not fabricate frames");
        const auto samples = reader.read_frames(2);
        require(samples.size() == 2 && samples[0] == 0.5 && samples[1] == -1.0,
                "the chunk limit still decodes legitimate multichunk samples exactly");
    }
    rejects_with_message(wav_with_chunks(chunk_limit + 1, "data"), "too many chunks",
                         "data chunk metadata has a bounded index");
    rejects_with_message(wav_with_chunks(chunk_limit + 1, "JUNK"), "too many chunks",
                         "unknown chunk enumeration has a bounded scan");
}

void retains_strict_padding_and_chunk_header_validation() {
    auto missing_pad = pcm24_wav().substr(12);
    missing_pad.pop_back();
    rejects_with_message(riff_with_body(missing_pad), "missing WAVE chunk padding",
                         "odd final audio chunk still requires padding");
    rejects_with_message(riff_with_body(pcm16_wav().substr(12) + "tail"), "truncated WAVE chunk header",
                         "short trailing chunk header remains invalid");
}
void decodes_pcm16_metadata_and_samples() {
    std::istringstream stream(pcm16_wav(), std::ios::binary);
    const auto audio = humtrace::decode_wav(stream);
    require(audio.sample_rate_hz == 8000, "sample rate is preserved");
    require(audio.channels == 1, "channel count is preserved");
    require(audio.bit_depth == 16, "bit depth is preserved");
    require(audio.interleaved_samples.size() == 2, "sample frames are decoded");
    require(audio.interleaved_samples[0] > 0.49 && audio.interleaved_samples[0] < 0.51,
            "positive PCM sample is normalized");
    require(audio.interleaved_samples[1] == -1.0, "minimum PCM sample is normalized");
}
void rejects_non_wave_input() {
    std::istringstream stream("NOPE", std::ios::binary);
    bool threw = false;
    try { (void)humtrace::decode_wav(stream); }
    catch (const std::runtime_error&) { threw = true; }
    require(threw, "invalid container is rejected");
}
void decodes_signed_24_bit_minimum() {
    std::istringstream stream(pcm24_wav(), std::ios::binary);
    const auto audio = humtrace::decode_wav(stream);
    require(audio.bit_depth == 24, "24-bit depth is preserved");
    require(audio.interleaved_samples.size() == 1, "odd-sized data chunk padding is skipped");
    require(audio.interleaved_samples[0] == -1.0, "24-bit sign extension is correct");
}
void decodes_ieee_float32_samples() {
    std::istringstream stream(float32_wav(), std::ios::binary);
    const auto audio = humtrace::decode_wav(stream);
    require(audio.format_code == 3, "IEEE float format code is preserved");
    require(audio.bit_depth == 32, "float bit depth is preserved");
    require(audio.interleaved_samples.size() == 1, "one float sample is decoded");
    require(std::abs(audio.interleaved_samples[0] - 0.25) < 1e-7,
            "little-endian IEEE float sample is decoded");
}
void streaming_reader_returns_bounded_frame_batches() {
    std::istringstream stream(pcm16_wav(), std::ios::binary);
    humtrace::WavStreamReader reader(stream);
    require(reader.metadata().frame_count == 2, "stream reader exposes total frame count");
    const auto first = reader.read_frames(1);
    const auto second = reader.read_frames(1);
    const auto end = reader.read_frames(8);
    require(first.size() == 1 && second.size() == 1, "reader respects requested frame batch size");
    require(first[0] > 0.49 && first[0] < 0.51 && second[0] == -1.0,
            "streaming sample order and normalization are preserved");
    require(end.empty(), "reader returns an empty batch at end of audio");
}
void streaming_reader_continues_across_data_chunks() {
    std::istringstream stream(pcm16_multiple_data_chunks_wav(), std::ios::binary);
    humtrace::WavStreamReader reader(stream);
    const auto samples = reader.read_frames(8);
    require(samples.size() == 2, "frames across multiple data chunks are returned together");
    require(samples[0] > 0.49 && samples[0] < 0.51 && samples[1] == -1.0,
            "sample order is retained across data chunk boundaries");
}
} // namespace

int main() {
    decodes_pcm16_metadata_and_samples();
    rejects_non_wave_input();
    decodes_signed_24_bit_minimum();
    decodes_ieee_float32_samples();
    streaming_reader_returns_bounded_frame_batches();
    streaming_reader_continues_across_data_chunks();
    rejects_duplicate_format_chunks();
    bounds_chunk_index_and_scan_without_changing_samples();
    retains_strict_padding_and_chunk_header_validation();
    std::cout << "All WAV tests passed.\n";
}
