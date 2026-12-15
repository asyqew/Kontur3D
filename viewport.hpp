#pragma once

#include "model.hpp"
#include <windows.h>
#include <GL/gl.h>

enum class Overlay { vertices, polygons, triangles };

class Viewport {
public:
    bool initialize(HWND window);
    void release();
    void show(Model model);
    void paint(int width, int height);
    void fit();
    void orbit(int dx, int dy);
    void pan(int dx, int dy, int width, int height);
    void zoom(float ticks);

    bool grid = true;
    bool wire = false;
    bool showTextures = true;
    Overlay overlay = Overlay::polygons;
    Model model;
private:
    using GenBuffers = void (APIENTRY*)(GLsizei, GLuint*);
    using BindBuffer = void (APIENTRY*)(GLenum, GLuint);
    using BufferData = void (APIENTRY*)(GLenum, std::ptrdiff_t, const void*, GLenum);
    using DeleteBuffers = void (APIENTRY*)(GLsizei, const GLuint*);
    using GenerateMipmap = void (APIENTRY*)(GLenum);

    void clearResources();
    void drawGrid() const;
    void drawMesh(size_t index, bool outline) const;
    Vec3 eyeDirection() const;

    HWND window{};
    HDC dc{};
    HGLRC context{};
    GenBuffers genBuffers{};
    BindBuffer bindBuffer{};
    BufferData bufferData{};
    DeleteBuffers deleteBuffers{};
    GenerateMipmap generateMipmap{};
    std::vector<GLuint> textures, buffers;
    float yaw{}, pitch{}, distance{};
    Vec3 target{};
};
