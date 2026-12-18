#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "viewport.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "language.hpp"

namespace {
constexpr GLenum arrayBuffer = 0x8892;
constexpr GLenum staticDraw = 0x88E4;
constexpr float halfFov = 0.361f;
constexpr Vec3 displayColors[]{
    {0.46f, 0.73f, 0.75f}, {0.89f, 0.63f, 0.48f}, {0.67f, 0.62f, 0.85f},
    {0.53f, 0.75f, 0.58f}, {0.85f, 0.70f, 0.43f}, {0.82f, 0.55f, 0.67f},
    {0.50f, 0.64f, 0.84f}, {0.68f, 0.75f, 0.48f},
};

template<typename T>
T glFunction(const char* name) {
    auto address = wglGetProcAddress(name);
    auto value = reinterpret_cast<std::uintptr_t>(address);
    return value > 3 && value != std::uintptr_t(-1) ? std::bit_cast<T>(address) : nullptr;
}

float dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
}

bool Viewport::initialize(HWND handle) {
    window = handle;
    dc = GetDC(window);
    PIXELFORMATDESCRIPTOR descriptor{};
    descriptor.nSize = sizeof(descriptor);
    descriptor.nVersion = 1;
    descriptor.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    descriptor.iPixelType = PFD_TYPE_RGBA;
    descriptor.cColorBits = 32;
    descriptor.cDepthBits = 24;
    const int format = ChoosePixelFormat(dc, &descriptor);
    if (!format || !SetPixelFormat(dc, format, &descriptor)) return false;
    context = wglCreateContext(dc);
    if (!context || !wglMakeCurrent(dc, context)) return false;
    genBuffers = glFunction<GenBuffers>("glGenBuffers");
    bindBuffer = glFunction<BindBuffer>("glBindBuffer");
    bufferData = glFunction<BufferData>("glBufferData");
    deleteBuffers = glFunction<DeleteBuffers>("glDeleteBuffers");
    generateMipmap = glFunction<GenerateMipmap>("glGenerateMipmap");
    const GLfloat ambient[] = {0.37f, 0.37f, 0.37f, 1};
    glLightModelfv(GL_LIGHT_MODEL_AMBIENT, ambient);
    glLightModeli(GL_LIGHT_MODEL_TWO_SIDE, GL_TRUE);
    glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);
    glEnable(GL_COLOR_MATERIAL);
    const GLfloat key[] = {0.76f, 0.76f, 0.76f, 1};
    const GLfloat fill[] = {0.27f, 0.29f, 0.31f, 1};
    glLightfv(GL_LIGHT0, GL_DIFFUSE, key);
    glLightfv(GL_LIGHT1, GL_DIFFUSE, fill);
    glEnable(GL_LIGHT0);
    glEnable(GL_LIGHT1);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    fit();
    return true;
}

void Viewport::clearResources() {
    if (!textures.empty()) glDeleteTextures(GLsizei(textures.size()), textures.data());
    if (!buffers.empty()) deleteBuffers(GLsizei(buffers.size()), buffers.data());
    textures.clear();
    buffers.clear();
}

void Viewport::release() {
    if (context) {
        clearResources();
        wglMakeCurrent(nullptr, nullptr);
        wglDeleteContext(context);
        context = nullptr;
    }
    if (dc) {
        ReleaseDC(window, dc);
        dc = nullptr;
    }
}

void Viewport::show(Model incoming) {
    clearResources();
    model = std::move(incoming);
    if (!model.images.empty()) {
        textures.resize(model.images.size());
        glGenTextures(GLsizei(textures.size()), textures.data());
        GLint maximum{};
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maximum);
        for (size_t i = 0; i < textures.size(); ++i) {
            const auto& image = model.images[i];
            glBindTexture(GL_TEXTURE_2D, textures[i]);
            int width = image.width, height = image.height;
            const std::uint8_t* pixels = image.pixels.data();
            std::vector<std::uint8_t> scaled;
            const auto powerOfTwo = [maximum](int size) {
                int result = 1;
                while (result < size && result < maximum) result *= 2;
                return result;
            };
            const int outputWidth = generateMipmap ? std::min(width, maximum) : powerOfTwo(width);
            const int outputHeight = generateMipmap ? std::min(height, maximum) : powerOfTwo(height);
            if (outputWidth != width || outputHeight != height) {
                scaled.resize(size_t(outputWidth) * outputHeight * 4);
                for (int row = 0; row < outputHeight; ++row) {
                    for (int col = 0; col < outputWidth; ++col) {
                        const size_t from = (size_t(row * height / outputHeight) * width + col * width / outputWidth) * 4;
                        const size_t to = (size_t(row) * outputWidth + col) * 4;
                        std::copy_n(pixels + from, 4, scaled.data() + to);
                    }
                }
                width = outputWidth;
                height = outputHeight;
                pixels = scaled.data();
            }
            glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, generateMipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
            if (generateMipmap) generateMipmap(GL_TEXTURE_2D);
            if (glGetError() != GL_NO_ERROR) {
                glDeleteTextures(1, &textures[i]);
                textures[i] = 0;
                model.warnings.push_back(ui::driver);
            }
        }
        model.images.clear();
    }
    if (!model.animation && genBuffers && bindBuffer && bufferData && deleteBuffers && !model.meshes.empty()) {
        buffers.resize(model.meshes.size());
        genBuffers(GLsizei(buffers.size()), buffers.data());
        for (size_t i = 0; i < buffers.size(); ++i) {
            auto& vertices = model.meshes[i].vertices;
            bindBuffer(arrayBuffer, buffers[i]);
            bufferData(arrayBuffer, std::ptrdiff_t(vertices.size() * sizeof(Vertex)), vertices.data(), staticDraw);
            if (glGetError() == GL_NO_ERROR && buffers[i]) std::vector<Vertex>().swap(vertices);
            else {
                deleteBuffers(1, &buffers[i]);
                buffers[i] = 0;
            }
        }
        bindBuffer(arrayBuffer, 0);
    }
    fit();
}

void Viewport::fit() {
    yaw = 0.72f;
    pitch = 0.36f;
    distance = 3.25f;
    target = {};
}

Vec3 Viewport::eyeDirection() const {
    return {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)};
}

void Viewport::orbit(int dx, int dy) {
    yaw = std::remainder(yaw - dx * 0.008f, 6.2831853f);
    pitch = std::clamp(pitch + dy * 0.008f, -1.54f, 1.54f);
}

void Viewport::pan(int dx, int dy, int width, int height) {
    const Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    const auto up = cross(eyeDirection(), right);
    const float factor = 2 * distance * halfFov / std::max(1, std::min(width, height));
    for (int axis = 0; axis < 3; ++axis) target[axis] += factor * (up[axis] * dy - right[axis] * dx);
}

void Viewport::zoom(float ticks) {
    distance = std::clamp(distance * std::pow(0.82f, ticks), 0.015f, 170.0f);
}

void Viewport::drawGrid() const {
    const float step = std::pow(2.0f, std::floor(std::log2(distance / 9)));
    const float extent = step * 25;
    const float y = model.floor - 0.003f;
    const float centerX = std::round(target[0] / step) * step;
    const float centerZ = std::round(target[2] / step) * step;
    glEnable(GL_BLEND);
    glBegin(GL_LINES);
    for (int i = -25; i <= 25; ++i) {
        const float tone = 0.46f;
        const float alpha = (1 - std::abs(i) / 26.0f) * (i % 5 == 0 ? 0.44f : 0.25f);
        const float x = centerX + i * step;
        const float z = centerZ + i * step;
        glColor4f(tone, tone + 0.02f, tone + 0.05f, 0); glVertex3f(x, y, centerZ - extent);
        glColor4f(tone, tone + 0.02f, tone + 0.05f, alpha); glVertex3f(x, y, centerZ);
        glVertex3f(x, y, centerZ);
        glColor4f(tone, tone + 0.02f, tone + 0.05f, 0); glVertex3f(x, y, centerZ + extent);
        glVertex3f(centerX - extent, y, z);
        glColor4f(tone, tone + 0.02f, tone + 0.05f, alpha); glVertex3f(centerX, y, z);
        glVertex3f(centerX, y, z);
        glColor4f(tone, tone + 0.02f, tone + 0.05f, 0); glVertex3f(centerX + extent, y, z);
    }
    glEnd();
    glDisable(GL_BLEND);
}

void Viewport::drawMesh(size_t index, bool outline) const {
    const auto& mesh = model.meshes[index];
    const GLuint buffer = buffers.empty() ? 0 : buffers[index];
    if (bindBuffer) bindBuffer(arrayBuffer, buffer);
    const auto* base = reinterpret_cast<const char*>(mesh.vertices.data());
    const auto attribute = [base, buffer](size_t offset) -> const void* {
        return buffer ? reinterpret_cast<const void*>(offset) : base + offset;
    };
    glVertexPointer(3, GL_FLOAT, sizeof(Vertex), attribute(offsetof(Vertex, position)));
    if (outline) {
        if (overlay == Overlay::vertices) {
            glDrawArrays(GL_POINTS, 0, GLsizei(mesh.vertexCount));
        } else if (overlay == Overlay::polygons && mesh.hasPolygonTopology) {
            if (!mesh.polygonEdges.empty())
                glDrawElements(GL_LINES, GLsizei(mesh.polygonEdges.size()), GL_UNSIGNED_INT, mesh.polygonEdges.data());
        } else if (!mesh.triangles.empty()) {
            glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
            glDrawElements(GL_TRIANGLES, GLsizei(mesh.triangles.size()), GL_UNSIGNED_INT, mesh.triangles.data());
            glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        }
        return;
    }
    glNormalPointer(GL_FLOAT, sizeof(Vertex), attribute(offsetof(Vertex, normal)));
    if (showTextures) glColorPointer(4, GL_FLOAT, sizeof(Vertex), attribute(offsetof(Vertex, color)));
    else glColor3fv(displayColors[mesh.displayColor % std::size(displayColors)].data());
    const GLuint texture = showTextures && mesh.image >= 0 ? textures[mesh.image] : 0;
    if (texture) {
        glEnable(GL_TEXTURE_2D);
        glEnableClientState(GL_TEXTURE_COORD_ARRAY);
        glBindTexture(GL_TEXTURE_2D, texture);
        glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), attribute(offsetof(Vertex, uv)));
    }
    if (showTextures && mesh.alpha == Alpha::mask) {
        glEnable(GL_ALPHA_TEST);
        glAlphaFunc(GL_GEQUAL, mesh.cutoff);
    }
    glEnable(GL_LIGHTING);
    if (!mesh.triangles.empty()) glDrawElements(GL_TRIANGLES, GLsizei(mesh.triangles.size()), GL_UNSIGNED_INT, mesh.triangles.data());
    glDisable(GL_LIGHTING);
    if (model.skeleton) {
        glLineWidth(4);
        glPointSize(9);
    }
    if (!mesh.lines.empty()) glDrawElements(GL_LINES, GLsizei(mesh.lines.size()), GL_UNSIGNED_INT, mesh.lines.data());
    if (!mesh.points.empty()) glDrawElements(GL_POINTS, GLsizei(mesh.points.size()), GL_UNSIGNED_INT, mesh.points.data());
    if (model.skeleton) {
        glLineWidth(1);
        glPointSize(3);
    }
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_TEXTURE_2D);
    glDisableClientState(GL_TEXTURE_COORD_ARRAY);
}

void Viewport::paint(int width, int height) {
    if (!context || width <= 0 || height <= 0) return;
    glViewport(0, 0, width, height);
    glClear(GL_DEPTH_BUFFER_BIT);
    glDisable(GL_DEPTH_TEST);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    glBegin(GL_QUADS);
    glColor3f(0.113f, 0.126f, 0.145f); glVertex2f(-1, -1); glVertex2f(1, -1);
    glColor3f(0.169f, 0.181f, 0.198f); glVertex2f(1, 1); glVertex2f(-1, 1);
    glEnd();

    const double aspect = double(width) / height;
    const double nearPlane = std::max(0.0005, double(distance) * 0.005);
    const double halfHeight = nearPlane * halfFov * std::max(1.0, 1 / aspect);
    glMatrixMode(GL_PROJECTION);
    glLoadIdentity();
    glFrustum(-halfHeight * aspect, halfHeight * aspect, -halfHeight, halfHeight, nearPlane,
              std::max(120.0, double(distance) * 12));
    glMatrixMode(GL_MODELVIEW);
    glLoadIdentity();
    const GLfloat key[] = {0.4f, 0.75f, 0.75f, 0};
    const GLfloat fill[] = {-0.65f, -0.15f, 0.55f, 0};
    glLightfv(GL_LIGHT0, GL_POSITION, key);
    glLightfv(GL_LIGHT1, GL_POSITION, fill);
    const auto back = eyeDirection();
    const Vec3 right{std::cos(yaw), 0, -std::sin(yaw)};
    const auto up = cross(back, right);
    const GLfloat view[] = {
        right[0], up[0], back[0], 0,
        right[1], up[1], back[1], 0,
        right[2], up[2], back[2], 0,
        -dot(right, target), -dot(up, target), -dot(back, target) - distance, 1,
    };
    glLoadMatrixf(view);
    if (grid) drawGrid();

    glEnable(GL_DEPTH_TEST);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnableClientState(GL_NORMAL_ARRAY);
    if (showTextures) glEnableClientState(GL_COLOR_ARRAY);
    glPointSize(3);
    if (wire) {
        glEnable(GL_POLYGON_OFFSET_FILL);
        glPolygonOffset(1, 1);
    }
    std::vector<size_t> transparent;
    for (size_t i = 0; i < model.meshes.size(); ++i) {
        if (showTextures && model.meshes[i].alpha == Alpha::blend) transparent.push_back(i);
        else drawMesh(i, false);
    }
    std::stable_sort(transparent.begin(), transparent.end(), [&](size_t a, size_t b) {
        return dot(model.meshes[a].center, back) < dot(model.meshes[b].center, back);
    });
    glEnable(GL_BLEND);
    glDepthMask(GL_FALSE);
    for (size_t index : transparent) drawMesh(index, false);
    glDepthMask(GL_TRUE);
    glDisable(GL_BLEND);
    glDisable(GL_POLYGON_OFFSET_FILL);
    glDisableClientState(GL_COLOR_ARRAY);
    glDisableClientState(GL_NORMAL_ARRAY);
    if (wire) {
        glDepthFunc(GL_LEQUAL);
        glPointSize(5);
        glColor3f(0.72f, 0.91f, 0.95f);
        for (size_t i = 0; i < model.meshes.size(); ++i) drawMesh(i, true);
        glDepthFunc(GL_LESS);
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    if (bindBuffer) bindBuffer(arrayBuffer, 0);
    SwapBuffers(dc);
}
