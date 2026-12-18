#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <assimp/Importer.hpp>
#include <assimp/IOStream.hpp>
#include <assimp/IOSystem.hpp>
#include <assimp/MemoryIOWrapper.h>
#include <assimp/GltfMaterial.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include "model.hpp"
#include "pack.hpp"
#include "language.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cwctype>
#include <limits>
#include <map>
#include <utility>
#include <set>
#include <string_view>

using Microsoft::WRL::ComPtr;

std::wstring wide(const std::string& value) {
    if (value.empty()) return {};
    UINT codepage = CP_UTF8;
    int length = MultiByteToWideChar(codepage, MB_ERR_INVALID_CHARS, value.data(), int(value.size()), nullptr, 0);
    if (!length) {
        codepage = CP_ACP;
        length = MultiByteToWideChar(codepage, 0, value.data(), int(value.size()), nullptr, 0);
    }
    std::wstring result(length, L'\0');
    MultiByteToWideChar(codepage, 0, value.data(), int(value.size()), result.data(), length);
    return result;
}

namespace {
Model loadStep(const fs::path& path, std::span<const std::uint8_t> bytes) {
    using ReadStep = void (*)(const wchar_t*, Model*, const std::uint8_t*, size_t);
    struct StepModule {
        ReadStep read{};
        DWORD error{};
    };
    static const StepModule module = [] {
        std::wstring executable(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(), DWORD(executable.size()));
        if (!length || length >= executable.size()) return StepModule{nullptr, GetLastError()};
        executable.resize(length);
        const auto library = fs::path(executable).parent_path() / L"step" / L"KonturStep.dll";
        const auto handle = LoadLibraryExW(library.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_APPLICATION_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!handle) return StepModule{nullptr, GetLastError()};
        const auto entry = GetProcAddress(handle, "readKonturStep");
        if (entry) return StepModule{std::bit_cast<ReadStep>(entry), 0};
        const auto error = GetLastError();
        FreeLibrary(handle);
        return StepModule{nullptr, error};
    }();
    Model model;
    if (!module.read) {
        model.error = ui::moduleError + std::to_wstring(module.error) + L").";
        return model;
    }
    module.read(path.c_str(), &model, bytes.data(), bytes.size());
    return model;
}

std::wstring extension(const fs::path& path) {
    auto ext = path.extension().wstring();
    for (auto& ch : ext) ch = wchar_t(std::towlower(ch));
    return ext;
}

std::string utf8(const fs::path& path) {
    const auto value = path.u8string();
    return {value.begin(), value.end()};
}

class FileStream final : public Assimp::IOStream {
public:
    explicit FileStream(FILE* file) : file(file) {
        _fseeki64(file, 0, SEEK_END);
        size = size_t(_ftelli64(file));
        _fseeki64(file, 0, SEEK_SET);
    }
    ~FileStream() override { std::fclose(file); }
    size_t Read(void* dst, size_t width, size_t count) override { return std::fread(dst, width, count, file); }
    size_t Write(const void*, size_t, size_t) override { return 0; }
    aiReturn Seek(size_t offset, aiOrigin origin) override {
        const auto displacement = origin == aiOrigin_END ? -static_cast<long long>(offset) : static_cast<long long>(offset);
        return _fseeki64(file, displacement, int(origin)) == 0 ? aiReturn_SUCCESS : aiReturn_FAILURE;
    }
    size_t Tell() const override { return size_t(_ftelli64(file)); }
    size_t FileSize() const override { return size; }
    void Flush() override {}
private:
    FILE* file;
    size_t size{};
};

bool samePath(const fs::path& a, const fs::path& b) {
    return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_EQUAL;
}

bool safeSidecar(const fs::path& root, const fs::path& path) {
    if (root.root_name().native().size() != 2 || !path.is_absolute() ||
        GetDriveTypeW(root.root_path().c_str()) != DRIVE_FIXED) return false;
    const auto normal = path.lexically_normal();
    if (normal.relative_path().native().find(L':') != std::wstring::npos) return false;
    // Restrict background extraction to ordinary local files in the model directory.
    auto parent = normal.parent_path();
    while (!parent.empty() && !samePath(parent, root)) {
        const auto next = parent.parent_path();
        if (parent == next) return false;
        parent = next;
    }
    if (parent.empty()) return false;
    for (auto part = normal; part != part.root_path(); part = part.parent_path()) {
        const DWORD attributes = GetFileAttributesW(part.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) return false;
    }
    std::error_code error;
    const auto size = fs::file_size(normal, error);
    return !error && size <= 32 * 1024 * 1024;
}

class LocalFiles final : public Assimp::IOSystem {
public:
    LocalFiles(std::set<std::wstring>& missing, const fs::path& path, std::span<const std::uint8_t> bytes)
        : missing(missing), path(path), bytes(bytes) {}
    bool Exists(const char* name) const override {
        fs::path candidate(wide(name));
        if (!bytes.empty()) {
            if (samePath(candidate, path)) return true;
            if (!safeSidecar(path.parent_path(), candidate)) return false;
        }
        std::error_code error;
        return fs::is_regular_file(candidate, error);
    }
    char getOsSeparator() const override { return '\\'; }
    Assimp::IOStream* Open(const char* name, const char* mode) override {
        if (mode[0] != 'r') return nullptr;
        const fs::path candidate(wide(name));
        if (!bytes.empty()) {
            if (samePath(candidate, path)) return new Assimp::MemoryIOStream(bytes.data(), bytes.size());
            if (!safeSidecar(path.parent_path(), candidate)) return nullptr;
        }
        if (auto* file = _wfopen(candidate.c_str(), L"rb")) return new FileStream(file);
        auto ext = extension(candidate);
        if (ext == L".mtl" || ext == L".bin") missing.insert(candidate.filename().wstring());
        return nullptr;
    }
    void Close(Assimp::IOStream* stream) override { delete stream; }
private:
    std::set<std::wstring>& missing;
    const fs::path& path;
    std::span<const std::uint8_t> bytes;
};

// Match clips by named joints and their parents. This does not retarget rigs.
bool matchesRig(const aiScene& base, const aiScene& source, const aiAnimation& clip) {
    if (!clip.mNumChannels) return false;
    for (unsigned i=0; i<clip.mNumChannels; ++i) {
        const auto& name = clip.mChannels[i]->mNodeName;
        const auto* a = base.mRootNode->FindNode(name);
        const auto* b = source.mRootNode->FindNode(name);
        if (!a || !b || !a->mParent || !b->mParent || a->mParent->mName != b->mParent->mName) return false;
    }
    return true;
}

std::unique_ptr<Assimp::Importer> importPack(std::vector<PackFile>& files,
                                            std::set<std::wstring>& missing, const fs::path& virtualPath) {
    struct Member {
        PackFile* file;
        std::unique_ptr<Assimp::Importer> reader;
    };
    std::vector<Member> members;
    size_t baseIndex = SIZE_MAX;
    for (auto& file : files) {
        auto reader = std::make_unique<Assimp::Importer>();
        reader->SetIOHandler(new LocalFiles(missing, virtualPath, file.data));
        const auto* scene = reader->ReadFile(utf8(virtualPath), aiProcess_GenSmoothNormals | aiProcess_JoinIdenticalVertices);
        if (!scene || !scene->mRootNode) continue;
        if (scene->mNumMeshes) {
            if (file.selected) return reader;
            if (baseIndex == SIZE_MAX) baseIndex = members.size();
            else continue;
        }
        // Keep only animation data for the remaining entries.
        members.push_back({&file, std::move(reader)});
    }
    if (members.empty()) return {};
    if (baseIndex == SIZE_MAX) baseIndex = 0;
    auto& base = members[baseIndex];
    auto* scene = const_cast<aiScene*>(base.reader->GetScene());
    std::vector<std::unique_ptr<aiAnimation>> clips;
    bool matched = false;
    for (auto& member : members) {
        auto* src = const_cast<aiScene*>(member.reader->GetScene());
        for (unsigned i=0; i<src->mNumAnimations; ++i) {
            auto* clip = src->mAnimations[i];
            if (src != scene && !matchesRig(*scene,*src,*clip)) continue;
            auto label = utf8(fs::path(member.file->name).replace_extension());
            if (src->mNumAnimations > 1) label += " / " + std::string(clip->mName.C_Str());
            clip->mName.Set(label);
            // Transfer ownership only for compatible animation channels.
            std::unique_ptr<aiAnimation> owned(std::exchange(src->mAnimations[i],nullptr));
            if (member.file->selected && !matched) {
                clips.insert(clips.begin(),std::move(owned));
                matched = true;
            } else clips.push_back(std::move(owned));
        }
    }
    if (!matched && std::any_of(files.begin(),files.end(),[](const auto& f){return f.selected;})) return {};
    // Packs often put the reference pose first. Prefer idle or a full motion.
    if (!matched) {
        auto rank = [](const aiAnimation* clip) {
            if (clip->mDuration <= 1) return 2;
            return _stricmp(clip->mName.C_Str(), "idle") == 0 ? 0 : 1;
        };
        std::stable_sort(clips.begin(), clips.end(), [&](const auto& a, const auto& b) {
            return rank(a.get()) < rank(b.get());
        });
    }
    auto list = std::make_unique<aiAnimation*[]>(clips.size());
    for (size_t i=0; i<clips.size(); ++i) list[i] = clips[i].release();
    delete[] scene->mAnimations;
    scene->mAnimations = list.release();
    scene->mNumAnimations = unsigned(clips.size());
    return std::move(base.reader);
}

struct ComApartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

bool validImageSize(unsigned width, unsigned height) {
    return width && height && width <= 16384 && height <= 16384 &&
           std::uint64_t(width) * height <= 64 * 1024 * 1024;
}

Image decode(IWICImagingFactory* factory, const aiTexture* embedded, const fs::path& file) {
    Image image;
    if (embedded && embedded->mHeight) {
        unsigned width = embedded->mWidth, height = embedded->mHeight;
        if (!validImageSize(width, height)) return {};
        image = {int(width), int(height), std::vector<std::uint8_t>(size_t(width) * height * 4)};
        for (size_t i = 0; i < size_t(width) * height; ++i) {
            const auto& pixel = embedded->pcData[i];
            std::uint8_t* out = image.pixels.data() + i * 4;
            out[0] = pixel.r; out[1] = pixel.g; out[2] = pixel.b; out[3] = pixel.a;
        }
    } else {
        if (!factory) return {};
        ComPtr<IWICBitmapDecoder> decoder;
        ComPtr<IWICStream> stream;
        if (embedded) {
            if (FAILED(factory->CreateStream(&stream)) ||
                FAILED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(embedded->pcData), embedded->mWidth)) ||
                FAILED(factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder))) return {};
        } else if (FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
                         WICDecodeMetadataCacheOnDemand, &decoder))) return {};

        ComPtr<IWICBitmapFrameDecode> frame;
        ComPtr<IWICFormatConverter> converter;
        if (FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&converter)) ||
            FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
                                        nullptr, 0, WICBitmapPaletteTypeCustom))) return {};
        UINT width{}, height{};
        if (FAILED(converter->GetSize(&width, &height)) || !validImageSize(width, height)) return {};
        image = {int(width), int(height), std::vector<std::uint8_t>(size_t(width) * height * 4)};
        if (FAILED(converter->CopyPixels(nullptr, width * 4, UINT(image.pixels.size()), image.pixels.data()))) return {};
    }
    const size_t stride = size_t(image.width) * 4;
    for (int row = 0; row < image.height / 2; ++row) {
        auto first = image.pixels.begin() + row * stride;
        std::swap_ranges(first, first + stride, image.pixels.begin() + (image.height - 1 - row) * stride);
    }
    return image;
}

struct Material {
    aiColor4D color{0.72f, 0.77f, 0.81f, 1};
    int image = -1;
    unsigned uvChannel{};
    Alpha alpha = Alpha::opaque;
    float cutoff = 0.5f;
};

std::vector<Material> loadMaterials(const aiScene& scene, const fs::path& path, Model& model, bool thumbnail) {
    ComApartment apartment;
    ComPtr<IWICImagingFactory> factory;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    std::map<std::string, int> images;
    const auto ext = extension(path);
    const bool gltf = ext == L".gltf" || ext == L".glb";
    std::vector<Material> materials(scene.mNumMaterials);
    for (unsigned i = 0; i < scene.mNumMaterials; ++i) {
        const auto& source = *scene.mMaterials[i];
        auto& material = materials[i];
        aiColor4D color;
        const bool hasColor = source.Get(AI_MATKEY_BASE_COLOR, color) == AI_SUCCESS ||
                              source.Get(AI_MATKEY_COLOR_DIFFUSE, color) == AI_SUCCESS;
        if (hasColor) material.color = color;
        float opacity = material.color.a;
        source.Get(AI_MATKEY_OPACITY, opacity);
        material.color.a = std::clamp(opacity, 0.0f, 1.0f);
        aiString alpha;
        if (source.Get(AI_MATKEY_GLTF_ALPHAMODE, alpha) == AI_SUCCESS) {
            if (std::string_view(alpha.C_Str()) == "MASK") material.alpha = Alpha::mask;
            if (std::string_view(alpha.C_Str()) == "BLEND") material.alpha = Alpha::blend;
        } else if (opacity < 0.999f) {
            material.alpha = Alpha::blend;
        }
        source.Get(AI_MATKEY_GLTF_ALPHACUTOFF, material.cutoff);

        aiString texture;
        if (source.GetTexture(aiTextureType_BASE_COLOR, 0, &texture, nullptr, &material.uvChannel) != AI_SUCCESS &&
            source.GetTexture(aiTextureType_DIFFUSE, 0, &texture, nullptr, &material.uvChannel) != AI_SUCCESS) continue;
        if (!hasColor) material.color = {1, 1, 1, material.color.a};
        const std::string key = texture.C_Str();
        auto [entry, fresh] = images.try_emplace(key, -1);
        if (fresh) {
            const aiTexture* embedded = scene.GetEmbeddedTexture(key.c_str());
            fs::path relative(wide(key));
            fs::path imagePath = path.parent_path() / relative;
            std::error_code error;
            if (!embedded && relative.has_parent_path()) {
                if (thumbnail) {
                    if (!safeSidecar(path.parent_path(), imagePath)) imagePath = path.parent_path() / relative.filename();
                } else if (!fs::is_regular_file(imagePath, error)) {
                    auto sibling = path.parent_path() / relative.filename();
                    if (fs::is_regular_file(sibling, error)) imagePath = std::move(sibling);
                }
            }
            auto image = embedded || !thumbnail || safeSidecar(path.parent_path(), imagePath)
                ? decode(factory.Get(), embedded, imagePath) : Image{};
            if (image.pixels.empty()) {
                model.warnings.push_back(ui::textureMissing + relative.wstring());
            } else {
                entry->second = int(model.images.size());
                model.images.push_back(std::move(image));
            }
        }
        material.image = entry->second;
        if (!gltf && material.image >= 0 && material.alpha == Alpha::opaque) {
            const auto& pixels = model.images[material.image].pixels;
            for (size_t channel = 3; channel < pixels.size(); channel += 4) {
                if (pixels[channel] < 255) {
                    material.alpha = Alpha::blend;
                    break;
                }
            }
        }
    }
    return materials;
}

template<typename Visit>
void traverse(const aiNode& node, const aiMatrix4x4& parent, const Visit& visit) {
    const auto world = parent * node.mTransformation;
    if (node.mNumMeshes) visit(node, world);
    for (unsigned i = 0; i < node.mNumChildren; ++i) traverse(*node.mChildren[i], world, visit);
}
}

bool supported(const fs::path& path) {
    const auto ext = extension(path);
    return ext == L".obj" || ext == L".ply" || ext == L".stl" ||
           ext == L".fbx" || ext == L".glb" || ext == L".gltf" || ext == L".step" || ext == L".stp";
}

fs::path absoluteModelPath(const fs::path& path) {
    // MinGW's filesystem::absolute treats UNC paths as relative to the current drive/share.
    const DWORD needed = GetFullPathNameW(path.c_str(), 0, nullptr, nullptr);
    if (!needed) return path;
    std::wstring result(needed, L'\0');
    const DWORD length = GetFullPathNameW(path.c_str(), needed, result.data(), nullptr);
    if (!length || length >= needed) return path;
    result.resize(length);
    return fs::path(std::move(result));
}

Model loadModel(const fs::path& path) {
    return loadModel(absoluteModelPath(path), {});
}

Model loadModel(const fs::path& path, std::span<const std::uint8_t> thumbnailBytes) {
    Model model;
    const bool zip = thumbnailBytes.empty() && extension(path) == L".zip";
    if (!zip && !supported(path)) {
        model.error = ui::supported;
        return model;
    }
    const auto ext = extension(path);
    if (ext == L".step" || ext == L".stp") return loadStep(path, thumbnailBytes);
    std::set<std::wstring> missing;
    const fs::path virtualPath(L"member.fbx");
    std::vector<PackFile> files;
    std::unique_ptr<Assimp::Importer> reader;
    if (zip || (ext == L".fbx" && thumbnailBytes.empty())) {
        files = readPack(path, !zip);
        if (!files.empty()) reader = importPack(files, missing, virtualPath);
    }
    const bool packed = bool(reader);
    if (!reader) {
        if (zip) {
            model.error = ui::noPack;
            return model;
        }
        reader = std::make_unique<Assimp::Importer>();
        reader->SetIOHandler(new LocalFiles(missing, path, thumbnailBytes));
        reader->ReadFile(utf8(path), aiProcess_GenSmoothNormals | aiProcess_JoinIdenticalVertices);
    }
    auto& importer = *reader;
    const auto* scene = importer.GetScene();
    struct Topology {
        std::uint64_t faces{};
        std::vector<unsigned> edges;
    };
    std::vector<Topology> topology;
    if (scene && scene->mRootNode) {
        topology.resize(scene->mNumMeshes);
        for (unsigned index = 0; index < scene->mNumMeshes; ++index) {
            const auto& mesh = *scene->mMeshes[index];
            auto& original = topology[index];
            bool hasNgon = false;
            for (unsigned i = 0; i < mesh.mNumFaces; ++i) {
                original.faces += mesh.mFaces[i].mNumIndices >= 3;
                hasNgon |= mesh.mFaces[i].mNumIndices > 3;
            }
            if (!hasNgon || !thumbnailBytes.empty()) continue;
            for (unsigned i = 0; i < mesh.mNumFaces; ++i) {
                const auto& face = mesh.mFaces[i];
                if (face.mNumIndices < 3) continue;
                unsigned previous = face.mIndices[face.mNumIndices - 1];
                for (unsigned j = 0; j < face.mNumIndices; ++j) {
                    original.edges.push_back(previous);
                    previous = face.mIndices[j];
                    original.edges.push_back(previous);
                }
            }
        }
        // Triangulation replaces faces while retaining the vertex indices.
        scene = importer.ApplyPostProcessing(aiProcess_Triangulate);
    }
    for (const auto& file : missing) model.warnings.push_back(ui::missing + file);
    if (!scene || !scene->mRootNode) {
        model.error = wide(importer.GetErrorString());
        if (model.error.empty()) model.error = ui::readFailed;
        return model;
    }

    if (!scene->mNumMeshes && scene->mNumAnimations && thumbnailBytes.empty()) {
        attachAnimation(model, importer, {}, 1.0);
        if (!model.animation || !model.lines) model.error = ui::empty;
        return model;
    }
    std::array<double, 3> low, high;
    low.fill(std::numeric_limits<double>::infinity());
    high.fill(-std::numeric_limits<double>::infinity());
    unsigned objectCount = 0;
    traverse(*scene->mRootNode, {}, [&](const aiNode& node, const aiMatrix4x4& transform) {
        ++objectCount;
        for (unsigned slot = 0; slot < node.mNumMeshes; ++slot) {
            const auto& mesh = *scene->mMeshes[node.mMeshes[slot]];
            for (unsigned i = 0; i < mesh.mNumVertices; ++i) {
                auto position = transform * mesh.mVertices[i];
                for (int axis = 0; axis < 3; ++axis) {
                    low[axis] = std::min(low[axis], double(position[axis]));
                    high[axis] = std::max(high[axis], double(position[axis]));
                }
            }
        }
    });
    if (!std::isfinite(low[0]) || !std::isfinite(low[1]) || !std::isfinite(low[2]) ||
        !std::isfinite(high[0]) || !std::isfinite(high[1]) || !std::isfinite(high[2])) {
        model.error = ui::invalid;
        return model;
    }
    std::array<double, 3> center;
    for (int axis = 0; axis < 3; ++axis) {
        model.dimensions[axis] = high[axis] - low[axis];
        center[axis] = low[axis] + model.dimensions[axis] * 0.5;
    }
    const double diagonal = std::hypot(model.dimensions[0], model.dimensions[1], model.dimensions[2]);
    const double scale = diagonal > 0 ? 2 / diagonal : 1;
    model.floor = float(-model.dimensions[1] * scale * 0.5);

    const auto materials = loadMaterials(*scene, packed ? virtualPath : path, model, packed || !thumbnailBytes.empty());
    auto addMesh = [&](unsigned index, const aiMatrix4x4& transform, unsigned object) {
        const auto& input = *scene->mMeshes[index];
        if (!input.mNumVertices) return;
        const auto& material = materials.at(input.mMaterialIndex);
        Mesh mesh;
        mesh.displayColor = objectCount == 1 ? input.mMaterialIndex : object;
        mesh.vertexCount = input.mNumVertices;
        mesh.polygonEdges = topology[index].edges;
        mesh.hasPolygonTopology = !mesh.polygonEdges.empty();
        model.faces += topology[index].faces;
        mesh.image = material.image;
        mesh.alpha = material.alpha;
        mesh.cutoff = material.cutoff;
        const bool vertexColors = input.HasVertexColors(0);
        const bool hasUv = input.HasTextureCoords(material.uvChannel);
        if (!hasUv) mesh.image = -1;
        auto normalTransform = aiMatrix3x3(transform);
        if (normalTransform.Determinant() != 0) normalTransform.Inverse().Transpose();
        mesh.vertices.reserve(input.mNumVertices);
        for (unsigned i = 0; i < input.mNumVertices; ++i) {
            const auto position = transform * input.mVertices[i];
            auto normal = input.HasNormals() ? normalTransform * input.mNormals[i] : aiVector3D(0, 1, 0);
            normal.NormalizeSafe();
            const auto uv = hasUv ? input.mTextureCoords[material.uvChannel][i] : aiVector3D();
            auto color = material.color;
            if (vertexColors) {
                const auto& vertex = input.mColors[0][i];
                color = {vertex.r * color.r, vertex.g * color.g, vertex.b * color.b, vertex.a * color.a};
            }
            Vec3 point;
            for (int axis = 0; axis < 3; ++axis) {
                point[axis] = float((double(position[axis]) - center[axis]) * scale);
                mesh.center[axis] += point[axis] / float(input.mNumVertices);
            }
            mesh.vertices.push_back({point, {normal.x, normal.y, normal.z}, {uv.x, uv.y}, {color.r, color.g, color.b, color.a}});
        }
        for (unsigned i = 0; i < input.mNumFaces; ++i) {
            const auto& face = input.mFaces[i];
            auto* indices = face.mNumIndices == 3 ? &mesh.triangles :
                            face.mNumIndices == 2 ? &mesh.lines :
                            face.mNumIndices == 1 ? &mesh.points : nullptr;
            if (indices) indices->insert(indices->end(), face.mIndices, face.mIndices + face.mNumIndices);
        }
        if (!input.mNumFaces) {
            mesh.points.reserve(input.mNumVertices);
            for (unsigned i = 0; i < input.mNumVertices; ++i) mesh.points.push_back(i);
        }
        model.vertices += mesh.vertices.size();
        model.triangles += mesh.triangles.size() / 3;
        model.lines += mesh.lines.size() / 2;
        model.points += mesh.points.size();
        model.meshes.push_back(std::move(mesh));
    };
    unsigned object = 0;
    traverse(*scene->mRootNode, {}, [&](const aiNode& node, const aiMatrix4x4& transform) {
        for (unsigned slot = 0; slot < node.mNumMeshes; ++slot) addMesh(node.mMeshes[slot], transform, object);
        ++object;
    });
    if (!model.vertices) model.error = ui::empty;
    else if (thumbnailBytes.empty()) attachAnimation(model, importer, center, scale);
    return model;
}
