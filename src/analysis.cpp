#include "humtrace/analysis.hpp"

#include "humtrace/psd.hpp"
#include "humtrace/sha256.hpp"
#include "humtrace/spectrum.hpp"
#include "humtrace/version.hpp"
#include "humtrace/wav.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <io.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace humtrace {
namespace {
constexpr std::size_t kMaxInterleavedWindowSamples = 16 * 1024 * 1024;
constexpr std::size_t kMaxFrameSize = 65536;
constexpr std::size_t kMaxPeaksPerFrame = 64;

bool is_power_of_two(std::size_t value) { return value != 0 && (value & (value - 1)) == 0; }

// Exclusive creation is required here: checking a path and then opening it with
// truncation can follow a hard link or a symlink planted between those operations.
class TemporaryOutput {
public:
    explicit TemporaryOutput(std::filesystem::path path) : path_(std::move(path)) {
#ifdef _WIN32
        const int descriptor = _wopen(path_.c_str(), _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT,
                                      _S_IREAD | _S_IWRITE);
#else
        int flags = O_WRONLY | O_CREAT | O_EXCL;
#ifdef O_CLOEXEC
        flags |= O_CLOEXEC;
#endif
        const int descriptor = ::open(path_.c_str(), flags, S_IRUSR | S_IWUSR);
#endif
        if (descriptor < 0)
            throw std::runtime_error("could not exclusively create temporary output file");
#ifdef _WIN32
        output_ = _wfdopen(descriptor, L"wb");
#else
        output_ = ::fdopen(descriptor, "wb");
#endif
        if (output_ == nullptr) {
#ifdef _WIN32
            _close(descriptor);
#else
            ::close(descriptor);
#endif
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
            throw std::runtime_error("could not open temporary output stream");
        }
    }

    TemporaryOutput(const TemporaryOutput&) = delete;
    TemporaryOutput& operator=(const TemporaryOutput&) = delete;

    ~TemporaryOutput() {
        if (output_ != nullptr)
            std::fclose(output_);
        if (!published_) {
            std::error_code ignored;
            std::filesystem::remove(path_, ignored);
        }
    }

    void write(const char* bytes, std::size_t count) {
        if (std::fwrite(bytes, 1, count, output_) != count)
            throw std::runtime_error("failed while writing temporary output file");
    }

    void publish(const std::filesystem::path& destination) {
        bool failed = std::fflush(output_) != 0;
        failed = std::fclose(output_) != 0 || failed;
        output_ = nullptr;
        if (failed)
            throw std::runtime_error("failed while closing temporary output file");
        std::filesystem::rename(path_, destination);
        published_ = true;
    }

private:
    std::filesystem::path path_;
    std::FILE* output_{nullptr};
    bool published_{false};
};

bool output_exists(const std::filesystem::path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path, ec);
    if (ec && ec != std::errc::no_such_file_or_directory)
        throw std::filesystem::filesystem_error("could not inspect output path", path, ec);
    if (std::filesystem::exists(status) && !std::filesystem::is_regular_file(status))
        throw std::runtime_error("output and backup paths must be regular files, not links or directories");
    return std::filesystem::exists(status);
}

void protect_input(const std::filesystem::path& path, const std::string& input_path) {
    if (!input_path.empty() && std::filesystem::equivalent(path, std::filesystem::path(input_path)))
        throw std::runtime_error("refusing to overwrite the input recording");
}

void check_cancel(const AnalysisOptions& options) {
    if (options.cancel != nullptr && options.cancel->load(std::memory_order_relaxed))
        throw AnalysisCancelled();
}

struct InputIdentity {
    std::uintmax_t device{};
    std::uintmax_t file_number{};
    std::uintmax_t size_bytes{};
    std::intmax_t modified_first{};
    std::intmax_t modified_second{};
    bool operator==(const InputIdentity&) const = default;
};

InputIdentity inspect_input(const std::filesystem::path& path) {
#ifdef _WIN32
    const HANDLE file = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        throw std::filesystem::filesystem_error("could not inspect input file", path,
            std::error_code(static_cast<int>(GetLastError()), std::system_category()));
    BY_HANDLE_FILE_INFORMATION details{};
    const bool have_details = GetFileInformationByHandle(file, &details) != FALSE;
    const DWORD error = have_details ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!have_details)
        throw std::filesystem::filesystem_error("could not inspect input file", path,
            std::error_code(static_cast<int>(error), std::system_category()));
    if ((details.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
        throw std::runtime_error("input must be a regular file");
    return {details.dwVolumeSerialNumber,
        (static_cast<std::uintmax_t>(details.nFileIndexHigh) << 32) | details.nFileIndexLow,
        (static_cast<std::uintmax_t>(details.nFileSizeHigh) << 32) | details.nFileSizeLow,
        details.ftLastWriteTime.dwHighDateTime, details.ftLastWriteTime.dwLowDateTime};
#else
    struct stat details{};
    if (::stat(path.c_str(), &details) != 0)
        throw std::filesystem::filesystem_error("could not inspect input file", path,
            std::error_code(errno, std::generic_category()));
    if (!S_ISREG(details.st_mode) || details.st_size < 0)
        throw std::runtime_error("input must be a regular file");
#ifdef __APPLE__
    const auto modified = details.st_mtimespec;
#else
    const auto modified = details.st_mtim;
#endif
    return {static_cast<std::uintmax_t>(details.st_dev), static_cast<std::uintmax_t>(details.st_ino),
        static_cast<std::uintmax_t>(details.st_size), modified.tv_sec, modified.tv_nsec};
#endif
}

struct InputDigest {
    std::string sha256;
    std::uint64_t size_bytes{};
};

InputDigest hash_input(std::istream& input, const AnalysisOptions& options) {
    input.clear();
    input.seekg(0, std::ios::beg);
    if (!input)
        throw std::runtime_error("could not rewind input file for hashing");
    Sha256 hash;
    std::vector<char> buffer(1 << 20);
    std::uint64_t total = 0;
    while (input) {
        check_cancel(options);
        input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const auto got = static_cast<std::size_t>(input.gcount());
        hash.update(reinterpret_cast<const unsigned char*>(buffer.data()), got);
        total += got;
        check_cancel(options);
    }
    if (input.bad() || !input.eof())
        throw std::runtime_error("failed while reading input file");
    return {hash.hex_digest(), total};
}

std::size_t choose_window(const WavMetadata& metadata, const AnalysisOptions& options) {
    const auto frames = metadata.frame_count;
    if (options.frame_size_samples != 0) {
        if (!is_power_of_two(options.frame_size_samples) || options.frame_size_samples < 4 ||
            options.frame_size_samples > kMaxFrameSize)
            throw std::runtime_error("frame size must be a power of two between 4 and 65536");
        if (options.frame_size_samples > frames)
            throw std::runtime_error("audio is shorter than the requested frame size");
        return options.frame_size_samples;
    }
    const auto limit = std::min<std::uint64_t>(
        frames, std::max<std::uint64_t>(4, std::min<std::uint64_t>(metadata.sample_rate_hz, kMaxFrameSize)));
    std::size_t window = 1;
    while (window <= limit / 2)
        window *= 2;
    return window;
}
} // namespace

AnalysisReport analyze_wav_file(const std::string& path, const AnalysisOptions& options) {
    AnalysisReport report;
    report.input_path = path;
    report.application_version = kVersion;
    report.support_threshold_dbfs = options.support_threshold_dbfs;
    report.minimum_prominence_db = options.minimum_prominence_db;
    if (!std::isfinite(options.minimum_prominence_db) || !std::isfinite(options.support_threshold_dbfs) ||
        options.minimum_prominence_db < 0.0 || options.support_threshold_dbfs > 0.0)
        throw std::runtime_error("threshold must be finite and <= 0 dBFS and prominence finite and >= 0 dB");
    report.psd_noise_floor.minimum_prominence_db = options.minimum_prominence_db;
    report.peak_picking = options.peak_picking;
    report.peak_picking.support_threshold_dbfs = options.support_threshold_dbfs;
    report.peak_picking.minimum_prominence_db = options.minimum_prominence_db;
    report.track_settings = options.tracks;
    if (report.peak_picking.max_peaks == 0 || report.peak_picking.max_peaks > kMaxPeaksPerFrame ||
        !std::isfinite(report.peak_picking.dynamic_range_db) || report.peak_picking.dynamic_range_db < 0.0)
        throw std::runtime_error("peaks per frame must be 1 to 64 and dynamic range finite and >= 0");
    if (!std::isfinite(options.tracks.frequency_tolerance_hz) || options.tracks.frequency_tolerance_hz < 0.0 ||
        options.tracks.min_observed_frames == 0)
        throw std::runtime_error("track tolerance must be finite and >= 0 and minimum frames >= 1");

    check_cancel(options);
    const auto identity = inspect_input(path);
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("could not open input file");
    if (inspect_input(path) != identity)
        throw std::runtime_error("input recording changed during analysis");
    const auto original_digest = hash_input(input, options);
    if (original_digest.size_bytes != identity.size_bytes)
        throw std::runtime_error("input recording changed during analysis");
    report.input_sha256 = original_digest.sha256;
    report.input_size_bytes = original_digest.size_bytes;
    input.clear();
    input.seekg(0, std::ios::beg);
    if (!input)
        throw std::runtime_error("could not rewind input file for analysis");
    WavStreamReader reader(input);
    const auto& metadata = reader.metadata();
    const auto frames = metadata.frame_count;
    if (frames < 4)
        throw std::runtime_error("audio is too short to analyze");
    const std::size_t window_size = choose_window(metadata, options);
    const std::size_t hop_size = window_size / 2;
    if (window_size > kMaxInterleavedWindowSamples / metadata.channels)
        throw std::runtime_error("too many channels for the selected analysis window");
    const auto windows = (frames - window_size) / hop_size + 1;
    if (windows > options.max_result_frames / metadata.channels)
        throw std::runtime_error("recording too long for the result limit; choose a larger frame size");
    if (options.build_display)
        validate_display_settings(frames, static_cast<std::size_t>(windows), metadata.channels, options.display);

    WelchSettings welch;
    welch.segment_size = options.psd_segment_size != 0 ? options.psd_segment_size : window_size;
    welch.hop_size = options.psd_hop_size != 0 ? options.psd_hop_size : welch.segment_size / 2;
    if (welch.segment_size < 4 || welch.segment_size > max_welch_segment_size ||
        !is_power_of_two(welch.segment_size))
        throw std::runtime_error("PSD segment size must be a power of two between 4 and 1048576");
    if (welch.hop_size == 0 || welch.hop_size > welch.segment_size)
        throw std::runtime_error("PSD hop size must be between 1 and the segment size");
    if (welch.segment_size > kMaxInterleavedWindowSamples / metadata.channels)
        throw std::runtime_error("too many channels for the selected PSD segment size");
    report.welch_psd = welch;

    report.sample_rate_hz = metadata.sample_rate_hz;
    report.channels = metadata.channels;
    report.bit_depth = metadata.bit_depth;
    report.format_code = metadata.format_code;
    report.duration_seconds = static_cast<double>(frames) / metadata.sample_rate_hz;
    report.frame_size_samples = window_size;
    report.hop_size_samples = hop_size;
    if ((frames - window_size) % hop_size != 0)
        report.warnings.push_back("trailing partial window shorter than one frame was not analyzed");
    if (metadata.sample_rate_hz < 200)
        report.warnings.push_back("sample rate is too low to resolve 50/60 Hz harmonics meaningfully");

    report.channel_results.resize(metadata.channels);
    for (std::uint16_t c = 0; c < metadata.channels; ++c) {
        report.channel_results[c].channel_number = static_cast<std::uint16_t>(c + 1);
        report.channel_results[c].frames.reserve(windows);
    }
    std::vector<std::vector<PeakFrame>> peak_timelines(metadata.channels);
    std::vector<WelchPsd> psd_estimators;
    psd_estimators.reserve(metadata.channels);
    for (std::uint16_t c = 0; c < metadata.channels; ++c)
        psd_estimators.emplace_back(static_cast<double>(metadata.sample_rate_hz), welch);
    std::vector<WaveformBuilder> waveforms;
    std::vector<SpectrogramBuilder> spectrograms;
    if (options.build_display) {
        waveforms.reserve(metadata.channels);
        spectrograms.reserve(metadata.channels);
        report.display.reserve(metadata.channels);
        for (std::uint16_t c = 0; c < metadata.channels; ++c) {
            waveforms.emplace_back(frames, options.display.waveform_buckets);
            spectrograms.emplace_back(static_cast<std::size_t>(windows), options.display.spectrogram_columns,
                                      options.display.spectrogram_rows, metadata.sample_rate_hz, window_size);
        }
    }
    // Every sample read from the file is fed to the per-channel PSD estimators exactly once, in order.
    std::vector<double> psd_channel;
    const auto push_to_psd = [&](const std::vector<double>& interleaved) {
        psd_channel.resize(interleaved.size() / metadata.channels);
        for (std::uint16_t c = 0; c < metadata.channels; ++c) {
            for (std::size_t f = 0; f < psd_channel.size(); ++f) {
                psd_channel[f] = interleaved[f * metadata.channels + c];
                if (options.build_display) waveforms[c].add(psd_channel[f]);
            }
            psd_estimators[c].push(psd_channel);
        }
    };
    auto window = reader.read_frames(window_size);
    const auto samples_per_window = window_size * metadata.channels;
    if (window.size() != samples_per_window)
        throw std::runtime_error("could not read the first complete analysis window");
    push_to_psd(window);
    std::uint64_t window_start = 0;
    std::vector<double> samples(window_size);
    while (true) {
        check_cancel(options);
        for (std::uint16_t c = 0; c < metadata.channels; ++c) {
            for (std::size_t f = 0; f < window_size; ++f)
                samples[f] = window[f * metadata.channels + c];
            // One spectrum per window feeds the dominant bin, harmonics and peak list.
            const auto spectrum = analyze_spectrum(samples, metadata.sample_rate_hz);
            report.channel_results[c].frames.push_back({window_start, strongest_peak(spectrum),
                measure_harmonics(spectrum, 50.0, options.support_threshold_dbfs, 10,
                                  options.minimum_prominence_db),
                measure_harmonics(spectrum, 60.0, options.support_threshold_dbfs, 10,
                                  options.minimum_prominence_db)});
            peak_timelines[c].push_back({window_start, find_spectral_peaks(spectrum, report.peak_picking)});
            if (options.build_display) spectrograms[c].add_frame(spectrum);
        }
        if (options.progress)
            options.progress(std::min(1.0, static_cast<double>(window_start + window_size) /
                                               static_cast<double>(frames)));
        if (window_start + hop_size + window_size > frames)
            break;
        const auto retained = hop_size * metadata.channels;
        std::move(window.begin() + static_cast<std::ptrdiff_t>(retained), window.end(), window.begin());
        auto next = reader.read_frames(hop_size);
        push_to_psd(next);
        if (next.size() != retained) {
            report.warnings.push_back("input ended before the declared data length");
            break;
        }
        std::copy(next.begin(), next.end(), window.end() - static_cast<std::ptrdiff_t>(next.size()));
        window_start += hop_size;
    }
    // The timeline loop stops before the last partial hop; the PSD consumes the rest of the file.
    while (true) {
        check_cancel(options);
        const auto rest = reader.read_frames(65536);
        if (rest.empty())
            break;
        push_to_psd(rest);
    }
    for (std::uint16_t c = 0; c < metadata.channels; ++c) {
        check_cancel(options);
        report.channel_results[c].psd = summarize_welch_psd(psd_estimators[c].finish(), report.psd_noise_floor);
        report.channel_results[c].tracks = associate_peak_tracks(
            peak_timelines[c], metadata.sample_rate_hz, options.tracks, report.channel_results[c].channel_number);
        if (options.build_display)
            report.display.push_back({static_cast<std::uint16_t>(c + 1), waveforms[c].take(), spectrograms[c].take()});
    }
    // Verify the same opened stream that supplied the analyzed samples, then
    // ensure its pathname still identifies the original file. These checks
    // detect changes; they do not provide an immutable snapshot of hostile I/O.
    const auto verified_digest = hash_input(input, options);
    if (verified_digest.sha256 != report.input_sha256 ||
        verified_digest.size_bytes != report.input_size_bytes || inspect_input(path) != identity)
        throw std::runtime_error("input recording changed during analysis");
    return report;
}

std::vector<SpectrumBin> load_frame_spectrum(const std::string& path, std::uint16_t channel_number,
                                             std::uint64_t start_sample, std::size_t frame_size) {
    std::ifstream input(path, std::ios::binary);
    if (!input)
        throw std::runtime_error("could not open input file");
    WavStreamReader reader(input);
    const auto& m = reader.metadata();
    if (channel_number == 0 || channel_number > m.channels)
        throw std::runtime_error("channel out of range");
    if (!is_power_of_two(frame_size) || frame_size < 4 || frame_size > kMaxFrameSize ||
        start_sample > m.frame_count || frame_size > m.frame_count - start_sample)
        throw std::runtime_error("frame is outside the recording");
    const auto maximum_batch = kMaxInterleavedWindowSamples / m.channels;
    if (frame_size > maximum_batch)
        throw std::runtime_error("too many channels for the selected analysis window");
    for (std::uint64_t skipped = 0; skipped < start_sample;) {
        const auto step = static_cast<std::size_t>(std::min<std::uint64_t>(
            start_sample - skipped, std::min<std::size_t>(65536, maximum_batch)));
        if (reader.read_frames(step).size() != step * m.channels)
            throw std::runtime_error("input ended early");
        skipped += step;
    }
    const auto block = reader.read_frames(frame_size);
    if (block.size() != frame_size * m.channels)
        throw std::runtime_error("input ended early");
    std::vector<double> samples(frame_size);
    for (std::size_t f = 0; f < frame_size; ++f)
        samples[f] = block[f * m.channels + (channel_number - 1U)];
    return analyze_spectrum(samples, m.sample_rate_hz);
}

void write_file_safely(const std::string& path, const std::string& contents,
                       const std::string& input_path) {
    namespace fs = std::filesystem;
    const fs::path target(path);
    if (path.empty())
        throw std::runtime_error("no output path given");
    const bool have_output = output_exists(target);
    const fs::path backup = target.string() + ".bak";
    if (have_output) {
        protect_input(target, input_path);
        if (output_exists(backup))
            protect_input(backup, input_path);
    }
    TemporaryOutput temporary(target.string() + ".tmp");
    temporary.write(contents.data(), contents.size());
    if (have_output) {
        // Stage the old report in a separately claimed file. copy_file with
        // overwrite_existing would truncate a pre-existing backup's link target.
        TemporaryOutput previous(backup.string() + ".tmp");
        std::ifstream input(target, std::ios::binary);
        if (!input)
            throw std::runtime_error("could not read the existing output file for backup");
        std::array<char, 65536> bytes{};
        while (input) {
            input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            previous.write(bytes.data(), static_cast<std::size_t>(input.gcount()));
        }
        if (input.bad() || !input.eof())
            throw std::runtime_error("failed while reading the existing output file for backup");
        input.close();
        previous.publish(backup);
    }
    temporary.publish(target);
}

} // namespace humtrace
