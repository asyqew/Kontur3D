#pragma once
#include "model.hpp"

struct PackFile {
    std::wstring name;
    std::vector<std::uint8_t> data;
    bool selected{};
};

// With a temporary Explorer file, return a pack only on an exact member match.
std::vector<PackFile> readPack(const fs::path& path, bool fromExplorer);
