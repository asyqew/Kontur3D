#pragma once

#include <array>
#include <memory>
#include <filesystem>
#include <span>
#include <string>
#include <vector>
#include <cstdint>

namespace fs = std::filesystem;
using Vec3 = std::array<float, 3>;

struct Vertex {
    Vec3 position;
    Vec3 normal;
    std::array<float, 2> uv;
    std::array<float, 4> color;
};

struct Image {
    int width{}, height{};
    std::vector<std::uint8_t> pixels;
};

enum class Alpha { opaque, mask, blend };

struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<unsigned> triangles, polygonEdges, lines, points;
    Vec3 center{};
    unsigned displayColor{};
    unsigned vertexCount{};
    bool hasPolygonTopology = false;
    int image = -1;
    Alpha alpha = Alpha::opaque;
    float cutoff = 0.5f;
};

struct Animation;
struct Model {
    std::shared_ptr<Animation> animation;
    std::vector<std::wstring> clipNames;
    int frames{};
    double duration{};
    std::vector<Mesh> meshes;
    std::vector<Image> images;
    std::uint64_t vertices{}, faces{}, triangles{}, lines{}, points{};
    std::array<double, 3> dimensions{};
    bool cad = false, skeleton = false;
    float floor{};
    std::vector<std::wstring> warnings;
    std::wstring error;
};

bool supported(const fs::path& path);
fs::path absoluteModelPath(const fs::path& path);
std::wstring wide(const std::string& value);
Model loadModel(const fs::path& path);
Model loadModel(const fs::path& path, std::span<const std::uint8_t> thumbnailBytes);

namespace Assimp { class Importer; }
void attachAnimation(Model&, Assimp::Importer&, std::array<double,3> center, double scale);
void selectClip(Model&, size_t index);
void poseFrame(Model&, int frame);
