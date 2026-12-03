CXX ?= c++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Wpedantic -Wconversion -Werror
CPPFLAGS ?= -Iinclude
BUILD_DIR ?= build
PYTHON ?= python3
CORE_SOURCES = src/spectrum.cpp src/wav.cpp src/report.cpp src/sha256.cpp src/analysis.cpp src/compare.cpp src/tracks.cpp src/psd.cpp src/display.cpp
CORE_HEADERS = $(wildcard include/humtrace/*.hpp) src/fft.hpp

.PHONY: all test clean
all: $(BUILD_DIR)/humtrace

$(BUILD_DIR):
	mkdir -p $@

$(BUILD_DIR)/humtrace: $(CORE_SOURCES) src/main.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) src/main.cpp -o $@

$(BUILD_DIR)/test_spectrum: src/spectrum.cpp tests/test_spectrum.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/spectrum.cpp tests/test_spectrum.cpp -o $@

$(BUILD_DIR)/test_psd: src/psd.cpp tests/test_psd.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/psd.cpp tests/test_psd.cpp -o $@

$(BUILD_DIR)/test_wav: src/wav.cpp tests/test_wav.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/wav.cpp tests/test_wav.cpp -o $@

$(BUILD_DIR)/test_report: src/report.cpp tests/test_report.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/report.cpp tests/test_report.cpp -o $@

$(BUILD_DIR)/test_tracks: src/spectrum.cpp src/tracks.cpp tests/test_tracks.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) src/spectrum.cpp src/tracks.cpp tests/test_tracks.cpp -o $@

$(BUILD_DIR)/test_core: $(CORE_SOURCES) tests/test_core.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) tests/test_core.cpp -o $@

$(BUILD_DIR)/test_display: $(CORE_SOURCES) tests/test_display.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) tests/test_display.cpp -o $@

$(BUILD_DIR)/fuzz_wav: $(CORE_SOURCES) tests/fuzz_wav.cpp $(CORE_HEADERS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(CORE_SOURCES) tests/fuzz_wav.cpp -o $@

test: $(BUILD_DIR)/fuzz_wav $(BUILD_DIR)/humtrace $(BUILD_DIR)/test_core $(BUILD_DIR)/test_spectrum $(BUILD_DIR)/test_wav $(BUILD_DIR)/test_report $(BUILD_DIR)/test_tracks $(BUILD_DIR)/test_psd $(BUILD_DIR)/test_display
	$(BUILD_DIR)/test_spectrum
	$(BUILD_DIR)/test_wav
	$(BUILD_DIR)/test_report
	$(BUILD_DIR)/test_tracks
	$(BUILD_DIR)/test_psd
	$(BUILD_DIR)/test_core
	$(BUILD_DIR)/test_display
	$(BUILD_DIR)/fuzz_wav
	$(PYTHON) tests/test_cli.py $(BUILD_DIR)/humtrace

clean:
	rm -rf $(BUILD_DIR)
