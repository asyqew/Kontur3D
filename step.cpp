#include "model.hpp"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBndLib.hxx>
#include <BRepLib_ToolTriangulatedShape.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <STEPCAFControl_Reader.hxx>
#include <STEPControl_Reader.hxx>
#include <Standard_Failure.hxx>
#include <TDF_LabelSequence.hxx>
#include <TDocStd_Document.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopExp_Explorer.hxx>
#include <XCAFDoc_DocumentTool.hxx>
#include <XCAFDoc_ShapeTool.hxx>
#include <XCAFPrs.hxx>

#include <algorithm>
#include <cmath>
#include <fstream>

namespace {
struct Frame {
    gp_Pnt center;
    double scale;

    Vec3 point(const gp_Pnt& p) const {
        return {float((p.X() - center.X()) * scale), float((p.Z() - center.Z()) * scale),
                float((center.Y() - p.Y()) * scale)};
    }
};

using Color = std::array<float, 4>;
constexpr Color neutral{0.72f, 0.77f, 0.81f, 1};

void addFace(const TopoDS_Face& face, const Frame& frame, const Color& color, Mesh& mesh) {
    TopLoc_Location location;
    const auto& surface = BRep_Tool::Triangulation(face, location);
    if (surface.IsNull() || !surface->NbTriangles()) return;
    if (!surface->HasNormals()) BRepLib_ToolTriangulatedShape::ComputeNormals(face, surface);
    const auto& transform = location.Transformation();
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    const bool flipWinding = reversed != transform.IsNegative();
    const auto offset = unsigned(mesh.vertices.size());
    for (int i = 1; i <= surface->NbNodes(); ++i) {
        const auto position = frame.point(surface->Node(i).Transformed(transform));
        auto normal = surface->HasNormals() ? surface->Normal(i).Transformed(transform) : gp_Dir(0, 0, 1);
        if (reversed) normal.Reverse();
        mesh.vertices.push_back({position, {float(normal.X()), float(normal.Z()), float(-normal.Y())}, {}, color});
    }
    for (int i = 1; i <= surface->NbTriangles(); ++i) {
        int a, b, c;
        surface->Triangle(i).Get(a, b, c);
        if (flipWinding) std::swap(b, c);
        mesh.triangles.insert(mesh.triangles.end(), {offset + a - 1, offset + b - 1, offset + c - 1});
    }
    for (TopExp_Explorer edges(face, TopAbs_EDGE); edges.More(); edges.Next()) {
        const auto& edge = TopoDS::Edge(edges.Current());
        const auto& polygon = BRep_Tool::PolygonOnTriangulation(edge, surface, location);
        if (polygon.IsNull()) continue;
        for (int i = 2; i <= polygon->NbNodes(); ++i) {
            mesh.polygonEdges.push_back(offset + polygon->Node(i - 1) - 1);
            mesh.polygonEdges.push_back(offset + polygon->Node(i) - 1);
        }
    }
}

void addCurve(const TopoDS_Edge& edge, const Frame& frame, double tolerance, const Color& color, Mesh& mesh) {
    if (BRep_Tool::Degenerated(edge)) return;
    BRepAdaptor_Curve curve(edge);
    GCPnts_QuasiUniformDeflection samples(curve, tolerance);
    if (!samples.IsDone()) return;
    const auto first = unsigned(mesh.vertices.size());
    for (int i = 1; i <= samples.NbPoints(); ++i) {
        mesh.vertices.push_back({frame.point(samples.Value(i)), {0, 1, 0}, {}, color});
        if (i > 1) mesh.lines.insert(mesh.lines.end(), {first + i - 2, first + i - 1});
    }
}

class SceneBuilder {
public:
    SceneBuilder(Model& model, Frame frame, double tolerance)
        : model(model), frame(std::move(frame)), tolerance(tolerance) {}

    void add(const TopoDS_Shape& shape, const XCAFPrs_IndexedDataMapOfShapeStyle& styles,
             Color inherited = neutral) {
        const auto color = styleFor(shape, styles, inherited);
        if (shape.ShapeType() == TopAbs_COMPOUND || shape.ShapeType() == TopAbs_COMPSOLID) {
            for (TopoDS_Iterator child(shape); child.More(); child.Next()) add(child.Value(), styles, color);
            return;
        }
        Mesh mesh;
        mesh.displayColor = unsigned(model.meshes.size());
        mesh.hasPolygonTopology = true;
        append(shape, styles, color, mesh);
        if (mesh.vertices.empty()) return;
        mesh.vertexCount = unsigned(mesh.vertices.size());
        for (const auto& vertex : mesh.vertices) {
            if (vertex.color[3] < 0.999f) mesh.alpha = Alpha::blend;
            for (int axis = 0; axis < 3; ++axis) mesh.center[axis] += vertex.position[axis] / mesh.vertexCount;
        }
        model.vertices += mesh.vertexCount;
        model.triangles += mesh.triangles.size() / 3;
        model.lines += mesh.lines.size() / 2;
        model.meshes.push_back(std::move(mesh));
    }

private:
    static Color styleFor(const TopoDS_Shape& shape, const XCAFPrs_IndexedDataMapOfShapeStyle& styles, Color fallback) {
        const auto* style = styles.Seek(shape);
        if (!style || !style->IsSetColorSurf()) return fallback;
        const auto& rgba = style->GetColorSurfRGBA();
        const auto& rgb = rgba.GetRGB();
        const auto srgb = [](double linear) { return float(Quantity_Color::Convert_LinearRGB_To_sRGB(linear)); };
        return {srgb(rgb.Red()), srgb(rgb.Green()), srgb(rgb.Blue()), rgba.Alpha()};
    }

    void append(const TopoDS_Shape& shape, const XCAFPrs_IndexedDataMapOfShapeStyle& styles, Color color, Mesh& mesh) {
        color = styleFor(shape, styles, color);
        switch (shape.ShapeType()) {
        case TopAbs_FACE:
            addFace(TopoDS::Face(shape), frame, color, mesh);
            ++model.faces;
            break;
        case TopAbs_EDGE:
            addCurve(TopoDS::Edge(shape), frame, tolerance, color, mesh);
            break;
        case TopAbs_VERTEX:
            mesh.points.push_back(unsigned(mesh.vertices.size()));
            mesh.vertices.push_back({frame.point(BRep_Tool::Pnt(TopoDS::Vertex(shape))), {0, 1, 0}, {}, color});
            ++model.points;
            break;
        default:
            for (TopoDS_Iterator child(shape); child.More(); child.Next()) append(child.Value(), styles, color, mesh);
            break;
        }
    }

    Model& model;
    Frame frame;
    double tolerance;
};

struct StepPart {
    TopoDS_Shape shape;
    XCAFPrs_IndexedDataMapOfShapeStyle styles;
};

void buildScene(const std::vector<StepPart>& parts, Model& model, bool thumbnail) {
    Bnd_Box bounds;
    for (const auto& part : parts) BRepBndLib::AddOptimal(part.shape, bounds, false, false);
    if (bounds.IsVoid() || bounds.IsOpen()) {
        model.error = L"Не удалось вычислить габариты модели STEP.";
        return;
    }
    const auto low = bounds.CornerMin(), high = bounds.CornerMax();
    model.cad = true;
    model.dimensions = {high.X() - low.X(), high.Y() - low.Y(), high.Z() - low.Z()};
    const auto diagonal = low.Distance(high);
    if (!std::isfinite(diagonal)) {
        model.error = L"Координаты модели STEP выходят за допустимые пределы.";
        return;
    }
    const Frame frame{gp_Pnt(low.XYZ() + (high.XYZ() - low.XYZ()) * 0.5), diagonal > 0 ? 2 / diagonal : 1};
    model.floor = frame.point(low)[1];
    const double tolerance = std::max(diagonal * (thumbnail ? 0.0025 : 0.0007), 1e-6);
    SceneBuilder builder(model, frame, tolerance);
    for (const auto& part : parts) {
        BRepMesh_IncrementalMesh tessellator(part.shape, tolerance, false, 0.2, !thumbnail);
        if (!tessellator.IsDone()) model.warnings.push_back(L"Часть поверхностей STEP не удалось подготовить для показа.");
        builder.add(part.shape, part.styles);
    }
    if (model.meshes.empty()) model.error = L"В файле STEP нет геометрии, которую можно отобразить.";
}

void importStep(const fs::path& path, Model& model) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        model.error = L"Не удалось открыть файл STEP.";
        return;
    }
    STEPCAFControl_Reader reader;
    reader.SetColorMode(true);
    const auto name = path.u8string();
    if (reader.ReadStream(reinterpret_cast<const char*>(name.c_str()), input) != IFSelect_RetDone) {
        model.error = L"Не удалось прочитать данные STEP.";
        return;
    }
    Handle(TDocStd_Document) document = new TDocStd_Document("BinXCAF");
    XCAFDoc_DocumentTool::SetLengthUnit(document, 0.001);
    if (!reader.Transfer(document)) {
        model.error = L"В файле STEP не найдена геометрия для импорта.";
        return;
    }
    const auto shapes = XCAFDoc_DocumentTool::ShapeTool(document->Main());
    TDF_LabelSequence roots;
    shapes->GetFreeShapes(roots);
    std::vector<StepPart> parts;
    for (const auto& root : roots) {
        auto shape = XCAFDoc_ShapeTool::GetShape(root);
        if (shape.IsNull()) continue;
        auto& part = parts.emplace_back();
        part.shape = std::move(shape);
        XCAFPrs::CollectStyleSettings(root, TopLoc_Location{}, part.styles);
    }
    buildScene(parts, model, false);
}

void importStepThumbnail(const std::uint8_t* bytes, size_t size, Model& model) {
    std::istringstream input(std::string(reinterpret_cast<const char*>(bytes), size), std::ios::binary);
    STEPControl_Reader reader;
    if (reader.ReadStream("thumbnail.step", input) != IFSelect_RetDone || !reader.TransferRoots()) {
        model.error = L"Не удалось прочитать данные STEP.";
        return;
    }
    buildScene({StepPart{reader.OneShape(), {}}}, model, true);
}
}

extern "C" __declspec(dllexport) void readKonturStep(const wchar_t* path, Model* model,
                                                   const std::uint8_t* bytes, size_t size) {
    try {
        if (size) importStepThumbnail(bytes, size, *model);
        else importStep(path, *model);
    } catch (const Standard_Failure&) {
        model->error = L"Не удалось построить геометрию STEP.";
    } catch (const std::exception&) {
        model->error = L"Не удалось загрузить модель STEP.";
    }
}
