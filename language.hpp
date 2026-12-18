#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winnls.h>

namespace ui {
constexpr bool russian(LANGID language) {
    return PRIMARYLANGID(language) == LANG_RUSSIAN;
}

inline bool useRussian() {
    // A per-process override lets us test both languages on one Windows installation.
    wchar_t value[3]{};
    if (GetEnvironmentVariableW(L"KONTUR3D_LANG", value, 3) == 2) {
        if (lstrcmpiW(value, L"en") == 0) return false;
        if (lstrcmpiW(value, L"ru") == 0) return true;
    }
    return russian(GetUserDefaultUILanguage());
}

inline const bool ru = useRussian();
inline const auto filter = ru
    ? L"3D-модели\0*.obj;*.ply;*.stl;*.fbx;*.glb;*.gltf;*.step;*.stp\0Модели STEP (*.step;*.stp)\0*.step;*.stp\0Все файлы\0*.*\0"
    : L"3D models\0*.obj;*.ply;*.stl;*.fbx;*.glb;*.gltf;*.step;*.stp\0STEP models (*.step;*.stp)\0*.step;*.stp\0All files\0*.*\0";
inline const auto title = ru ? L"Контур 3D" : L"Kontur 3D";
inline const auto mouseHelp = ru ? L"ЛКМ  Вращать     ПКМ  Сдвигать     Колесо  Масштаб" : L"Left drag  Orbit     Right drag  Pan     Wheel  Zoom";
inline const auto colors = ru ? L"Цвета модели" : L"Model colors";
inline const auto textures = ru ? L"Текстуры модели" : L"Textures";
inline const auto faces = ru ? L"Грани" : L"Faces";
inline const auto polygons = ru ? L"Полигоны" : L"Polygons";
inline const auto opening = ru ? L"Открываем " : L"Opening ";
inline const auto warnings = ru ? L"Есть предупреждения" : L"Warnings";
inline const auto openFailed = ru ? L"Не удалось открыть " : L"Could not open ";
inline const auto copied = ru ? L"Путь скопирован" : L"Path copied";
inline const auto copyFailed = ru ? L"Не удалось скопировать" : L"Could not copy path";
inline const auto loading = ru ? L"Загрузка модели…" : L"Loading model…";
inline const auto unavailable = ru ? L"3D-сцена недоступна" : L"3D view unavailable";
inline const auto welcome = ru ? L"Откройте 3D-модель" : L"Open a 3D model";
inline const auto drop = ru ? L"Перетащите файл в окно" : L"Drop a file here";
inline const auto geometry = ru ? L"Геометрия" : L"Geometry";
inline const auto pointsLines = ru ? L"Точки / линии" : L"Points / lines";
inline const auto lines = ru ? L"Линии" : L"Lines";
inline const auto boundsMm = ru ? L"Габариты, мм" : L"Size (mm)";
inline const auto bounds = ru ? L"Габариты" : L"Size";
inline const auto open = ru ? L"Открыть…" : L"Open…";
inline const auto fit = ru ? L"Вписать в кадр" : L"Fit to view";
inline const auto grid = ru ? L"Сетка пола" : L"Floor grid";
inline const auto wire = ru ? L"Каркас модели" : L"Wireframe";
inline const auto details = ru ? L"Подробности" : L"Details";
inline const auto vertices = ru ? L"Вершины" : L"Vertices";
inline const auto triangles = ru ? L"Треугольники" : L"Triangles";
inline const auto openFile = ru ? L"Открыть файл…" : L"Open file…";
inline const auto glError = ru ? L"Не удалось запустить OpenGL." : L"Could not initialize OpenGL.";
inline const auto moduleError = ru ? L"Не удалось загрузить модуль импорта STEP (код " : L"Could not load the STEP importer (error ";
inline const auto textureMissing = ru ? L"Текстура недоступна: " : L"Missing texture: ";
inline const auto supported = ru ? L"Поддерживаются OBJ, PLY, STL, FBX, GLB, glTF и STEP." : L"Supported formats include OBJ, PLY, STL, FBX, GLB, glTF and STEP.";
inline const auto missing = ru ? L"Файл недоступен: " : L"Missing file: ";
inline const auto readFailed = ru ? L"Не удалось прочитать модель." : L"Could not read the model.";
inline const auto invalid = ru ? L"В файле нет геометрии с корректными координатами." : L"The file contains no geometry with valid coordinates.";
inline const auto empty = ru ? L"В файле нет вершин." : L"The file contains no vertices.";
inline const auto stepSize = ru ? L"Не удалось вычислить габариты модели STEP." : L"Could not measure the STEP model.";
inline const auto stepRange = ru ? L"Координаты модели STEP выходят за допустимые пределы." : L"STEP coordinates are out of range.";
inline const auto stepPartial = ru ? L"Часть поверхностей STEP не удалось подготовить для показа." : L"Some STEP surfaces could not be displayed.";
inline const auto stepEmpty = ru ? L"В файле STEP нет геометрии, которую можно отобразить." : L"The STEP file contains no displayable geometry.";
inline const auto stepOpen = ru ? L"Не удалось открыть файл STEP." : L"Could not open the STEP file.";
inline const auto stepRead = ru ? L"Не удалось прочитать данные STEP." : L"Could not read STEP data.";
inline const auto stepGeometry = ru ? L"В файле STEP не найдена геометрия для импорта." : L"No geometry to import in the STEP file.";
inline const auto stepBuild = ru ? L"Не удалось построить геометрию STEP." : L"Could not build STEP geometry.";
inline const auto stepLoad = ru ? L"Не удалось загрузить модель STEP." : L"Could not load the STEP model.";
inline const auto driver = ru ? L"Видеодрайвер не смог загрузить текстуру." : L"The graphics driver could not load a texture.";
inline const auto animation = ru ? L"Анимация" : L"Animation";
inline const auto noPack = ru ? L"ZIP не содержит доступного набора FBX или превышает лимит размера." :
    L"No readable FBX pack in this ZIP, or the size limit was exceeded.";
} // namespace ui
