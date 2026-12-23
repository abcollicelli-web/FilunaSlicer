#include "slic3r/GUI/CAD/McpControl.hpp"
#include "libslic3r/Point.hpp"
#include <stdexcept>
#include <math.h>
#include <TopAbs_ShapeEnum.hxx>
#include <Standard_TypeDef.hxx>
#include <exception>
#include <cstdint>

// The handlers run on every platform: on Windows the customer's own AI drives the Design tab
// through filuna_cad_rpc (Filuna CAD). Only the Unix-socket transport at the end is POSIX.
#ifndef _WIN32
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/stat.h>   // umask/chmod: the socket's file mode IS its access control
#include <unistd.h>
#endif
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <thread>
#include <future>
#include <chrono>
#include <memory>
#include <cmath>
#include <algorithm>
#include <utility>
#include <atomic>
#include <set>
#include <map>
#include <cstdio>

#include <nlohmann/json.hpp>
#include <boost/log/trivial.hpp>
#include <Standard_Failure.hxx>   // OCCT base error

#include "slic3r/GUI/GUI_App.hpp"
#include "slic3r/GUI/MainFrame.hpp"
#include "slic3r/GUI/CAD/DesignPanel.hpp"
#include "slic3r/GUI/CAD/CadTestes.hpp"
#include "slic3r/GUI/CAD/DesignCanvas.hpp"
#include "slic3r/GUI/CAD/DesignSketchTool.hpp"
#include "slic3r/GUI/CAD/DesignOffer.hpp"   // offer table — served whole by list_verbs, fired by run_verb

#include "libslic3r/CAD/CadDocument.hpp"
#include "libslic3r/CAD/SketchEngine.hpp"
#include "libslic3r/CAD/GeometryEngine.hpp"
#include "libslic3r/CAD/SketchImport.hpp"
#include "libslic3r/CAD/SketchEngine.hpp"
#include "slic3r/Utils/WxFontUtils.hpp"
#include "libslic3r/CAD/CadAnalise.hpp"
#include "libslic3r/CAD/CadRaster.hpp"
#include "libslic3r/CAD/CadForca.hpp"
#include "libslic3r/CAD/CadMecanica.hpp"
#include "libslic3r/CAD/ThreadStandards.hpp"
#include "libslic3r/AppConfig.hpp"
#include <functional>
#include "libslic3r/Config.hpp"
#include "libslic3r/TriangleMesh.hpp"
#include "slic3r/GUI/Plater.hpp"
#include "libslic3r/Format/OBJ.hpp"
#include <boost/algorithm/string/case_conv.hpp>
#include <boost/filesystem/path.hpp>
#include "libslic3r/BoundingBox.hpp"

#include <gp_Pln.hxx>
#include <BRepAlgoAPI_Section.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Compound.hxx>
#include <BRep_Builder.hxx>
#include <GProp_GProps.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <BRepBndLib.hxx>
#include <Standard_ConstructionError.hxx>
#include <TopLoc_Location.hxx>
#include <gp_Trsf.hxx>

#include <wx/base64.h>
#include <wx/bitmap.h>
#include <wx/dcmemory.h>
#include <wx/font.h>
#include <wx/image.h>
#include <wx/imagpng.h>
#include <wx/mstream.h>

using json = nlohmann::json;

namespace Slic3r { namespace GUI {

namespace {

const char* feature_type_name(CadFeatureType t)
{
    switch (t) {
        case CadFeatureType::Sketch:  return "Sketch";
        case CadFeatureType::Extrude: return "Extrude";
        case CadFeatureType::Fillet:  return "Fillet";
        case CadFeatureType::Chamfer: return "Chamfer";
        case CadFeatureType::Hole:    return "Hole";
        case CadFeatureType::Thread:  return "Thread";
        case CadFeatureType::Shell:   return "Shell";
        case CadFeatureType::Revolve: return "Revolve";
        case CadFeatureType::Sweep:   return "Sweep";
        case CadFeatureType::Pattern: return "Pattern";
        case CadFeatureType::Plane:   return "Plane";
        case CadFeatureType::Loft:    return "Loft";
        case CadFeatureType::Draft:   return "Draft";
        case CadFeatureType::Import:  return "Import";
        case CadFeatureType::Boolean: return "Boolean";
         case CadFeatureType::Cut:     return "Cut";
        case CadFeatureType::Mirror:  return "Mirror";
        case CadFeatureType::Axis:    return "Axis";
        case CadFeatureType::CoordSys: return "CoordSys";
        case CadFeatureType::Helix:    return "Helix";
        case CadFeatureType::Transform: return "Transform";
        case CadFeatureType::Thicken:  return "Thicken";
        case CadFeatureType::Project:  return "Project";
        case CadFeatureType::DeleteFace: return "DeleteFace";
        case CadFeatureType::Rib:        return "Rib";
        case CadFeatureType::SurfaceExtrude: return "SurfaceExtrude";
        case CadFeatureType::SurfaceRevolve: return "SurfaceRevolve";
        case CadFeatureType::ThickenSurface: return "ThickenSurface";
        case CadFeatureType::SurfaceOffset:   return "SurfaceOffset";
        case CadFeatureType::SurfaceLoft:     return "SurfaceLoft";
        case CadFeatureType::SurfaceFill:     return "SurfaceFill";
        case CadFeatureType::Mate:      return "Mate";
    }
    return "Unknown";
}

// --- JSON-RPC envelope helpers -------------------------------------------------
std::string rpc_result(const json& id, const json& result)
{
    return json{{"jsonrpc", "2.0"}, {"id", id}, {"result", result}}.dump();
}
std::string rpc_error(const json& id, int code, const std::string& msg)
{
    return json{{"jsonrpc", "2.0"}, {"id", id},
                {"error", {{"code", code}, {"message", msg}}}}.dump();
}

// --- the three slice-1 methods (run on the wx MAIN thread) ---------------------

json describe_tools()
{
    // Hand-written descriptor. The bridge turns this into MCP tool schemas; later
    // slices grow this list (ideally from the kernel directly).
    return json{
        {"app", "Orca CAD"},
        {"protocol", "jsonrpc-2.0"},
        {"slice", 5},
        // Read this before using any face or edge id.
        {"id_lifetime",
         "Global face and edge ids are indices into the CURRENT topology and expire the moment "
         "a feature rebuilds the model. Reading the scene once and then issuing several "
         "operations addresses the wrong edge on every call after the first, and does NOT "
         "error, because a stale id still names a real edge. Either re-read query_topology "
         "before each id-taking call, or pass the 'generation' you were given back with the "
         "call and have it refused if the model has moved on."},
        {"tools", json::array({
            json{{"name", "describe_tools"}, {"summary", "List callable tools and their parameters."},
                 {"params", json::array()}},
            json{{"name", "describe_scene"}, {"summary", "Feature tree + per-body bounding boxes of the Design document."},
                 {"params", json::array()}},
            json{{"name", "extrude"}, {"summary", "Extrude a profile to a depth. Give an explicit closed `profile` (list of [x,y]) or default to a centred width x height rectangle. End conditions match Onshape."},
                 {"params", json::array({
                     json{{"name", "width"},    {"type", "number"}, {"unit", "mm"}, {"default", 20}, {"min", 0.01}},
                     json{{"name", "height"},   {"type", "number"}, {"unit", "mm"}, {"default", 20}, {"min", 0.01}},
                     json{{"name", "distance"}, {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                     json{{"name", "plane"},    {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "profile"},  {"type", "array"}, {"default", json::array()}, {"description", "optional closed contour [[x,y],...] in plane mm; overrides width/height"}},
                     json{{"name", "boolean"},  {"type", "string"}, {"enum", json::array({"new", "union", "subtract", "intersect"})}, {"default", "new"}},
                     json{{"name", "end"},      {"type", "string"}, {"enum", json::array({"blind", "symmetric", "two_sided", "through_all", "up_to_face"})}, {"default", "blind"}},
                     json{{"name", "distance2"},{"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "second-side depth when end=two_sided (else falls back to distance)"}},
                     json{{"name", "up_to_face"},{"type", "integer"}, {"default", -1}, {"description", "target face id (query_topology on the last body) when end=up_to_face"}},
                     json{{"name", "taper"},    {"type", "number"}, {"unit", "deg"}, {"default", 0}, {"description", "draft/taper of the side wall"}},
                     json{{"name", "flip"},     {"type", "boolean"}, {"default", false}},
                 })}},
            json{{"name", "revolve"}, {"summary", "Revolve a profile about a plane axis. Give an explicit `profile` offset from the axis (or a rectangle) — angle degrees about axis 0=plane X / 1=plane Y."},
                 {"params", json::array({
                     json{{"name", "width"},   {"type", "number"}, {"unit", "mm"}, {"default", 20}, {"min", 0.01}},
                     json{{"name", "height"},  {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                     json{{"name", "angle"},   {"type", "number"}, {"unit", "deg"}, {"default", 360}},
                     json{{"name", "axis"},    {"type", "integer"}, {"enum", json::array({0, 1})}, {"default", 0}},
                     json{{"name", "flip"},    {"type", "boolean"}, {"default", false}},
                     json{{"name", "plane"},   {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "profile"}, {"type", "array"}, {"default", json::array()}, {"description", "optional closed contour [[x,y],...] in plane mm; overrides width/height"}},
                     json{{"name", "boolean"}, {"type", "string"}, {"enum", json::array({"new", "union", "subtract", "intersect"})}, {"default", "new"}},
                 })}},
            json{{"name", "fillet"}, {"summary", "Round measured edges of a body (edge ids from query_topology on that body)."},
                 {"params", json::array({
                     json{{"name", "edge"},   {"type", "integer|array"}, {"description", "one edge id, or an array of ids rounded together in one feature"}},
                     json{{"name", "radius"}, {"type", "number"}, {"unit", "mm"}, {"default", 1}, {"min", 0.01}},
                     json{{"name", "body"},   {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body. edge id is resolved against THIS body."}},
                     json{{"name", "arestas"}, {"type", "string"}, {"enum", json::array({"topo", "base", "verticais", "horizontais", "circulares", "todas"})}, {"description", "instead of 'edge': pick the edges by geometry (no ids, no generation needed)"}},
                     json{{"name", "corpo"},  {"type", "integer"}, {"description", "same as body"}},
                 })}},
            json{{"name", "chamfer"}, {"summary", "Chamfer measured edges of a body (edge ids from query_topology on that body)."},
                 {"params", json::array({
                     json{{"name", "edge"},     {"type", "integer|array"}, {"description", "one edge id, or an array of ids chamfered together in one feature"}},
                     json{{"name", "distance"}, {"type", "number"}, {"unit", "mm"}, {"default", 1}, {"min", 0.01}},
                     json{{"name", "body"},     {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body. edge id is resolved against THIS body."}},
                     json{{"name", "arestas"},  {"type", "string"}, {"enum", json::array({"topo", "base", "verticais", "horizontais", "circulares", "todas"})}, {"description", "instead of 'edge': pick the edges by geometry (no ids, no generation needed)"}},
                     json{{"name", "corpo"},    {"type", "integer"}, {"description", "same as body"}},
                 })}},
            json{{"name", "hole"}, {"summary", "Drill a circular hole into the current body at (x,y) on a plane."},
                 {"params", json::array({
                     json{{"name", "diameter"}, {"type", "number"}, {"unit", "mm"}, {"default", 5}, {"min", 0.01}},
                     json{{"name", "depth"},    {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                     json{{"name", "through"},  {"type", "boolean"}, {"default", false}},
                     json{{"name", "x"},        {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "y"},        {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "plane"},    {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                 })}},
            json{{"name", "hole_styled"}, {"summary", "Drill a hole with optional counterbore (style=1) or countersink (style=2) at (x,y) on a plane."},
                 {"params", json::array({
                     json{{"name", "diameter"},        {"type", "number"}, {"unit", "mm"}, {"default", 5}, {"min", 0.01}},
                     json{{"name", "depth"},           {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                     json{{"name", "through"},         {"type", "boolean"}, {"default", true}},
                     json{{"name", "x"},               {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "y"},               {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "plane"},           {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "style"},           {"type", "integer"}, {"default", 0}, {"description", "0=simple, 1=counterbore, 2=countersink"}},
                     json{{"name", "cbore_diameter"},  {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "cbore_depth"},     {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "csink_diameter"},  {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "csink_angle"},     {"type", "number"}, {"unit", "deg"}, {"default", 90}},
                     json{{"name", "standard"},        {"type", "string"}, {"default", ""}, {"description", "provenance designation, e.g. M6"}},
                 })}},
            json{{"name", "hole_standard"}, {"summary", "Drill a standard clearance hole (ISO 273 / ANSI) at (x,y) on a plane. style: 0=simple, 1=counterbore, 2=countersink."},
                 {"params", json::array({
                     json{{"name", "designation"},  {"type", "string"}, {"description", "e.g. M6, 1/4-20"}},
                     json{{"name", "style"},        {"type", "integer"}, {"default", 0}},
                     json{{"name", "through"},      {"type", "boolean"}, {"default", true}},
                     json{{"name", "depth"},        {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                     json{{"name", "x"},            {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "y"},            {"type", "number"}, {"unit", "mm"}, {"default", 0}, {"description", "in the sketch plane's frame (origin = describe_scene.modeling_origin), NOT world"}},
                     json{{"name", "plane"},        {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                 })}},
            json{{"name", "boolean"}, {"summary", "Combine two bodies: union | subtract (tool from target) | intersect."},
                 {"params", json::array({
                     json{{"name", "op"},        {"type", "string"}, {"enum", json::array({"union", "subtract", "intersect"})}, {"default", "subtract"}},
                     json{{"name", "target"},    {"type", "integer"}, {"default", 0}},
                     json{{"name", "tool"},      {"type", "integer"}, {"default", 1}},
                     json{{"name", "keep_tool"}, {"type", "boolean"}, {"default", false}},
                     json{{"name", "tolerance"}, {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                 })}},
            json{{"name", "pattern"}, {"summary", "Replicate a body: linear (count along a plane axis at spacing) or circular (count over an angle about the plane normal)."},
                 {"params", json::array({
                     json{{"name", "circular"}, {"type", "boolean"}, {"default", false}},
                     json{{"name", "count"},    {"type", "integer"}, {"default", 3}, {"min", 1}},
                     json{{"name", "spacing"},  {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"description", "linear step"}},
                     json{{"name", "dir"},      {"type", "integer"}, {"enum", json::array({0, 1})}, {"default", 0}, {"description", "linear axis: 0=plane X, 1=plane Y"}},
                     json{{"name", "angle"},    {"type", "number"}, {"unit", "deg"}, {"default", 360}, {"description", "circular total sweep"}},
                     json{{"name", "plane"},    {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "body"},     {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                 })}},
            json{{"name", "pattern_on_curve"}, {"summary", "Replicate a body along a sketch curve: `count` copies placed at equal-parameter points on the entity, each translated by (P_i - P_0)."},
                 {"params", json::array({
                     json{{"name", "count"},  {"type", "integer"}, {"default", 3}, {"min", 1}},
                     json{{"name", "sketch"}, {"type", "integer"}, {"description", "feature index of the sketch holding the guide curve"}},
                     json{{"name", "entity"}, {"type", "integer"}, {"description", "entity index of the guide curve within that sketch"}},
                     json{{"name", "body"},   {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                 })}},
            json{{"name", "shell"}, {"summary", "Hollow a body to a wall thickness (inward); optionally leave one face open."},
                 {"params", json::array({
                     json{{"name", "thickness"}, {"type", "number"}, {"unit", "mm"}, {"default", 1}, {"min", 0.01}},
                     json{{"name", "face"},      {"type", "integer"}, {"default", -1}, {"description", "face id to leave open (query_topology); omit for a closed hollow"}},
                     json{{"name", "body"},      {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                 })}},
            json{{"name", "draft"}, {"summary", "Taper a body face by an angle about its base (pull direction +Z)."},
                 {"params", json::array({
                     json{{"name", "face"},  {"type", "integer"}, {"description", "face id to draft (query_topology)"}},
                     json{{"name", "angle"}, {"type", "number"}, {"unit", "deg"}, {"default", 5}},
                     json{{"name", "body"},  {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                 })}},
            json{{"name", "mirror"}, {"summary", "Mirror a body about a base plane. mode=new creates a mirrored copy; mode=add fuses the mirror back into the source."},
                 {"params", json::array({
                     json{{"name", "plane"},        {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XZ"}},
                     json{{"name", "mode"},         {"type", "string"}, {"enum", json::array({"new", "add"})},     {"default", "new"}},
                     json{{"name", "keep_original"},{"type", "boolean"}, {"default", true}, {"description", "when mode=new, keep the source body"}},
                     json{{"name", "body"},         {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                 })}},
            json{{"name", "transform"}, {"summary", "Move and/or rotate a body (B-rep transform). copy=true keeps the source and appends the transformed copy as a new body."},
                 {"params", json::array({
                     json{{"name", "body"},    {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                     json{{"name", "dx"},      {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "dy"},      {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "dz"},      {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "axis_x"},  {"type", "number"}, {"default", 0}},
                     json{{"name", "axis_y"},  {"type", "number"}, {"default", 0}},
                     json{{"name", "axis_z"},  {"type", "number"}, {"default", 1}},
                     json{{"name", "pivot_x"}, {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "pivot_y"}, {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "pivot_z"}, {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "angle"},   {"type", "number"}, {"unit", "deg"}, {"default", 0}},
                     json{{"name", "copy"},    {"type", "boolean"}, {"default", false}},
                 })}},
            json{{"name", "axis"}, {"summary", "Create a datum axis (reference line): two points, face normal, cylinder centreline, plane intersection, or along edge."},
                 {"params", json::array({
                     json{{"name", "type"},     {"type", "string"}, {"enum", json::array({"two_points", "face_normal", "cylinder", "plane_intersection", "along_edge"})}, {"default", "two_points"}},
                     json{{"name", "p1"},       {"type", "array"}, {"default", json::array({0,0,0})}, {"description", "first point [x,y,z] for two_points"}},
                     json{{"name", "p2"},       {"type", "array"}, {"default", json::array({0,0,10})}, {"description", "second point [x,y,z] for two_points"}},
                     json{{"name", "body"},     {"type", "integer"}, {"default", -1}, {"description", "body for face/edge refs"}},
                     json{{"name", "face"},     {"type", "integer"}, {"default", -1}, {"description", "face id (query_topology) for face_normal/cylinder"}},
                     json{{"name", "edge"},     {"type", "integer"}, {"default", -1}, {"description", "edge id (query_topology) for along_edge"}},
                     json{{"name", "plane_a"},  {"type", "integer"}, {"default", -1}, {"description", "first datum plane feature index for plane_intersection"}},
                     json{{"name", "plane_b"},  {"type", "integer"}, {"default", -1}, {"description", "second datum plane feature index for plane_intersection"}},
                 })}},
            json{{"name", "coordsys"}, {"summary", "Create a datum coordinate system (origin + orthonormal axes). PointWorld aligns to world; FaceAndDirection uses a face for Z and an edge/hint for X."},
                 {"params", json::array({
                     json{{"name", "type"},      {"type", "string"}, {"enum", json::array({"point_world", "face_and_direction"})}, {"default", "point_world"}},
                     json{{"name", "point"},     {"type", "array"}, {"default", json::array({0,0,0})}, {"description", "origin [x,y,z] for point_world"}},
                     json{{"name", "body"},      {"type", "integer"}, {"default", -1}, {"description", "body for face/edge refs"}},
                     json{{"name", "face"},      {"type", "integer"}, {"default", -1}, {"description", "face id (query_topology) for Z axis"}},
                     json{{"name", "edge"},      {"type", "integer"}, {"default", -1}, {"description", "edge id (query_topology) for X axis hint"}},
                     json{{"name", "x_hint"},    {"type", "array"}, {"default", json::array({1,0,0})}, {"description", "fallback X direction hint if no edge given"}},
                 })}},
            json{{"name", "helix"}, {"summary", "Create a helical curve (consumed by sweep as a path to build springs/coils/augers). pitch = axial rise per turn. left_handed flips the winding. taper_deg != 0 gives a conical helix."},
                 {"params", json::array({
                     json{{"name", "radius"},      {"type", "number"}, {"unit", "mm"},  {"default", 10}, {"min", 0.01}},
                     json{{"name", "pitch"},       {"type", "number"}, {"unit", "mm"},  {"default", 5},  {"min", 0.01}},
                     json{{"name", "height"},      {"type", "number"}, {"unit", "mm"},  {"default", 20}, {"min", 0.01}},
                     json{{"name", "left_handed"}, {"type", "boolean"}, {"default", false}},
                     json{{"name", "taper_deg"},   {"type", "number"}, {"unit", "deg"}, {"default", 0}},
                     json{{"name", "plane"},       {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                 })}},
            json{{"name", "thread"}, {"summary", "Rosca de verdade. internal=false: sem body (ou numa face) faz a haste roscada como corpo novo; com body rosqueia o cilindro que já existe naquele lugar. internal=true: abre o furo roscado em body. A folga de impressão já entra na medida."},
                 {"params", json::array({
                     json{{"name", "designation"}, {"type", "string"}, {"description", "rosca da tabela: M6, M8, M8x1, 1/4-20 UNC... (ou diameter + pitch)"}},
                     json{{"name", "diameter"}, {"type", "number"}, {"min", 1}, {"max", 500}, {"description", "diâmetro nominal, mm"}},
                     json{{"name", "pitch"}, {"type", "number"}, {"min", 0.2}, {"max", 50}, {"description", "passo, mm"}},
                     json{{"name", "height"}, {"type", "number"}, {"default", 10}, {"min", 0.5}, {"max", 1000}, {"description", "comprimento da rosca, mm"}},
                     json{{"name", "internal"}, {"type", "boolean"}, {"default", false}, {"description", "true = furo roscado"}},
                     json{{"name", "folga"}, {"type", "number"}, {"min", 0}, {"max", 1}, {"description", "folga de impressão por lado, mm (padrão: a do cliente, 0,2)"}},
                     json{{"name", "x"}, {"type", "number"}, {"default", 0}, {"description", "posição no plano, mm (0 = centro da mesa ou da face)"}},
                     json{{"name", "y"}, {"type", "number"}, {"default", 0}, {"description", "posição no plano, mm"}},
                     json{{"name", "plane"}, {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}, {"description", "plano pelo centro da mesa"}},
                     json{{"name", "offset"}, {"type", "number"}, {"default", 0}, {"description", "afasta o plano, mm, pela normal dele"}},
                     json{{"name", "face"}, {"type", "integer"}, {"default", -1}, {"description", "face plana (query_topology) de body: a origem vira o centro da face; mande generation"}},
                     json{{"name", "body"}, {"type", "integer"}, {"default", -1}, {"description", "corpo que recebe a rosca (ou dono da face)"}},
                     json{{"name", "flip"}, {"type", "boolean"}, {"default", false}, {"description", "inverte o sentido"}},
                 })}},
            json{{"name", "sweep"}, {"summary", "Varredura: passa uma seção por um caminho (esboço aberto ou helix). Mola, tubo e cabo: use diameter, que cria a seção redonda no lugar certo."},
                 {"params", json::array({
                     json{{"name", "path"}, {"type", "integer"}, {"description", "índice do recurso do caminho: esboço ou helix"}},
                     json{{"name", "profile"}, {"type", "integer"}, {"description", "índice do esboço fechado da seção, desenhado no começo do caminho"}},
                     json{{"name", "diameter"}, {"type", "number"}, {"min", 0.2}, {"max", 1000}, {"description", "seção redonda deste diâmetro, mm, em vez de profile"}},
                     json{{"name", "boolean"}, {"type", "string"}, {"enum", json::array({"new", "union", "subtract", "intersect"})}, {"default", "new"}, {"description", "o que fazer com o sólido"}},
                     json{{"name", "body"}, {"type", "integer"}, {"default", -1}, {"description", "corpo que recebe union/subtract (padrão: o último)"}},
                 })}},
            json{{"name", "loft"}, {"summary", "Transição: sólido que liga 2 ou mais esboços fechados, cada um num plano (sketch_begin com offset põe esboços em alturas diferentes)."},
                 {"params", json::array({
                     json{{"name", "profiles"}, {"type", "array"}, {"description", "índices dos esboços, na ordem"}},
                     json{{"name", "ruled"}, {"type", "boolean"}, {"default", false}, {"description", "true = lados retos entre as seções"}},
                     json{{"name", "boolean"}, {"type", "string"}, {"enum", json::array({"new", "union", "subtract", "intersect"})}, {"default", "new"}, {"description", "o que fazer com o sólido"}},
                     json{{"name", "body"}, {"type", "integer"}, {"default", -1}, {"description", "corpo que recebe union/subtract (padrão: o último)"}},
                 })}},
            json{{"name", "engrenagem"}, {"summary", "Engrenagem de dentes retos com perfil evolvente: externa, interna (coroa) ou cremalheira. dentes_do_par cria também a segunda engrenagem, já na distância certa (+X) e engrenada. Engrenagens que trabalham juntas têm o mesmo modulo. Devolve os diâmetros e a distância entre eixos."},
                 {"params", json::array({
                     json{{"name", "tipo"}, {"type", "string"}, {"enum", json::array({"externa", "interna", "cremalheira"})}, {"default", "externa"}, {"description", "tipo"}},
                     json{{"name", "modulo"}, {"type", "number"}, {"default", 2}, {"min", 0.3}, {"max", 50}, {"description", "diâmetro primitivo / dentes, mm (impressão: 1,5 ou mais)"}},
                     json{{"name", "dentes"}, {"type", "integer"}, {"default", 20}, {"min", 1}, {"max", 400}, {"description", "número de dentes (externa: 8+, interna: 20+)"}},
                     json{{"name", "espessura"}, {"type", "number"}, {"default", 8}, {"min", 0.4}, {"max", 500}, {"description", "mm"}},
                     json{{"name", "furo"}, {"type", "number"}, {"default", 0}, {"min", 0}, {"description", "diâmetro do furo do eixo, mm (externa)"}},
                     json{{"name", "borda"}, {"type", "number"}, {"default", 0}, {"min", 0}, {"description", "interna: diâmetro de fora; cremalheira: altura do corpo embaixo dos dentes (0 = automático)"}},
                     json{{"name", "angulo_pressao"}, {"type", "number"}, {"default", 20}, {"min", 14}, {"max", 30}, {"description", "graus"}},
                     json{{"name", "folga"}, {"type", "number"}, {"default", 0.15}, {"min", 0}, {"max", 2}, {"description", "mm tirados da espessura do dente para girar solto"}},
                     json{{"name", "dentes_do_par"}, {"type", "integer"}, {"default", 0}, {"min", 0}, {"max", 400}, {"description", "dentes da segunda engrenagem (0 = só uma)"}},
                     json{{"name", "furo_do_par"}, {"type", "number"}, {"min", 0}, {"description", "furo da segunda, mm (padrão: o mesmo)"}},
                     json{{"name", "giro"}, {"type", "number"}, {"default", 0}, {"description", "gira a engrenagem, graus"}},
                     json{{"name", "x"}, {"type", "number"}, {"default", 0}, {"description", "posição no plano, mm (0 = centro da mesa ou da face)"}},
                     json{{"name", "y"}, {"type", "number"}, {"default", 0}, {"description", "posição no plano, mm"}},
                     json{{"name", "plane"}, {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}, {"description", "plano pelo centro da mesa"}},
                     json{{"name", "offset"}, {"type", "number"}, {"default", 0}, {"description", "afasta o plano, mm, pela normal dele"}},
                     json{{"name", "face"}, {"type", "integer"}, {"default", -1}, {"description", "face plana (query_topology) de body: a origem vira o centro da face; mande generation"}},
                     json{{"name", "boolean"}, {"type", "string"}, {"enum", json::array({"new", "union", "subtract", "intersect"})}, {"default", "new"}, {"description", "o que fazer com o sólido"}},
                     json{{"name", "body"}, {"type", "integer"}, {"default", -1}, {"description", "dono da face, ou corpo que recebe union/subtract"}},
                 })}},
            json{{"name", "colmeia"}, {"summary", "Colmeia: abre hexágonos inteiros numa face plana, sem encostar na borda nem nos furos. Alivia peso e material de tampas, grades e suportes."},
                 {"params", json::array({
                     json{{"name", "face"}, {"type", "integer"}, {"description", "face plana (query_topology); mande generation"}},
                     json{{"name", "body"}, {"type", "integer"}, {"default", -1}, {"description", "dono da face (padrão: o último)"}},
                     json{{"name", "celula"}, {"type", "number"}, {"default", 8}, {"min", 1}, {"max", 200}, {"description", "largura do hexágono, mm"}},
                     json{{"name", "parede"}, {"type", "number"}, {"default", 2}, {"min", 0.4}, {"max", 100}, {"description", "parede entre hexágonos, mm"}},
                     json{{"name", "borda"}, {"type", "number"}, {"default", 4}, {"min", 0}, {"max", 200}, {"description", "distância da borda, mm"}},
                     json{{"name", "profundidade"}, {"type", "number"}, {"default", 0}, {"min", 0}, {"max", 1000}, {"description", "mm; 0 = atravessa a peça inteira (numa caixa, corta também o outro lado)"}},
                 })}},
            json{{"name", "lista_de_corte"}, {"summary", "Lista de corte para laser, CNC ou faca (só leitura): acha os corpos que são chapa de espessura única, junta os iguais e dá quantidade, espessura, medidas, área e comprimento de corte. O arquivo DXF quem salva é o cliente, em Projeto > Exportar DXF."},
                 {"params", json::array({
                 })}},
            json{{"name", "teste_de_forca"}, {"summary", "Teste de força de um corpo (só leitura): prende um lado, empurra outro e calcula quanto entorta, onde quebra primeiro, o fator de segurança e a força máxima, com imagem colorida. Conta de peça maciça: serve para comparar e reforçar, não garante segurança de pessoas."},
                 {"params", json::array({
                     json{{"name", "corpo"}, {"type", "integer"}, {"min", 0}, {"description", "índice do corpo (pode faltar se houver um só)"}},
                     json{{"name", "prender"}, {"type", "string"}, {"enum", json::array({"base", "topo", "esquerda", "direita", "frente", "tras"})}, {"default", "base"}, {"description", "lado preso"}},
                     json{{"name", "prender_faces"}, {"type", "array"}, {"description", "faces presas (query_topology), no lugar de prender; mande generation"}},
                     json{{"name", "forca_em"}, {"type", "string"}, {"enum", json::array({"base", "topo", "esquerda", "direita", "frente", "tras"})}, {"default", "topo"}, {"description", "lado que recebe a força"}},
                     json{{"name", "forca_faces"}, {"type", "array"}, {"description", "faces que recebem a força, no lugar de forca_em; mande generation"}},
                     json{{"name", "forca_kg"}, {"type", "number"}, {"min", 0.001}, {"max", 100000}, {"description", "força total em quilos"}},
                     json{{"name", "forca_n"}, {"type", "number"}, {"min", 0.01}, {"max", 1000000}, {"description", "ou em newtons"}},
                     json{{"name", "peso_proprio"}, {"type", "boolean"}, {"default", false}, {"description", "conta também o peso da própria peça (pode ir sem força)"}},
                     json{{"name", "direcao"}, {"type", "string|array"}, {"description", "para_dentro (padrão) | baixo | cima | direita | esquerda | frente | tras | [x,y,z]"}},
                     json{{"name", "material"}, {"type", "string"}, {"description", "PLA, PETG, ABS, ASA, Nylon, PC ou TPU (padrão: o do Preparar)"}},
                     json{{"name", "elementos"}, {"type", "integer"}, {"min", 500}, {"max", 200000}, {"description", "detalhe da conta (padrão 40000)"}},
                     json{{"name", "imagem"}, {"type", "boolean"}, {"default", true}, {"description", "manda a imagem colorida"}},
                 })}},
            json{{"name", "thicken"}, {"summary", "Offset a face of a body by a wall thickness, producing a new thin solid body."},
                 {"params", json::array({
                     json{{"name", "body"},      {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                     json{{"name", "face"},      {"type", "integer"}, {"description", "face id to thicken (query_topology)"}},
                     json{{"name", "thickness"}, {"type", "number"}, {"unit", "mm"}, {"default", 2}, {"min", 0.01}},
                     json{{"name", "flip"},      {"type", "boolean"}, {"default", false}},
                 })}},
            json{{"name", "split"}, {"summary", "Split a body along the plane of a picked face."},
                 {"params", json::array({
                     json{{"name", "body"},      {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                     json{{"name", "face_body"}, {"type", "integer"}, {"default", -1}, {"description", "body that owns the face; -1 = target"}},
                     json{{"name", "face"},      {"type", "integer"}, {"description", "face id to split along (query_topology)"}},
                     json{{"name", "keep_upper"},{"type", "boolean"}, {"default", true}},
                     json{{"name", "keep_lower"},{"type", "boolean"}, {"default", true}},
                 })}},
             json{{"name", "project"}, {"summary", "Project edges of a solid onto a sketch plane, producing a new sketch feature."},
                  {"params", json::array({
                      json{{"name", "source_body"}, {"type", "integer"}, {"default", -1}, {"description", "body owning the edges; -1 = last body"}},
                      json{{"name", "face"},        {"type", "integer"}, {"default", -1}, {"description", "global face id on the source body; when set, all its edges are projected"}},
                      json{{"name", "edges"},       {"type", "array"}, {"default", json::array()}, {"description", "global edge ids to project; empty => project the face"}},
                      json{{"name", "plane"},       {"type", "string"}, {"default", "XY"}, {"description", "target sketch plane (XY/XZ/YZ)"}},
                  })}},
             json{{"name", "delete_face"}, {"summary", "Remove faces from a solid, healing the gap via OCCT defeaturing."},
                  {"params", json::array({
                      json{{"name", "body"},  {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                      json{{"name", "faces"}, {"type", "array"}, {"description", "global face ids to delete"}},
                  })}},
            json{{"name", "bridge"}, {"summary", "Build a cubic-Bezier G1 bridge (BSpline) between two sketch-entity endpoints within a sketch feature."},
                  {"params", json::array({
                      json{{"name", "sketch"}, {"type", "integer"}, {"description", "sketch feature index"}},
                      json{{"name", "ent_a"},  {"type", "integer"}, {"description", "first entity index within the sketch"}},
                      json{{"name", "end_a"},  {"type", "integer"}, {"enum", json::array({0, 1})}, {"default", 1}, {"description", "0 = start/p0 side, 1 = end/p1 side"}},
                      json{{"name", "ent_b"},  {"type", "integer"}, {"description", "second entity index within the sketch"}},
                      json{{"name", "end_b"},  {"type", "integer"}, {"enum", json::array({0, 1})}, {"default", 0}, {"description", "0 = start/p0 side, 1 = end/p1 side"}},
                  })}},
            json{{"name", "rib"}, {"summary", "Grow a thin rib wall (stiffener) from an open Line sketch entity, fused to a body."},
                  {"params", json::array({
                      json{{"name", "sketch"},    {"type", "integer"}, {"description", "sketch feature index holding the open line"}},
                      json{{"name", "entity"},    {"type", "integer"}, {"description", "entity index of the open Line within the sketch"}},
                      json{{"name", "thickness"}, {"type", "number"}, {"unit", "mm"}, {"default", 2}, {"min", 0.01}},
                      json{{"name", "depth"},     {"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                      json{{"name", "body"},      {"type", "integer"}, {"default", -1}, {"description", "target body; omit for the last body"}},
                  })}},
            json{{"name", "surface_extrude"}, {"summary", "Extrude a sketch wire with no end caps -> an open sheet body."},
                  {"params", json::array({
                      json{{"name", "sketch"},  {"type", "integer"}, {"description", "sketch feature index"}},
                      json{{"name", "distance"},{"type", "number"}, {"unit", "mm"}, {"default", 10}, {"min", 0.01}},
                  })}},
            json{{"name", "surface_revolve"}, {"summary", "Revolve a sketch wire with no caps -> an open sheet body."},
                  {"params", json::array({
                      json{{"name", "sketch"},  {"type", "integer"}, {"description", "sketch feature index"}},
                      json{{"name", "angle"},   {"type", "number"}, {"unit", "deg"}, {"default", 360}},
                      json{{"name", "axis"},    {"type", "integer"}, {"enum", json::array({0, 1})}, {"default", 0}},
                  })}},
            json{{"name", "mate"}, {"summary", "Mate two bodies: transform the moving body (cs_b) so its connector lands on the fixed one (cs_a). kind: 0=Fastened, 1=Planar, 2=Revolute, 3=Slider, 4=Cylindrical."},
                 {"params", json::array({
                     json{{"name", "kind"},    {"type", "integer"}, {"default", 0}, {"description", "0=Fastened (rigid), 1=Planar (normal only), 2=Revolute (free rotation about axis), 3=Slider (free translation along axis), 4=Cylindrical (free rotation+translation)"}},
                     json{{"name", "cs_a"},    {"type", "integer"}, {"description", "feature index of the fixed CoordSys (mate connector A)"}},
                     json{{"name", "cs_b"},    {"type", "integer"}, {"description", "feature index of the CoordSys on the body that moves"}},
                     json{{"name", "offset"},  {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                     json{{"name", "angle"},   {"type", "number"}, {"unit", "deg"}, {"default", 0}},
                     json{{"name", "flip"},    {"type", "boolean"}, {"default", false}},
                 })}},
            json{{"name", "check_interference"}, {"summary", "Solid bodies that overlap, as {body_a, body_b, volume}. Read-only; bodies that merely touch enclose no volume and are not reported."},
                 {"params", json::array({
                     json{{"name", "min_volume"}, {"type", "number"}, {"unit", "mm^3"}, {"default", 1e-6}, {"description", "overlap volume above which a pair counts as interfering"}},
                 })}},
            json{{"name", "query_topology"}, {"summary", "Measured faces (centroid/normal/cylinder) and edges (length/circle) of a body."},
                 {"params", json::array({
                     json{{"name", "body"}, {"type", "integer"}, {"default", 0}},
                 })}},
            json{{"name", "measure"}, {"summary", "Distance (and angle, when both have direction) between two refs {face|edge|point} on a body."},
                 {"params", json::array({
                     json{{"name", "body"}, {"type", "integer"}, {"default", 0}},
                     json{{"name", "a"}, {"type", "object"}},
                     json{{"name", "b"}, {"type", "object"}},
                 })}},
            json{{"name", "mass_properties"}, {"summary", "Volume / surface area / centre of mass / inertia tensor of a body."},
                 {"params", json::array({
                     json{{"name", "body"}, {"type", "integer"}, {"default", 0}},
                 })}},
            json{{"name", "slice_body"}, {"summary", "Cross-section of a body by a base plane at an offset (sections-as-evidence); returns ordered world contours, each flagged closed/open."},
                 {"params", json::array({
                     json{{"name", "body"}, {"type", "integer"}, {"default", 0}},
                     json{{"name", "plane"}, {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "offset"}, {"type", "number"}, {"unit", "mm"}, {"default", 0}},
                 })}},
            json{{"name", "text"}, {"summary", "Real lettering from a font (never draw letters with strokes): relief (added) or engraved (cut) text, on a plane or centred on a face of a body. Check the result with 'ver'."},
                 {"params", json::array({
                     json{{"name", "text"}, {"type", "string"}},
                     json{{"name", "font"}, {"type", "string"}, {"default", "Noto Sans"}},
                     json{{"name", "bold"}, {"type", "boolean"}, {"default", true}},
                     json{{"name", "italic"}, {"type", "boolean"}, {"default", false}},
                     json{{"name", "size"}, {"type", "number"}, {"unit", "mm"}, {"default", 10}},
                     json{{"name", "depth"}, {"type", "number"}, {"unit", "mm"}, {"default", 1}},
                     json{{"name", "mode"}, {"type", "string"}, {"enum", json::array({"relief", "engrave"})}, {"default", "relief"}},
                     json{{"name", "plane"}, {"type", "string"}, {"enum", json::array({"XY", "XZ", "YZ"})}, {"default", "XY"}},
                     json{{"name", "at"}, {"type", "array"}, {"unit", "mm"}},
                     json{{"name", "face"}, {"type", "integer"}},
                     json{{"name", "body"}, {"type", "integer"}},
                 })}},
            json{{"name", "import_step"}, {"summary", "Import a STEP file as native B-rep bodies (the reference part to measure)."},
                 {"params", json::array({
                     json{{"name", "path"}, {"type", "string"}},
                 })}},
            json{{"name", "import_mesh"}, {"summary", "Convert a triangle mesh (STL/OBJ) into an editable B-rep body. Reports whether the result is a real solid or an open shell, and why."},
                 {"params", json::array({
                     json{{"name", "path"}, {"type", "string"}},
                     json{{"name", "tolerance"}, {"type", "number"}, {"default", 0.01}},
                     json{{"name", "merge_angle_deg"}, {"type", "number"}, {"default", 5.0}},
                 })}},
            json{{"name", "validate_against"}, {"summary", "Volume + bbox/centroid + surface deviation (max/mean/rms mm) of a body vs a reference {step:path|body:id} (the RE acceptance metric)."},
                 {"params", json::array({
                     json{{"name", "body"}, {"type", "integer"}, {"default", 0}},
                     json{{"name", "reference"}, {"type", "object"}},
                 })}},
        })},
    };
}

json describe_scene(DesignPanel* panel)
{
    CadDocument& doc = panel->mcp_doc();

    json features = json::array();
    for (size_t i = 0; i < doc.features.size(); ++i) {
        const CadFeature& f = doc.features[i];
        features.push_back(json{
            {"index", int(i)}, {"type", feature_type_name(f.type)},
            {"name", f.name}, {"enabled", f.enabled}});
    }

    json bodies = json::array();
    for (size_t i = 0; i < doc.bodies.size(); ++i) {
        // The user's name when the body has one, the derived maker name otherwise — the same
        // rule the Bodies row shows, so a driver and a person read the same thing.
        json b{{"index", int(i)},
               {"name", doc.bodies[i].has_user_name ? doc.bodies[i].user_name : doc.bodies[i].name},
               {"user_name", doc.bodies[i].has_user_name},
               {"has_color", doc.bodies[i].has_color}};
        // Per-body bbox/centre from the already-tessellated display meshes.
        if (i < doc.display_body_meshes.size() && !doc.display_body_meshes[i].empty()) {
            BoundingBoxf3 bb = doc.display_body_meshes[i].bounding_box();
            b["bbox"] = json{{"min", {bb.min.x(), bb.min.y(), bb.min.z()}},
                             {"max", {bb.max.x(), bb.max.y(), bb.max.z()}}};
            Vec3d c = bb.center();
            b["center"] = {c.x(), c.y(), c.z()};
        }
        bodies.push_back(std::move(b));
    }

    return json{
        {"modeling_origin", {doc.modeling_origin.x(), doc.modeling_origin.y(), doc.modeling_origin.z()}},
        {"features", std::move(features)},
        {"bodies", std::move(bodies)},
        {"error", doc.error},
        // Pass this back as "generation" on any call that takes a face or edge id and the call
        // is refused if the topology has moved on. See the note on the dispatcher.
        {"generation", doc.topo_generation},
    };
}

// --- Measure layer (read-only "evidence" half of the RE loop) ------------------
inline json vec3(const Vec3d& v) { return json::array({v.x(), v.y(), v.z()}); }

// Shared Build helpers.
SketchPlane plane_from(const json& params, const CadDocument& doc)
{
    std::string n = params.value("plane", std::string("XY"));
    SketchPlane pl = n == "XZ" ? SketchPlane::XZ() : n == "YZ" ? SketchPlane::YZ() : SketchPlane::XY();
    pl.origin = doc.modeling_origin;   // land on the bed centre, like the GUI
    return pl;
}
// The plane a step works on: a flat face (its frame looks out of the part, origin at the face's centre) or
// XY/XZ/YZ through the bed centre; then moved `offset` mm along its normal.
SketchPlane plano_do_passo(const json& params, const CadDocument& doc)
{
    SketchPlane pl = plane_from(params, doc);
    if (params.contains("face") && params["face"].get<int>() >= 0) {
        const int b = params.value("body", int(doc.bodies.size()) - 1);
        if (!doc.plane_of_face(b, params["face"].get<int>(), pl))
            throw std::runtime_error("'face' precisa ser uma face plana de 'body' (veja query_topology)");
    }
    pl.origin += pl.normal * params.value("offset", 0.0);
    return pl;
}

BooleanMode bool_from(const std::string& s)
{
    if (s == "union" || s == "add")       return BooleanMode::Add;
    if (s == "subtract" || s == "cut")    return BooleanMode::Cut;
    if (s == "intersect" || s == "common")return BooleanMode::Intersect;
    return BooleanMode::New;
}
// Optional explicit closed profile: params["profile"] = [[x,y],...] in plane mm.
// This is the Measure->Build bridge — feed a measured contour straight back.
bool profile_from(const json& params, SketchProfile& out)
{
    if (!params.contains("profile")) return false;
    out.points.clear();
    for (const auto& p : params["profile"]) out.points.emplace_back(p[0].get<double>(), p[1].get<double>());
    out.closed = true;
    return out.points.size() >= 3;
}

// Resolve body index -> shape, throwing a clear error if out of range / null.
const TopoDS_Shape& body_shape(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    int idx = params.value("body", 0);
    if (idx < 0 || idx >= int(doc.bodies.size()))
        throw std::runtime_error("body index out of range (have " + std::to_string(doc.bodies.size()) + ")");
    if (doc.bodies[idx].shape.IsNull())
        throw std::runtime_error("body has no shape");
    return doc.bodies[idx].shape;
}

json query_topology(DesignPanel* panel, const json& params)
{
    const TopoDS_Shape& shape = body_shape(panel, params);
    // Enumerate once. The _by_index accessors rescan the shape on every call (edge_by_index
    // rebuilds the whole indexed map), so indexing a body face-by-face is quadratic: ~15 s on a
    // 4.7k-face imported solid, on the UI thread. faces_of/edges_of keep the very same ids.
    const std::vector<TopoDS_Face> all_faces = GeometryEngine::faces_of(shape);
    const std::vector<TopoDS_Edge> all_edges = GeometryEngine::edges_of(shape);

    json faces = json::array();
    const int nf = int(all_faces.size());
    for (int i = 0; i < nf; ++i) {
        const TopoDS_Face& f = all_faces[i];
        if (f.IsNull()) continue;
        json jf{{"id", i}, {"centroid", vec3(GeometryEngine::face_centroid_world(f))},
                {"normal", vec3(GeometryEngine::face_normal_world(f))}, {"kind", "planar"}};
        GeometryEngine::CylinderFace cyl = GeometryEngine::cylinder_of_face(f);
        if (cyl.ok) { jf["kind"] = "cylindrical"; jf["radius"] = cyl.radius;
                      jf["axis"] = vec3(cyl.axis); jf["internal"] = cyl.internal; }
        faces.push_back(std::move(jf));
    }
    json edges = json::array();
    const int ne = int(all_edges.size());
    for (int i = 0; i < ne; ++i) {
        const TopoDS_Edge& e = all_edges[i];
        if (e.IsNull()) continue;
        std::vector<Vec3d> pts = GeometryEngine::sample_edge_world(e);
        if (pts.size() < 2) continue;
        double len = 0; for (size_t k = 1; k < pts.size(); ++k) len += (pts[k] - pts[k-1]).norm();
        json je{{"id", i}, {"length", len}, {"p0", vec3(pts.front())}, {"p1", vec3(pts.back())},
                {"kind", "line"}};
        GeometryEngine::CylinderFace circ = GeometryEngine::circle_of_edge(e);
        if (circ.ok) { je["kind"] = "circle"; je["radius"] = circ.radius; je["center"] = vec3(circ.base); }
        edges.push_back(std::move(je));
    }
    return json{{"body", params.value("body", 0)}, {"face_count", nf}, {"edge_count", ne},
                {"faces", std::move(faces)}, {"edges", std::move(edges)},
                // The ids above are indices into this exact topology and expire with it. Echo
                // this back as "generation" on the calls that consume them.
                {"generation", panel->mcp_doc().topo_generation}};
}

// One measurement reference -> a representative point and (optionally) a direction.
// ref = {"face": id} | {"edge": id} | {"point": [x,y,z]} on the given body.
bool resolve_ref(const TopoDS_Shape& shape, const json& ref, Vec3d& point, Vec3d& dir, bool& has_dir)
{
    has_dir = false;
    if (ref.contains("point")) { auto p = ref["point"]; point = Vec3d(p[0], p[1], p[2]); return true; }
    if (ref.contains("face")) {
        TopoDS_Face f = GeometryEngine::face_by_index(shape, ref["face"].get<int>());
        if (f.IsNull()) return false;
        point = GeometryEngine::face_centroid_world(f);
        dir = GeometryEngine::face_normal_world(f); has_dir = true; return true;
    }
    if (ref.contains("edge")) {
        TopoDS_Edge e = GeometryEngine::edge_by_index(shape, ref["edge"].get<int>());
        if (e.IsNull()) return false;
        std::vector<Vec3d> pts = GeometryEngine::sample_edge_world(e);
        if (pts.empty()) return false;
        point = pts[pts.size() / 2];                       // midpoint sample
        if (pts.size() >= 2) { dir = (pts.back() - pts.front()).normalized(); has_dir = true; }
        return true;
    }
    return false;
}

json measure(DesignPanel* panel, const json& params)
{
    const TopoDS_Shape& shape = body_shape(panel, params);
    Vec3d pa, pb, da, db; bool hda = false, hdb = false;
    if (!params.contains("a") || !params.contains("b"))
        throw std::runtime_error("measure needs refs 'a' and 'b' ({face|edge|point})");
    if (!resolve_ref(shape, params["a"], pa, da, hda) || !resolve_ref(shape, params["b"], pb, db, hdb))
        throw std::runtime_error("could not resolve a measurement reference");
    json r{{"distance", (pa - pb).norm()}, {"point_a", vec3(pa)}, {"point_b", vec3(pb)}};
    if (hda && hdb) {
        double c = std::max(-1.0, std::min(1.0, da.normalized().dot(db.normalized())));
        r["angle_deg"] = std::acos(c) * 180.0 / PI;
    }
    return r;
}

json mass_properties(DesignPanel* panel, const json& params)
{
    const TopoDS_Shape& shape = body_shape(panel, params);
    auto mp = GeometryEngine::mass_properties(shape);
    if (!mp.valid) throw std::runtime_error("mass properties could not be computed (null/empty shape)");
    // A sheet body has no volume and no inertia. Report the area and say so, rather than
    // returning numbers a caller would reasonably treat as a material check.
    if (!mp.is_solid)
        return json{
            {"surface_area", mp.surface_area},
            {"volume", 0.0},
            {"is_solid", false},
            {"valid", mp.valid},
            {"note", "sheet body (open shell): it encloses no material, so volume and inertia "
                     "are not defined; surface_area is exact"},
        };
    return json{
        {"volume", mp.volume},
        {"surface_area", mp.surface_area},
        {"center_of_mass", json::array({mp.center_of_mass.x(), mp.center_of_mass.y(), mp.center_of_mass.z()})},
        {"inertia", mp.inertia},
        {"is_solid", true},
        {"valid", mp.valid},
    };
}

// Chain raw section segments (each a sampled-edge polyline) into ordered contours by joining
// endpoints within tol. Grows the tail; when the tail is stuck, reverses the contour and grows
// the other end. A contour is closed when its two ends meet. OCCT section vertices are exact,
// so a small absolute tol suffices.
std::vector<std::pair<std::vector<Vec3d>, bool>>
chain_segments(std::vector<std::vector<Vec3d>> segs, double tol)
{
    std::vector<std::pair<std::vector<Vec3d>, bool>> contours;
    std::vector<char> used(segs.size(), 0);
    auto meets = [&](const Vec3d& a, const Vec3d& b) { return (a - b).norm() <= tol; };
    for (size_t i = 0; i < segs.size(); ++i) {
        if (used[i] || segs[i].size() < 2) continue;
        used[i] = 1;
        std::vector<Vec3d> c = segs[i];
        for (int side = 0; side < 2; ) {           // grow tail; reverse once when stuck
            bool grew = false;
            for (size_t j = 0; j < segs.size(); ++j) {
                if (used[j] || segs[j].size() < 2) continue;
                if (meets(c.back(), segs[j].front())) {
                    c.insert(c.end(), segs[j].begin() + 1, segs[j].end()); used[j] = 1; grew = true;
                } else if (meets(c.back(), segs[j].back())) {
                    for (auto it = segs[j].rbegin() + 1; it != segs[j].rend(); ++it) c.push_back(*it);
                    used[j] = 1; grew = true;
                }
            }
            if (grew) { side = 0; continue; }
            std::reverse(c.begin(), c.end()); ++side;   // try the other end
        }
        bool closed = c.size() > 2 && meets(c.front(), c.back());
        contours.emplace_back(std::move(c), closed);
    }
    return contours;
}

// sections-as-evidence: cross-section of a body by a named base plane at an offset.
json slice_body(DesignPanel* panel, const json& params)
{
    const TopoDS_Shape& shape = body_shape(panel, params);
    const std::string plane_name = params.value("plane", std::string("XY"));
    const double offset = params.value("offset", 0.0);
    // Base plane normal; offset shifts the plane along it.
    gp_Dir n = plane_name == "XZ" ? gp_Dir(0, 1, 0)
             : plane_name == "YZ" ? gp_Dir(1, 0, 0)
                                  : gp_Dir(0, 0, 1);
    gp_Pnt o(n.X() * offset, n.Y() * offset, n.Z() * offset);
    BRepAlgoAPI_Section sect(shape, gp_Pln(o, n), false);
    sect.ComputePCurveOn1(false);
    sect.Approximation(true);
    sect.Build();
    if (!sect.IsDone()) throw std::runtime_error("section failed");
    std::vector<std::vector<Vec3d>> segs;
    for (TopExp_Explorer ex(sect.Shape(), TopAbs_EDGE); ex.More(); ex.Next()) {
        std::vector<Vec3d> pts = GeometryEngine::sample_edge_world(TopoDS::Edge(ex.Current()));
        if (pts.size() >= 2) segs.push_back(std::move(pts));
    }
    const int raw = int(segs.size());
    auto contours = chain_segments(std::move(segs), 1e-3);
    json jcont = json::array();
    int closed_n = 0;
    for (auto& pc : contours) {
        if (pc.second) ++closed_n;
        json pts = json::array();
        for (const Vec3d& p : pc.first) pts.push_back(vec3(p));
        jcont.push_back(json{{"closed", pc.second}, {"points", std::move(pts)}});
    }
    return json{{"body", params.value("body", 0)}, {"plane", plane_name}, {"offset", offset},
                {"segment_count", raw}, {"contour_count", int(contours.size())},
                {"closed_count", closed_n}, {"contours", std::move(jcont)}};
}

// --- Build: bring a reference part in (Import STEP as native B-rep bodies) ------
json import_step(DesignPanel* panel, const json& params)
{
    if (!params.contains("path")) throw std::runtime_error("import_step needs 'path'");
    const std::string path = params["path"].get<std::string>();
    std::string err;
    std::vector<TopoDS_Shape> solids = GeometryEngine::read_step_solids(path, err);
    if (solids.empty()) throw std::runtime_error(err.empty() ? "no solids in STEP" : err);

    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    int first = int(doc.features.size());
    for (const TopoDS_Shape& s : solids) {
        CadFeature f;
        f.type           = CadFeatureType::Import;
        f.name           = "STEP" + std::to_string(int(doc.features.size()) + 1);
        f.imported_solid = s;
        f.mode           = BooleanMode::New;   // each solid = its own coexisting body
        doc.features.push_back(f);
    }
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"imported", int(solids.size())}, {"first_feature", first},
                {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

// --- Import a triangle mesh as a B-rep body (GeometryEngine::mesh_to_brep) ---
// Same destination as import_step: a CadFeatureType::Import body every feature tool can edit.
// The full conversion stats come back so a caller can tell an honest solid from an open shell
// instead of discovering it later when a boolean silently fails.
json import_mesh(DesignPanel* panel, const json& params)
{
    if (!params.contains("path")) throw std::runtime_error("import_mesh needs 'path'");
    const std::string path       = params["path"].get<std::string>();
    const double tolerance       = params.value("tolerance", 0.01);
    const double merge_angle_deg = params.value("merge_angle_deg", 5.0);

    TriangleMesh mesh;
    const std::string ext = boost::algorithm::to_lower_copy(
        boost::filesystem::path(path).extension().string());
    if (ext == ".stl") {
        if (!mesh.ReadSTLFile(path.c_str())) throw std::runtime_error("could not read STL: " + path);
    } else if (ext == ".obj") {
        ObjInfo obj_info; std::string obj_err;
        if (!load_obj(path.c_str(), &mesh, obj_info, obj_err))
            throw std::runtime_error("could not read OBJ: " + obj_err);
    } else {
        throw std::runtime_error("unsupported mesh format (want .stl or .obj): " + ext);
    }

    GeometryEngine::MeshBrepStats st;
    const TopoDS_Shape shape = GeometryEngine::mesh_to_brep(mesh.its, tolerance, merge_angle_deg, st);
    if (shape.IsNull()) throw std::runtime_error("mesh conversion produced no geometry");

    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    const int first = int(doc.features.size());
    CadFeature f;
    f.type           = CadFeatureType::Import;
    f.name           = "Mesh" + std::to_string(first + 1);
    f.imported_solid = shape;
    f.mode           = BooleanMode::New;
    doc.features.push_back(f);

    const bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"first_feature", first}, {"bodies", int(doc.bodies.size())},
                {"input_triangles", st.input_tris}, {"kept_triangles", st.kept_tris},
                {"degenerate_collapsed", st.degenerate_collapsed},
                {"degenerate_sliver", st.degenerate_sliver},
                {"faces_built", st.faces_built}, {"faces_failed", st.faces_failed},
                {"faces_final", st.faces_final}, {"unique_edges", st.unique_edges},
                {"boundary_edges", st.boundary_edges},
                {"nonmanifold_edges", st.nonmanifold_edges},
                {"watertight", st.watertight}, {"is_solid", st.is_solid},
                {"volume", st.volume}, {"error", doc.error}};
}

// --- Validate: volume + bbox deviation of a body vs a reference (the "scarto %") --
// ponytail: volume delta + bbox/centroid offset (the RE skill's actual acceptance metric).
// Surface-deviation heat-map is the upgrade path (per-vertex BRepExtrema), add when needed.
struct ShapeMetrics { double volume; Vec3d centroid, bmin, bmax; };
ShapeMetrics shape_metrics(const TopoDS_Shape& s)
{
    GProp_GProps vp; BRepGProp::VolumeProperties(s, vp);
    gp_Pnt c = vp.CentreOfMass();
    Bnd_Box bb; BRepBndLib::Add(s, bb);
    double x0, y0, z0, x1, y1, z1; bb.Get(x0, y0, z0, x1, y1, z1);
    return {vp.Mass(), Vec3d(c.X(), c.Y(), c.Z()), Vec3d(x0, y0, z0), Vec3d(x1, y1, z1)};
}

json validate_against(DesignPanel* panel, const json& params)
{
    const TopoDS_Shape& cand = body_shape(panel, params);   // candidate = the reconstruction
    if (!params.contains("reference")) throw std::runtime_error("validate_against needs 'reference' {step|body}");
    const json& r = params["reference"];

    TopoDS_Shape ref;
    if (r.contains("step")) {
        std::string err;
        std::vector<TopoDS_Shape> solids = GeometryEngine::read_step_solids(r["step"].get<std::string>(), err);
        if (solids.empty()) throw std::runtime_error(err.empty() ? "reference STEP has no solids" : err);
        BRep_Builder b; TopoDS_Compound comp; b.MakeCompound(comp);
        for (const TopoDS_Shape& s : solids) if (!s.IsNull()) b.Add(comp, s);
        ref = comp;
    } else if (r.contains("body")) {
        CadDocument& doc = panel->mcp_doc();
        int idx = r["body"].get<int>();
        if (idx < 0 || idx >= int(doc.bodies.size()) || doc.bodies[idx].shape.IsNull())
            throw std::runtime_error("reference body index out of range / null");
        ref = doc.bodies[idx].shape;
    } else {
        throw std::runtime_error("reference must be {\"step\": path} or {\"body\": id}");
    }

    ShapeMetrics a = shape_metrics(cand), b = shape_metrics(ref);
    double dv = b.volume > 0 ? (a.volume - b.volume) / b.volume * 100.0 : 0.0;
    Vec3d coff = a.centroid - b.centroid;
    Vec3d dmin = a.bmin - b.bmin, dmax = a.bmax - b.bmax;
    // Surface-level deviation (one-sided Hausdorff, candidate vertices -> reference solid):
    // catches local shape error that matching volume + bbox can hide.
    GeometryEngine::Deviation dev = GeometryEngine::surface_deviation(cand, ref);
    return json{
        {"volume", a.volume}, {"volume_reference", b.volume}, {"volume_delta_pct", dv},
        {"centroid_offset", vec3(coff)}, {"centroid_offset_mm", coff.norm()},
        {"bbox", json{{"min", vec3(a.bmin)}, {"max", vec3(a.bmax)}}},
        {"bbox_reference", json{{"min", vec3(b.bmin)}, {"max", vec3(b.bmax)}}},
        {"bbox_delta", json{{"min", vec3(dmin)}, {"max", vec3(dmax)}}},
        {"surface_deviation", json{{"max_mm", dev.max_mm}, {"mean_mm", dev.mean_mm},
                                   {"rms_mm", dev.rms_mm}, {"samples", dev.sample_count}}},
    };
}

json action_extrude(DesignPanel* panel, const json& params)
{
    const double d = params.value("distance", 10.0);
    if (d <= 0) throw std::runtime_error("distance must be > 0");
    CadDocument& doc = panel->mcp_doc();
    SketchPlane pl = plane_from(params, doc);
    BooleanMode mode = bool_from(params.value("boolean", std::string("new")));

    SketchProfile prof;
    bool has_prof = profile_from(params, prof);
    double w = 0, h = 0;
    if (!has_prof) {
        w = params.value("width", 20.0); h = params.value("height", 20.0);
        if (w <= 0 || h <= 0) throw std::runtime_error("width and height must be > 0");
    }
    doc.checkpoint();
    int s = has_prof ? doc.add_sketch_profile(prof, pl, "Sketch")
                     : doc.add_sketch(SketchShape::Rectangle, pl, w, h, 0.0, "Sketch");
    int e = doc.add_extrude(s, d, /*symmetric*/false, mode, "Extrude");
    // End condition (Onshape parity). apply reads extrude_end directly; the kernel `symmetric`
    // bool is unused, so set the field here. up_to_face id comes from query_topology on the
    // target (last) body. taper_deg lofts the side wall; flip negates the direction.
    const std::string end = params.value("end", std::string("blind"));
    CadFeature& fe = doc.features[e];
    fe.flip      = params.value("flip", false);
    fe.taper_deg = params.value("taper", 0.0);
    if      (end == "symmetric")   fe.extrude_end = ExtrudeEnd::Symmetric;
    else if (end == "two_sided")  { fe.extrude_end = ExtrudeEnd::TwoSided; fe.distance2 = params.value("distance2", d); }
    else if (end == "through_all")  fe.extrude_end = ExtrudeEnd::ThroughAll;
    else if (end == "up_to_face")  { fe.extrude_end = ExtrudeEnd::UpToFace; fe.up_to_face = params.value("up_to_face", -1); }
    else                            fe.extrude_end = ExtrudeEnd::Blind;
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"sketch_index", s}, {"extrude_index", e}, {"end", end},
                {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

// Texto com fonte de verdade (2.5.110, pedido do Anderson): o contorno das letras sai da fonte (Noto Sans Bold por
// padrão), como no botão Texto do Design, e vira relevo (soma) ou gravação (corte) na peça. Nada de letra desenhada a traço.
// params: text, font (nome da fonte), bold (true), italic, size (altura em mm), depth (mm), mode "relief"|"engrave",
//         plane XY/XZ/YZ + at [x,y] (mm) — ou face + body (de query_topology) para ficar centrado numa face da peça.
json action_text(DesignPanel* panel, const json& params)
{
    const std::string txt = params.value("text", std::string());
    if (txt.empty()) throw std::runtime_error("text needs 'text'");
    const double size  = params.value("size", 10.0);
    const double depth = params.value("depth", 1.0);
    if (size <= 0 || depth <= 0) throw std::runtime_error("size and depth must be > 0");
    const std::string mode = params.value("mode", std::string("relief"));
    if (mode != "relief" && mode != "engrave") throw std::runtime_error("mode must be 'relief' or 'engrave'");
    wxFontInfo info(12);
    info.FaceName(wxString::FromUTF8(params.value("font", std::string("Noto Sans")))).Bold(params.value("bold", true)).Italic(params.value("italic", false));
    wxFont font(info);
    std::shared_ptr<const Emboss::FontFile> ff;
    if (font.IsOk() && WxFontUtils::can_load(font))
        ff = WxFontUtils::create_font_file(font);
    if (!ff) throw std::runtime_error("this font cannot be loaded on this computer; try another 'font' (e.g. 'Noto Sans', 'Arial')");
    const ImportRegions regions = text_to_regions(txt, size, ff);
    if (regions.empty()) throw std::runtime_error("the font has no outline for this text");

    CadDocument& doc = panel->mcp_doc();
    SketchPlane pl   = plane_from(params, doc);
    Vec2d       off(0, 0);
    int         face_body = -1;
    if (params.contains("face")) {
        const int bi = params.value("body", int(doc.bodies.size()) - 1);
        if (bi < 0 || bi >= int(doc.bodies.size())) throw std::runtime_error("body index out of range");
        const TopoDS_Face face = GeometryEngine::face_by_index(doc.bodies[bi].shape, params.value("face", -1));
        if (face.IsNull()) throw std::runtime_error("face id not found on that body (read query_topology again)");
        pl        = SketchPlane::from_face(face);
        off       = pl.project(GeometryEngine::face_centroid_world(face), pl.normal);
        face_body = bi;
    }
    if (params.contains("at") && params["at"].is_array() && params["at"].size() >= 2)
        off += Vec2d(params["at"][0].get<double>(), params["at"][1].get<double>());

    doc.checkpoint();
    CadFeature f;
    f.type             = CadFeatureType::Sketch;
    f.name             = "Text";
    f.plane            = pl;
    f.import_offset    = off;
    f.import_on_face   = face_body >= 0;
    f.import_face_body = face_body;
    f.imported_regions = regions;
    f.text_string      = txt;
    f.text_font        = WxFontUtils::store_wxFont(font);
    f.text_height      = size;
    doc.features.push_back(f);
    const int s = int(doc.features.size()) - 1;
    const bool engrave = mode == "engrave";
    const int  e = doc.add_extrude(s, depth, false, engrave ? BooleanMode::Cut : (doc.bodies.empty() ? BooleanMode::New : BooleanMode::Add), engrave ? "Engrave" : "Emboss");
    doc.features[e].flip = engrave ? !params.value("flip", false) : params.value("flip", false);   // gravar = entrar na peça
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    double lo_x = 1e9, lo_y = 1e9, hi_x = -1e9, hi_y = -1e9;
    for (const auto& r : regions) for (const auto& c : r) for (const Vec2d& p : c) {
        lo_x = std::min(lo_x, p.x()); hi_x = std::max(hi_x, p.x()); lo_y = std::min(lo_y, p.y()); hi_y = std::max(hi_y, p.y());
    }
    return json{{"ok", ok}, {"sketch_index", s}, {"extrude_index", e}, {"mode", mode},
                {"text_size_mm", json::array({hi_x - lo_x, hi_y - lo_y})}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_revolve(DesignPanel* panel, const json& params)
{
    const double angle = params.value("angle", 360.0);
    const int    axis  = params.value("axis", 0);          // 0 = plane X, 1 = plane Y
    const bool   flip  = params.value("flip", false);
    CadDocument& doc = panel->mcp_doc();
    SketchPlane pl = plane_from(params, doc);
    BooleanMode mode = bool_from(params.value("boolean", std::string("new")));

    SketchProfile prof;
    bool has_prof = profile_from(params, prof);
    double w = 0, h = 0;
    if (!has_prof) {   // ponytail: rectangle centred on the axis may self-overlap; offset via `profile`
        w = params.value("width", 20.0); h = params.value("height", 10.0);
        if (w <= 0 || h <= 0) throw std::runtime_error("width and height must be > 0");
    }
    doc.checkpoint();
    int s = has_prof ? doc.add_sketch_profile(prof, pl, "Sketch")
                     : doc.add_sketch(SketchShape::Rectangle, pl, w, h, 0.0, "Sketch");
    int r = doc.add_revolve(s, angle, axis, flip, mode, "Revolve");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"sketch_index", s}, {"revolve_index", r},
                {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

// Resolve an optional explicit body target. Default (no `body`, or <0) = last body, which is
// what the kernel picks anyway. Validated BEFORE any checkpoint so a bad index throws clean.
int target_body_arg(const json& params, const CadDocument& doc)
{
    int bi = params.value("body", -1);
    if (bi >= int(doc.bodies.size()))
        throw std::runtime_error("body index out of range (have " + std::to_string(doc.bodies.size()) + ")");
    return bi;   // <0 -> kernel uses the last body
}

// `edge` is one id or an array of ids; an array becomes ONE feature, every id resolved
// against the same body (a chain of single-edge features would see the ids drift).
std::vector<int> edge_ids_arg(const json& params, const char* verb)
{
    if (!params.contains("edge"))
        throw std::runtime_error(std::string(verb) + " needs 'edge' (id or array of ids from query_topology)");
    const json& e = params["edge"];
    std::vector<int> ids;
    if (e.is_array()) for (const json& v : e) ids.push_back(v.get<int>());
    else              ids.push_back(e.get<int>());
    if (ids.empty()) throw std::runtime_error(std::string(verb) + ": 'edge' is an empty array");
    return ids;
}

// Filuna CAD: `arestas` ("topo", "base", "verticais"...) picks the edges by geometry on the target body, so the
// AI can round "the top edges" without reading ids that expire with the next rebuild. `corpo` = `body`.
json with_body_alias(const json& params)
{
    json p = params;
    if (p.contains("corpo") && !p.contains("body")) p["body"] = p["corpo"];
    return p;
}

std::vector<int> edges_for(DesignPanel* panel, const json& params, const char* verb)
{
    if (!params.contains("arestas")) return edge_ids_arg(params, verb);
    if (params.contains("edge")) throw std::runtime_error(std::string(verb) + ": give 'edge' or 'arestas', not both");
    const std::string nome = params["arestas"].get<std::string>();
    CadAnalise::Arestas qual;
    if (!CadAnalise::arestas_de_nome(nome, qual))
        throw std::runtime_error("arestas '" + nome + "' unknown (use: " + CadAnalise::nomes_de_arestas() + ")");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error(std::string("no body to ") + verb);
    int bi = target_body_arg(params, doc);
    if (bi < 0) bi = int(doc.bodies.size()) - 1;
    std::vector<int> ids = CadAnalise::selecionar_arestas(doc.bodies[bi].shape, qual);
    if (ids.empty()) throw std::runtime_error("no '" + nome + "' edge on body " + std::to_string(bi));
    return ids;
}

json action_fillet(DesignPanel* panel, const json& params_in)
{
    const json params = with_body_alias(params_in);
    const std::vector<int> edges = edges_for(panel, params, "fillet");
    const double radius = params.value("radius", 1.0);
    if (radius <= 0) throw std::runtime_error("radius must be > 0");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to fillet");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int f = doc.add_fillet(radius, edges, "Fillet");
    if (bi >= 0) doc.features[f].target_body = bi;   // edge id resolved against THIS body's shape
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"fillet_index", f}, {"body", bi < 0 ? int(doc.bodies.size()) - 1 : bi},
                {"edges", edges}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_chamfer(DesignPanel* panel, const json& params_in)
{
    const json params = with_body_alias(params_in);
    const std::vector<int> edges = edges_for(panel, params, "chamfer");
    const double dist = params.value("distance", 1.0);
    if (dist <= 0) throw std::runtime_error("distance must be > 0");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to chamfer");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int c = doc.add_chamfer(dist, edges, "Chamfer");
    if (bi >= 0) doc.features[c].target_body = bi;   // edge id resolved against THIS body's shape
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"chamfer_index", c}, {"body", bi < 0 ? int(doc.bodies.size()) - 1 : bi},
                {"edges", edges}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_hole(DesignPanel* panel, const json& params)
{
    const double dia   = params.value("diameter", 5.0);
    const double depth = params.value("depth", 10.0);
    const bool   thru  = params.value("through", false);
    const double x = params.value("x", 0.0), y = params.value("y", 0.0);
    if (dia <= 0) throw std::runtime_error("diameter must be > 0");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to drill");
    SketchPlane pl = plane_from(params, doc);
    doc.checkpoint();
    int h = doc.add_hole(dia, depth, thru, x, y, pl, "Hole");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"hole_index", h}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_hole_styled(DesignPanel* panel, const json& params)
{
    const double dia   = params.value("diameter", 5.0);
    const double depth = params.value("depth", 10.0);
    const bool   thru  = params.value("through", true);
    const double x = params.value("x", 0.0), y = params.value("y", 0.0);
    const int    style          = params.value("style", 0);
    const double cbore_diameter = params.value("cbore_diameter", 0.0);
    const double cbore_depth    = params.value("cbore_depth", 0.0);
    const double csink_diameter = params.value("csink_diameter", 0.0);
    const double csink_angle    = params.value("csink_angle", 90.0);
    const std::string standard  = params.value("standard", std::string(""));
    if (dia <= 0) throw std::runtime_error("diameter must be > 0");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to drill");
    SketchPlane pl = plane_from(params, doc);
    doc.checkpoint();
    int h = doc.add_hole_styled(dia, depth, thru, x, y, pl, style,
                                cbore_diameter, cbore_depth,
                                csink_diameter, csink_angle, standard, "Hole");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"hole_index", h}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_hole_standard(DesignPanel* panel, const json& params)
{
    const std::string desig = params.value("designation", std::string(""));
    if (desig.empty()) throw std::runtime_error("designation is required");
    const int    style  = params.value("style", 0);
    const bool   thru   = params.value("through", true);
    const double depth  = params.value("depth", 10.0);
    const double x = params.value("x", 0.0), y = params.value("y", 0.0);
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to drill");
    SketchPlane pl = plane_from(params, doc);
    doc.checkpoint();
    try {
        int h = doc.add_hole_standard(desig, style, thru, depth, x, y, pl, "Hole");
        bool ok = DesignPanel::recompute_off_ui(doc);
        if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
        panel->mcp_after_change();
        return json{{"ok", ok}, {"hole_index", h}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
    } catch (const std::exception& ex) {
        doc.undo();
        panel->mcp_after_change();
        return json{{"ok", false}, {"error", ex.what()}};
    }
}

json action_boolean(DesignPanel* panel, const json& params)
{
    BooleanMode m = bool_from(params.value("op", std::string("subtract")));
    if (m == BooleanMode::New) throw std::runtime_error("op must be union | subtract | intersect");
    const int target = params.value("target", 0);
    const int tool   = params.value("tool", 1);
    const bool keep  = params.value("keep_tool", false);
    const double tol = params.value("tolerance", 0.0);
    CadDocument& doc = panel->mcp_doc();
    int n = int(doc.bodies.size());
    if (target < 0 || target >= n || tool < 0 || tool >= n)
        throw std::runtime_error("target/tool body index out of range (have " + std::to_string(n) + ")");
    if (target == tool) throw std::runtime_error("target and tool must differ");
    doc.checkpoint();
    int b = doc.add_boolean(m, target, tool, keep, tol, -1, -1, "Boolean");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"boolean_index", b}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_pattern(DesignPanel* panel, const json& params)
{
    const bool   circular = params.value("circular", false);
    const int    count    = params.value("count", 3);
    const double spacing  = params.value("spacing", 10.0);   // linear step (mm)
    const int    dir      = params.value("dir", 0);          // 0 = plane X, 1 = plane Y
    const double angle    = params.value("angle", 360.0);    // circular total sweep (deg)
    if (count < 1) throw std::runtime_error("count must be >= 1");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to pattern");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int p = doc.add_pattern(circular, count, spacing, dir, angle, bi, "Pattern");
    doc.features[p].plane = plane_from(params, doc);   // axis (circular) / step dirs (linear)
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"pattern_index", p}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_pattern_on_curve(DesignPanel* panel, const json& params)
{
    const int count  = params.value("count", 3);
    if (count < 1) throw std::runtime_error("count must be >= 1");
    if (!params.contains("sketch")) throw std::runtime_error("pattern_on_curve needs 'sketch' (feature index)");
    if (!params.contains("entity")) throw std::runtime_error("pattern_on_curve needs 'entity' (entity index)");
    const int sketch = params["sketch"].get<int>();
    const int entity = params["entity"].get<int>();
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to pattern");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int p = doc.add_pattern_on_curve(count, sketch, entity, bi, "PatternOnCurve");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"pattern_index", p}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_shell(DesignPanel* panel, const json& params)
{
    const double thickness = params.value("thickness", 1.0);
    if (thickness <= 0) throw std::runtime_error("thickness must be > 0");
    const int face = params.value("face", -1);   // face id to leave open (-1 = closed hollow)
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to shell");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int s = doc.add_shell(thickness, face, bi, "Shell");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"shell_index", s}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_rib(DesignPanel* panel, const json& params)
{
    if (!params.contains("sketch")) throw std::runtime_error("rib needs 'sketch' (feature index)");
    if (!params.contains("entity")) throw std::runtime_error("rib needs 'entity' (entity index)");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to rib");
    int sketch    = params["sketch"].get<int>();
    int entity    = params["entity"].get<int>();
    double thickness = params.value("thickness", 2.0);
    double depth     = params.value("depth", 10.0);
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int idx = doc.add_rib(sketch, entity, thickness, depth, bi, "Rib");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"rib_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_surface_extrude(DesignPanel* panel, const json& params)
{
    if (!params.contains("sketch")) throw std::runtime_error("surface_extrude needs 'sketch' (feature index)");
    CadDocument& doc = panel->mcp_doc();
    int sketch = params["sketch"].get<int>();
    double distance = params.value("distance", 10.0);
    doc.checkpoint();
    int idx = doc.add_surface_extrude(sketch, distance, "SurfaceExtrude");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_surface_revolve(DesignPanel* panel, const json& params)
{
    if (!params.contains("sketch")) throw std::runtime_error("surface_revolve needs 'sketch' (feature index)");
    CadDocument& doc = panel->mcp_doc();
    int sketch = params["sketch"].get<int>();
    double angle = params.value("angle", 360.0);
    int axis = params.value("axis", 0);
    doc.checkpoint();
    int idx = doc.add_surface_revolve(sketch, angle, axis, "SurfaceRevolve");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_thicken_surface(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no sheet body to thicken");
    int bi = target_body_arg(params, doc);
    double thickness = params.value("thickness", 2.0);
    bool flip = params.value("flip", false);
    doc.checkpoint();
    int idx = doc.add_thicken_surface(bi, thickness, flip, "ThickenSurface");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_surface_offset(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no sheet body to offset");
    int bi = target_body_arg(params, doc);
    double offset = params.value("offset", 1.0);
    doc.checkpoint();
    int idx = doc.add_surface_offset(bi, offset, "SurfaceOffset");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_surface_loft(DesignPanel* panel, const json& params)
{
    if (!params.contains("profiles") || !params["profiles"].is_array())
        throw std::runtime_error("surface_loft needs 'profiles' (array of int feature indices)");
    CadDocument& doc = panel->mcp_doc();
    std::vector<int> profiles;
    for (const json& j : params["profiles"]) profiles.push_back(j.get<int>());
    bool ruled = params.value("ruled", false);
    doc.checkpoint();
    int idx = doc.add_surface_loft(profiles, ruled, "SurfaceLoft");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_surface_fill(DesignPanel* panel, const json& params)
{
    if (!params.contains("sketch")) throw std::runtime_error("surface_fill needs 'sketch' (feature index)");
    CadDocument& doc = panel->mcp_doc();
    int sketch = params["sketch"].get<int>();
    doc.checkpoint();
    int idx = doc.add_surface_fill(sketch, "SurfaceFill");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_draft(DesignPanel* panel, const json& params)
{
    if (!params.contains("face")) throw std::runtime_error("draft needs 'face' (id from query_topology)");
    const double angle = params.value("angle", 5.0);
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to draft");
    int bi = target_body_arg(params, doc);
    doc.checkpoint();
    int d = doc.add_draft(angle, params["face"].get<int>(), bi, "Draft");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"draft_index", d}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

// ---- 2D sketch verbs --------------------------------------------------------------------
//
// The model is FreeCAD's Sketcher, adapted to this tab's right-click world. Three ideas are
// taken over deliberately:
//
//   * GEOMETRY IS SEPARATE FROM CONSTRAINTS. You add curves, then you constrain them; the
//     solver reports degrees of freedom and whether it is consistent. `sketch_describe` returns
//     both halves plus the DoF, which is the whole state a caller needs to reason about.
//   * A SKETCH IS JUDGED BY ITS LOOPS, not by its coordinates. FreeCAD asks whether the profile
//     is closed before it will build from it; `sketch_describe` answers that directly, listing
//     each closed loop, the loops it encloses as VOIDS, and — the actionable part — the exact
//     plane coordinates where a chain is still open.
//   * VALIDATE, THEN FIX. FreeCAD's ValidateSketch finds vertices that overlap within a
//     tolerance but carry no coincidence, and adds the missing ones. `sketch_validate` reports
//     them, `sketch_heal` welds and constrains them. That is what turns a loop that is closed by
//     floating-point luck into one that is closed by construction and stays closed through
//     every later solve.
//
// What is NOT taken over: FreeCAD's Sketcher is a modal dialog with its own toolbars. Here the
// vocabulary is the right-click offer, so these verbs are named after what the menu offers on a
// selection, and every one of them drives the SAME DesignSketchTool the mouse drives.

DesignSketchTool& mcp_sketch(DesignPanel* panel)
{
    DesignCanvas* vp = panel->mcp_viewport();
    if (vp == nullptr) throw std::runtime_error("no viewport");
    if (!vp->is_sketching())
        throw std::runtime_error("no sketch is open — call sketch_begin first");
    return vp->mcp_sketch_tool();
}

SketchEntity sketch_entity_from(const json& j)
{
    const std::string t = j.value("type", std::string(""));
    SketchEntity e;
    auto p = [&](const char* k, double dx, double dy) {
        if (!j.contains(k)) return Vec2d(dx, dy);
        const json& a = j.at(k);
        if (!a.is_array() || a.size() < 2) throw std::runtime_error(std::string(k) + " must be [x, y]");
        return Vec2d(a[0].get<double>(), a[1].get<double>());
    };
    e.construction = j.value("construction", false);
    // A circle and an arc are defined BY their centre, so a request that does not carry one is
    // incomplete, not a request for a circle at the origin. Defaulting it silently put geometry
    // somewhere the caller never asked for and then reported perfectly consistent loops, areas
    // and hole attribution ABOUT THAT WRONG GEOMETRY — which is far more expensive to disbelieve
    // than an error would have been. `p0` is accepted as an alias because that is exactly what a
    // circle stores internally (e.p0 = e.center below), so a caller who writes p0 means centre.
    auto centre_of = [&](const char* what) {
        if (j.contains("center")) return p("center", 0, 0);
        if (j.contains("centre")) return p("centre", 0, 0);
        if (j.contains("p0"))     return p("p0", 0, 0);
        throw std::runtime_error(std::string(what) + " needs a 'center' (or 'p0')");
    };
    if (t == "line") {
        e.type = SketchEntity::Type::Line;
        e.p0 = p("p0", 0, 0); e.p1 = p("p1", 0, 0);
    } else if (t == "circle") {
        e.type   = SketchEntity::Type::Circle;
        e.center = centre_of("circle");
        e.radius = j.value("radius", 0.0);
        e.p0     = e.center;
        if (e.radius <= 0.0) throw std::runtime_error("circle needs a positive 'radius'");
    } else if (t == "arc") {
        e.type        = SketchEntity::Type::Arc;
        e.center      = centre_of("arc");
        e.radius      = j.value("radius", 0.0);
        // Radians (start_angle/end_angle), or degrees (start_deg/end_deg) like every other angle here.
        e.start_angle = j.contains("start_deg") ? j.at("start_deg").get<double>() * PI / 180.0 : j.value("start_angle", 0.0);
        e.end_angle   = j.contains("end_deg")   ? j.at("end_deg").get<double>()   * PI / 180.0 : j.value("end_angle", 0.0);
        if (e.radius <= 0.0) throw std::runtime_error("arc needs a positive 'radius'");
        e.p0 = e.center + e.radius * Vec2d(std::cos(e.start_angle), std::sin(e.start_angle));
        e.p1 = e.center + e.radius * Vec2d(std::cos(e.end_angle),   std::sin(e.end_angle));
    } else if (t == "point") {
        e.type = SketchEntity::Type::Point;
        e.p0   = p("p", 0, 0);
    } else {
        throw std::runtime_error("unknown entity type '" + t + "' (line, arc, circle, point)");
    }
    return e;
}

json sketch_entity_to(const SketchEntity& e, int index)
{
    json j{{"index", index}, {"construction", e.construction}};
    switch (e.type) {
    case SketchEntity::Type::Line:
        j["type"] = "line";
        j["p0"] = json::array({e.p0.x(), e.p0.y()});
        j["p1"] = json::array({e.p1.x(), e.p1.y()});
        j["length"] = (e.p1 - e.p0).norm();
        break;
    case SketchEntity::Type::Circle:
        j["type"] = "circle";
        j["center"] = json::array({e.center.x(), e.center.y()});
        j["radius"] = e.radius;
        break;
    case SketchEntity::Type::Arc:
        j["type"] = "arc";
        j["center"] = json::array({e.center.x(), e.center.y()});
        j["radius"] = e.radius;
        j["start_angle"] = e.start_angle;
        j["end_angle"]   = e.end_angle;
        j["p0"] = json::array({e.p0.x(), e.p0.y()});
        j["p1"] = json::array({e.p1.x(), e.p1.y()});
        break;
    case SketchEntity::Type::Point:
        j["type"] = "point";
        j["p"] = json::array({e.p0.x(), e.p0.y()});
        break;
    // Ellipses and splines used to serialise as a TYPE NAME and nothing else, so every
    // parameter they have was invisible to the only read-back this project has. A ladder could
    // count them and grade the faceted area of the loop they close (2e-2, the faceting error) —
    // it could not check a single axis, angle or pole. "Precise definition of every aspect"
    // cannot be asserted about an entity whose aspects the instrument cannot see.
    case SketchEntity::Type::Ellipse:
        j["type"]     = "ellipse";
        j["center"]   = json::array({e.center.x(), e.center.y()});
        j["radius"]   = e.radius;     // semi-major (a)
        j["rminor"]   = e.rminor;     // semi-minor (b)
        j["rotation"] = e.rotation;   // major-axis angle, radians
        break;
    case SketchEntity::Type::EllipseArc:
        j["type"]        = "ellipse_arc";
        j["center"]      = json::array({e.center.x(), e.center.y()});
        j["radius"]      = e.radius;
        j["rminor"]      = e.rminor;
        j["rotation"]    = e.rotation;
        j["start_angle"] = e.start_angle;
        j["end_angle"]   = e.end_angle;
        j["p0"] = json::array({e.p0.x(), e.p0.y()});
        j["p1"] = json::array({e.p1.x(), e.p1.y()});
        break;
    case SketchEntity::Type::BSpline: {
        j["type"] = "spline";
        json poles = json::array();
        for (const Vec2d& c : e.ctrl) poles.push_back(json::array({c.x(), c.y()}));
        j["ctrl"] = poles;
        j["p0"] = json::array({e.p0.x(), e.p0.y()});
        j["p1"] = json::array({e.p1.x(), e.p1.y()});
        break;
    }
    }
    return j;
}

// Which entities a verb acts on: an explicit "entities" array, else the current selection,
// else — only where the verb says so — everything. Same precedence the menu uses: what you
// pointed at wins, and the menu never silently acts on the whole sketch.
std::vector<int> sketch_targets(const json& params, DesignSketchTool& t, bool all_if_empty)
{
    std::vector<int> out;
    if (params.contains("entities")) {
        for (const auto& v : params.at("entities")) out.push_back(v.get<int>());
        return out;
    }
    out = t.selection();
    if (out.empty() && all_if_empty)
        for (int i = 0; i < int(t.entities().size()); ++i) out.push_back(i);
    return out;
}

json action_sketch_begin(DesignPanel* panel, const json& params)
{
    DesignCanvas* vp = panel->mcp_viewport();
    if (vp == nullptr) throw std::runtime_error("no viewport");
    if (vp->is_sketching()) throw std::runtime_error("a sketch is already open");
    const std::string pl = params.value("plane", std::string("XY"));
    if (pl != "XY" && pl != "XZ" && pl != "YZ") throw std::runtime_error("plane must be XY, XZ or YZ");
    // Through the bed centre, like every other step: until 2.5.121 it opened at the world origin, the bed's
    // CORNER, and what was drawn did not line up with an extrude or a hole at the same coordinates.
    const SketchPlane plane = plano_do_passo(params, panel->mcp_doc());
    vp->begin_sketch(plane, DesignSketchTool::Mode::Select);
    // The panel has to enter sketch mode too, or the app is half in it: the tool sketches, the
    // offer menu offers sketch verbs, and every sketch KEY is dead because key dispatch tests
    // m_ui_mode while the menu tests the viewport. Driving the socket must leave the GUI in the
    // state a user would be in, not a state only the socket can produce.
    panel->mcp_set_sketch_mode(true);
    return json{{"ok", true}, {"plane", params.value("face", -1) >= 0 ? std::string("face") : pl}, {"origin", vec3(plane.origin)},
                {"x_axis", vec3(plane.x_axis)}, {"y_axis", vec3(plane.y_axis)}, {"normal", vec3(plane.normal)}};
}

json action_sketch_commit(DesignPanel* panel, const json& params)
{
    (void)params;
    DesignCanvas* vp = panel->mcp_viewport();
    if (vp == nullptr || !vp->is_sketching()) throw std::runtime_error("no sketch is open");
    vp->finish_sketch();
    panel->mcp_set_sketch_mode(false);
    panel->mcp_after_change();
    return json{{"ok", true}, {"features", int(panel->mcp_doc().features.size())}};
}

json action_sketch_cancel(DesignPanel* panel, const json& params)
{
    (void)params;
    DesignCanvas* vp = panel->mcp_viewport();
    if (vp == nullptr || !vp->is_sketching()) throw std::runtime_error("no sketch is open");
    vp->cancel_sketch();
    panel->mcp_set_sketch_mode(false);
    return json{{"ok", true}};
}

json action_sketch_add(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    std::vector<SketchEntity> ents;
    if (params.contains("entities")) {
        for (const auto& j : params.at("entities")) ents.push_back(sketch_entity_from(j));
    } else if (params.contains("type")) {
        ents.push_back(sketch_entity_from(params));      // single-entity shorthand
    } else if (params.contains("rect")) {
        // Corner rectangle as four shared-endpoint lines, so it arrives as ONE closed loop
        // rather than four segments that happen to touch.
        const json& r = params.at("rect");
        if (!r.is_array() || r.size() < 4) throw std::runtime_error("rect must be [x0, y0, x1, y1]");
        const double x0 = r[0].get<double>(), y0 = r[1].get<double>();
        const double x1 = r[2].get<double>(), y1 = r[3].get<double>();
        const bool c = params.value("construction", false);
        auto seg = [&](Vec2d a, Vec2d b) { SketchEntity e; e.type = SketchEntity::Type::Line;
                                           e.p0 = a; e.p1 = b; e.construction = c; return e; };
        ents.push_back(seg({x0, y0}, {x1, y0}));
        ents.push_back(seg({x1, y0}, {x1, y1}));
        ents.push_back(seg({x1, y1}, {x0, y1}));
        ents.push_back(seg({x0, y1}, {x0, y0}));
    } else {
        throw std::runtime_error("sketch_add needs 'entities', a single 'type', or 'rect'");
    }
    const int base = t.add_entities_scripted(ents);
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", base >= 0}, {"first_index", base}, {"added", int(ents.size())},
                {"entities", int(t.entities().size())}, {"dof", t.dof()}};
}

json action_sketch_select(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    std::vector<int> idx;
    if (params.contains("entities"))
        for (const auto& v : params.at("entities")) idx.push_back(v.get<int>());
    const bool any = t.select_indices(idx);
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", true}, {"selected", int(t.selection().size())}, {"any", any}};
}

json action_sketch_delete(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    const std::vector<int> tgt = sketch_targets(params, t, false);
    if (tgt.empty()) throw std::runtime_error("nothing selected and no 'entities' given");
    const int before = int(t.entities().size());
    t.select_indices(tgt);
    t.delete_selected();
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", true}, {"removed", before - int(t.entities().size())},
                {"entities", int(t.entities().size())}};
}

json action_sketch_construction(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    const std::vector<int> tgt = sketch_targets(params, t, false);
    if (tgt.empty()) throw std::runtime_error("nothing selected and no 'entities' given");
    t.select_indices(tgt);
    const int n = t.toggle_selection_construction();
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", n > 0}, {"changed", n}};
}

json action_sketch_offset(DesignPanel* panel, const json& params)
{
    if (!params.contains("distance")) throw std::runtime_error("sketch_offset needs 'distance'");
    DesignSketchTool& t = mcp_sketch(panel);
    const double d = params.at("distance").get<double>();
    const std::vector<int> tgt = sketch_targets(params, t, true);
    std::vector<SketchEntity> src;
    for (int i : tgt)
        if (i >= 0 && i < int(t.entities().size())) src.push_back(t.entities()[i]);
    if (src.empty()) throw std::runtime_error("nothing to offset");
    const auto out = SketchEngine::offset_entities(src, d);
    if (out.empty()) throw std::runtime_error("offset produced nothing (ellipses and splines are not offset)");
    const int base = t.add_entities_scripted(out);
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", true}, {"first_index", base}, {"added", int(out.size())}, {"dof", t.dof()}};
}

json action_sketch_mirror(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    auto pt = [&](const char* k, double dx, double dy) {
        if (!params.contains(k)) return Vec2d(dx, dy);
        const json& a = params.at(k);
        if (!a.is_array() || a.size() < 2) throw std::runtime_error(std::string(k) + " must be [x, y]");
        return Vec2d(a[0].get<double>(), a[1].get<double>());
    };
    const Vec2d a = pt("axis_a", 0, 0), b = pt("axis_b", 0, 1);
    const std::vector<int> tgt = sketch_targets(params, t, true);
    std::vector<SketchEntity> src;
    for (int i : tgt)
        if (i >= 0 && i < int(t.entities().size())) src.push_back(t.entities()[i]);
    if (src.empty()) throw std::runtime_error("nothing to mirror");
    const auto out = SketchEngine::mirror_entities(src, a, b);
    const int base = t.add_entities_scripted(out);
    panel->mcp_viewport()->request_repaint();
    return json{{"ok", true}, {"first_index", base}, {"added", int(out.size())}, {"dof", t.dof()}};
}

json sketch_report(DesignSketchTool& t)
{
    const auto rep = t.loop_report();
    json loops = json::array();
    for (const auto& l : rep.loops) {
        json holes = json::array();
        for (int h : l.holes) holes.push_back(h);
        loops.push_back(json{{"entities", l.ents}, {"holes", holes},
                             {"closed", l.closed}, {"area", l.area}});
    }
    json open_ends = json::array();
    for (const Vec2d& p : rep.open_ends) open_ends.push_back(json::array({p.x(), p.y()}));
    // A profile is buildable when at least one loop closed, nothing is left dangling and no loop
    // crosses or folds back on itself.
    json defects = json::array();
    for (const auto& l : rep.loops)
        if (l.defect) defects.push_back(json::array({l.defect_at.x(), l.defect_at.y()}));
    const bool buildable = !rep.loops.empty() && rep.open_ends.empty() && defects.empty();
    return json{{"closed_loops", loops}, {"open_ends", open_ends}, {"defects", defects}, {"buildable", buildable}};
}

json action_sketch_describe(DesignPanel* panel, const json& params)
{
    (void)params;
    DesignSketchTool& t = mcp_sketch(panel);
    json ents = json::array();
    for (int i = 0; i < int(t.entities().size()); ++i)
        ents.push_back(sketch_entity_to(t.entities()[i], i));
    // The armed TOOL and its pending anchors. Without these the only way to tell which tool a
    // menu row actually armed is to draw with it and infer from what came out — which is how a
    // menu walk that lands one row off gets diagnosed as "the tool is broken".
    static const char* const kModeNames[] = {
        "select", "dimension", "polyline", "line", "rect_corner", "rect_center", "rect_oblique",
        "rect_rounded", "circle_center", "circle_2pt", "point",
        "circle_3pt", "arc_3pt", "arc_tangent", "arc_center", "slot", "slot_arc", "polygon",
        "ellipse", "ellipse_arc", "spline",
        "fillet", "chamfer", "offset", "mirror",
        "trim", "extend",
        "move", "rotate", "scale", "array", "array_polar",
        "transform_art",
        "constrain" };
    const int mi = int(t.mode());
    json out{{"ok", true},
             {"entities", ents},
             {"constraints", int(t.constraints().size())},
             {"dof", t.dof()},
             {"solve_ok", t.solve_ok()},
             {"tool", (mi >= 0 && mi < int(sizeof(kModeNames) / sizeof(kModeNames[0])))
                          ? kModeNames[mi] : "unknown"},
             {"pending", t.pending_points()},
             {"editing", t.value_field_open()},
             {"selection", t.selection()}};
    out.update(sketch_report(t));
    return out;
}

json action_sketch_validate(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    const double tol = params.value("tolerance", 1e-3);
    json out{{"ok", true}, {"tolerance", tol}, {"dof", t.dof()}, {"solve_ok", t.solve_ok()}};
    out.update(sketch_report(t));
    return out;
}

json action_sketch_heal(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    const double tol = params.value("tolerance", 1e-3);
    const bool   ic  = params.value("ignore_construction", true);
    const int welded = t.heal_coincidences(tol, ic);
    panel->mcp_viewport()->request_repaint();
    json out{{"ok", true}, {"welded", welded}, {"tolerance", tol},
             {"dof", t.dof()}, {"solve_ok", t.solve_ok()}};
    out.update(sketch_report(t));
    return out;
}

// Why sketch_set_value exists: committing a typed dimension could previously only be exercised
// by driving the in-canvas value field, and the rig's window manager never gives that frame
// keyboard focus, so the behaviour of apply_dimension on CONSTRAINED geometry was untestable.
// This calls the same function the widget calls, so the geometry can be asserted with no window
// manager involved. Note apply_dimension clears the selection.
json action_sketch_set_value(DesignPanel* panel, const json& params)
{
    DesignSketchTool& t = mcp_sketch(panel);
    if (!params.contains("value")) throw std::runtime_error("sketch_set_value needs 'value'");
    const double value = params["value"].get<double>();
    const DesignSketchTool::DimType kind = t.dimension_kind();
    if (kind == DesignSketchTool::DimType::None)
        throw std::runtime_error("the selection has no value to set — pick a line, an arc, a circle, or two entities");

    const char* kind_name = "none";
    switch (kind) {
    case DesignSketchTool::DimType::Length:         kind_name = "length"; break;
    case DesignSketchTool::DimType::Radius:         kind_name = "radius"; break;
    case DesignSketchTool::DimType::Diameter:       kind_name = "diameter"; break;
    case DesignSketchTool::DimType::Angle:          kind_name = "angle"; break;
    case DesignSketchTool::DimType::Distance:       kind_name = "distance"; break;
    case DesignSketchTool::DimType::DistanceToLine: kind_name = "distance_to_line"; break;
    default: break;
    }

    // Validate BEFORE apply_dimension, at the socket boundary. The tool only MOVES geometry when
    // the value passes its own per-case thresholds, but it records the driving constraint
    // UNCONDITIONALLY afterwards — a negative/zero/NaN value that moved nothing would still be
    // pushed to the solver as a constraint it must satisfy and cannot, silently corrupting the
    // sketch rather than failing. (apply_dimension has the same flaw for any other caller; this
    // guard protects the socket, not the tool.) Fail loudly instead of recording a poison value.
    if (!std::isfinite(value))
        throw std::runtime_error("dimension must be finite — NaN or infinity is not a dimension");
    switch (kind) {
    case DesignSketchTool::DimType::Length:
    case DesignSketchTool::DimType::Radius:
    case DesignSketchTool::DimType::Diameter:
        if (value <= 0.0)
            throw std::runtime_error(std::string(kind_name) + " must be positive (got " + std::to_string(value) + ")");
        break;
    case DesignSketchTool::DimType::Distance:
    case DesignSketchTool::DimType::DistanceToLine:
        if (value < 0.0)
            throw std::runtime_error(std::string(kind_name) + " must be >= 0 (zero means coincident / on the line)");
        break;
    case DesignSketchTool::DimType::Angle:
    default:
        break;   // any finite angle is valid
    }

    const double before = t.dimension_current();
    t.apply_dimension(value);
    panel->mcp_viewport()->request_repaint();

    json out{{"ok", true}, {"kind", kind_name}, {"before", before}, {"value", value},
             {"dof", t.dof()}, {"solve_ok", t.solve_ok()}};
    out.update(sketch_report(t));
    return out;
}

// Verbs whose handler opens a MODAL dialog. This matters more than it looks: the socket thread
// posts the call to the wx main thread and waits 15 s on a future, so a verb that blocks that
// thread inside ShowModal() times the RPC out AND leaves the main thread blocked until a human
// dismisses the dialog — every later call then times out too, 15 s at a time. Which is exactly
// the trap for the deck user this surface exists for: one button press and the app is modal,
// waiting for a mouse they may not be reaching for.
//
// So run_verb NEVER dispatches inline. The list here is only so list_verbs can label the keys
// that will want a mouse; re-derive it with
//     grep -n ShowModal src/slic3r/GUI/CAD/DesignPanel.cpp
// and map each handler back to its action string in DesignOffer.hpp.
bool verb_is_modal(const char* id)
{
    static const char* kModal[] = { "sk_text", "sk_svg", "colour" };
    for (const char* m : kModal)
        if (std::strcmp(m, id) == 0) return true;
    return false;
}

// Why list_verbs exists: the deck profile in VSD_n1_streamcontroller is built by parsing
// DesignPanel's key tables out of the SOURCE, so a verb without a keyboard shortcut is invisible
// to it. Serving the whole offer table over the socket lets the profile be generated from the
// running app instead, and lets a deck key name a verb rather than spend a letter.
json action_list_verbs(DesignPanel* panel, const json& params)
{
    const int      kind      = panel->mcp_offer_selection_kind();
    const uint32_t bit       = offer_bit(OfferSel(kind));
    const bool     applicable_only = params.value("applicable_only", false);
    const bool     has_sketch_mode = params.contains("sketch_mode");
    const bool     want_sketch_mode = has_sketch_mode && params["sketch_mode"].get<bool>();

    json verbs = json::array();
    for (int i = 0; i < kOfferVerbCount; ++i) {
        const OfferVerb& v = kOfferVerbs[i];
        const bool applies = (v.accepts & bit) != 0;
        if (applicable_only && !applies) continue;
        if (has_sketch_mode && v.sketch_mode != want_sketch_mode) continue;
        // Verbs whose action is nullptr exist in the vocabulary but have no GUI path yet — report
        // them with a null action rather than dropping them.
        verbs.push_back(json{
            {"id", v.id},
            {"name", v.name},
            {"row", v.row},
            {"row_name", kOfferRowNames[v.row]},
            {"key", v.key ? json(v.key) : json(nullptr)},
            {"action", v.action ? json(v.action) : json(nullptr)},
            {"sketch_mode", v.sketch_mode},
            {"applies", applies},
            {"modal", verb_is_modal(v.id)},   // opening a dialog: this key will want a mouse
            {"hint", v.hint ? json(v.hint) : json(nullptr)},
        });
    }
    return json{{"ok", true}, {"selection_kind", kind}, {"count", verbs.size()},
                {"verbs", std::move(verbs)}};
}

json action_run_verb(DesignPanel* panel, const json& params)
{
    if (!params.contains("verb")) throw std::runtime_error("run_verb needs 'verb' (an offer verb id)");
    const std::string verb = params["verb"].get<std::string>();

    // Scan the offer table BEFORE dispatching so the failure message can tell an unknown id from
    // one that exists in the vocabulary but has no GUI path (action == nullptr).
    bool known = false;
    bool has_action = false;
    const char* action = nullptr;
    for (int i = 0; i < kOfferVerbCount; ++i) {
        if (std::strcmp(kOfferVerbs[i].id, verb.c_str()) == 0) {
            known = true;
            has_action = (kOfferVerbs[i].action != nullptr);
            action = kOfferVerbs[i].action;
            break;
        }
    }

    if (!known)      throw std::runtime_error("run_verb: unknown verb '" + verb + "'");
    if (!has_action) throw std::runtime_error("run_verb: '" + verb + "' has no GUI path yet");

    // Whether the verb would be OFFERED for the current selection. Not a refusal: the GUI lets
    // you press a tool's shortcut whatever is selected, and refusing here would make the socket
    // stricter than the keyboard for no reason. Reported so a caller can tell "did nothing
    // because it did not apply" from "did nothing because it is broken".
    const int      kind    = panel->mcp_offer_selection_kind();
    const uint32_t bit     = offer_bit(OfferSel(kind));
    bool           applies = false;
    for (int i = 0; i < kOfferVerbCount; ++i)
        if (std::strcmp(kOfferVerbs[i].id, verb.c_str()) == 0) { applies = (kOfferVerbs[i].accepts & bit) != 0; break; }

    // The rule is not "validate more", it is "the socket should offer exactly what the GUI
    // offers, no more and no less". A "btn:"/"fly:" verb is reachable in the GUI ONLY through
    // the offer menu, which GREYS its row when it does not apply to the current selection — so
    // a socket caller must not be able to fire it either. But a "key:" verb is reachable from
    // the KEYBOARD whatever is selected, and the app permits that, so refusing it would make
    // the socket stricter than the keyboard for no reason. Refuse only the menu-only verbs.
    if (!applies && action &&
        (std::strncmp(action, "btn:", 4) == 0 || std::strncmp(action, "fly:", 4) == 0)) {
        throw std::runtime_error("run_verb: '" + verb +
                                 "' does not apply to the current selection (selection_kind " +
                                 std::to_string(kind) + ")");
    }

    // Dispatch on the NEXT turn of the event loop, never inline. See verb_is_modal above: a verb
    // that opens a dialog would otherwise block the thread this call is running on. Deferring
    // costs the ability to report the verb's outcome — which run_offer_action never returned
    // anyway — and buys a socket that cannot be wedged by any verb in the table.
    wxGetApp().CallAfter([panel, verb]() { panel->mcp_run_verb(verb.c_str()); });

    return json{{"ok", true}, {"verb", verb}, {"dispatched", true},
                {"applies", applies}, {"modal", verb_is_modal(verb.c_str())},
                {"selection_kind", kind}};
}

json action_mirror(DesignPanel* panel, const json& params)
{
    std::string m_str = params.value("mode", std::string("new"));
    BooleanMode m = (m_str == "add") ? BooleanMode::Add : BooleanMode::New;
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to mirror");
    int bi = target_body_arg(params, doc);
    bool keep = params.value("keep_original", true);
    doc.checkpoint();
    int idx = doc.add_mirror(plane_from(params, doc), bi, m, "Mirror");
    doc.features[idx].mirror_keep_original = keep;
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"mirror_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_transform(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to transform");
    int bi = target_body_arg(params, doc);
    Vec3d translate(params.value("dx", 0.0), params.value("dy", 0.0), params.value("dz", 0.0));
    Vec3d axis(params.value("axis_x", 0.0), params.value("axis_y", 0.0), params.value("axis_z", 1.0));
    Vec3d pivot(params.value("pivot_x", 0.0), params.value("pivot_y", 0.0), params.value("pivot_z", 0.0));
    double angle = params.value("angle", 0.0);
    bool copy = params.value("copy", false);
    doc.checkpoint();
    int idx = doc.add_transform(bi, translate, axis, pivot, angle, copy, "Transform");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"transform_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_thicken(DesignPanel* panel, const json& params)
{
    if (!params.contains("face")) throw std::runtime_error("thicken needs 'face' (id from query_topology)");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to thicken");
    int bi = target_body_arg(params, doc);
    int face = params["face"].get<int>();
    double thickness = params.value("thickness", 2.0);
    bool flip = params.value("flip", false);
    doc.checkpoint();
    int idx = doc.add_thicken(bi, face, thickness, flip, "Thicken");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"thicken_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_split(DesignPanel* panel, const json& params)
{
    if (!params.contains("face")) throw std::runtime_error("split needs 'face' (id from query_topology)");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to split");
    int bi = target_body_arg(params, doc);
    int face_body = params.value("face_body", -1);
    int face = params["face"].get<int>();
    bool keep_upper = params.value("keep_upper", true);
    bool keep_lower = params.value("keep_lower", true);
    doc.checkpoint();
    int idx = doc.add_split_by_face(bi, face_body, face, keep_upper, keep_lower, "Split");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"split_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_project(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no source body to project from");
    int source_body = params.value("source_body", -1);
    int face = params.value("face", -1);
    std::vector<int> edges;
    if (params.contains("edges") && params["edges"].is_array())
        for (const auto& v : params["edges"]) edges.push_back(v.get<int>());
    SketchPlane pl = plane_from(params, doc);
    doc.checkpoint();
    int idx = doc.add_project_edges(source_body, edges, face, pl, "Project");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"project_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_delete_face(DesignPanel* panel, const json& params)
{
    if (!params.contains("faces")) throw std::runtime_error("delete_face needs 'faces' (array of face ids)");
    CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("no body to delete faces from");
    int bi = target_body_arg(params, doc);
    std::vector<int> faces;
    if (params["faces"].is_array())
        for (const auto& v : params["faces"]) faces.push_back(v.get<int>());
    doc.checkpoint();
    int idx = doc.add_delete_face(bi, faces, "DeleteFace");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_bridge(DesignPanel* panel, const json& params)
{
    if (!params.contains("sketch")) throw std::runtime_error("bridge needs 'sketch' (feature index)");
    if (!params.contains("ent_a"))  throw std::runtime_error("bridge needs 'ent_a' (entity index)");
    if (!params.contains("ent_b"))  throw std::runtime_error("bridge needs 'ent_b' (entity index)");
    int sketch = params["sketch"].get<int>();
    int ent_a  = params["ent_a"].get<int>();
    int ent_b  = params["ent_b"].get<int>();
    int end_a  = params.value("end_a", 1);
    int end_b  = params.value("end_b", 0);
    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    int ei = doc.add_bridge(sketch, ent_a, end_a, ent_b, end_b, "Bridge");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"sketch_index", sketch}, {"entity_index", ei},
                {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_axis(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    std::string t = params.value("type", std::string("two_points"));
    AxisType at = AxisType::TwoPoints;
    if (t == "face_normal")        at = AxisType::FaceNormal;
    else if (t == "cylinder")      at = AxisType::CylinderCenterline;
    else if (t == "plane_intersection") at = AxisType::PlaneIntersection;
    else if (t == "along_edge")    at = AxisType::AlongEdge;
    doc.checkpoint();
    int idx = doc.add_axis(at, "Axis");
    CadFeature& f = doc.features[idx];
    if (params.contains("p1") && params["p1"].is_array() && params["p1"].size() >= 3)
        f.axis_p1 = Vec3d(params["p1"][0].get<double>(), params["p1"][1].get<double>(), params["p1"][2].get<double>());
    if (params.contains("p2") && params["p2"].is_array() && params["p2"].size() >= 3)
        f.axis_p2 = Vec3d(params["p2"][0].get<double>(), params["p2"][1].get<double>(), params["p2"][2].get<double>());
    f.axis_body     = params.value("body", -1);
    f.axis_face     = params.value("face", -1);
    f.axis_edge     = params.value("edge", -1);
    f.axis_plane_a  = params.value("plane_a", -1);
    f.axis_plane_b  = params.value("plane_b", -1);
    // Datum features don't produce a body; check for an error returned by resolve.
    bool recompute_ok = DesignPanel::recompute_off_ui(doc);
    auto axes = doc.resolve_datum_axes();
    std::string err = doc.error;
    if (recompute_ok && err.empty() && !axes.empty() && !axes.back().error.empty())
        err = axes.back().error;
    panel->mcp_after_change();
    return json{{"ok", true}, {"axis_index", idx}, {"error", err}};
}

json action_coordsys(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    std::string t = params.value("type", std::string("point_world"));
    CoordSysType ct = CoordSysType::PointWorld;
    if (t == "face_and_direction") ct = CoordSysType::FaceAndDirection;
    Vec3d pt(0, 0, 0);
    if (params.contains("point") && params["point"].is_array() && params["point"].size() >= 3)
        pt = Vec3d(params["point"][0].get<double>(), params["point"][1].get<double>(), params["point"][2].get<double>());
    doc.checkpoint();
    int idx = doc.add_coordsys(ct, pt, "CoordSys");
    CadFeature& f = doc.features[idx];
    f.coordsys_body  = params.value("body", -1);
    f.coordsys_face  = params.value("face", -1);
    f.coordsys_edge  = params.value("edge", -1);
    if (params.contains("x_hint") && params["x_hint"].is_array() && params["x_hint"].size() >= 3)
        f.coordsys_x_hint = Vec3d(params["x_hint"][0].get<double>(), params["x_hint"][1].get<double>(), params["x_hint"][2].get<double>());
    bool recompute_ok = DesignPanel::recompute_off_ui(doc);
    auto css = doc.resolve_datum_coordsys();
    std::string err = doc.error;
    if (recompute_ok && err.empty() && !css.empty() && !css.back().error.empty())
        err = css.back().error;
    panel->mcp_after_change();
    return json{{"ok", true}, {"coordsys_index", idx}, {"error", err}};
}

json action_helix(DesignPanel* panel, const json& params)
{
    const double radius      = params.value("radius", 10.0);
    const double pitch       = params.value("pitch", 5.0);
    const double height      = params.value("height", 20.0);
    const bool   left_handed = params.value("left_handed", false);
    const double taper       = params.value("taper_deg", 0.0);
    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    int idx = doc.add_helix(plane_from(params, doc), radius, pitch, height, left_handed, taper, "Helix");
    panel->mcp_after_change();
    return json{{"ok", true}, {"helix_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_mate(DesignPanel* panel, const json& params)
{
    if (!params.contains("cs_a")) throw std::runtime_error("mate needs 'cs_a' (CoordSys feature index)");
    if (!params.contains("cs_b")) throw std::runtime_error("mate needs 'cs_b' (CoordSys feature index)");
    const int kind      = params.value("kind", 0);
    const int cs_a      = params["cs_a"].get<int>();
    const int cs_b      = params["cs_b"].get<int>();
    const double offset = params.value("offset", 0.0);
    const double angle  = params.value("angle", 0.0);
    const bool flip     = params.value("flip", false);
    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    int idx = doc.add_mate(kind, cs_a, cs_b, offset, angle, flip, "Mate");
    bool ok = DesignPanel::recompute_off_ui(doc);
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"mate_index", idx}, {"bodies", int(doc.bodies.size())}, {"error", doc.error}};
}

json action_check_interference(DesignPanel* panel, const json& params)
{
    const double min_volume = params.value("min_volume", 1e-6);
    CadDocument& doc = panel->mcp_doc();
    // Read-only: no checkpoint(), no recompute(), no mcp_after_change().
    const auto hits = doc.check_interference(min_volume);
    json arr = json::array();
    for (const auto& h : hits) {
        arr.push_back(json{{"body_a", h.body_a}, {"body_b", h.body_b}, {"volume", h.volume}});
    }
    return json{{"ok", true}, {"count", int(hits.size())}, {"interferences", arr}};
}

json action_set_variable(DesignPanel* panel, const json& params)
{
    if (!params.contains("name")) throw std::runtime_error("set_variable needs 'name'");
    if (!params.contains("expr")) throw std::runtime_error("set_variable needs 'expr'");
    CadDocument& doc = panel->mcp_doc();
    std::string name = params["name"].get<std::string>();
    std::string expr = params["expr"].get<std::string>();
    std::string old = doc.variables.count(name) ? doc.variables[name] : "";
    doc.checkpoint();
    doc.variables[name] = expr;
    bool ok = DesignPanel::recompute_off_ui(doc);
    // undo() recomputes, which succeeds and clears doc.error; carry the reason across so
    // the JSON reply below reports why the edit was rejected instead of an empty string.
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"name", name}, {"error", doc.error}};
}

json action_set_feature_expr(DesignPanel* panel, const json& params)
{
    if (!params.contains("feature")) throw std::runtime_error("set_feature_expr needs 'feature' index");
    if (!params.contains("field"))   throw std::runtime_error("set_feature_expr needs 'field' name");
    if (!params.contains("expr"))    throw std::runtime_error("set_feature_expr needs 'expr' string");
    CadDocument& doc = panel->mcp_doc();
    int fi = params["feature"].get<int>();
    if (fi < 0 || fi >= (int)doc.features.size())
        return json{{"ok", false}, {"error", "feature index out of range"}};
    std::string field = params["field"].get<std::string>();
    std::string expr  = params["expr"].get<std::string>();
    std::string old = doc.features[fi].expr.count(field) ? doc.features[fi].expr[field] : "";
    doc.checkpoint();
    doc.features[fi].expr[field] = expr;
    bool ok = DesignPanel::recompute_off_ui(doc);
    // undo() recomputes, which succeeds and clears doc.error; carry the reason across so
    // the JSON reply below reports why the edit was rejected instead of an empty string.
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; }
    panel->mcp_after_change();
    return json{{"ok", ok}, {"feature", fi}, {"field", field}, {"error", doc.error}};
}

// ---- Filuna CAD: what the customer's AI sees ("ver") and the printability report ("laudo") ----------------

// The printer's bed from the current printer profile, in world mm (the Design world is the bed's). When the
// profile cannot be read, 256 x 256 x 256 mm around the modelling origin, and do_perfil says so.
CadAnalise::Mesa mesa_da_impressora(const CadDocument& doc)
{
    CadAnalise::Mesa m;
    const Plater*             pl   = wxGetApp().plater();
    const DynamicPrintConfig* cfg  = pl != nullptr ? pl->config() : nullptr;
    const auto*               area = cfg != nullptr ? cfg->opt<ConfigOptionPoints>("printable_area") : nullptr;
    if (area != nullptr && area->values.size() >= 3) {
        BoundingBoxf bb;
        for (const Vec2d& p : area->values) bb.merge(p);
        const auto* ph = cfg->opt<ConfigOptionFloat>("printable_height");
        m.xmin = bb.min.x(); m.ymin = bb.min.y(); m.xmax = bb.max.x(); m.ymax = bb.max.y();
        m.zmax      = ph != nullptr && ph->value > 0 ? ph->value : 256.0;
        m.do_perfil = bb.size().x() > 0 && bb.size().y() > 0;
    }
    if (!m.do_perfil) {
        m.xmin = doc.modeling_origin.x() - 128; m.xmax = doc.modeling_origin.x() + 128;
        m.ymin = doc.modeling_origin.y() - 128; m.ymax = doc.modeling_origin.y() + 128;
        m.zmax = 256;
    }
    return m;
}

double arred(double v, double passo = 0.01) { return std::round(v / passo) * passo; }

// A body where the Design plate shows it: its Move transform as an OCCT location (no copy of the geometry).
// A transform OCCT cannot take (a scale) leaves the body where its features put it.
TopoDS_Shape corpo_na_mesa(const TopoDS_Shape& s, const Transform3d& t)
{
    if (s.IsNull() || t.isApprox(Transform3d::Identity())) return s;
    try {
        const auto& m = t.matrix();
        gp_Trsf tr;
        tr.SetValues(m(0, 0), m(0, 1), m(0, 2), m(0, 3), m(1, 0), m(1, 1), m(1, 2), m(1, 3), m(2, 0), m(2, 1), m(2, 2), m(2, 3));
        return s.Moved(TopLoc_Location(tr));
    } catch (const Standard_Failure&) {
        return s;
    }
}

const char* explicar_codigo(const std::string& c)
{
    if (c == "corpo_aberto")     return "casca ou superfície aberta, não é um sólido fechado: não imprime";
    if (c == "volume_zero")      return "sem volume";
    if (c == "pedacos_soltos")   return "mais de um sólido solto no mesmo corpo";
    if (c == "nao_cabe_na_mesa") return "maior que a mesa da impressora";
    if (c == "fora_da_mesa")     return "não está apoiado em Z = 0 ou passa da borda da mesa";
    if (c == "pode_tombar")      return "o centro de massa cai fora da área de apoio";
    return "";
}

// Cheap enough to run after every step: the result is kept until the model, the body moves or the bed change.
json laudo_json(DesignPanel* panel)
{
    CadDocument&                   doc  = panel->mcp_doc();
    const std::vector<Transform3d> xf   = panel->filuna_body_xforms();
    const std::vector<bool>        vis  = panel->filuna_body_visible();
    const CadAnalise::Mesa         mesa = mesa_da_impressora(doc);

    std::string chave = std::to_string(doc.topo_generation) + "|" + std::to_string(doc.bodies.size()) + "|" +
                        std::to_string(mesa.xmin) + "," + std::to_string(mesa.ymin) + "," + std::to_string(mesa.xmax) + "," +
                        std::to_string(mesa.ymax) + "," + std::to_string(mesa.zmax);
    for (size_t i = 0; i < xf.size(); ++i) {
        chave += i < vis.size() && !vis[i] ? "h" : "v";
        for (int k = 0; k < 12; ++k) chave += std::to_string(xf[i].matrix()(k % 3, k / 3)) + ",";
    }
    static std::string ultima_chave;
    static json        ultimo;
    if (chave == ultima_chave) return ultimo;

    json corpos = json::array();
    std::vector<std::string> codigos;
    bool bloqueado = false, aviso = false;
    for (size_t i = 0; i < doc.bodies.size(); ++i) {
        const CadBody& b = doc.bodies[i];
        const bool visivel = i >= vis.size() || vis[i];
        const CadAnalise::LaudoCorpo l = CadAnalise::laudar_corpo(corpo_na_mesa(b.shape, i < xf.size() ? xf[i] : Transform3d::Identity()), mesa);
        json motivos = json::object();
        for (const std::string& c : l.codigos) motivos[c] = explicar_codigo(c);
        corpos.push_back(json{
            {"indice", int(i)}, {"nome", b.has_user_name ? b.user_name : b.name}, {"visivel", visivel},
            {"fechado", l.fechado}, {"volume_mm3", arred(l.volume_mm3)}, {"pedacos", l.pedacos},
            {"caixa_mm", json::array({arred(l.max[0] - l.min[0]), arred(l.max[1] - l.min[1]), arred(l.max[2] - l.min[2])})},
            {"min_mm", json::array({arred(l.min[0]), arred(l.min[1]), arred(l.min[2])})},
            {"cabe_na_mesa", l.cabe_na_mesa}, {"apoio_mm2", arred(l.apoio_mm2)}, {"centro_massa_no_apoio", l.centro_massa_no_apoio},
            {"codigos", l.codigos}, {"motivos", motivos}});
        if (!visivel) continue;   // a hidden body does not go to the plate (on_commit skips it)
        for (const std::string& c : l.codigos) {
            if (std::find(codigos.begin(), codigos.end(), c) == codigos.end()) codigos.push_back(c);
            (CadAnalise::codigo_bloqueia(c) ? bloqueado : aviso) = true;
        }
    }
    json r{{"status", bloqueado ? "bloqueado" : aviso ? "aviso" : "ok"},
           {"codigos", codigos},
           {"corpos", std::move(corpos)},
           {"mesa_mm", json::array({arred(mesa.xmax - mesa.xmin), arred(mesa.ymax - mesa.ymin), arred(mesa.zmax)})},
           {"mesa_do_perfil", mesa.do_perfil}};
    if (!mesa.do_perfil)
        r["aviso_mesa"] = "não deu para ler a mesa da impressora atual; usei 256 x 256 x 256 mm centrada na origem do Design";
    ultima_chave = chave;
    ultimo       = r;
    return r;
}

json action_laudo(DesignPanel* panel, const json&) { return laudo_json(panel); }

// ---- Filuna CAD: the project's technical document (documento técnico) -----------------------------------------
// Read-only. Measures every body (box, volume, mass with the chosen filament, holes and pins, the best way to lie
// on the bed), the gap between parts that sit near each other in the assembly, how far each moving mate turns or
// slides before it hits something, the FDM tolerances for the current nozzle, and the parts list with the
// assembly steps. Returns the numbers and the same document written out in Portuguese (markdown).

std::string num_br(double v, int casas = 1)
{
    char b[64];
    std::snprintf(b, sizeof b, "%.*f", casas, v);
    std::string s(b);
    for (char& c : s) if (c == '.') c = ',';
    return s;
}

const char* nome_orientacao(const std::string& n)
{
    if (n == "como_esta")            return "como está no Design";
    if (n == "de_cabeca_para_baixo") return "de cabeça para baixo";
    if (n == "deitado_+x")           return "deitado para a direita (+X para baixo)";
    if (n == "deitado_-x")           return "deitado para a esquerda (-X para baixo)";
    if (n == "deitado_+y")           return "deitado para trás (+Y para baixo)";
    if (n == "deitado_-y")           return "deitado para a frente (-Y para baixo)";
    return "";
}

const char* nome_da_junta(int kind)
{
    switch (kind) {
    case 0: return "fixa (não se mexe)";
    case 1: return "apoiada num plano (desliza no plano)";
    case 2: return "gira em volta de um eixo (dobradiça ou pino)";
    case 3: return "corre num trilho";
    case 4: return "gira e corre no eixo";
    default: return "junta";
    }
}

json action_documento_tecnico(DesignPanel* panel, const json& params)
{
    CadDocument&                   doc = panel->mcp_doc();
    const std::vector<Transform3d> xf  = panel->filuna_body_xforms();
    const std::vector<bool>        vis = panel->filuna_body_visible();
    if (doc.bodies.empty()) throw std::runtime_error("o Design está vazio: modele a peça antes de pedir o documento técnico");
    const double tempo_total = std::clamp(params.value("tempo_s", 12.0), 2.0, 60.0);
    const auto   fim         = std::chrono::steady_clock::now() + std::chrono::milliseconds(long(tempo_total * 1000));
    const std::string titulo = params.value("titulo", std::string("Projeto do Design"));

    // Filament and nozzle from the current presets; the caller may name another material and density.
    std::string material = "PLA";
    double      densidade = 1.24, bico = 0.4;
    if (const Plater* pl = wxGetApp().plater())
        if (const DynamicPrintConfig* cfg = pl->config()) {
            if (const auto* t = cfg->opt<ConfigOptionStrings>("filament_type"); t != nullptr && !t->values.empty() && !t->values[0].empty())
                material = t->values[0];
            if (const auto* d = cfg->opt<ConfigOptionFloats>("filament_density"); d != nullptr && !d->values.empty() && d->values[0] > 0.3)
                densidade = d->values[0];
            if (const auto* n = cfg->opt<ConfigOptionFloats>("nozzle_diameter"); n != nullptr && !n->values.empty() && n->values[0] > 0.05)
                bico = n->values[0];
        }
    if (params.contains("material") && params["material"].is_string()) material = params["material"].get<std::string>();
    if (params.contains("densidade") && params["densidade"].is_number() && params["densidade"].get<double>() > 0.3)
        densidade = params["densidade"].get<double>();

    auto nome_corpo = [&](int i) {
        const CadBody& b = doc.bodies[size_t(i)];
        return b.has_user_name ? b.user_name : b.name;
    };

    // Mates: which body moves on which, and how.
    std::vector<CadDocument::DatumCoordSys> frames_ordem = doc.resolve_datum_coordsys();
    std::map<int, CadDocument::DatumCoordSys> frame_da_feature;
    for (int fi = 0, k = 0; fi < int(doc.features.size()); ++fi)
        if (doc.features[size_t(fi)].type == CadFeatureType::CoordSys && doc.features[size_t(fi)].enabled && k < int(frames_ordem.size()))
            frame_da_feature[fi] = frames_ordem[size_t(k++)];
    struct Junta { int feature, kind, a, b; CadDocument::DatumCoordSys fa; };
    std::vector<Junta> juntas;
    for (int fi = 0; fi < int(doc.features.size()); ++fi) {
        const CadFeature& f = doc.features[size_t(fi)];
        if (f.type != CadFeatureType::Mate || !f.enabled) continue;
        if (f.mate_cs_a < 0 || f.mate_cs_b < 0 || f.mate_cs_a >= int(doc.features.size()) || f.mate_cs_b >= int(doc.features.size())) continue;
        const int a = doc.features[size_t(f.mate_cs_a)].coordsys_body, b = doc.features[size_t(f.mate_cs_b)].coordsys_body;
        if (b < 0 || b >= int(doc.bodies.size()) || !frame_da_feature.count(f.mate_cs_a)) continue;
        juntas.push_back({fi, f.mate_kind, a, b, frame_da_feature[f.mate_cs_a]});
    }
    auto par_movel = [&](int i, int j) {
        for (const Junta& jt : juntas)
            if (jt.kind != 0 && ((jt.a == i && jt.b == j) || (jt.a == j && jt.b == i))) return true;
        return false;
    };

    // ---- per body
    json corpos = json::array();
    double massa_total = 0;
    for (int i = 0; i < int(doc.bodies.size()); ++i) {
        const TopoDS_Shape na_mesa = corpo_na_mesa(doc.bodies[size_t(i)].shape, size_t(i) < xf.size() ? xf[size_t(i)] : Transform3d::Identity());
        const CadAnalise::LaudoCorpo l = CadAnalise::laudar_corpo(na_mesa, mesa_da_impressora(doc));
        const double massa = l.volume_mm3 / 1000.0 * densidade;
        const bool   visivel = size_t(i) >= vis.size() || vis[size_t(i)];
        if (visivel) massa_total += massa;
        json cil = json::array();
        for (const CadAnalise::Cilindro& c : CadAnalise::furos_e_pinos(na_mesa))
            cil.push_back(json{{"tipo", c.furo ? "furo" : "pino"}, {"diametro_mm", arred(c.diametro_mm)}, {"quantidade", c.quantidade}});
        json ors = json::array();
        const std::vector<CadAnalise::Orientacao> os = CadAnalise::orientacoes(na_mesa);
        const int m = CadAnalise::melhor_orientacao(os);
        for (const CadAnalise::Orientacao& o : os)
            ors.push_back(json{{"nome", o.nome}, {"descricao", nome_orientacao(o.nome)}, {"apoio_mm2", arred(o.apoio_mm2, 1)},
                               {"suporte_mm2", arred(o.suporte_mm2, 1)}, {"altura_mm", arred(o.altura_mm)}});
        bool mexe = false;
        for (const Junta& jt : juntas) if (jt.kind != 0 && (jt.a == i || jt.b == i)) mexe = true;
        std::string sugestao = material;
        std::string porque   = "o filamento escolhido no Preparar";
        if (mexe && (material == "PLA" || material == "PLA+")) {
            sugestao = material + " ou PETG";
            porque   = "a peça gira ou corre: o PETG desgasta e quebra menos no atrito; o PLA serve se o uso for leve";
        }
        corpos.push_back(json{
            {"indice", i}, {"nome", nome_corpo(i)}, {"visivel", visivel},
            {"caixa_mm", json::array({arred(l.max[0] - l.min[0]), arred(l.max[1] - l.min[1]), arred(l.max[2] - l.min[2])})},
            {"volume_cm3", arred(l.volume_mm3 / 1000.0, 0.01)}, {"massa_macica_g", arred(massa, 0.1)},
            {"furos_e_pinos", cil}, {"orientacoes", ors}, {"orientacao_sugerida", m >= 0 ? os[size_t(m)].nome : std::string()},
            {"material_sugerido", sugestao}, {"material_porque", porque}, {"laudo_codigos", l.codigos}});
    }

    // ---- gaps between parts near each other (assembly space: where the mates put them)
    json folgas = json::array();
    bool cortou = false, bloqueado = false;
    for (int i = 0; i < int(doc.bodies.size()); ++i)
        for (int j = i + 1; j < int(doc.bodies.size()); ++j) {
            if (std::chrono::steady_clock::now() > fim) { cortou = true; break; }
            const TopoDS_Shape& a = doc.bodies[size_t(i)].shape;
            const TopoDS_Shape& b = doc.bodies[size_t(j)].shape;
            Bnd_Box ba, bb;
            BRepBndLib::Add(a, ba);
            BRepBndLib::Add(b, bb);
            ba.Enlarge(3.0);
            if (ba.IsOut(bb)) continue;
            const double d = CadAnalise::distancia(a, b);
            if (d < 0 || d > 3.0) continue;
            const double comum = d < 1e-6 ? CadAnalise::volume_comum(a, b) : 0.0;
            const bool movel = par_movel(i, j);
            const CadAnalise::Folga f = CadAnalise::classificar_folga(d, comum, movel);
            bloqueado = bloqueado || f.bloqueia;
            folgas.push_back(json{{"corpo_a", i}, {"corpo_b", j}, {"nome_a", nome_corpo(i)}, {"nome_b", nome_corpo(j)},
                                  {"distancia_mm", arred(d, 0.001)}, {"volume_comum_mm3", arred(std::max(0.0, comum), 0.01)},
                                  {"se_mexe", movel}, {"tipo", f.tipo}, {"texto", f.texto}, {"bloqueia", f.bloqueia}, {"aviso", f.aviso}});
        }

    // ---- moving mates: how far they go
    json movimentos = json::array();
    for (const Junta& jt : juntas) {
        if (jt.kind == 0 || jt.kind == 1) continue;
        const double resta = std::chrono::duration<double>(fim - std::chrono::steady_clock::now()).count();
        if (resta < 0.3) { cortou = true; break; }
        const TopoDS_Shape& movel = doc.bodies[size_t(jt.b)].shape;
        std::vector<TopoDS_Shape> fixos;
        for (int k = 0; k < int(doc.bodies.size()); ++k)
            if (k != jt.b) fixos.push_back(doc.bodies[size_t(k)].shape);
        const Vec3d o = jt.fa.origin, x = jt.fa.x, y = jt.fa.y;
        const Vec3d z = x.cross(y).normalized();
        json mv{{"feature", jt.feature}, {"corpo_fixo", jt.a}, {"corpo_que_mexe", jt.b}, {"nome_que_mexe", nome_corpo(jt.b)},
                {"nome_fixo", jt.a >= 0 ? nome_corpo(jt.a) : std::string("a mesa")}, {"junta", nome_da_junta(jt.kind)},
                {"eixo", json::array({arred(z.x(), 0.001), arred(z.y(), 0.001), arred(z.z(), 0.001)})}};
        const double tempo = std::min(resta / 2, 6.0);
        auto faixa_json = [](const CadAnalise::Faixa& f) {
            return json{{"menos", arred(f.menos)}, {"mais", arred(f.mais)}, {"livre_menos", f.livre_menos}, {"livre_mais", f.livre_mais},
                        {"medido", f.medido}, {"preso_no_inicio", f.preso_no_inicio}};
        };
        if (jt.kind == 2 || jt.kind == 4) {
            const CadAnalise::Faixa g = CadAnalise::faixa_de_giro(movel, fixos, {o.x(), o.y(), o.z()}, {z.x(), z.y(), z.z()}, 5.0, tempo);
            mv["giro_graus"] = faixa_json(g);
            if (!g.medido) cortou = true;
        }
        if (jt.kind == 3 || jt.kind == 4) {
            Bnd_Box bx;
            for (const TopoDS_Shape& s : fixos) BRepBndLib::Add(s, bx);
            BRepBndLib::Add(movel, bx);
            const double alcance = bx.IsVoid() ? 100.0 : std::sqrt(bx.SquareExtent());
            const CadAnalise::Faixa c = CadAnalise::faixa_de_curso(movel, fixos, {z.x(), z.y(), z.z()}, alcance, std::max(0.5, alcance / 200), tempo);
            mv["curso_mm"] = faixa_json(c);
            if (!c.medido) cortou = true;
        }
        movimentos.push_back(mv);
    }

    // ---- FDM tolerances for this nozzle
    const json tolerancias{
        {"bico_mm", bico},
        {"xy_mm", 0.2}, {"z_mm", 0.1},
        {"furo_sai_menor_mm", json::array({0.1, 0.2})},
        {"encaixe_mm", json::array({0.2, 0.3})}, {"articulacao_mm", json::array({0.35, 0.5})},
        {"parede_minima_mm", arred(bico * 2, 0.01)}, {"detalhe_minimo_mm", arred(bico, 0.01)},
        {"balanco_sem_suporte_graus", 45}};

    // ---- the document, written out
    std::string md = "# Documento técnico — " + titulo + "\n\n";
    md += "Gerado pela Filuna a partir do Design. Material: " + material + " (" + num_br(densidade, 2) + " g/cm³), bico de " +
          num_br(bico, 2) + " mm.\n\n## Lista de peças\n\n| Nº | Peça | Medidas (L × P × A) | Volume | Massa maciça | Material |\n|---|---|---|---|---|---|\n";
    for (const json& c : corpos) {
        if (!c["visivel"].get<bool>()) continue;
        const auto& cx = c["caixa_mm"];
        md += "| " + std::to_string(c["indice"].get<int>() + 1) + " | " + c["nome"].get<std::string>() + " | " + num_br(cx[0].get<double>()) +
              " × " + num_br(cx[1].get<double>()) + " × " + num_br(cx[2].get<double>()) + " mm | " + num_br(c["volume_cm3"].get<double>(), 2) +
              " cm³ | " + num_br(c["massa_macica_g"].get<double>()) + " g | " + c["material_sugerido"].get<std::string>() + " |\n";
    }
    md += "\nMassa maciça total: " + num_br(massa_total) + " g. A massa impressa é menor (paredes e preenchimento): o Preparar dá o valor certo ao fatiar.\n";
    md += "\n## Cotas, furos e pinos\n\n";
    bool algum_cil = false;
    for (const json& c : corpos) {
        if (!c["visivel"].get<bool>() || c["furos_e_pinos"].empty()) continue;
        algum_cil = true;
        md += "- **" + c["nome"].get<std::string>() + ":** ";
        bool primeiro = true;
        for (const json& f : c["furos_e_pinos"]) {
            md += std::string(primeiro ? "" : "; ") + std::to_string(f["quantidade"].get<int>()) + " " +
                  (f["tipo"] == "furo" ? "furo" : "pino") + (f["quantidade"].get<int>() > 1 ? "s" : "") + " de Ø " +
                  num_br(f["diametro_mm"].get<double>(), 2) + " mm";
            primeiro = false;
        }
        md += "\n";
    }
    if (!algum_cil) md += "Nenhum furo ou pino redondo.\n";
    md += "\n## Orientação na mesa\n\n";
    for (const json& c : corpos) {
        if (!c["visivel"].get<bool>()) continue;
        const std::string sug = c["orientacao_sugerida"].get<std::string>();
        for (const json& o : c["orientacoes"])
            if (o["nome"] == sug) {
                md += "- **" + c["nome"].get<std::string>() + ":** " + nome_orientacao(sug) + ". Apoio de " + num_br(o["apoio_mm2"].get<double>(), 0) +
                      " mm², área que pede suporte de " + num_br(o["suporte_mm2"].get<double>(), 0) + " mm², altura de " +
                      num_br(o["altura_mm"].get<double>()) + " mm.\n";
                break;
            }
    }
    md += "\n## Folgas e encaixes\n\n";
    if (folgas.empty()) md += "Nenhuma peça a menos de 3 mm de outra na montagem.\n";
    for (const json& f : folgas)
        md += "- " + f["nome_a"].get<std::string>() + " e " + f["nome_b"].get<std::string>() + ": " +
              (f["tipo"] == "atravessa" ? std::string("atravessam ") + num_br(f["volume_comum_mm3"].get<double>(), 2) + " mm³"
                                        : num_br(f["distancia_mm"].get<double>(), 2) + " mm") + " — " + f["texto"].get<std::string>() +
              (f["bloqueia"].get<bool>() ? " **(corrigir antes de imprimir)**" : f["aviso"].get<bool>() ? " (atenção)" : "") + "\n";
    md += "\n## Movimentos e limites\n\n";
    if (movimentos.empty()) md += "Nenhuma junta que gira ou corre.\n";
    for (const json& mv : movimentos) {
        md += "- **" + mv["nome_que_mexe"].get<std::string>() + "** em " + mv["nome_fixo"].get<std::string>() + ": " + mv["junta"].get<std::string>() + ". ";
        auto lado = [](const json& f, const char* un, double inteiro) {
            if (f["preso_no_inicio"].get<bool>()) return std::string("já está batendo em outra peça na posição atual");
            if (!f["medido"].get<bool>()) return std::string("não deu tempo de medir");
            auto um = [&](bool livre, double v) { return livre ? std::string("livre") : num_br(v, 1) + " " + un; };
            if (f["livre_mais"].get<bool>() && f["livre_menos"].get<bool>() && inteiro > 0) return std::string("livre (volta inteira)");
            return "para um lado " + um(f["livre_mais"].get<bool>(), f["mais"].get<double>()) + ", para o outro " +
                   um(f["livre_menos"].get<bool>(), f["menos"].get<double>());
        };
        if (mv.contains("giro_graus")) md += "Giro: " + lado(mv["giro_graus"], "graus", 360) + ". ";
        if (mv.contains("curso_mm")) md += "Curso: " + lado(mv["curso_mm"], "mm", 0) + ".";
        md += "\n";
    }
    md += "\n## Tolerâncias de impressão (FDM, bico de " + num_br(bico, 2) + " mm)\n\n"
          "- Medidas na mesa (X e Y): ±0,2 mm. Altura (Z): ±0,1 mm, uma camada.\n"
          "- Furos saem 0,1 a 0,2 mm menores: para um parafuso ou pino entrar, desenhe o furo um pouco maior.\n"
          "- Encaixe fixo: 0,2 a 0,3 mm de folga. Peça que gira ou corre: 0,35 a 0,5 mm.\n"
          "- Parede mínima: " + num_br(bico * 2, 2) + " mm (duas linhas do bico). Detalhe mínimo: " + num_br(bico, 2) + " mm.\n"
          "- Balanço sem suporte: até 45° da vertical.\n";
    md += "\n## Montagem\n\n";
    if (juntas.empty()) md += "As peças não têm juntas no Design: monte como desenhado.\n";
    int passo = 1;
    for (const Junta& jt : juntas)
        md += std::to_string(passo++) + ". Monte **" + nome_corpo(jt.b) + "** em " + (jt.a >= 0 ? "**" + nome_corpo(jt.a) + "**" : std::string("a mesa")) +
              ": " + nome_da_junta(jt.kind) + ".\n";
    if (cortou) md += "\nParte das contas parou no limite de tempo; peça o documento de novo com mais tempo (tempo_s) para completar.\n";

    return json{{"ok", true}, {"status", bloqueado ? "bloqueado" : "ok"}, {"material", material}, {"densidade_g_cm3", densidade},
                {"massa_macica_total_g", arred(massa_total, 0.1)}, {"corpos", corpos}, {"folgas", folgas}, {"movimentos", movimentos},
                {"tolerancias", tolerancias}, {"completo", !cortou}, {"documento_md", md}};
}

// Filuna palette for bodies without a colour of their own.
std::array<uint8_t, 3> cor_filuna(size_t i)
{
    static const std::array<uint8_t, 3> k[] = {{{255, 46, 138}}, {{123, 75, 255}}, {{255, 107, 26}},
                                               {{31, 143, 95}},  {{194, 24, 91}},  {{59, 130, 196}}};
    return k[i % (sizeof(k) / sizeof(k[0]))];
}

std::string mm_txt(double v)
{
    char b[32];
    std::snprintf(b, sizeof(b), std::abs(v) >= 100 ? "%.0f" : "%.1f", v);
    std::string s = b;
    if (s.size() > 2 && s.compare(s.size() - 2, 2, ".0") == 0) s.resize(s.size() - 2);
    std::replace(s.begin(), s.end(), '.', ',');
    return s;
}

std::string png_da_imagem(const wxImage& img)
{
    if (wxImage::FindHandler(wxBITMAP_TYPE_PNG) == nullptr) wxImage::AddHandler(new wxPNGHandler);
    wxMemoryOutputStream out;
    if (!img.SaveFile(out, wxBITMAP_TYPE_PNG)) throw std::runtime_error("could not encode the PNG");
    std::string bytes(size_t(out.GetSize()), '\0');
    out.CopyTo(bytes.data(), bytes.size());
    return wxBase64Encode(bytes.data(), bytes.size()).ToStdString();
}

// The image with its caption (view, scale, a ruler, the box size, body numbers), as base64 PNG.
std::string png_com_legenda(const CadRaster::Imagem& im, CadRaster::Vista vista,
                            const std::vector<std::pair<int, std::array<double, 3>>>& rotulos)
{
    wxImage img(im.largura, im.altura, false);
    std::memcpy(img.GetData(), im.rgb.data(), im.rgb.size());
    {
        wxBitmap   bmp(img);
        wxMemoryDC dc(bmp);
        const int  W  = im.largura;
        const int  fs = std::max(9, W / 60);
        dc.SetFont(wxFont(wxFontInfo(fs).Family(wxFONTFAMILY_SWISS)));
        const wxColour tinta(52, 56, 64);
        dc.SetTextForeground(tinta);
        dc.SetBackgroundMode(wxTRANSPARENT);
        const int m = W / 40;
        std::string titulo = CadRaster::nome_da_vista(vista);
        std::transform(titulo.begin(), titulo.end(), titulo.begin(), ::toupper);
        dc.DrawText(wxString::FromUTF8(titulo + "  ·  1 px = " + mm_txt(im.escala_mm_por_px) + " mm"), m, m);
        if (!im.vazia)
            dc.DrawText(wxString::FromUTF8("caixa " + mm_txt(im.max[0] - im.min[0]) + " × " + mm_txt(im.max[1] - im.min[1]) +
                                           " × " + mm_txt(im.max[2] - im.min[2]) + " mm (X × Y × Z)"), m, m + fs * 2);
        // Ruler: a round length close to a fifth of the width.
        const double alvo = 0.2 * W * im.escala_mm_por_px;
        double       L    = std::pow(10.0, std::floor(std::log10(alvo)));
        if (5 * L <= alvo) L *= 5; else if (2 * L <= alvo) L *= 2;
        const int px = std::max(1, int(std::lround(L / im.escala_mm_por_px)));
        const int y  = im.altura - m - fs;
        dc.SetPen(wxPen(tinta, std::max(2, W / 320)));
        dc.DrawLine(m, y, m + px, y);
        dc.DrawLine(m, y - fs / 2, m, y + fs / 2);
        dc.DrawLine(m + px, y - fs / 2, m + px, y + fs / 2);
        dc.DrawText(wxString::FromUTF8(mm_txt(L) + " mm"), m, y - fs * 2);
        // Body numbers (the index the commands take) at each body's centre.
        if (rotulos.size() > 1)
            for (const auto& [idx, c] : rotulos) {
                const auto p = CadRaster::projetar(im, c);
                const wxString t = wxString::Format("%d", idx);
                const wxSize   ts = dc.GetTextExtent(t);
                dc.SetBrush(wxBrush(wxColour(255, 255, 255)));
                dc.SetPen(wxPen(tinta, 1));
                dc.DrawRoundedRectangle(int(p[0]) - ts.x / 2 - 4, int(p[1]) - ts.y / 2 - 2, ts.x + 8, ts.y + 4, 4);
                dc.DrawText(t, int(p[0]) - ts.x / 2, int(p[1]) - ts.y / 2);
            }
        dc.SelectObject(wxNullBitmap);
        img = bmp.ConvertToImage();
    }
    return png_da_imagem(img);
}

std::string png_simples(const CadRaster::Imagem& im)
{
    wxImage img(im.largura, im.altura, false);
    std::memcpy(img.GetData(), im.rgb.data(), im.rgb.size());
    return png_da_imagem(img);
}

// Images of the bodies, drawn in software from the display meshes: works with the Design tab hidden.
json action_ver(DesignPanel* panel, const json& params)
{
    CadDocument& doc = panel->mcp_doc();
    json jv = params.contains("vistas") ? params["vistas"] : json::array({"iso"});
    if (jv.is_string()) jv = json::array({jv});
    if (!jv.is_array()) throw std::runtime_error(std::string("vistas must be a list of: ") + CadRaster::nomes_das_vistas());
    std::vector<CadRaster::Vista> vistas;
    for (const json& v : jv) {
        CadRaster::Vista x;
        if (!v.is_string() || !CadRaster::vista_de_nome(v.get<std::string>(), x))
            throw std::runtime_error("unknown view " + v.dump() + " (use: " + CadRaster::nomes_das_vistas() + ")");
        if (std::find(vistas.begin(), vistas.end(), x) == vistas.end()) vistas.push_back(x);
    }
    if (vistas.empty()) vistas.push_back(CadRaster::Vista::Iso);
    const int tamanho = params.value("tamanho", 640);
    if (tamanho < 256 || tamanho > 1024) throw std::runtime_error("tamanho must be 256..1024");
    const int corpo = params.contains("corpo") ? params["corpo"].get<int>() : -1;
    if (corpo >= int(doc.bodies.size()) || (params.contains("corpo") && corpo < 0))
        throw std::runtime_error("corpo out of range (have " + std::to_string(doc.bodies.size()) + ")");

    // Exploded view and a joint moved: only in this picture, the part stays as it is.
    CadMecanica::Pose pose;
    pose.explodir = params.value("explodir", 0.0);
    pose.junta    = params.value("junta", -1);
    pose.giro     = params.value("giro", 0.0);
    pose.curso    = params.value("curso", 0.0);
    if (pose.junta < 0 && (pose.giro != 0 || pose.curso != 0)) throw std::runtime_error("giro e curso precisam de 'junta' (índice do recurso mate)");
    std::vector<Transform3d> xf = panel->filuna_body_xforms();
    if (pose.explodir > 0 || pose.junta >= 0) xf = CadMecanica::poses_de_vista(doc, xf, pose);
    if (params.contains("mecanismo")) {
        const std::vector<Transform3d> p = CadMundo::poses_em(doc.bodies.size(), filuna_movimentos_do(panel, filuna_mecanismo_salvo(panel, params["mecanismo"].get<std::string>())),
                                                              params.value("momento", 1.0));
        xf.resize(doc.bodies.size(), Transform3d::Identity());
        for (size_t b = 0; b < p.size(); ++b) xf[b] = p[b] * xf[b];
    }
    const std::vector<bool>        vis = panel->filuna_body_visible();
    std::vector<std::vector<float>> pontos;
    std::vector<CadRaster::Malha>   malhas;
    std::vector<std::pair<int, std::array<double, 3>>> rotulos;
    std::vector<int> ocultos;
    pontos.reserve(doc.bodies.size());
    static_assert(sizeof(doc.display_body_meshes[0].its.indices[0]) == 3 * sizeof(int32_t), "triangle = 3 x int32");
    for (size_t b = 0; b < doc.bodies.size() && b < doc.display_body_meshes.size(); ++b) {
        if (corpo >= 0 && int(b) != corpo) continue;
        if (corpo < 0 && b < vis.size() && !vis[b]) { ocultos.push_back(int(b)); continue; }
        const indexed_triangle_set& its = doc.display_body_meshes[b].its;
        if (its.indices.empty()) continue;
        const Transform3d t = b < xf.size() ? xf[b] : Transform3d::Identity();
        std::vector<float> v;
        v.reserve(its.vertices.size() * 3);
        BoundingBoxf3 bb;
        for (const stl_vertex& p : its.vertices) {
            const Vec3d q = t * p.cast<double>();
            v.push_back(float(q.x())); v.push_back(float(q.y())); v.push_back(float(q.z()));
            bb.merge(q);
        }
        pontos.push_back(std::move(v));
        CadRaster::Malha m;
        m.xyz        = pontos.back().data();
        m.n_vertices = its.vertices.size();
        m.tri        = reinterpret_cast<const int32_t*>(its.indices.data());
        m.n_tri      = its.indices.size();
        const CadBody& body = doc.bodies[b];
        m.cor = body.has_color ? std::array<uint8_t, 3>{{uint8_t(std::clamp(body.color.r(), 0.f, 1.f) * 255),
                                                         uint8_t(std::clamp(body.color.g(), 0.f, 1.f) * 255),
                                                         uint8_t(std::clamp(body.color.b(), 0.f, 1.f) * 255)}}
                               : cor_filuna(b);
        malhas.push_back(m);
        const Vec3d c = bb.center();
        rotulos.push_back({int(b), {c.x(), c.y(), c.z()}});
    }

    const CadAnalise::Mesa mesa = mesa_da_impressora(doc);
    CadRaster::Mesa rm;
    rm.tem = true; rm.xmin = mesa.xmin; rm.ymin = mesa.ymin; rm.xmax = mesa.xmax; rm.ymax = mesa.ymax;
    json imagens = json::array();
    json cameras = json::array();
    for (CadRaster::Vista v : vistas) {
        const CadRaster::Imagem im = CadRaster::desenhar(malhas, v, tamanho, rm);
        json cam{{"vista", CadRaster::nome_da_vista(v)},
                 {"centro", json::array({arred(im.centro[0]), arred(im.centro[1]), arred(im.centro[2])})},
                 {"escala_mm_por_px", arred(im.escala_mm_por_px, 0.0001)},
                 {"direita", json::array({arred(im.direita[0], 0.001), arred(im.direita[1], 0.001), arred(im.direita[2], 0.001)})},
                 {"cima", json::array({arred(im.cima[0], 0.001), arred(im.cima[1], 0.001), arred(im.cima[2], 0.001)})}};
        imagens.push_back(json{{"vista", CadRaster::nome_da_vista(v)}, {"png_base64", png_com_legenda(im, v, rotulos)},
                               {"largura", im.largura}, {"altura", im.altura}, {"camera", cam}});
        cameras.push_back(std::move(cam));
    }
    json r{{"ok", true}, {"imagens", std::move(imagens)}, {"camera", cameras[0]}, {"cameras", cameras},
           {"aviso", "imagem não é medida; use describe_scene/measure para medidas"}};
    if (malhas.empty()) r["vazio"] = "nenhum corpo visível para desenhar";
    if (!ocultos.empty()) r["ocultos"] = ocultos;
    return r;
}

// ---- Filuna 2.5.122: thread, sweep, loft, gear, honeycomb, cut list and strength test ------------------------

// Run what `montar` adds to the document as ONE Undo step: whatever fails (an exception too) leaves the part as it was.
json um_passo(DesignPanel* panel, const std::function<json(CadDocument&)>& montar)
{
    CadDocument& doc = panel->mcp_doc();
    doc.checkpoint();
    json r;
    bool ok = false;
    try {
        r  = montar(doc);
        ok = DesignPanel::recompute_off_ui(doc);
    } catch (const Standard_Failure& ex) {   // derives from std::exception, so it comes first
        doc.error = *ex.what() ? ex.what() : "OCCT failure";
    } catch (const std::exception& ex) {
        doc.error = ex.what();
    }
    if (!ok) { const std::string why = doc.error; doc.undo(); doc.error = why; r = json::object(); }
    panel->mcp_after_change();
    r["ok"]     = ok;
    r["bodies"] = int(doc.bodies.size());
    r["error"]  = doc.error;
    return r;
}

// Body a cut or a union acts on; -1 = the last one.
void escolher_corpo(CadDocument& doc, int feature, const json& params)
{
    const int b = params.value("body", -1);
    if (b >= int(doc.bodies.size()))
        throw std::runtime_error("body index out of range (have " + std::to_string(doc.bodies.size()) + ")");
    doc.features[size_t(feature)].target_body = b;
}

json action_thread(DesignPanel* panel, const json& params)
{
    const bool        interna = params.value("internal", false);
    const std::string norma   = params.value("designation", std::string());
    double            diam = params.value("diameter", 0.0), passo = params.value("pitch", 0.0);
    if (!norma.empty()) {
        const ThreadSpec* t = find_thread_standard(norma);
        if (t == nullptr) throw std::runtime_error("rosca '" + norma + "' não está na tabela (ex.: M6, M8x1, 1/4-20 UNC); mande diameter e pitch");
        diam  = t->major_diameter_mm;
        passo = t->pitch_mm;
    }
    if (diam <= 0 || passo <= 0) throw std::runtime_error("diga a rosca: designation (ex.: \"M8\") ou diameter e pitch");
    // The printing clearance of the Thread card: the hole grows and the screw shrinks by it, on each side.
    double folga = 0.2;
    if (params.contains("folga")) folga = params["folga"].get<double>();
    else if (const std::string s = wxGetApp().app_config->get("filuna_rosca_folga"); !s.empty()) {
        try { folga = std::stod(s); } catch (const std::exception&) {}
    }
    const double raio   = diam / 2 + (interna ? folga : -folga);
    const double fundo  = (interna ? 0.54125 : 0.6134) * passo;
    const double altura = params.value("height", 10.0);
    const bool   no_corpo = interna || params.contains("body");
    if (interna && panel->mcp_doc().bodies.empty()) throw std::runtime_error("rosca interna precisa de um corpo para abrir o furo");

    json r = um_passo(panel, [&](CadDocument& doc) {
        SketchPlane pl = plano_do_passo(params, doc);
        pl.origin      = pl.to_world(Vec2d(params.value("x", 0.0), params.value("y", 0.0)));
        // On a face, a tapped hole goes INTO the part; a rod always comes out of it.
        if ((interna && params.value("face", -1) >= 0) != params.value("flip", false)) pl = SketchPlane::normal_a(pl.origin, -pl.normal);
        int alvo = params.value("body", -1);
        if (alvo >= int(doc.bodies.size())) throw std::runtime_error("body index out of range (have " + std::to_string(doc.bodies.size()) + ")");
        json out;
        if (!interna && (!no_corpo || params.value("face", -1) >= 0)) {   // the rod itself, as a new body
            const int s = doc.add_sketch(SketchShape::Circle, pl, 0, 0, raio, "Haste (desenho)");
            out["rod_index"] = doc.add_extrude(s, altura, false, BooleanMode::New, "Haste");
            alvo = int(doc.bodies.size());
            out["body"] = alvo;
        }
        const int t = doc.add_thread(raio, passo, altura, fundo, interna, 0, 0, pl, norma.empty() ? "Rosca" : "Rosca " + norma);
        doc.features[size_t(t)].target_body = alvo;
        out["thread_index"] = t;
        return out;
    });
    r["diametro_nominal_mm"] = diam;
    r["diametro_feito_mm"]   = arred(2 * raio);
    r["passo_mm"]            = passo;
    r["folga_por_lado_mm"]   = folga;
    if (passo < 1.0) r["aviso"] = "passo abaixo de 1 mm costuma sair falhado em bico de 0,4 mm: prefira M6 ou maior";
    return r;
}

json action_sweep(DesignPanel* panel, const json& params)
{
    if (!params.contains("path")) throw std::runtime_error("sweep needs 'path' (sketch or helix feature index)");
    if (params.contains("profile") == params.contains("diameter"))
        throw std::runtime_error("sweep precisa de 'profile' (índice de um esboço fechado) OU 'diameter' (seção redonda)");
    return um_passo(panel, [&](CadDocument& doc) {
        const int   path = params["path"].get<int>();
        std::string why;
        Vec3d       p, d;
        if (!doc.path_start(path, p, d, why)) throw std::runtime_error(why);
        int perfil = params.contains("profile") ? params["profile"].get<int>() : -1;
        if (perfil < 0) {   // a round section, square to the path where it starts
            SketchEntity c;
            c.type   = SketchEntity::Type::Circle;
            c.radius = params["diameter"].get<double>() / 2;
            perfil   = doc.add_sketch_entities({c}, SketchPlane::normal_a(p, d), "Round section");
        } else if (perfil >= int(doc.features.size()) ||
                   (doc.features[size_t(perfil)].type != CadFeatureType::Sketch && doc.features[size_t(perfil)].type != CadFeatureType::Project))
            throw std::runtime_error("'profile' precisa ser o índice de um esboço");
        const int s = doc.add_sweep(perfil, path, bool_from(params.value("boolean", std::string("new"))), "Varredura");
        escolher_corpo(doc, s, params);
        return json{{"sweep_index", s}, {"profile_index", perfil}};
    });
}

json action_loft(DesignPanel* panel, const json& params)
{
    std::vector<int> perfis;
    if (params.contains("profiles") && params["profiles"].is_array())
        for (const json& j : params["profiles"]) perfis.push_back(j.get<int>());
    if (perfis.size() < 2) throw std::runtime_error("loft needs 'profiles': 2+ sketch feature indices, in order");
    return um_passo(panel, [&](CadDocument& doc) {
        for (int p : perfis)
            if (p < 0 || p >= int(doc.features.size()) ||
                (doc.features[size_t(p)].type != CadFeatureType::Sketch && doc.features[size_t(p)].type != CadFeatureType::Project))
                throw std::runtime_error("'profiles': o recurso " + std::to_string(p) + " não é um esboço");
        const int l = doc.add_loft(perfis, params.value("ruled", false), bool_from(params.value("boolean", std::string("new"))), "Transição");
        escolher_corpo(doc, l, params);
        return json{{"loft_index", l}};
    });
}

json action_engrenagem(DesignPanel* panel, const json& params)
{
    using namespace CadMecanica;
    Engrenagem        e;
    const std::string tipo = params.value("tipo", std::string("externa"));
    e.tipo           = tipo == "interna" ? TipoEngrenagem::Interna : tipo == "cremalheira" ? TipoEngrenagem::Cremalheira : TipoEngrenagem::Externa;
    e.modulo         = params.value("modulo", e.modulo);
    e.dentes         = params.value("dentes", e.dentes);
    e.angulo_pressao = params.value("angulo_pressao", e.angulo_pressao);
    e.folga          = params.value("folga", e.folga);
    e.furo           = params.value("furo", 0.0);
    e.borda          = params.value("borda", 0.0);
    const double altura = params.value("espessura", 8.0);
    const int    par    = params.value("dentes_do_par", 0);
    const MedidasEngrenagem m = medidas_da_engrenagem(e);   // refuses what cannot be made before touching the document
    Engrenagem segunda = e;
    if (par > 0) {
        if (e.tipo == TipoEngrenagem::Cremalheira) throw std::runtime_error("cremalheira: faça a engrenagem num passo separado, com o mesmo módulo");
        if (e.tipo == TipoEngrenagem::Interna && par > e.dentes - 10) throw std::runtime_error("a engrenagem de dentro precisa ter pelo menos 10 dentes a menos que a coroa");
        segunda.tipo   = TipoEngrenagem::Externa;
        segunda.dentes = par;
        segunda.furo   = params.value("furo_do_par", e.tipo == TipoEngrenagem::Externa ? e.furo : 0.0);
        medidas_da_engrenagem(segunda);
    }
    const double dist = par > 0 ? distancia_entre_eixos(e.modulo, e.dentes, par, e.tipo == TipoEngrenagem::Interna) : 0.0;

    SketchPlane onde;
    json r = um_passo(panel, [&](CadDocument& doc) {
        const SketchPlane base = plano_do_passo(params, doc);
        onde = base;
        auto fazer = [&](const Engrenagem& g, double x, double giro, BooleanMode modo) {
            const std::string nome = "Engrenagem " + std::to_string(g.dentes) + " dentes";
            SketchPlane  pl = base;
            const double a  = giro * PI / 180;
            pl.origin = base.to_world(Vec2d(params.value("x", 0.0) + x, params.value("y", 0.0)));
            pl.x_axis = base.x_axis * std::cos(a) + base.y_axis * std::sin(a);
            pl.y_axis = base.y_axis * std::cos(a) - base.x_axis * std::sin(a);
            const int s = doc.add_sketch_entities(perfil_da_engrenagem(g), pl, nome + " (desenho)");
            return doc.add_extrude(s, altura, false, modo, nome);
        };
        const double giro = params.value("giro", 0.0);
        json         out;
        const int    x = fazer(e, 0, giro, bool_from(params.value("boolean", std::string("new"))));
        escolher_corpo(doc, x, params);
        out["extrude_index"] = x;
        if (par > 0) {
            const double razao = double(e.dentes) / par * (e.tipo == TipoEngrenagem::Interna ? 1 : -1);
            out["extrude_index_do_par"] = fazer(segunda, dist, giro_do_par(par, e.tipo == TipoEngrenagem::Interna) + giro * razao, BooleanMode::New);
        }
        return out;
    });
    r["diametro_primitivo_mm"] = arred(m.diametro_primitivo);
    r["diametro_externo_mm"]   = arred(m.diametro_externo);
    r["diametro_raiz_mm"]      = arred(m.diametro_raiz);
    r["passo_mm"]              = arred(m.passo);
    if (par > 0) {
        r["distancia_entre_eixos_mm"] = arred(dist, 0.001);
        r["relacao"]                  = arred(double(par) / e.dentes, 0.001);
        // The pair turns together from the start: kept as a mechanism the customer can play.
        const CadDocument& doc = panel->mcp_doc();
        auto corpo_do = [&](const char* k) {
            for (int b = 0; r.contains(k) && b < int(doc.bodies.size()); ++b) if (doc.bodies[size_t(b)].source_feature == r[k].get<int>()) return b;
            return -1;
        };
        const int a = corpo_do("extrude_index"), b = corpo_do("extrude_index_do_par");
        if (r.value("ok", false) && a >= 0 && b >= 0) {
            const double x = params.value("x", 0.0), y = params.value("y", 0.0);
            auto         v3 = [](const Vec3d& p) { return json::array({p.x(), p.y(), p.z()}); };
            const json   mec{{"nome", "Engrenagens " + std::to_string(e.dentes) + ":" + std::to_string(par) + " (corpos " + std::to_string(a) + " e " + std::to_string(b) + ")"},
                             {"movimentos", json::array({json{{"corpos", json::array({a})}, {"origem", v3(onde.to_world(Vec2d(x, y)))}, {"eixo", v3(onde.normal)}, {"giro", 360.0}},
                                                         json{{"corpos", json::array({b})}, {"origem", v3(onde.to_world(Vec2d(x + dist, y)))}, {"eixo", v3(onde.normal)},
                                                              {"giro", 360.0 * e.dentes / par * (e.tipo == TipoEngrenagem::Interna ? 1 : -1)}}})}};
            filuna_guardar_mecanismo(panel, mec);
            r["mecanismo"] = mec["nome"];
        }
    }
    if (!m.avisos.empty()) r["avisos"] = m.avisos;
    return r;
}

json action_colmeia(DesignPanel* panel, const json& params)
{
    if (!params.contains("face")) throw std::runtime_error("colmeia precisa de 'face' (face plana, de query_topology)");
    int  n = 0;
    json r = um_passo(panel, [&](CadDocument& doc) {
        const int b = params.value("body", int(doc.bodies.size()) - 1);
        CadFeature f;
        f.type = CadFeatureType::Sketch;
        f.name = "Colmeia (desenho)";
        if (!doc.plane_of_face(b, params["face"].get<int>(), f.plane))
            throw std::runtime_error("'face' precisa ser uma face plana de 'body' (veja query_topology)");
        f.imported_regions = CadMecanica::colmeia(GeometryEngine::face_by_index(doc.bodies[size_t(b)].shape, params["face"].get<int>()), f.plane,
                                                  params.value("celula", 8.0), params.value("parede", 2.0), params.value("borda", 4.0), 400);
        n = int(f.imported_regions.size());
        doc.features.push_back(f);
        const double fundo = params.value("profundidade", 0.0);
        const int    x     = doc.add_extrude(int(doc.features.size()) - 1, fundo > 0 ? fundo : 1.0, false, BooleanMode::Cut, "Colmeia");
        doc.features[size_t(x)].target_body = b;
        doc.features[size_t(x)].flip        = true;   // the face looks out of the part
        if (fundo <= 0) doc.features[size_t(x)].extrude_end = ExtrudeEnd::ThroughAll;
        return json{{"extrude_index", x}};
    });
    r["celulas"] = n;
    return r;
}

std::string nome_do_corpo(const CadDocument& doc, int i)
{
    const CadBody& b = doc.bodies[size_t(i)];
    return b.has_user_name ? b.user_name : b.name;
}

json action_lista_de_corte(DesignPanel* panel, const json&)
{
    const CadDocument&      doc = panel->mcp_doc();
    const std::vector<bool> vis = panel->filuna_body_visible();
    std::vector<TopoDS_Shape> formas;
    std::vector<int>          qual;
    for (int i = 0; i < int(doc.bodies.size()); ++i)
        if (size_t(i) >= vis.size() || vis[size_t(i)]) { formas.push_back(doc.bodies[size_t(i)].shape); qual.push_back(i); }
    std::vector<std::pair<int, std::string>> fora;
    json itens = json::array(), nao = json::array();
    for (const CadMecanica::ItemDeCorte& it : CadMecanica::lista_de_corte(formas, &fora)) {
        json corpos = json::array(), nomes = json::array();
        for (int c : it.corpos) { corpos.push_back(qual[size_t(c)]); nomes.push_back(nome_do_corpo(doc, qual[size_t(c)])); }
        itens.push_back(json{{"corpos", corpos}, {"nomes", nomes}, {"quantidade", int(it.corpos.size())},
                             {"espessura_mm", arred(it.chapa.espessura)}, {"largura_mm", arred(it.chapa.largura)}, {"altura_mm", arred(it.chapa.altura)},
                             {"area_mm2", arred(it.chapa.area, 0.1)}, {"corte_mm", arred(it.chapa.corte, 0.1)}, {"recortes_internos", it.chapa.furos}});
    }
    for (const auto& [c, motivo] : fora) nao.push_back(json{{"corpo", qual[size_t(c)]}, {"nome", nome_do_corpo(doc, qual[size_t(c)])}, {"motivo", motivo}});
    return json{{"ok", true}, {"pecas", itens}, {"nao_sao_chapa", nao},
                {"aviso", "medidas da peça pronta: a largura do corte do laser não está descontada"}};
}

const std::array<std::array<uint8_t, 3>, 6>& cores_da_tensao()
{
    static const std::array<std::array<uint8_t, 3>, 6> c{{{{59, 130, 196}}, {{64, 176, 166}}, {{150, 200, 90}},
                                                          {{250, 204, 60}}, {{255, 107, 26}}, {{205, 24, 60}}}};
    return c;
}

} // namespace

Vec3d filuna_direcao_da_forca(const std::string& nome)
{
    if (nome == "baixo") return -Vec3d::UnitZ();
    if (nome == "cima") return Vec3d::UnitZ();
    if (nome == "direita") return Vec3d::UnitX();
    if (nome == "esquerda") return -Vec3d::UnitX();
    if (nome == "frente") return -Vec3d::UnitY();
    if (nome == "tras") return Vec3d::UnitY();
    if (nome == "para_dentro") return Vec3d::Zero();
    throw std::runtime_error("direcao: use para_dentro, baixo, cima, direita, esquerda, frente, tras ou [x,y,z]");
}

nlohmann::json filuna_um_passo(DesignPanel* panel, const std::function<nlohmann::json(CadDocument&)>& montar) { return um_passo(panel, montar); }

TopoDS_Shape filuna_corpo_na_mesa(DesignPanel* panel, int corpo)
{
    const CadDocument& doc = panel->mcp_doc();
    if (corpo < 0 || corpo >= int(doc.bodies.size())) throw std::runtime_error("corpo fora da lista (há " + std::to_string(doc.bodies.size()) + ")");
    const std::vector<Transform3d> xf = panel->filuna_body_xforms();
    return corpo_na_mesa(doc.bodies[size_t(corpo)].shape, size_t(corpo) < xf.size() ? xf[size_t(corpo)] : Transform3d::Identity());
}

std::string filuna_png_base64(const std::vector<uint8_t>& rgb, int largura, int altura)
{
    CadRaster::Imagem im;
    im.rgb = rgb; im.largura = largura; im.altura = altura; im.vazia = false;
    return png_simples(im);
}

CadForca::Resultado filuna_testar_forca(DesignPanel* panel, int corpo, CadForca::Pedido p)
{
    p.corpo = filuna_corpo_na_mesa(panel, corpo);
    CadForca::Resultado r;
    DesignPanel::fora_da_tela([&] { r = CadForca::testar(p); });
    return r;
}

std::vector<uint8_t> filuna_imagem_da_forca(const CadForca::Resultado& r, int tamanho, int& largura, int& altura)
{
    std::vector<CadRaster::Malha> ms;
    for (size_t i = 0; i < r.faixas.size(); ++i) {
        if (r.faixas[i].empty()) continue;
        CadRaster::Malha m;
        m.xyz = r.xyz.data(); m.n_vertices = r.xyz.size() / 3;
        m.tri = r.faixas[i].data(); m.n_tri = r.faixas[i].size() / 3;
        m.cor = cores_da_tensao()[i];
        ms.push_back(m);
    }
    CadRaster::Imagem im = CadRaster::desenhar(ms, CadRaster::Vista::Iso, tamanho, CadRaster::Mesa{});
    largura = im.largura; altura = im.altura;
    return std::move(im.rgb);
}

namespace {

json action_teste_de_forca(DesignPanel* panel, const json& params)
{
    const CadDocument& doc = panel->mcp_doc();
    if (doc.bodies.empty()) throw std::runtime_error("o Design está vazio: modele a peça antes de testar");
    if (!params.contains("corpo") && doc.bodies.size() > 1) throw std::runtime_error("há mais de um corpo: diga 'corpo' (o índice em describe_scene)");
    CadForca::Pedido p;
    auto onde = [&](const char* faces, const char* lado, const char* padrao, CadForca::Onde& o) {
        if (params.contains(faces) && params[faces].is_array())
            for (const json& f : params[faces]) o.faces.push_back(f.get<int>());
        o.lado = params.value(lado, std::string(padrao));
    };
    onde("prender_faces", "prender", "base", p.presa);
    onde("forca_faces", "forca_em", "topo", p.forca_em);
    if (params.contains("forca_n")) p.forca_n = params["forca_n"].get<double>();
    else if (params.contains("forca_kg")) p.forca_n = params["forca_kg"].get<double>() * 9.80665;
    else if (!params.value("peso_proprio", false)) throw std::runtime_error("diga a força: forca_kg (peso em quilos) ou forca_n (newtons), ou peso_proprio: true");
    if (params.value("peso_proprio", false)) p.peso_g = 1;
    if (params.contains("direcao")) {
        const json& d = params["direcao"];
        if (d.is_string()) p.direcao = filuna_direcao_da_forca(d.get<std::string>());
        else if (d.is_array() && d.size() >= 3) p.direcao = Vec3d(d[0].get<double>(), d[1].get<double>(), d[2].get<double>());
        else throw std::runtime_error("direcao: um nome ou [x,y,z]");
    }
    p.material = params.value("material", std::string());
    if (p.material.empty()) p.material = filuna_material_do_preparar();
    p.elementos = params.value("elementos", p.elementos);

    const CadForca::Resultado r = filuna_testar_forca(panel, params.value("corpo", 0), p);
    if (!r.ok) return json{{"ok", false}, {"error", r.erro}};
    json out{{"ok", true}, {"veredito", r.veredito}, {"material", CadForca::material_de(p.material).nome},
             {"forca_n", json::array({arred(r.forca.x()), arred(r.forca.y()), arred(r.forca.z())})},
             {"entorta_mm", arred(r.desloc_max_mm, 0.001)}, {"entorta_onde", json::array({arred(r.desloc_onde.x()), arred(r.desloc_onde.y()), arred(r.desloc_onde.z())})},
             {"tensao_mpa", arred(r.tensao_mpa)}, {"tensao_pico_mpa", arred(r.tensao_max_mpa)},
             {"tensao_onde", json::array({arred(r.tensao_onde.x()), arred(r.tensao_onde.y()), arred(r.tensao_onde.z())})},
             {"limite_mpa", CadForca::material_de(p.material).limite_mpa}, {"fator_de_seguranca", arred(r.fator)}, {"fator_pedido", r.fator_pedido},
             {"puxa_entre_camadas_mpa", arred(r.puxa_camada_mpa)}, {"forca_maxima_kg", arred(r.forca_maxima_n / 9.80665, 0.1)},
             {"elementos", r.elementos}, {"tijolo_mm", json::array({arred(r.tijolo.x()), arred(r.tijolo.y()), arred(r.tijolo.z())})},
             {"avisos", r.avisos},
             {"limites", "conta de peça MACIÇA de material uniforme, com valores típicos de tabela: peça com pouco preenchimento aguenta menos. "
                         "Não vale para impacto (teste_de_queda), calor (teste_de_calor), uso repetido nem para algo que segure pessoas."}};
    if (r.fator_camada > 0) out["fator_entre_camadas"] = arred(r.fator_camada);
    if (params.value("imagem", true)) {
        CadRaster::Imagem im;
        im.rgb   = filuna_imagem_da_forca(r, 640, im.largura, im.altura);
        im.vazia = false;
        out["imagens"] = json::array({json{{"vista", "tensao"}, {"png_base64", png_simples(im)}, {"largura", im.largura}, {"altura", im.altura}}});
        out["cores"]   = "azul = folgado, amarelo = metade, vermelho = onde sofre mais ('tensao_mpa'); a deformação está exagerada no desenho";
    }
    return out;
}

// Dispatch one parsed request ON THE MAIN THREAD. Returns a JSON-RPC reply string.
std::string handle_on_main(const std::string& method, const json& params, const json& id)
{
    // The panel is built on first use, and in a headless session nobody clicks the tab that
    // would build it -- so build it here rather than refusing. Safe: this runs on the main
    // thread (see the CallAfter that dispatches us).
    DesignPanel* panel = DesignPanel::ensure();
    if (!panel)
        return rpc_error(id, -32001, "Design panel not ready");
    // A project opened without ever showing the Design tab has its recipe only in the Model;
    // load it, as showing the tab would, before anything reads or writes the document.
    panel->hydrate_from_model();

    // Methods that only LOOK. Everything else changes the document or the live sketch, and
    // must not do it under a GUI editor, a sketch session it does not own, or a rebuild in
    // progress (the GUI's worker thread holds the document then).
    static const std::set<std::string> kReadOnly = {
        "describe_tools", "describe_scene", "query_topology", "measure", "mass_properties",
        "slice_body", "validate_against", "list_verbs", "sketch_describe", "sketch_validate",
        "check_interference", "ver", "view", "laudo", "documento_tecnico", "lista_de_corte", "teste_de_forca" };
    if (kReadOnly.count(method) == 0 && !filuna_testes_so_olha(method)) {
        std::string why;
        if (panel->mcp_busy(method.rfind("sketch_", 0) == 0, why))
            return rpc_error(id, -32002, "Design tab busy: " + why);
    }

    // Stale-id guard, checked here rather than in each handler.
    //
    // Global face and edge ids are indices into TopExp::MapShapes, valid only against the
    // topology that produced them. Every dress-up rewrites those maps, so the natural way to
    // drive this socket — read the scene once, then issue several operations — silently
    // addresses the WRONG edge on every call after the first. Measured on a box: four chamfers
    // with ids re-read each time remove 0.400/0.397/0.397/0.395 mm3; the same four with ids
    // captured up front remove 0.400/0.008/0.397/0.280. Neither run errors, because a stale id
    // still resolves to a real edge — just not the one that was asked for.
    //
    // So a caller may pass back the "generation" it got from describe_scene or query_topology,
    // and a mismatch is refused instead of silently obeyed. Optional by design: omitting it
    // keeps every existing script working exactly as before, and supplying it is what buys the
    // guarantee. One check at the dispatcher rather than one per handler, so a method added
    // later cannot forget it.
    //
    // The type check is not decoration: this runs OUTSIDE the try below, and a bare
    // get<uint64_t>() on `"generation": "x"` throws nlohmann::type_error straight out of
    // the CallAfter lambda that invoked us — through a wx event loop, which does not catch,
    // so the whole GUI went down on one malformed line. Refuse it as a parameter error.
    if (params.is_object() && params.contains("generation")) {
        if (!params["generation"].is_number_unsigned())
            return rpc_error(id, -32602, "generation must be an unsigned integer");
        const uint64_t want = params["generation"].get<uint64_t>();
        const uint64_t have = panel->mcp_doc().topo_generation;
        if (want != have)
            return rpc_error(id, -32010,
                "stale face/edge ids: they were read at generation " + std::to_string(want)
                + " but the model is now at " + std::to_string(have)
                + ". Re-read query_topology and use the new ids — the old ones still name real "
                  "edges, just not the ones you measured.");
    }

    try {
        if (method == "describe_tools") {
            json d = describe_tools();
            for (json& t : filuna_testes_descricao()) d["tools"].push_back(std::move(t));
            return rpc_result(id, d);
        }
        if (method == "describe_scene") return rpc_result(id, describe_scene(panel));
        if (method == "query_topology") return rpc_result(id, query_topology(panel, params));
        if (method == "measure")        return rpc_result(id, measure(panel, params));
        if (method == "mass_properties") return rpc_result(id, mass_properties(panel, params));
        if (method == "slice_body")     return rpc_result(id, slice_body(panel, params));
        if (method == "import_step")    return rpc_result(id, import_step(panel, params));
        if (method == "import_mesh")    return rpc_result(id, import_mesh(panel, params));
        if (method == "validate_against") return rpc_result(id, validate_against(panel, params));
        if (method == "extrude")        return rpc_result(id, action_extrude(panel, params));
        if (method == "text")           return rpc_result(id, action_text(panel, params));
        if (method == "revolve")        return rpc_result(id, action_revolve(panel, params));
        if (method == "fillet")         return rpc_result(id, action_fillet(panel, params));
        if (method == "chamfer")        return rpc_result(id, action_chamfer(panel, params));
        if (method == "hole")           return rpc_result(id, action_hole(panel, params));
        if (method == "hole_styled")   return rpc_result(id, action_hole_styled(panel, params));
        if (method == "hole_standard") return rpc_result(id, action_hole_standard(panel, params));
        if (method == "boolean")        return rpc_result(id, action_boolean(panel, params));
        if (method == "pattern")        return rpc_result(id, action_pattern(panel, params));
        if (method == "pattern_on_curve") return rpc_result(id, action_pattern_on_curve(panel, params));
        if (method == "shell")          return rpc_result(id, action_shell(panel, params));
        if (method == "rib")            return rpc_result(id, action_rib(panel, params));
        if (method == "draft")          return rpc_result(id, action_draft(panel, params));
        if (method == "mirror")         return rpc_result(id, action_mirror(panel, params));
        if (method == "sketch_begin")   return rpc_result(id, action_sketch_begin(panel, params));
        if (method == "sketch_commit")  return rpc_result(id, action_sketch_commit(panel, params));
        if (method == "sketch_cancel")  return rpc_result(id, action_sketch_cancel(panel, params));
        if (method == "sketch_add")     return rpc_result(id, action_sketch_add(panel, params));
        if (method == "sketch_select")  return rpc_result(id, action_sketch_select(panel, params));
        if (method == "sketch_delete")  return rpc_result(id, action_sketch_delete(panel, params));
        if (method == "sketch_construction") return rpc_result(id, action_sketch_construction(panel, params));
        if (method == "sketch_offset")  return rpc_result(id, action_sketch_offset(panel, params));
        if (method == "sketch_mirror")  return rpc_result(id, action_sketch_mirror(panel, params));
        if (method == "sketch_describe") return rpc_result(id, action_sketch_describe(panel, params));
        if (method == "sketch_validate") return rpc_result(id, action_sketch_validate(panel, params));
        if (method == "sketch_heal")    return rpc_result(id, action_sketch_heal(panel, params));
        if (method == "sketch_set_value") return rpc_result(id, action_sketch_set_value(panel, params));
        if (method == "list_verbs")     return rpc_result(id, action_list_verbs(panel, params));
        if (method == "run_verb")       return rpc_result(id, action_run_verb(panel, params));
        if (method == "transform")      return rpc_result(id, action_transform(panel, params));
        if (method == "thicken")        return rpc_result(id, action_thicken(panel, params));
        if (method == "split")          return rpc_result(id, action_split(panel, params));
        if (method == "project")        return rpc_result(id, action_project(panel, params));
        if (method == "delete_face")    return rpc_result(id, action_delete_face(panel, params));
        if (method == "bridge")         return rpc_result(id, action_bridge(panel, params));
        if (method == "axis")           return rpc_result(id, action_axis(panel, params));
        if (method == "coordsys")       return rpc_result(id, action_coordsys(panel, params));
        if (method == "helix")          return rpc_result(id, action_helix(panel, params));
        if (method == "set_variable")     return rpc_result(id, action_set_variable(panel, params));
        if (method == "set_feature_expr") return rpc_result(id, action_set_feature_expr(panel, params));
        if (method == "surface_extrude")  return rpc_result(id, action_surface_extrude(panel, params));
        if (method == "surface_revolve")  return rpc_result(id, action_surface_revolve(panel, params));
        if (method == "thicken_surface")  return rpc_result(id, action_thicken_surface(panel, params));
        if (method == "surface_offset")   return rpc_result(id, action_surface_offset(panel, params));
        if (method == "surface_loft")    return rpc_result(id, action_surface_loft(panel, params));
        if (method == "surface_fill")    return rpc_result(id, action_surface_fill(panel, params));
        if (method == "mate")          return rpc_result(id, action_mate(panel, params));
        if (method == "check_interference") return rpc_result(id, action_check_interference(panel, params));
        if (method == "ver" || method == "view") return rpc_result(id, action_ver(panel, params));
        if (method == "laudo")         return rpc_result(id, action_laudo(panel, params));
        if (method == "documento_tecnico") return rpc_result(id, action_documento_tecnico(panel, params));
        if (method == "thread")        return rpc_result(id, action_thread(panel, params));
        if (method == "sweep")         return rpc_result(id, action_sweep(panel, params));
        if (method == "loft")          return rpc_result(id, action_loft(panel, params));
        if (method == "engrenagem")    return rpc_result(id, action_engrenagem(panel, params));
        if (method == "colmeia")       return rpc_result(id, action_colmeia(panel, params));
        if (method == "lista_de_corte") return rpc_result(id, action_lista_de_corte(panel, params));
        if (method == "teste_de_forca") return rpc_result(id, action_teste_de_forca(panel, params));
        if (json r; filuna_testes_rodar(panel, method, params, r)) return rpc_result(id, r);
        return rpc_error(id, -32601, "Unknown method: " + method);
    } catch (const Standard_Failure& ex) {   // derives from std::exception, so it comes first
        return rpc_error(id, -32000, std::string("OCCT: ") + (*ex.what() ? ex.what() : "failure"));
    } catch (const std::exception& ex) {
        return rpc_error(id, -32000, ex.what());
    }
}

#ifndef _WIN32   // the socket transport
// Marshal a request to the main thread and block (with a timeout) for the reply.
std::string dispatch_request(const std::string& line)
{
    json req;
    try { req = json::parse(line); }
    catch (const std::exception& ex) { return rpc_error(nullptr, -32700, std::string("parse error: ") + ex.what()); }

    json id           = req.contains("id") ? req["id"] : json(nullptr);
    std::string method = req.value("method", std::string());
    json params        = req.contains("params") ? req["params"] : json::object();
    if (method.empty()) return rpc_error(id, -32600, "missing method");

    auto prom = std::make_shared<std::promise<std::string>>();
    auto fut  = prom->get_future();
    // 0 = queued, 1 = running, 2 = abandoned. A request that timed out while still QUEUED must
    // never run: the client has been told it failed, and a retry would otherwise apply it twice.
    auto state = std::make_shared<std::atomic<int>>(0);
    // Nothing may escape this lambda. It is invoked by the wx event loop, which has no
    // handler of its own, so an escaping exception is std::terminate — the socket would
    // become a way for any client to kill the application. handle_on_main() catches what
    // it knows about; this catches what it does not, and still answers the caller.
    wxGetApp().CallAfter([prom, state, method, params, id]() {
        int queued = 0;
        if (!state->compare_exchange_strong(queued, 1)) return;   // abandoned by a timeout
        try {
            prom->set_value(handle_on_main(method, params, id));
        } catch (const std::exception& ex) {
            prom->set_value(rpc_error(id, -32000, std::string("internal error: ") + ex.what()));
        } catch (...) {
            prom->set_value(rpc_error(id, -32000, "internal error: unknown exception"));
        }
    });
    if (fut.wait_for(std::chrono::seconds(15)) != std::future_status::ready) {
        int queued = 0;
        if (state->compare_exchange_strong(queued, 2))
            return rpc_error(id, -32000, "main-thread timeout: the command was NOT run");
        // Already running: it will finish, so wait for its real answer rather than report a
        // failure for a command that is in fact being applied.
        fut.wait();
    }
    return fut.get();
}

// Read newline-delimited requests off one client connection until EOF. A line may not grow
// past kMaxLine: a client that never sends a newline would otherwise grow this buffer until the
// process runs out of memory.
void serve_client(int cfd)
{
    constexpr size_t kMaxLine = 16u << 20;   // 16 MB — far above any real request
    std::string buf;
    char chunk[4096];
    for (;;) {
        ssize_t n = ::read(cfd, chunk, sizeof(chunk));
        if (n <= 0) break;
        buf.append(chunk, size_t(n));
        if (buf.size() > kMaxLine && buf.find('\n') == std::string::npos) {
            BOOST_LOG_TRIVIAL(error) << "MCP: request line over " << kMaxLine << " bytes; closing the connection";
            return;
        }
        size_t nl;
        while ((nl = buf.find('\n')) != std::string::npos) {
            std::string line = buf.substr(0, nl);
            buf.erase(0, nl + 1);
            if (line.empty()) continue;
            std::string reply = dispatch_request(line);
            reply.push_back('\n');
            // Never a bare write(): a client that hangs up between its request and our
            // reply raises SIGPIPE, whose default action kills the process — so closing
            // a socket mid-call would take the GUI with it.
#ifdef MSG_NOSIGNAL
            if (::send(cfd, reply.data(), reply.size(), MSG_NOSIGNAL) < 0) return;
#else
            if (::write(cfd, reply.data(), reply.size()) < 0) return;   // SO_NOSIGPIPE set at accept
#endif
        }
    }
}

// Where the socket lives, for the exit handler.
std::string g_sock_path;

void remove_socket_at_exit()
{
    struct stat st{};
    if (!g_sock_path.empty() && ::lstat(g_sock_path.c_str(), &st) == 0 && S_ISSOCK(st.st_mode))
        ::unlink(g_sock_path.c_str());
}

void server_thread(std::string sock_path)
{
    // Clear a stale socket from an earlier run — and ONLY a socket. ORCA_CAD_MCP names a path,
    // and unlinking it unconditionally deleted whatever file that path happened to be.
    {
        struct stat st{};
        if (::lstat(sock_path.c_str(), &st) == 0) {
            if (!S_ISSOCK(st.st_mode)) {
                BOOST_LOG_TRIVIAL(error) << "MCP: " << sock_path << " exists and is not a socket; refusing to replace it";
                return;
            }
            ::unlink(sock_path.c_str());
        }
    }
    int sfd = ::socket(AF_UNIX, SOCK_STREAM, 0);
    if (sfd < 0) { BOOST_LOG_TRIVIAL(error) << "MCP: socket() failed"; return; }

    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    std::strncpy(addr.sun_path, sock_path.c_str(), sizeof(addr.sun_path) - 1);
    // The socket is the full CAD command surface, including import_step on absolute paths.
    // It lands in a world-writable directory by default (/tmp), so its access control is
    // its file mode and nothing else — leaving that to the ambient umask means any local
    // process may drive the modeller. umask around bind() makes it 0600 with no window in
    // which a wider mode exists; the chmod afterwards covers platforms that do not apply
    // umask to sockets.
    const mode_t old_umask = ::umask(0177);
    const int bind_rc = ::bind(sfd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr));
    ::umask(old_umask);
    if (bind_rc < 0) {
        BOOST_LOG_TRIVIAL(error) << "MCP: bind() failed on " << sock_path;
        ::close(sfd); return;
    }
    if (::chmod(sock_path.c_str(), S_IRUSR | S_IWUSR) < 0) {
        BOOST_LOG_TRIVIAL(error) << "MCP: cannot restrict " << sock_path << " to the owner; refusing to listen";
        ::close(sfd); ::unlink(sock_path.c_str()); return;
    }
    if (::listen(sfd, 1) < 0) { BOOST_LOG_TRIVIAL(error) << "MCP: listen() failed"; ::close(sfd); return; }
    g_sock_path = sock_path;
    std::atexit(remove_socket_at_exit);   // do not leave the socket file behind
    BOOST_LOG_TRIVIAL(info) << "MCP control listening on " << sock_path;

    for (;;) {
        int cfd = ::accept(sfd, nullptr, nullptr);
        if (cfd < 0) continue;
#if !defined(MSG_NOSIGNAL) && defined(SO_NOSIGPIPE)
        const int on = 1;                                   // macOS/BSD equivalent of MSG_NOSIGNAL
        ::setsockopt(cfd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
#endif
        serve_client(cfd);
        ::close(cfd);
    }
}

#endif // !_WIN32: the socket transport

} // namespace

std::string filuna_cad_rpc(const std::string& method, const std::string& params_json)
{
    json params = json::object();
    try {
        if (!params_json.empty()) params = json::parse(params_json);
    } catch (const std::exception& ex) {
        return rpc_error(nullptr, -32700, std::string("parse error: ") + ex.what());
    }
    try {
        return handle_on_main(method, params, json(1));
    } catch (const std::exception& ex) {
        return rpc_error(json(1), -32000, std::string("internal error: ") + ex.what());
    }
}

void start_mcp_control_if_enabled()
{
#ifdef _WIN32
    return;   // no socket transport on Windows; the Filuna CAD AI goes through filuna_cad_rpc
#else
    const char* env = std::getenv("ORCA_CAD_MCP");
    if (!env || !*env) return;
    std::string path = (std::strcmp(env, "1") == 0) ? "/tmp/orca-cad-mcp.sock" : env;
    static bool started = false;
    if (started) return;
    started = true;
    std::thread(server_thread, path).detach();
#endif
}

}} // namespace Slic3r::GUI
