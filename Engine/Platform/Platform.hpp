#pragma once
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace ge::platform {
std::filesystem::path executable_directory();
std::vector<std::byte> read_file(const std::filesystem::path& path,
                                 std::size_t byte_limit = 64u * 1024u * 1024u);
void write_file(const std::filesystem::path& path, std::span<const std::byte> bytes);
void replace_file(const std::filesystem::path& path, std::span<const std::byte> bytes);
void enable_console_utf8();
std::vector<std::byte> alarm_wave();
void signal_alarm();
void write_png(const std::filesystem::path& file,unsigned width,unsigned height,std::span<const std::uint8_t> rgba);
bool is_standalone_console();
} // namespace ge::platform
