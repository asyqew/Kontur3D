#include "model.hpp"
#include "language.hpp"
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <type_traits>

namespace {
struct Joint {
    aiMatrix4x4 local, world;
    size_t parent;
    const aiNodeAnim* track{};
    aiVector3D scale, position;
    aiQuaternion rotation;
};

struct Binding {
    const aiMesh* mesh;
    size_t owner;
    std::vector<size_t> joints;
    std::vector<float> weights;
};

template<class Key, class Value>
Value sample(const Key* keys, unsigned count, double time, Value fallback) {
    if (!count) return fallback;
    if (time <= keys->mTime) return keys->mValue;
    auto b = std::upper_bound(keys, keys + count, time,
        [](double t, const Key& key) { return t < key.mTime; });
    if (b == keys + count) return keys[count - 1].mValue;
    if (b == keys) return keys->mValue;
    const auto& a = b[-1];
    if (b->mTime <= a.mTime) return a.mValue;
    const float t = float((time - a.mTime) / (b->mTime - a.mTime));
    if constexpr (std::is_same_v<Value, aiQuaternion>) {
        aiQuaternion q;
        aiQuaternion::Interpolate(q, a.mValue, b->mValue, t);
        return q.Normalize();
    } else return a.mValue + (b->mValue - a.mValue) * t;
}

aiMatrix3x3 normals(const aiMatrix4x4& world) {
    aiMatrix3x3 m(world);
    if (m.Determinant() != 0) m.Inverse().Transpose();
    return m;
}
}

struct Clip {
    std::vector<std::pair<size_t, const aiNodeAnim*>> tracks;
    double ticks{}, duration{};
    int frames{};
    std::array<double,3> center{};
    double scale{};
    float floor{};
    bool fitted{};
};

struct Animation {
    std::vector<Clip> clips;
    std::unique_ptr<aiScene> scene;
    std::vector<Joint> nodes;
    std::vector<Binding> bindings;
    std::array<double,3> center;
    double scale{}, ticks{};
    std::vector<aiVector3D> positions, directions;

    void evaluate(Model& model, double time) {
        for (auto& node : nodes) {
            auto local = node.local;
            if (const auto* c = node.track) {
                auto p = sample(c->mPositionKeys, c->mNumPositionKeys, time, node.position);
                auto q = sample(c->mRotationKeys, c->mNumRotationKeys, time, node.rotation);
                auto s = sample(c->mScalingKeys, c->mNumScalingKeys, time, node.scale);
                aiMatrix4x4 scaling;
                aiMatrix4x4::Scaling(s, scaling);
                local = aiMatrix4x4(q.GetMatrix()) * scaling;
                local.a4 = p.x; local.b4 = p.y; local.c4 = p.z;
            }
            node.world = node.parent == SIZE_MAX ? local : nodes[node.parent].world * local;
        }
        if (model.skeleton) {
            auto& mesh = model.meshes.front();
            for (size_t i = 1; i < nodes.size(); ++i) {
                const auto& m = nodes[i].world;
                mesh.vertices[i-1].position = {float((m.a4-center[0])*scale),
                                               float((m.b4-center[1])*scale),
                                               float((m.c4-center[2])*scale)};
            }
            return;
        }
        for (size_t j = 0; j < bindings.size(); ++j) {
            auto& out = model.meshes[j];
            const auto& binding = bindings[j];
            const auto& src = *binding.mesh;
            positions.assign(src.mNumVertices, aiVector3D());
            directions.assign(src.mNumVertices, aiVector3D());
            for (unsigned k = 0; k < src.mNumBones; ++k) {
                if (binding.joints[k] == SIZE_MAX) continue;
                const auto& bone = *src.mBones[k];
                const auto matrix = nodes[binding.joints[k]].world * bone.mOffsetMatrix;
                const auto normal = normals(matrix);
                for (unsigned w = 0; w < bone.mNumWeights; ++w) {
                    const auto [v, weight] = bone.mWeights[w];
                    if (v >= src.mNumVertices || !(weight > 0)) continue;
                    positions[v] += (matrix * src.mVertices[v]) * weight;
                    if (src.HasNormals()) directions[v] += (normal * src.mNormals[v]) * weight;
                }
            }
            const auto& world = nodes[binding.owner].world;
            const auto normal = normals(world);
            out.center = {};
            for (unsigned i = 0; i < src.mNumVertices; ++i) {
                const float weight = binding.weights[i];
                auto p = weight > 0 ? positions[i] / weight : world * src.mVertices[i];
                auto n = !src.HasNormals() ? aiVector3D(0,1,0) :
                    weight > 0 ? directions[i] : normal * src.mNormals[i];
                n.NormalizeSafe();
                for (int axis = 0; axis < 3; ++axis) {
                    const float x = float((p[axis] - center[axis]) * scale);
                    out.vertices[i].position[axis] = x;
                    out.vertices[i].normal[axis] = n[axis];
                    out.center[axis] += x / src.mNumVertices;
                }
            }
        }
    }
};

void poseFrame(Model& model, int frame) {
    if (!model.animation) return;
    auto& a = *model.animation;
    a.evaluate(model, a.ticks * std::clamp(frame, 0, model.frames - 1) / (model.frames - 1));
}

void attachAnimation(Model& model, Assimp::Importer& importer, std::array<double,3> center, double scale) {
    const auto& scene = *importer.GetScene();
    if (!scene.mNumAnimations) return;
    auto a = std::make_shared<Animation>();
    std::unordered_map<std::string,size_t> lookup;
    // Match the depth-first mesh instance order used by the static importer.
    auto visit = [&](auto& self, const aiNode& n, size_t parent) -> void {
        const auto id = a->nodes.size();
        lookup.emplace(n.mName.C_Str(), id);
        auto& joint = a->nodes.emplace_back();
        joint.parent = parent;
        joint.local = n.mTransformation;
        for (unsigned i = 0; i < n.mNumMeshes; ++i) {
            const auto* mesh = scene.mMeshes[n.mMeshes[i]];
            if (mesh->mNumVertices) a->bindings.push_back({mesh, id, {}, {}});
        }
        for (unsigned i = 0; i < n.mNumChildren; ++i) self(self, *n.mChildren[i], id);
    };
    visit(visit, *scene.mRootNode, SIZE_MAX);
    if (a->bindings.size() != model.meshes.size()) return;
    for (unsigned i = 0; i < scene.mNumAnimations; ++i) {
        const auto& clip = *scene.mAnimations[i];
        if (!std::isfinite(clip.mDuration) || clip.mDuration <= 0) continue;
        const double rate = clip.mTicksPerSecond > 0 ? clip.mTicksPerSecond : 30;
        const double seconds = clip.mDuration / rate;
        if (!std::isfinite(seconds) || seconds < 1e-6 || seconds > 1e7) continue;
        Clip entry;
        for (unsigned k = 0; k < clip.mNumChannels; ++k) {
            auto* channel = clip.mChannels[k];
            auto it = lookup.find(channel->mNodeName.C_Str());
            if (it == lookup.end()) continue;
            auto& joint = a->nodes[it->second];
            entry.tracks.emplace_back(it->second, channel);
            joint.local.Decompose(joint.scale, joint.rotation, joint.position);
        }
        if (entry.tracks.empty()) continue;
        entry.ticks = clip.mDuration;
        entry.duration = seconds;
        entry.center = center;
        entry.scale = scale;
        entry.floor = model.floor;
        const double fps = rate >= 1 && rate <= 240 ? rate : 60;
        entry.frames = int(std::clamp(std::round(seconds * fps), 1.0, 1e9)) + 1;
        a->clips.push_back(std::move(entry));
        auto name = wide(clip.mName.C_Str());
        if (name.find_first_not_of(L" \t\n\r") == std::wstring::npos) name = ui::animation;
        model.clipNames.push_back(std::to_wstring(a->clips.size()) + L". " + name);
    }
    if (a->clips.empty()) return;
    if (a->bindings.empty()) {
        // The scene root is an import coordinate frame, not an actual joint.
        if (a->nodes.size() < 3) return;
        model.skeleton = true;
        auto& mesh = model.meshes.emplace_back();
        for (unsigned i = 1; i < a->nodes.size(); ++i) {
            mesh.vertices.push_back({{}, {0,1,0}, {}, {0.52f,0.88f,0.94f,1}});
            mesh.points.push_back(i-1);
            const auto parent = a->nodes[i].parent;
            if (parent) mesh.lines.insert(mesh.lines.end(), {unsigned(parent-1), i-1});
        }
        model.vertices = model.points = mesh.vertexCount = unsigned(mesh.vertices.size());
        model.lines = mesh.lines.size()/2;
    }
    for (auto& binding : a->bindings) {
        const auto& src = *binding.mesh;
        binding.weights.resize(src.mNumVertices);
        for (unsigned k = 0; k < src.mNumBones; ++k) {
            const auto& bone = *src.mBones[k];
            auto it = lookup.find(bone.mName.C_Str());
            binding.joints.push_back(it == lookup.end() ? SIZE_MAX : it->second);
            if (it == lookup.end()) continue;
            for (unsigned w = 0; w < bone.mNumWeights; ++w) {
                const auto [v, weight] = bone.mWeights[w];
                if (v < src.mNumVertices && weight > 0) binding.weights[v] += weight;
            }
        }
    }
    a->scene.reset(importer.GetOrphanedScene());
    model.animation = std::move(a);
    selectClip(model, 0);
}

void selectClip(Model& model, size_t index) {
    if (!model.animation || index >= model.animation->clips.size()) return;
    auto& motion = *model.animation;
    auto& clip = motion.clips[index];
    // Unkeyed bones must return to the bind pose, even after a different clip.
    for (auto& node : motion.nodes) node.track = nullptr;
    for (const auto& [id, track] : clip.tracks) motion.nodes[id].track = track;
    motion.ticks = clip.ticks;
    motion.center = clip.center;
    motion.scale = clip.scale;
    model.duration = clip.duration;
    model.frames = clip.frames;
    model.floor = clip.floor;
    if (!clip.fitted) {
        // Fit a single stable view to the motion, including translation of the root.
        // Limit startup work for dense models. The source dimensions stay in bind pose.
        const int probes = std::min({model.frames, 65, int(1500000 / model.vertices)});
        if (probes >= 2) {
            Vec3 lo{INFINITY, INFINITY, INFINITY}, hi{-INFINITY, -INFINITY, -INFINITY};
            for (int k = 0; k < probes; ++k) {
                motion.evaluate(model, motion.ticks * k / (probes - 1));
                for (const auto& mesh : model.meshes) for (const auto& v : mesh.vertices)
                    for (int axis = 0; axis < 3; ++axis) {
                        lo[axis] = std::min(lo[axis], v.position[axis]);
                        hi[axis] = std::max(hi[axis], v.position[axis]);
                    }
            }
            const double diagonal = std::hypot(hi[0]-lo[0], hi[1]-lo[1], hi[2]-lo[2]);
            if (std::isfinite(diagonal) && diagonal > 0) {
                for (int axis = 0; axis < 3; ++axis)
                    motion.center[axis] += (double(lo[axis]) + hi[axis]) / (2 * motion.scale);
                if (model.skeleton) for (int axis = 0; axis < 3; ++axis)
                    model.dimensions[axis] = hi[axis] - lo[axis];
                motion.scale *= 2 / diagonal;
                model.floor = float((lo[1] - hi[1]) / diagonal);
            }
        }
        clip.center = motion.center;
        clip.scale = motion.scale;
        clip.floor = model.floor;
        clip.fitted = true;
    }
    poseFrame(model, 0);
}
