#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "viewport.hpp"
#include "thumbnail.hpp"
#include <windowsx.h>
#include <commdlg.h>
#include <shellapi.h>
#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <cstring>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

namespace {
constexpr wchar_t title[] = L"Контур 3D";
constexpr COLORREF chrome = RGB(22, 24, 28);
constexpr COLORREF panel = RGB(28, 31, 36);
constexpr COLORREF text = RGB(233, 237, 241);
constexpr COLORREF muted = RGB(164, 174, 185);
constexpr COLORREF accent = RGB(151, 218, 227);
constexpr COLORREF warning = RGB(251, 191, 131);
constexpr UINT_PTR loadTimer = 1;
constexpr UINT_PTR copyTimer = 2;
constexpr UINT initializeGraphics = WM_APP + 1;
enum Control { openFile = 100, fitView, floorGrid, wireframe, details, textures, copyPath,
               vertices, polygons, triangles, welcomeOpen };
constexpr int controlCount = welcomeOpen - openFile + 1;
constexpr wchar_t mouseHelp[] = L"ЛКМ  Вращать     ПКМ  Сдвигать     Колесо  Масштаб";

std::wstring count(std::uint64_t number);

struct App {
    HWND frame{}, canvas{}, info{}, empty{}, hint{}, notice{};
    HWND buttons[controlCount]{};
    HFONT font{}, strong{}, heading{};
    UINT dpi = 96;
    Viewport view;
    std::thread worker;
    Model loaded;
    std::atomic<bool> ready{false};
    std::optional<fs::path> pending;
    fs::path current, requested;
    std::wstring status;
    std::wstring detail;
    bool statusWarning = false;
    const wchar_t* copyFeedback{};
    bool copied = false;
    bool orbiting = false;
    bool panning = false;
    bool closing = false;
    bool glReady = false;
    bool glFailed = false;
    POINT cursor{};

    ~App() { if (worker.joinable()) worker.join(); }

    int scale(int value) const { return MulDiv(value, dpi, 96); }
    HWND button(int id) const { return buttons[id - openFile]; }

    void makeFonts() {
        if (font) DeleteObject(font);
        if (strong) DeleteObject(strong);
        if (heading) DeleteObject(heading);
        const auto make = [&](int size, int weight) {
            return CreateFontW(-scale(size), 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                               OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                               DEFAULT_PITCH, L"Segoe UI");
        };
        font = make(13, FW_NORMAL);
        strong = make(13, FW_SEMIBOLD);
        heading = make(21, FW_SEMIBOLD);
        for (auto button : buttons) if (button) SendMessageW(button, WM_SETFONT, WPARAM(font), TRUE);
    }

    void layout(int width, int height) {
        const int inset = scale(10), gap = scale(6), barHeight = scale(32);
        SetWindowPos(canvas, HWND_BOTTOM, 0, 0, width, height, SWP_NOACTIVATE);
        const auto place = [](HWND window, int x, int y, int w, int h) {
            SetWindowPos(window, HWND_TOP, x, y, std::max(1, w), h, SWP_NOACTIVATE);
        };
        const int ids[]{openFile, fitView, floorGrid, wireframe, textures};
        const int widths[]{85, 123, 108, 130, 143};
        const int infoWidth = scale(213);
        const bool stacked = width < scale(855) && !current.empty();
        int left = inset, top = inset;
        for (int i = 0; i < int(std::size(ids)); ++i) {
            const int w = scale(widths[i]);
            if (left > inset && left + w > width - inset) {
                left = inset;
                top += barHeight + gap;
            }
            place(button(ids[i]), left, top, w, barHeight);
            left += w + gap;
        }
        const int infoLeft = width - inset - infoWidth;
        const int infoTop = stacked ? top + barHeight + gap : inset;
        const int rowHeight = scale(21);
        const int infoHeight = scale(26) + rowHeight * (view.model.lines || view.model.points ? 5 : 4);
        place(info, infoLeft, infoTop, infoWidth, infoHeight);
        for (int i = 0; i < 3; ++i) {
            place(button(vertices + i), infoLeft + scale(5), infoTop + scale(23) + i * rowHeight,
                  infoWidth - scale(10), rowHeight);
        }
        const int emptyWidth = scale(424), emptyHeight = scale(175);
        const int welcomeTop = (height - emptyHeight) / 2;
        const int welcomeWidth = scale(160);
        place(empty, (width - emptyWidth) / 2, welcomeTop, emptyWidth, emptyHeight);
        place(button(welcomeOpen), (width - welcomeWidth) / 2, welcomeTop + scale(90), welcomeWidth, scale(36));

        const int bottom = height - inset - scale(24);
        const bool hasHint = !current.empty() && detail.empty() && width >= scale(720);
        const int rightWidth = !detail.empty() ? scale(106) : hasHint ? scale(355) : 0;
        ShowWindow(hint, hasHint ? SW_SHOWNA : SW_HIDE);
        place(hint, width - inset - rightWidth, bottom, rightWidth, scale(24));
        place(button(details), width - inset - rightWidth, bottom, rightWidth, scale(24));
        const auto path = current.native();
        HDC dc = GetDC(frame);
        auto oldFont = SelectObject(dc, font);
        SIZE pathSize{};
        GetTextExtentPoint32W(dc, path.c_str(), int(path.size()), &pathSize);
        SelectObject(dc, oldFont);
        ReleaseDC(frame, dc);
        const int available = width - 2 * inset - rightWidth - (rightWidth ? gap : 0);
        place(button(copyPath), inset, bottom, std::min(available, std::max(scale(133), int(pathSize.cx) + scale(14))),
              scale(24));
        place(notice, inset, current.empty() ? bottom : bottom - scale(27),
              std::min(available, scale(400)), scale(24));
        InvalidateRect(canvas, nullptr, FALSE);
    }

    void update() {
        const bool hasModel = !current.empty();
        ShowWindow(info, hasModel ? SW_SHOWNA : SW_HIDE);
        ShowWindow(empty, hasModel ? SW_HIDE : SW_SHOWNA);
        ShowWindow(button(welcomeOpen), !hasModel && !worker.joinable() && !glFailed ? SW_SHOWNA : SW_HIDE);
        for (int id : {openFile, fitView, floorGrid, wireframe, textures})
            ShowWindow(button(id), hasModel ? SW_SHOWNA : SW_HIDE);
        ShowWindow(notice, !status.empty() && (hasModel || !worker.joinable()) ? SW_SHOWNA : SW_HIDE);
        ShowWindow(button(details), detail.empty() ? SW_HIDE : SW_SHOWNA);
        ShowWindow(button(copyPath), current.empty() ? SW_HIDE : SW_SHOWNA);
        EnableWindow(button(fitView), !current.empty());
        EnableWindow(button(wireframe), !current.empty());
        EnableWindow(button(textures), !current.empty());
        SetWindowTextW(button(textures), view.model.cad ? L"Цвета модели" : L"Текстуры модели");
        SetWindowTextW(button(polygons), view.model.cad ? L"Грани" : L"Полигоны");
        for (int id = vertices; id <= triangles; ++id) {
            ShowWindow(button(id), current.empty() ? SW_HIDE : SW_SHOWNA);
            EnableWindow(button(id), id == vertices || view.model.triangles != 0);
        }
        SetWindowTextW(button(copyPath), current.c_str());
        RECT area{};
        GetClientRect(frame, &area);
        layout(area.right, area.bottom);
        InvalidateRect(info, nullptr, FALSE);
        InvalidateRect(empty, nullptr, FALSE);
        InvalidateRect(notice, nullptr, FALSE);
        for (auto handle : buttons) InvalidateRect(handle, nullptr, FALSE);
    }

    void startLoad(fs::path file) {
        if (glFailed) return;
        if (worker.joinable()) {
            pending = std::move(file);
            return;
        }
        std::error_code error;
        auto absolute = fs::absolute(file, error);
        requested = error ? std::move(file) : std::move(absolute);
        status = L"Открываем " + requested.filename().wstring() + L"…";
        statusWarning = false;
        detail.clear();
        ready.store(false, std::memory_order_relaxed);
        worker = std::thread([this, path = requested] {
            try {
                loaded = loadModel(path);
            } catch (const std::exception& failure) {
                loaded.error = wide(failure.what());
            }
            ready.store(true, std::memory_order_release);
        });
        SetTimer(frame, loadTimer, 20, nullptr);
        update();
    }

    void finishLoad() {
        if (!worker.joinable() || !ready.load(std::memory_order_acquire)) return;
        worker.join();
        auto model = std::exchange(loaded, {});
        KillTimer(frame, loadTimer);
        if (closing) {
            DestroyWindow(frame);
            return;
        }
        if (glFailed) return;
        if (pending) {
            auto next = std::move(*pending);
            pending.reset();
            startLoad(std::move(next));
            return;
        }
        detail = model.error;
        if (model.error.empty()) {
            current = requested;
            copyFeedback = nullptr;
            if (!model.triangles) view.overlay = Overlay::vertices;
            view.show(std::move(model));
            for (const auto& issue : view.model.warnings) {
                if (!detail.empty()) detail += L"\r\n";
                detail += issue;
            }
            auto caption = current.filename().wstring() + L"  ·  " + title;
            SetWindowTextW(frame, caption.c_str());
            status = detail.empty() ? L"" : L"Есть предупреждения";
        } else {
            for (const auto& issue : model.warnings) detail += L"\r\n" + issue;
            status = L"Не удалось открыть " + requested.filename().wstring();
        }
        statusWarning = !detail.empty();
        update();
    }

    void pick() {
        wchar_t file[32768]{};
        OPENFILENAMEW dialog{};
        dialog.lStructSize = sizeof(dialog);
        dialog.hwndOwner = frame;
        dialog.lpstrFilter = L"3D-модели\0*.obj;*.ply;*.stl;*.fbx;*.glb;*.gltf;*.step;*.stp\0"
                             L"Модели STEP (*.step;*.stp)\0*.step;*.stp\0Все файлы\0*.*\0";
        dialog.lpstrFile = file;
        dialog.nMaxFile = DWORD(std::size(file));
        dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&dialog)) startLoad(file);
    }

    void action(int id) {
        switch (id) {
        case openFile:
        case welcomeOpen: if (!glFailed) pick(); break;
        case fitView: view.fit(); break;
        case floorGrid: view.grid = !view.grid; break;
        case wireframe: if (!current.empty()) view.wire = !view.wire; break;
        case textures: if (!current.empty()) view.showTextures = !view.showTextures; break;
        case vertices:
        case polygons:
        case triangles:
            if (current.empty() || (id != vertices && !view.model.triangles)) break;
            view.overlay = static_cast<Overlay>(id - vertices);
            view.wire = true;
            break;
        case copyPath:
            if (!current.empty()) copyCurrentPath();
            return;
        case details:
            if (!detail.empty()) MessageBoxW(frame, detail.c_str(), title, MB_OK | MB_ICONINFORMATION);
            return;
        }
        for (int toggle : {floorGrid, wireframe, textures, vertices, polygons, triangles})
            InvalidateRect(button(toggle), nullptr, FALSE);
        InvalidateRect(canvas, nullptr, FALSE);
    }

    void copyCurrentPath() {
        const auto& path = current.native();
        const auto bytes = (path.size() + 1) * sizeof(wchar_t);
        copied = false;
        if (HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, bytes)) {
            if (void* memory = GlobalLock(data)) {
                std::memcpy(memory, path.c_str(), bytes);
                GlobalUnlock(data);
                if (OpenClipboard(frame)) {
                    if (EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, data)) {
                        data = nullptr;
                        copied = true;
                    }
                    CloseClipboard();
                }
            }
            if (data) GlobalFree(data);
        }
        copyFeedback = copied ? L"Путь скопирован" : L"Не удалось скопировать";
        SetTimer(frame, copyTimer, 1500, nullptr);
        InvalidateRect(button(copyPath), nullptr, FALSE);
    }
};

App* app{};

void fill(HDC dc, const RECT& rect, COLORREF color) {
    auto brush = CreateSolidBrush(color);
    FillRect(dc, &rect, brush);
    DeleteObject(brush);
}

void label(HDC dc, std::wstring_view value, RECT bounds, HFONT font, COLORREF color, UINT flags) {
    auto old = SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, color);
    DrawTextW(dc, value.data(), int(value.size()), &bounds, flags | DT_NOPREFIX);
    SelectObject(dc, old);
}

std::wstring count(std::uint64_t number) {
    auto value = std::to_wstring(number);
    for (int i = int(value.size()) - 3; i > 0; i -= 3) value.insert(size_t(i), 1, L'\u202f');
    return value;
}

LRESULT CALLBACK overlayProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_ERASEBKGND) return TRUE;
    if (message == WM_NCHITTEST) return HTTRANSPARENT;
    if (message != WM_PAINT) return DefWindowProcW(window, message, wParam, lParam);
    PAINTSTRUCT paint{};
    HDC dc = BeginPaint(window, &paint);
    RECT rect{};
    GetClientRect(window, &rect);
    fill(dc, rect, window == app->hint || window == app->notice ? RGB(29, 33, 39) : panel);
    const int padding = app->scale(10);
    if (window == app->hint) {
        label(dc, mouseHelp, {padding, 0, rect.right - padding, rect.bottom}, app->font, muted,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    } else if (window == app->notice) {
        label(dc, app->status, {padding, 0, rect.right - padding, rect.bottom}, app->font,
              app->statusWarning ? warning : muted, DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else if (window == app->empty) {
        const bool loading = app->worker.joinable();
        label(dc, loading ? L"Загрузка модели…" : app->glFailed ? L"3D-сцена недоступна" : L"Откройте 3D-модель",
              {padding, app->scale(22), rect.right - padding, app->scale(55)}, app->heading, text,
              DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        label(dc, loading ? app->requested.filename().wstring() : L"Перетащите файл в окно",
              {padding, app->scale(55), rect.right - padding, app->scale(80)}, app->font, muted,
              DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
        label(dc, L"OBJ  ·  PLY  ·  STL  ·  FBX  ·  GLB  ·  glTF  ·  STEP",
              {padding, app->scale(135), rect.right - padding, app->scale(159)}, app->font, muted,
              DT_CENTER | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    } else {
        const auto& model = app->view.model;
        const int rowHeight = app->scale(21);
        int y = app->scale(23) + 3 * rowHeight;
        auto row = [&](std::wstring_view name, std::wstring value) {
            label(dc, name, {padding, y, rect.right - padding, y + rowHeight}, app->font, muted,
                  DT_SINGLELINE | DT_VCENTER);
            label(dc, value, {app->scale(69), y, rect.right - padding, y + rowHeight}, app->strong, text,
                  DT_RIGHT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
            y += rowHeight;
        };
        label(dc, L"Геометрия", {padding, 0, rect.right - padding, app->scale(23)}, app->strong, accent,
              DT_CENTER | DT_SINGLELINE | DT_VCENTER);
        if (model.points || model.lines) row(model.points ? L"Точки / линии" : L"Линии",
            model.points ? count(model.points) + L" / " + count(model.lines) : count(model.lines));
        wchar_t dimensions[100]{};
        std::swprintf(dimensions, std::size(dimensions), L"%.3g × %.3g × %.3g",
                      model.dimensions[0], model.dimensions[1], model.dimensions[2]);
        row(model.cad ? L"Габариты, мм" : L"Габариты", dimensions);
    }
    EndPaint(window, &paint);
    return 0;
}

LRESULT CALLBACK canvasProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_ERASEBKGND: return TRUE;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        BeginPaint(window, &paint);
        RECT bounds{};
        GetClientRect(window, &bounds);
        if (app->glReady) app->view.paint(bounds.right, bounds.bottom);
        else fill(paint.hdc, bounds, panel);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_LBUTTONDOWN:
    case WM_RBUTTONDOWN:
    case WM_MBUTTONDOWN:
        SetFocus(window);
        SetCapture(window);
        app->orbiting = message == WM_LBUTTONDOWN && !(wParam & MK_SHIFT);
        app->panning = !app->orbiting;
        app->cursor = {GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        return 0;
    case WM_LBUTTONUP:
    case WM_RBUTTONUP:
    case WM_MBUTTONUP:
        ReleaseCapture();
        return 0;
    case WM_CAPTURECHANGED:
        app->orbiting = app->panning = false;
        return 0;
    case WM_MOUSEMOVE:
        if (app->orbiting || app->panning) {
            POINT cursor{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            int dx = cursor.x - app->cursor.x, dy = cursor.y - app->cursor.y;
            app->cursor = cursor;
            RECT area{};
            GetClientRect(window, &area);
            if (app->orbiting) app->view.orbit(dx, dy);
            else app->view.pan(dx, dy, area.right, area.bottom);
            InvalidateRect(window, nullptr, FALSE);
        }
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void drawButton(const DRAWITEMSTRUCT& item) {
    const auto id = item.CtlID;
    const bool geometry = id >= vertices && id <= triangles;
    const bool path = id == copyPath;
    const bool active = (id == floorGrid && app->view.grid) || (id == wireframe && app->view.wire) ||
                        (id == textures && app->view.showTextures) ||
                        (geometry && app->view.wire && id - vertices == unsigned(app->view.overlay));
    const bool primary = id == openFile || id == welcomeOpen;
    const bool disabled = item.itemState & ODS_DISABLED;
    const COLORREF background = primary ? accent : active ? RGB(42, 64, 69) : geometry ? panel : RGB(29, 33, 39);
    const COLORREF border = active ? RGB(96, 153, 159) : RGB(59, 67, 76);
    if (!geometry && !path) fill(item.hDC, item.rcItem, primary ? accent : border);
    RECT inside = item.rcItem;
    if (!geometry && !path) InflateRect(&inside, -1, -1);
    fill(item.hDC, inside, item.itemState & ODS_SELECTED ? RGB(98, 144, 153) : background);
    wchar_t caption[48]{};
    GetWindowTextW(item.hwndItem, caption, int(std::size(caption)));
    if (geometry) {
        const auto& model = app->view.model;
        const std::uint64_t values[]{model.vertices, model.faces, model.triangles};
        const RECT bounds{inside.left + app->scale(5), inside.top, inside.right - app->scale(5), inside.bottom};
        label(item.hDC, caption, bounds, app->font, active ? accent : muted, DT_SINGLELINE | DT_VCENTER);
        label(item.hDC, count(values[id - vertices]), bounds, app->strong, active ? accent : text,
              DT_RIGHT | DT_SINGLELINE | DT_VCENTER);
    } else if (path) {
        const RECT bounds{inside.left + app->scale(7), inside.top, inside.right - app->scale(7), inside.bottom};
        const std::wstring_view value = app->copyFeedback ? app->copyFeedback : std::wstring_view(app->current.native());
        const COLORREF color = app->copyFeedback ? (app->copied ? accent : warning) : muted;
        label(item.hDC, value, bounds, app->font, color,
              DT_SINGLELINE | DT_VCENTER | DT_PATH_ELLIPSIS);
    } else {
        label(item.hDC, caption, inside, app->strong,
              disabled ? RGB(112, 121, 130) : primary ? RGB(16, 29, 34) : active ? accent : text,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }
    if (item.itemState & ODS_FOCUS) {
        InflateRect(&inside, -app->scale(3), -app->scale(3));
        DrawFocusRect(item.hDC, &inside);
    }
}

LRESULT CALLBACK mainProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        app->frame = window;
        app->dpi = GetDpiForWindow(window);
        const auto instance = GetModuleHandleW(nullptr);
        app->canvas = CreateWindowExW(0, L"KonturCanvas", L"", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS,
                                     0, 0, 1, 1, window, nullptr, instance, nullptr);
        app->info = CreateWindowExW(0, L"KonturOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                   0, 0, 1, 1, window, nullptr, instance, nullptr);
        app->empty = CreateWindowExW(0, L"KonturOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                    0, 0, 1, 1, window, nullptr, instance, nullptr);
        app->hint = CreateWindowExW(0, L"KonturOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                   0, 0, 1, 1, window, nullptr, instance, nullptr);
        app->notice = CreateWindowExW(0, L"KonturOverlay", L"", WS_CHILD | WS_CLIPSIBLINGS,
                                     0, 0, 1, 1, window, nullptr, instance, nullptr);
        const wchar_t* labels[]{L"Открыть…", L"Вписать в кадр", L"Сетка пола", L"Каркас модели", L"Подробности",
                                L"Текстуры модели", L"", L"Вершины", L"Полигоны", L"Треугольники", L"Открыть файл…"};
        for (int i = 0; i < controlCount; ++i) {
            app->buttons[i] = CreateWindowExW(0, L"BUTTON", labels[i],
                WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_CLIPSIBLINGS | BS_OWNERDRAW,
                0, 0, 1, 1, window, HMENU(INT_PTR(openFile + i)), instance, nullptr);
        }
        app->makeFonts();
        BOOL dark = TRUE;
        DwmSetWindowAttribute(window, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
        DwmSetWindowAttribute(window, DWMWA_CAPTION_COLOR, &chrome, sizeof(chrome));
        DwmSetWindowAttribute(window, DWMWA_BORDER_COLOR, &chrome, sizeof(chrome));
        DwmSetWindowAttribute(window, DWMWA_TEXT_COLOR, &text, sizeof(text));
        DragAcceptFiles(window, TRUE);
        app->update();
        return 0;
    }
    case initializeGraphics:
        app->glReady = app->view.initialize(app->canvas);
        app->glFailed = !app->glReady;
        if (!app->glReady) {
            app->status = L"Не удалось запустить OpenGL.";
            app->statusWarning = true;
            EnableWindow(app->buttons[0], FALSE);
        }
        app->update();
        return 0;
    case WM_ERASEBKGND: return TRUE;
    case WM_SIZE:
        if (app->canvas && wParam != SIZE_MINIMIZED) app->layout(LOWORD(lParam), HIWORD(lParam));
        return 0;
    case WM_DPICHANGED: {
        app->dpi = HIWORD(wParam);
        app->makeFonts();
        const auto& area = *reinterpret_cast<RECT*>(lParam);
        SetWindowPos(window, nullptr, area.left, area.top, area.right - area.left, area.bottom - area.top, SWP_NOZORDER);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* limits = reinterpret_cast<MINMAXINFO*>(lParam);
        limits->ptMinTrackSize = {app->scale(584), app->scale(360)};
        return 0;
    }
    case WM_DRAWITEM:
        drawButton(*reinterpret_cast<DRAWITEMSTRUCT*>(lParam));
        return TRUE;
    case WM_COMMAND:
        if (LOWORD(wParam) >= openFile && LOWORD(wParam) <= welcomeOpen) app->action(LOWORD(wParam));
        return 0;
    case WM_MOUSEWHEEL:
        app->view.zoom(float(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA);
        InvalidateRect(app->canvas, nullptr, FALSE);
        return 0;
    case WM_DROPFILES: {
        const auto drop = reinterpret_cast<HDROP>(wParam);
        UINT size = DragQueryFileW(drop, 0, nullptr, 0);
        if (size) {
            std::wstring file(size + 1, L'\0');
            DragQueryFileW(drop, 0, file.data(), size + 1);
            file.resize(size);
            app->startLoad(file);
        }
        DragFinish(drop);
        return 0;
    }
    case WM_TIMER:
        if (wParam == loadTimer) app->finishLoad();
        if (wParam == copyTimer) {
            KillTimer(window, copyTimer);
            app->copyFeedback = nullptr;
            InvalidateRect(app->button(copyPath), nullptr, FALSE);
        }
        return 0;
    case WM_PAINT: {
        PAINTSTRUCT paint{};
        HDC dc = BeginPaint(window, &paint);
        RECT area{};
        GetClientRect(window, &area);
        fill(dc, area, chrome);
        EndPaint(window, &paint);
        return 0;
    }
    case WM_CLOSE:
        if (app->worker.joinable()) {
            app->closing = true;
            app->pending.reset();
            ShowWindow(window, SW_HIDE);
            return 0;
        }
        DestroyWindow(window);
        return 0;
    case WM_DESTROY:
        app->view.release();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void registerWindow(HINSTANCE instance, const wchar_t* name, WNDPROC proc, UINT style, HICON icon = nullptr) {
    WNDCLASSEXW type{};
    type.cbSize = sizeof(type);
    type.style = style;
    type.lpfnWndProc = proc;
    type.hInstance = instance;
    type.hIcon = icon;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.lpszClassName = name;
    RegisterClassExW(&type);
}
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    int argc = 0;
    auto argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv && argc == 3 && std::wstring_view(argv[1]) == L"--thumbnail") {
        wchar_t* end{};
        const auto handle = std::wcstoull(argv[2], &end, 10);
        const bool valid = handle && end && !*end;
        LocalFree(argv);
        return valid ? thumbnail::run(handle) : 1;
    }
    const fs::path startupModel = argv && argc > 1 ? argv[1] : L"";
    if (argv) LocalFree(argv);
    App state;
    app = &state;
    registerWindow(instance, L"KonturCanvas", canvasProc, CS_OWNDC | CS_HREDRAW | CS_VREDRAW);
    registerWindow(instance, L"KonturOverlay", overlayProc, CS_HREDRAW | CS_VREDRAW);
    auto icon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    registerWindow(instance, L"Kontur3D", mainProc, CS_HREDRAW | CS_VREDRAW, icon);
    const auto dpi = GetDpiForSystem();
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int width = std::min(int(work.right - work.left), MulDiv(1000, dpi, 96));
    const int height = std::min(int(work.bottom - work.top), MulDiv(710, dpi, 96));
    HWND frame = CreateWindowExW(0, L"Kontur3D", title, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        work.left + (work.right - work.left - width) / 2, work.top + (work.bottom - work.top - height) / 2,
        width, height, nullptr, nullptr, instance, nullptr);
    if (!frame) return 1;
    const ACCEL shortcuts[]{{FVIRTKEY | FCONTROL, 'O', openFile}, {FVIRTKEY, 'F', fitView},
                            {FVIRTKEY, 'G', floorGrid}, {FVIRTKEY, 'W', wireframe},
                            {FVIRTKEY, 'T', textures}};
    auto keys = CreateAcceleratorTableW(const_cast<ACCEL*>(shortcuts), int(std::size(shortcuts)));
    ShowWindow(frame, show);
    UpdateWindow(frame);
    PostMessageW(frame, initializeGraphics, 0, 0);
    if (!startupModel.empty()) state.startLoad(startupModel);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (TranslateAcceleratorW(frame, keys, &message)) continue;
        if (message.message == WM_KEYDOWN && (message.wParam == VK_TAB || message.wParam == VK_RETURN) &&
            IsDialogMessageW(frame, &message)) continue;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    DestroyAcceleratorTable(keys);
    DeleteObject(state.font);
    DeleteObject(state.strong);
    DeleteObject(state.heading);
    return int(message.wParam);
}
