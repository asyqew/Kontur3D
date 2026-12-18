#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#include <minizip/unzip.h>
#include <minizip/iowin32.h>
#include "pack.hpp"
#include <fstream>
#include <cstring>
#include <cwctype>
#include <type_traits>

namespace {
constexpr size_t maxFile = 64 * 1024 * 1024;

fs::path originalZip(const fs::path& path) {
    // Explorer extracts a member to %TEMP%/<guid>_name.zip.name.zip/.
    wchar_t temp[MAX_PATH+1]{};
    const auto length = GetTempPathW(MAX_PATH, temp);
    if (!length || length >= MAX_PATH) return {};
    auto folder = path.parent_path();
    if (_wcsicmp(folder.parent_path().c_str(), fs::path(temp).parent_path().c_str())) return {};
    auto name = folder.filename().wstring();
    if (name.size() < 48 || name[36] != L'_') return {};
    for (int i=0; i<36; ++i) {
        const bool dash = i==8 || i==13 || i==18 || i==23;
        if (dash ? name[i]!=L'-' : !std::iswxdigit(name[i])) return {};
    }
    name.erase(0,37);
    const auto half = name.size()/2;
    if (name.size()%2 != 1 || name[half] != L'.' || name.substr(0,half) != name.substr(half+1)) return {};
    name.resize(half);
    if (name.find(L':') != name.npos || _wcsicmp(fs::path(name).extension().c_str(), L".zip")) return {};
    PWSTR downloads{};
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, KF_FLAG_DONT_VERIFY, nullptr, &downloads))) return {};
    fs::path zip = fs::path(downloads) / name;
    CoTaskMemFree(downloads);
    if (GetDriveTypeW(zip.root_path().c_str()) != DRIVE_FIXED) return {};
    const auto attributes = GetFileAttributesW(zip.c_str());
    if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY))) return {};
    return zip;
}
}

std::vector<PackFile> readPack(const fs::path& path, bool fromExplorer) {
    auto zip = fromExplorer ? originalZip(path) : path;
    if (zip.empty()) return {};
    zlib_filefunc64_def io{};
    fill_win32_filefunc64W(&io);
    const auto handle = unzOpen2_64(zip.c_str(), &io);
    if (!handle) return {};
    std::unique_ptr<std::remove_pointer_t<unzFile>, decltype(&unzClose)> guard(handle, unzClose);
    std::vector<PackFile> files;
    size_t budget = 128 * 1024 * 1024;
    bool matched = false;
    int count = 0;
    for (int status=unzGoToFirstFile(handle); status==UNZ_OK; status=unzGoToNextFile(handle)) {
        if (++count > 10000) return {};
        unz_file_info64 info{};
        char name[2048]{};
        if (unzGetCurrentFileInfo64(handle,&info,name,sizeof(name),nullptr,0,nullptr,0) != UNZ_OK) return {};
        if (info.size_filename >= sizeof(name) || info.size_filename != std::strlen(name) ||
            !info.uncompressed_size || (info.flag & 1)) continue;
        fs::path member(wide(name));
        if (_wcsicmp(member.extension().c_str(),L".fbx") || member.filename().wstring().starts_with(L"._")) continue;
        if (info.uncompressed_size > maxFile || info.uncompressed_size > budget || files.size() >= 128) return {};
        budget -= size_t(info.uncompressed_size);
        // Never extract names to disk or use them as paths for external assets.
        PackFile entry{member.wstring(), std::vector<std::uint8_t>(size_t(info.uncompressed_size))};
        if (unzOpenCurrentFile(handle)!=UNZ_OK) continue;
        const int n = unzReadCurrentFile(handle,entry.data.data(),unsigned(entry.data.size()));
        if (unzCloseCurrentFile(handle)!=UNZ_OK || n != int(entry.data.size())) continue;
        if (fromExplorer && !matched && !_wcsicmp(member.c_str(),path.filename().c_str())) {
            std::ifstream input(path,std::ios::binary|std::ios::ate);
            if (!input || input.tellg()!=n) return {};
            input.seekg(0);
            std::vector<std::uint8_t> copy(entry.data.size());
            if (!input.read(reinterpret_cast<char*>(copy.data()),n) || copy != entry.data) return {};
            matched = entry.selected = true;
        }
        files.push_back(std::move(entry));
    }
    if (fromExplorer && !matched) return {};
    return files;
}
