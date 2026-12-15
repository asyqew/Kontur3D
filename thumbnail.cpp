#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include "model.hpp"
#include "thumbnail.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <string_view>

namespace thumbnail {
namespace {
const wchar_t* detect(std::span<const std::uint8_t> bytes) {
    auto text = std::string_view(reinterpret_cast<const char*>(bytes.data()), std::min<size_t>(bytes.size(), 65536));
    if (text.starts_with("glTF")) return L".glb";
    if (text.starts_with("Kaydara FBX Binary")) return L".fbx";
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    const auto first = text.find_first_not_of(" \r\n\t");
    if (first != std::string_view::npos) text.remove_prefix(first);
    if (text.starts_with("ISO-10303-21;")) return L".step";
    if (text.starts_with("ply\r") || text.starts_with("ply\n")) return L".ply";
    if (text.starts_with("{")) return L".gltf";
    if (text.starts_with("; FBX") || text.find("FBXHeaderExtension:") != std::string_view::npos) return L".fbx";
    if (bytes.size() >= 84) {
        std::uint32_t count{};
        std::memcpy(&count, bytes.data() + 80, sizeof(count));
        if (84 + std::uint64_t(count) * 50 == bytes.size()) return L".stl";
    }
    if (text.starts_with("solid") && text.find("facet normal") != std::string_view::npos) return L".stl";
    return L".obj";
}

float dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

struct Screen {
    float x{}, y{}, z{};
};

class Raster {
public:
    explicit Raster(unsigned edge) : edge(int(edge) * 2), pixels(this->edge * this->edge),
        depth(pixels.size(), -std::numeric_limits<float>::infinity()) {}

    bool render(const Model& model, Pixel* output) {
        if (model.meshes.empty() || model.vertices > 2500000) return false;
        const Vec3 right{0.78f, 0, -0.626f};
        const Vec3 up{-0.264f, 0.907f, -0.329f};
        const Vec3 view{0.568f, 0.422f, 0.708f};
        std::vector<std::vector<Screen>> points(model.meshes.size());
        float minX = 2, minY = 2, maxX = -2, maxY = -2;
        for (size_t i = 0; i < model.meshes.size(); ++i) {
            const auto& mesh = model.meshes[i];
            auto& projection = points[i];
            projection.reserve(mesh.vertices.size());
            for (const auto& vertex : mesh.vertices) {
                const Screen p{dot(vertex.position, right), -dot(vertex.position, up), dot(vertex.position, view)};
                if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z)) return false;
                minX = std::min(minX, p.x);
                maxX = std::max(maxX, p.x);
                minY = std::min(minY, p.y);
                maxY = std::max(maxY, p.y);
                projection.push_back(p);
            }
        }
        const float scale = 0.86f * edge / std::max({maxX - minX, maxY - minY, 1e-4f});
        for (size_t i = 0; i < model.meshes.size(); ++i) {
            auto& projection = points[i];
            for (auto& p : projection) {
                p.x = (p.x - (minX + maxX) * 0.5f) * scale + edge * 0.5f;
                p.y = (p.y - (minY + maxY) * 0.5f) * scale + edge * 0.5f;
            }
            const auto& mesh = model.meshes[i];
            const Image* image = mesh.image < 0 ? nullptr : &model.images.at(mesh.image);
            for (size_t j = 0; j + 2 < mesh.triangles.size(); j += 3) {
                const unsigned a = mesh.triangles[j], b = mesh.triangles[j + 1], c = mesh.triangles[j + 2];
                triangle(projection.at(a), projection.at(b), projection.at(c),
                         mesh.vertices.at(a), mesh.vertices.at(b), mesh.vertices.at(c), image, mesh, view);
            }
            for (unsigned index : mesh.points) {
                const auto& p = projection.at(index);
                const auto color = pixel(mesh.vertices.at(index).color);
                for (int dy = 0; dy <= 2; ++dy)
                    for (int dx = 0; dx <= 2; ++dx)
                        put(int(p.x) + dx - 1, int(p.y) + dy - 1, p.z, color);
            }
            for (size_t j = 0; j + 1 < mesh.lines.size(); j += 2) {
                const auto& a = projection.at(mesh.lines[j]);
                const auto& b = projection.at(mesh.lines[j + 1]);
                const auto color = pixel(mesh.vertices.at(mesh.lines[j]).color);
                const int steps = std::max(1, int(std::ceil(std::max(std::abs(a.x - b.x), std::abs(a.y - b.y)))));
                for (int k = 0; k <= steps; ++k) {
                    const float t = float(k) / steps;
                    put(int(std::lerp(a.x, b.x, t)), int(std::lerp(a.y, b.y, t)), std::lerp(a.z, b.z, t), color);
                }
            }
        }
        bool visible = false;
        for (int y = 0; y < edge; y += 2) {
            for (int x = 0; x < edge; x += 2) {
                const Pixel a = pixels[y * edge + x], b = pixels[y * edge + x + 1];
                const Pixel c = pixels[(y + 1) * edge + x], d = pixels[(y + 1) * edge + x + 1];
                const auto average = [](int sum) { return std::uint8_t((sum + 2) / 4); };
                const Pixel p{average(a.b + b.b + c.b + d.b), average(a.g + b.g + c.g + d.g),
                              average(a.r + b.r + c.r + d.r), average(a.a + b.a + c.a + d.a)};
                *output++ = p;
                visible |= p.a != 0;
            }
        }
        return visible;
    }

private:
    static Pixel pixel(const std::array<float, 4>& color) {
        const auto channel = [](float value) {
            return std::uint8_t(std::isfinite(value) ? std::clamp(value, 0.0f, 1.0f) * 255 + 0.5f : 0);
        };
        return {channel(color[2] * color[3]), channel(color[1] * color[3]), channel(color[0] * color[3]), channel(color[3])};
    }

    void put(int x, int y, float z, Pixel p) {
        if (x < 0 || y < 0 || x >= edge || y >= edge || !p.a) return;
        const int offset = y * edge + x;
        if (z <= depth[offset]) return;
        depth[offset] = z;
        pixels[offset] = p;
    }

    void triangle(Screen a, Screen b, Screen c, const Vertex& va, const Vertex& vb, const Vertex& vc,
                  const Image* image, const Mesh& mesh, const Vec3& view) {
        const auto cross = [](Screen p, Screen q, float x, float y) {
            return (q.x - p.x) * (y - p.y) - (q.y - p.y) * (x - p.x);
        };
        const float area = cross(a, b, c.x, c.y);
        if (std::abs(area) < 1e-5f) return;
        const float inv = 1 / area;
        const int left = std::max(0, int(std::floor(std::min({a.x, b.x, c.x}))));
        const int top = std::max(0, int(std::floor(std::min({a.y, b.y, c.y}))));
        const int right = std::min(edge - 1, int(std::ceil(std::max({a.x, b.x, c.x}))));
        const int bottom = std::min(edge - 1, int(std::ceil(std::max({a.y, b.y, c.y}))));
        const Vec3 light{-0.1f, 0.88f, 0.46f};
        const auto illumination = [&](const Vertex& v) {
            const float sign = dot(v.normal, view) < 0 ? -1.0f : 1.0f;
            return 0.46f + 0.54f * std::max(0.0f, sign * dot(v.normal, light));
        };
        const float la = illumination(va), lb = illumination(vb), lc = illumination(vc);
        for (int y = top; y <= bottom; ++y) {
            for (int x = left; x <= right; ++x) {
                const float u = cross(b, c, x + 0.5f, y + 0.5f) * inv;
                const float v = cross(c, a, x + 0.5f, y + 0.5f) * inv;
                const float w = 1 - u - v;
                if (u < 0 || v < 0 || w < 0) continue;
                const float z = a.z * u + b.z * v + c.z * w;
                if (z <= depth[y * edge + x]) continue;
                std::array<float, 4> color;
                for (int i = 0; i < 4; ++i) color[i] = va.color[i] * u + vb.color[i] * v + vc.color[i] * w;
                if (image) {
                    const auto wrap = [](float t) { return std::isfinite(t) ? t - std::floor(t) : 0; };
                    const int col = std::min(image->width - 1, int(wrap(va.uv[0] * u + vb.uv[0] * v + vc.uv[0] * w) * image->width));
                    const int row = std::min(image->height - 1, int(wrap(va.uv[1] * u + vb.uv[1] * v + vc.uv[1] * w) * image->height));
                    const auto src = image->pixels.data() + (size_t(row) * image->width + col) * 4;
                    for (int i = 0; i < 4; ++i) color[i] *= src[i] / 255.0f;
                }
                if (mesh.alpha == Alpha::mask && color[3] < mesh.cutoff) continue;
                if (mesh.alpha != Alpha::blend) color[3] = 1;
                const float intensity = la * u + lb * v + lc * w;
                for (int i = 0; i < 3; ++i) color[i] *= intensity;
                put(x, y, z, pixel(color));
            }
        }
    }

    int edge;
    std::vector<Pixel> pixels;
    std::vector<float> depth;
};
}

int run(std::uintptr_t value) {
    const auto handle = reinterpret_cast<HANDLE>(value);
    auto* header = static_cast<Request*>(MapViewOfFile(handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Request)));
    if (!header) return 1;
    const unsigned size = header->size;
    UnmapViewOfFile(header);
    if (size > maxInput) return 1;
    auto* request = static_cast<Request*>(MapViewOfFile(handle, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, sizeof(Request) + size));
    if (!request) return 1;
    int result = 1;
    if (request->edge && request->edge <= maxEdge && request->path[std::size(request->path) - 1] == L'\0') {
        try {
            const auto* start = reinterpret_cast<const std::uint8_t*>(request + 1);
            std::span bytes(start, size);
            fs::path name(request->path);
            std::vector<std::uint8_t> file;
            if (bytes.empty() && name.is_absolute() && supported(name)) {
                std::ifstream input(name, std::ios::binary | std::ios::ate);
                const auto length = input.tellg();
                if (length > 0 && length <= maxInput) {
                    file.resize(size_t(length));
                    input.seekg(0);
                    if (input.read(reinterpret_cast<char*>(file.data()), length)) bytes = file;
                }
            }
            if (bytes.empty()) {
                UnmapViewOfFile(request);
                CloseHandle(handle);
                return 1;
            }
            if (!supported(name)) name = std::wstring(L"thumbnail") + detect(bytes);
            auto model = loadModel(name, bytes);
            if (model.error.empty() && Raster(request->edge).render(model, request->pixels)) result = 0;
        } catch (const std::exception&) {
            result = 1;
        }
    }
    UnmapViewOfFile(request);
    CloseHandle(handle);
    return result;
}
}
