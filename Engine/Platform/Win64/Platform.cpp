#include "Platform/Platform.hpp"
#include <Windows.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace ge::platform {
namespace fs = std::filesystem;
namespace {
std::string display(const fs::path& p) {
    auto str = p.u8string();
    return {reinterpret_cast<const char*>(str.data()), str.size()};
}
}
void enable_console_utf8() {
    // Leave an inherited terminal's encoding untouched.
    if (is_standalone_console()) SetConsoleOutputCP(CP_UTF8);
}
bool is_standalone_console() {
    DWORD pids[2]{};
    return GetConsoleProcessList(pids, 2) == 1;
}
fs::path executable_directory() {
    std::wstring name(512, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
        if (!n) throw std::system_error(static_cast<int>(GetLastError()), std::system_category());
        if (n < name.size()) return fs::path(name.substr(0, n)).parent_path();
        if (name.size() >= 32768) throw std::length_error("Executable path too long");
        name.resize(name.size() * 2);
    }
}
std::vector<std::byte> read_file(const fs::path& path, std::size_t byte_limit) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) throw std::runtime_error("Cannot open: " + display(path));
    const std::streamoff n = in.tellg();
    if (n < 0 || static_cast<std::size_t>(n) > byte_limit)
        throw std::length_error("Invalid size or read limit exceeded: " + display(path));
    std::vector<std::byte> bytes(static_cast<std::size_t>(n));
    in.seekg(0);
    if (n && !in.read(reinterpret_cast<char*>(bytes.data()), n))
        throw std::runtime_error("Short read: " + display(path));
    return bytes;
}
void write_file(const fs::path& path, std::span<const std::byte> bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) throw std::runtime_error("Cannot create: " + display(path));
    if (!bytes.empty())
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("Write failed: " + display(path));
}
void replace_file(const fs::path& path,std::span<const std::byte> bytes){
    auto staging=path;
    staging+=L".tmp."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetCurrentThreadId());
    auto handle=CreateFileW(staging.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(handle==INVALID_HANDLE_VALUE) throw std::system_error(int(GetLastError()),std::system_category(),"create staging file");
    DWORD n=0;
    bool ok=bytes.size()<=MAXDWORD && WriteFile(handle,bytes.data(),DWORD(bytes.size()),&n,nullptr) &&
            n==bytes.size() && FlushFileBuffers(handle);
    auto error=GetLastError();
    CloseHandle(handle);
    if(ok && MoveFileExW(staging.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)) return;
    if(ok) error=GetLastError();
    DeleteFileW(staging.c_str());
    throw std::system_error(int(error),std::system_category(),"replace "+display(path));
}
} // namespace ge::platform
