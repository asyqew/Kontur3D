#pragma once

#include <cstddef>
#include <cstdint>

namespace thumbnail {
inline constexpr unsigned maxEdge = 256;
inline constexpr unsigned maxInput = 48 * 1024 * 1024;
inline constexpr unsigned timeoutMs = 4500;

struct Pixel {
    std::uint8_t b{}, g{}, r{}, a{};
};
static_assert(sizeof(Pixel) == 4);

struct Request {
    unsigned size;
    unsigned edge;
    wchar_t path[32768];
    Pixel pixels[maxEdge * maxEdge];
};

int run(std::uintptr_t handle);
}
