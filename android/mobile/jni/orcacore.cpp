// JNI surface of the Snapmaker Orca mobile port.
//
// M1 brought the engine up headless: mirror the vendor catalog into <data>/system, then let
// PresetBundle do the desktop startup (the recipe is src/slicer_perf_test/U1Config.cpp). M2.1 adds the
// preset switching / parameter editing the UI needs, plus model import.
//
// Every entry point answers JSON: {"ok": ...} on success, {"ok": false, "error": "..."} on failure.

#include <jni.h>

#include <android/log.h>

#include <pthread.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <exception>
#include <filesystem>
#include <functional>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>

#include "nlohmann/json.hpp"

#include "libslic3r/AppConfig.hpp"
#include "libslic3r/GCode/GCodeProcessor.hpp"
#include "libslic3r/Model.hpp"
#include "libslic3r/Preset.hpp"
#include "libslic3r/PresetBundle.hpp"
#include "libslic3r/Print.hpp"
#include "libslic3r/PrintConfig.hpp"
#include "libslic3r/Utils.hpp"

// libslic3r's headers alias `fs` to boost::filesystem at global scope, so the std::filesystem alias
// has to stay inside this translation unit's anonymous namespace (as src/slicer_perf_test/U1Config.cpp does).
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char *LOG_TAG = "orcacore";

// The printer the UI starts with: Snapmaker's flagship in the vendored profile tree
// (submodules/Profiles/Snapmaker.json, machine_model_list).
constexpr const char *PREFERRED_MODEL   = "Snapmaker U1";
constexpr const char *PREFERRED_VARIANT = "0.4";

std::mutex                            g_mutex;
std::unique_ptr<Slic3r::AppConfig>    g_app;
std::unique_ptr<Slic3r::PresetBundle> g_bundle;
std::unique_ptr<Slic3r::Model>        g_model;
// The UI's parameter edits, applied on top of the selected presets. Keeping them here instead of
// writing into the presets keeps "reset to preset" free: dropping this config is the reset.
Slic3r::DynamicPrintConfig g_overrides;

// M2.3 slicing runs for tens of seconds on a phone, so its progress is read without the engine lock:
// the UI polls these, the engine mutex stays held by whichever thread is slicing.
std::atomic<bool>        g_slice_running{false};
std::atomic<int>         g_slice_percent{0};
std::atomic<Slic3r::Print *> g_running_print{nullptr};
std::mutex               g_stage_mutex;
std::string              g_slice_stage = "空闲";

struct PreviewLayer
{
    float              z{0};
    std::vector<float> segments;   // x0, y0, x1, y1 per extrusion segment, mm
    std::vector<uint8_t> kinds;    // 0 外壁, 1 内壁, 2 填充, 3 支撑, 4 其他
};

std::vector<PreviewLayer> g_preview;
double                    g_preview_bed[4] = {0, 0, 0, 0};


void set_stage(const std::string &stage)
{
    std::lock_guard<std::mutex> lock(g_stage_mutex);
    g_slice_stage = stage;
}

std::string to_std(JNIEnv *env, jstring value)
{
    if (value == nullptr)
        return {};
    const char *utf = env->GetStringUTFChars(value, nullptr);
    std::string out = utf != nullptr ? utf : "";
    if (utf != nullptr)
        env->ReleaseStringUTFChars(value, utf);
    return out;
}

// NewStringUTF expects *modified* UTF-8 and aborts on 4-byte sequences, which engine warnings can carry.
// Decoding to UTF-16 and using NewString keeps every payload safe (surrogate pairs for astral chars).
std::u16string utf8_to_utf16(const std::string &text)
{
    std::u16string out;
    for (size_t i = 0; i < text.size();) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        uint32_t code_point = 0;
        size_t extra = 0;
        if (lead < 0x80) {
            code_point = lead;
        } else if ((lead & 0xE0) == 0xC0) {
            code_point = lead & 0x1F;
            extra = 1;
        } else if ((lead & 0xF0) == 0xE0) {
            code_point = lead & 0x0F;
            extra = 2;
        } else if ((lead & 0xF8) == 0xF0) {
            code_point = lead & 0x07;
            extra = 3;
        } else {
            out.push_back(u'?');
            ++i;
            continue;
        }
        if (i + extra >= text.size()) {
            out.push_back(u'?');
            break;
        }
        bool valid = true;
        for (size_t k = 1; k <= extra; ++k) {
            const unsigned char next = static_cast<unsigned char>(text[i + k]);
            if ((next & 0xC0) != 0x80) {
                valid = false;
                break;
            }
            code_point = (code_point << 6) | (next & 0x3F);
        }
        if (!valid) {
            out.push_back(u'?');
            ++i;
            continue;
        }
        i += extra + 1;
        if (code_point < 0x10000) {
            out.push_back(char16_t(code_point));
        } else {
            code_point -= 0x10000;
            out.push_back(char16_t(0xD800 + (code_point >> 10)));
            out.push_back(char16_t(0xDC00 + (code_point & 0x3FF)));
        }
    }
    return out;
}

jstring make_string(JNIEnv *env, const std::string &text)
{
    const std::u16string utf16 = utf8_to_utf16(text);
    return env->NewString(reinterpret_cast<const jchar *>(utf16.data()), jsize(utf16.size()));
}

// Slicing recurses deeply (perimeters, infill, CGAL); desktop builds hand it an 8 MB stack while an
// Android thread starts at ~1 MB, and a stack overflow is a SIGSEGV the app cannot catch. All engine work
// therefore runs on a pthread with a 64 MB stack.
void run_with_large_stack(const std::function<void()> &work)
{
    struct Task
    {
        const std::function<void()> *work;
    } task{&work};
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, 64u * 1024u * 1024u);
    pthread_t thread;
    auto trampoline = [](void *arg) -> void * {
        (*static_cast<Task *>(arg)->work)();
        return nullptr;
    };
    if (pthread_create(&thread, &attributes, trampoline, &task) != 0) {
        // No big thread available: run inline rather than fail the slice outright.
        __android_log_print(ANDROID_LOG_WARN, LOG_TAG, "slice: falling back to the JNI thread stack");
        pthread_attr_destroy(&attributes);
        work();
        return;
    }
    pthread_join(thread, nullptr);
    pthread_attr_destroy(&attributes);
}

// The engine discovers vendor catalogs only as <data>/system/<Vendor>.json, so the read-only APK
// payload is mirrored into the writable data dir. Copying unconditionally costs a few MB per start
// and keeps the data dir in step with an app update that shipped new profiles.
std::size_t mirror_vendor_presets(const fs::path &profiles, const fs::path &system)
{
    std::error_code ec;
    fs::create_directories(system, ec);
    std::size_t copied = 0;
    for (const auto &entry : fs::directory_iterator(profiles, ec)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".json")
            continue;
        const fs::path vendor_dir = profiles / entry.path().stem();
        fs::copy_file(entry.path(), system / entry.path().filename(), fs::copy_options::overwrite_existing, ec);
        if (!fs::is_directory(vendor_dir, ec))
            continue;
        for (const auto &file : fs::recursive_directory_iterator(vendor_dir, ec)) {
            if (!file.is_regular_file() || file.path().extension() != ".json")
                continue;
            const fs::path target = system / entry.path().stem() / file.path().lexically_relative(vendor_dir);
            fs::create_directories(target.parent_path(), ec);
            fs::copy_file(file.path(), target, fs::copy_options::overwrite_existing, ec);
            ++copied;
        }
    }
    return copied;
}

// begin()/end() skip the "- default -" entries that every PresetCollection starts with.
json describe(const Slic3r::PresetCollection &collection)
{
    json presets = json::array();
    for (const Slic3r::Preset &preset : collection) {
        json item;
        item["name"]    = preset.name;
        item["visible"] = preset.is_visible;
        if (preset.type == Slic3r::Preset::TYPE_PRINTER) {
            item["model"]   = preset.config.opt_string("printer_model");
            item["variant"] = preset.config.opt_string("printer_variant");
        }
        presets.push_back(std::move(item));
    }
    return presets;
}

json catalog()
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    json result;
    result["printer"]   = g_bundle->printers.get_selected_preset().name;
    result["print"]     = g_bundle->prints.get_selected_preset().name;
    result["filament"]  = g_bundle->filaments.get_selected_preset().name;
    result["prints"]    = describe(g_bundle->prints);
    result["filaments"] = describe(g_bundle->filaments);
    result["printers"]  = describe(g_bundle->printers);
    return result;
}

Slic3r::PresetCollection &collection_of(const std::string &kind)
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    if (kind == "print")
        return g_bundle->prints;
    if (kind == "filament")
        return g_bundle->filaments;
    if (kind == "printer")
        return g_bundle->printers;
    throw std::runtime_error("unknown preset kind: " + kind);
}

// The parameters the M2.1 UI offers. Keys are candidates: a key the selected presets do not define is
// skipped, so profile-naming drift (BBS vs. upstream) cannot break the list.
struct EditableKey
{
    const char *key;
    bool        numeric;   // number pad vs. free text in the UI
};

const std::vector<EditableKey> &editable_keys()
{
    static const std::vector<EditableKey> keys = {
        {"layer_height", true},
        {"initial_layer_print_height", true},
        {"wall_loops", true},
        {"top_shell_layers", true},
        {"bottom_shell_layers", true},
        {"sparse_infill_density", true},
        {"sparse_infill_pattern", false},
        {"enable_support", true},
        {"support_type", false},
        {"brim_type", false},
        {"seam_position", false},
        {"outer_wall_speed", true},
        {"inner_wall_speed", true},
        {"sparse_infill_speed", true},
        {"initial_layer_speed", true},
        {"nozzle_temperature", true},
        {"nozzle_temperature_initial_layer", true},
        {"hot_plate_temp", true},
        {"hot_plate_temp_initial_layer", true},
        {"filament_type", false},
        {"filament_flow_ratio", true},
        {"filament_diameter", true},
    };
    return keys;
}

// The selected presets plus the UI's edits: the single source of truth for what will be sliced.
Slic3r::DynamicPrintConfig effective_config()
{
    Slic3r::DynamicPrintConfig config = g_bundle->full_config();
    config.apply(g_overrides, true);
    return config;
}

json config_snapshot()
{
    const Slic3r::DynamicPrintConfig config = effective_config();
    json result;
    result["printer"]  = g_bundle->printers.get_selected_preset().name;
    result["print"]    = g_bundle->prints.get_selected_preset().name;
    result["filament"] = g_bundle->filaments.get_selected_preset().name;
    json values        = json::object();
    for (const EditableKey &entry : editable_keys()) {
        const Slic3r::ConfigOption *option = config.option(entry.key);
        if (option == nullptr)
            continue;
        values[entry.key] = {{"value", config.opt_serialize(entry.key)}, {"numeric", entry.numeric}};
    }
    result["values"] = std::move(values);
    return result;
}

json select_preset(const std::string &kind, const std::string &name)
{
    Slic3r::PresetCollection &collection = collection_of(kind);
    if (!collection.select_preset_by_name(name, true))
        throw std::runtime_error("cannot select " + kind + " preset: " + name);
    // A new printer changes which filaments/prints are compatible, and vice versa.
    g_bundle->update_compatible(Slic3r::PresetSelectCompatibleType::Always);
    return config_snapshot();
}

json set_config_value(const std::string &key, const std::string &value)
{
    const Slic3r::DynamicPrintConfig config = effective_config();
    if (config.option(key) == nullptr)
        throw std::runtime_error("unknown parameter: " + key);
    // This Orca vintage requires a substitution context; EnableSilent makes unknown values non-fatal.
    Slic3r::ConfigSubstitutionContext substitutions(Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent);
    g_overrides.set_deserialize(key, value, substitutions);
    return config_snapshot();
}

json describe_model()
{
    json result;
    if (!g_model) {
        result["loaded"] = false;
        return result;
    }
    result["loaded"] = true;
    json objects     = json::array();
    for (const Slic3r::ModelObject *object : g_model->objects) {
        const Slic3r::BoundingBoxf3 box = object->bounding_box_approx();
        json item;
        item["name"]      = object->name;
        item["instances"] = object->instances.size();
        item["triangles"] = object->mesh().stats().number_of_facets;
        item["size"]      = {box.size().x(), box.size().y(), box.size().z()};
        item["min"]       = {box.min.x(), box.min.y(), box.min.z()};
        item["max"]       = {box.max.x(), box.max.y(), box.max.z()};
        objects.push_back(std::move(item));
    }
    const Slic3r::BoundingBoxf3 box = g_model->bounding_box_approx();
    result["objects"]               = std::move(objects);
    result["size"]                  = {box.size().x(), box.size().y(), box.size().z()};
    result["min"]                   = {box.min.x(), box.min.y(), box.min.z()};
    result["max"]                   = {box.max.x(), box.max.y(), box.max.z()};
    return result;
}

json import_model(const std::string &path)
{
    if (!g_bundle)
        throw std::runtime_error("init() has not run");
    if (!fs::is_regular_file(path))
        throw std::runtime_error("file not found: " + path);

    // The 3MF reader writes project settings into this config; M2.1 slices with the app's presets
    // instead, so the imported project config is deliberately dropped (LoadConfig is not requested).
    Slic3r::DynamicPrintConfig            project;
    project.apply(Slic3r::FullPrintConfig::defaults());
    Slic3r::ConfigSubstitutionContext     substitutions(Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent);
    Slic3r::Model loaded = Slic3r::Model::read_from_file(
        path, &project, &substitutions,
        Slic3r::LoadStrategy::AddDefaultInstances | Slic3r::LoadStrategy::LoadModel | Slic3r::LoadStrategy::Silence);
    if (loaded.objects.empty())
        throw std::runtime_error("no printable object in file: " + path);
    g_model = std::make_unique<Slic3r::Model>(std::move(loaded));
    g_preview.clear();
    return describe_model();
}

json clear_model()
{
    g_model.reset();
    g_preview.clear();
    return describe_model();
}

// ── M2.2 摆放 ───────────────────────────────────────────────────────────────

struct Bed
{
    std::vector<Slic3r::Vec2d> polygon;
    double min_x{0}, min_y{0}, max_x{0}, max_y{0}, height{0};
};

Bed bed_of(const Slic3r::DynamicPrintConfig &config)
{
    const auto *area = config.opt<Slic3r::ConfigOptionPoints>("printable_area");
    if (area == nullptr || area->values.empty())
        throw std::runtime_error("printable_area is missing from the printer preset");
    Bed bed;
    bed.min_x = bed.min_y = std::numeric_limits<double>::max();
    bed.max_x = bed.max_y = std::numeric_limits<double>::lowest();
    for (const Slic3r::Vec2d &point : area->values) {
        bed.polygon.push_back(point);
        bed.min_x = std::min(bed.min_x, point.x());
        bed.min_y = std::min(bed.min_y, point.y());
        bed.max_x = std::max(bed.max_x, point.x());
        bed.max_y = std::max(bed.max_y, point.y());
    }
    bed.height = config.has("max_print_height") ? config.opt_float("max_print_height") : 0.0;
    return bed;
}

// Ray casting: a rectangular footprint is inside only if all four corners are, which is what a circular
// bed needs (a bounding-box test would accept parts hanging over the arc).
bool inside_polygon(const std::vector<Slic3r::Vec2d> &polygon, double x, double y)
{
    bool inside = false;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Slic3r::Vec2d &a = polygon[i];
        const Slic3r::Vec2d &b = polygon[j];
        if (((a.y() > y) != (b.y() > y)) && (x < (b.x() - a.x()) * (y - a.y()) / (b.y() - a.y()) + a.x()))
            inside = !inside;
    }
    return inside;
}

json footprint_state(const Slic3r::BoundingBoxf3 &box, const Bed &bed)
{
    json result;
    const double corners[4][2] = {{box.min.x(), box.min.y()}, {box.max.x(), box.min.y()},
                                  {box.min.x(), box.max.y()}, {box.max.x(), box.max.y()}};
    bool inside = true;
    for (const auto &corner : corners)
        inside = inside && inside_polygon(bed.polygon, corner[0], corner[1]);
    result["inside_bed"] = inside;
    result["height_ok"]  = bed.height <= 0.0 || box.max.z() <= bed.height + 1e-6;
    return result;
}

json bed_fit()
{
    if (!g_model)
        return json{{"loaded", false}};
    const Bed bed = bed_of(effective_config());
    json objects  = json::array();
    bool all_fit  = true;
    for (const Slic3r::ModelObject *object : g_model->objects) {
        json item = footprint_state(object->bounding_box_approx(), bed);
        item["name"] = object->name;
        all_fit = all_fit && item["inside_bed"].get<bool>() && item["height_ok"].get<bool>();
        objects.push_back(std::move(item));
    }
    json result;
    result["loaded"]   = true;
    result["all_fit"]  = all_fit;
    result["bed_size"] = {bed.max_x - bed.min_x, bed.max_y - bed.min_y, bed.height};
    result["objects"]  = std::move(objects);
    return result;
}

Slic3r::ModelObject *object_at(int index)
{
    if (!g_model)
        throw std::runtime_error("no model loaded");
    if (index < 0 || index >= int(g_model->objects.size()))
        throw std::runtime_error("object index out of range: " + std::to_string(index));
    return g_model->objects[size_t(index)];
}

// Rotation and scaling act on the model's own frame: ModelVolume::rotate takes radians and
// ModelObject::rotate recenters the object, which is why every path ends with ensure_on_bed().
json transform_model(int index, double dx, double dy, double dz, double rotate_deg, double scale)
{
    Slic3r::ModelObject *object = object_at(index);
    if (rotate_deg != 0.0) {
        constexpr double kPi = 3.14159265358979323846;
        object->rotate(rotate_deg * kPi / 180.0, Slic3r::Z);
    }
    if (scale > 0.0 && std::abs(scale - 1.0) > 1e-9)
        object->scale(scale);
    if (dx != 0.0 || dy != 0.0 || dz != 0.0)
        object->translate(dx, dy, dz);
    // Numbers in, geometry out: never leave a part floating or below the bed.
    object->ensure_on_bed();
    // The preview describes the geometry that was sliced; placement just changed it.
    g_preview.clear();
    return describe_model();
}

// There is no libnest2d arranger in this branch, so "auto arrange" is a grid over the bed: predictable
// and enough for the common case of a handful of parts.
json arrange_model()
{
    if (!g_model)
        throw std::runtime_error("no model loaded");
    const Bed bed = bed_of(effective_config());
    constexpr double spacing = 3.0;
    double cursor_x = bed.min_x, cursor_y = bed.min_y, row_height = 0.0;
    for (Slic3r::ModelObject *object : g_model->objects) {
        object->ensure_on_bed();
        const Slic3r::BoundingBoxf3 box = object->bounding_box_approx();
        if (box.size().x() > bed.max_x - bed.min_x || box.size().y() > bed.max_y - bed.min_y)
            throw std::runtime_error("object is larger than the bed: " + object->name);
        if (cursor_x + box.size().x() > bed.max_x + 1e-6 && row_height > 0.0) {
            cursor_x = bed.min_x;
            cursor_y += row_height + spacing;
            row_height = 0.0;
        }
        object->translate_instances(Slic3r::Vec3d(cursor_x - box.min.x(), cursor_y - box.min.y(), 0.0));
        cursor_x += box.size().x() + spacing;
        row_height = std::max(row_height, box.size().y());
    }
    json result  = bed_fit();
    result["ok"] = true;
    return result;
}

// ── M2.4 层预览 ─────────────────────────────────────────────────────────────
// The G-code result is ~1M move vertices for a real part; keeping it would cost tens of MB on the phone,
// so after each slice the extrusion moves are folded into one flat segment buffer per layer.

int kind_of(Slic3r::ExtrusionRole role)
{
    switch (role) {
    case Slic3r::erExternalPerimeter: return 0;
    case Slic3r::erPerimeter:
    case Slic3r::erOverhangPerimeter: return 1;
    case Slic3r::erInternalInfill:
    case Slic3r::erSolidInfill:
    case Slic3r::erTopSolidInfill:
    case Slic3r::erBottomSurface:
    case Slic3r::erBridgeInfill:
    case Slic3r::erInternalBridgeInfill:
    case Slic3r::erGapFill: return 2;
    case Slic3r::erSupportMaterial:
    case Slic3r::erSupportMaterialInterface:
    case Slic3r::erSupportTransition: return 3;
    default: return 4;
    }
}

void build_preview(const Slic3r::GCodeProcessorResult &result, const Bed &bed)
{
    g_preview.clear();
    g_preview_bed[0] = bed.min_x;
    g_preview_bed[1] = bed.min_y;
    g_preview_bed[2] = bed.max_x;
    g_preview_bed[3] = bed.max_y;

    Slic3r::Vec3f previous = Slic3r::Vec3f::Zero();
    for (const Slic3r::GCodeProcessorResult::MoveVertex &move : result.moves) {
        if (move.type == Slic3r::EMoveType::Extrude) {
            const float z = move.position.z();
            // A new layer starts when the nozzle goes up; the epsilon keeps sublayer heights together.
            if (g_preview.empty() || z > g_preview.back().z + 0.005f)
                g_preview.push_back(PreviewLayer{z, {}, {}});
            PreviewLayer &layer = g_preview.back();
            layer.segments.insert(layer.segments.end(),
                                  {previous.x(), previous.y(), move.position.x(), move.position.y()});
            layer.kinds.push_back(uint8_t(kind_of(move.extrusion_role)));
        }
        previous = move.position;
    }
}

json preview_info()
{
    json layers = json::array();
    json counts = json::array();
    for (const PreviewLayer &layer : g_preview) {
        layers.push_back(layer.z);
        counts.push_back(int(layer.kinds.size()));
    }
    json result;
    result["layers"]   = std::move(layers);
    result["segments"] = std::move(counts);
    result["bed"]      = {g_preview_bed[0], g_preview_bed[1], g_preview_bed[2], g_preview_bed[3]};
    result["kinds"]    = {"外壁", "内壁", "填充", "支撑", "其他"};
    return result;
}

json preview_layer(int index)
{
    if (index < 0 || index >= int(g_preview.size()))
        throw std::runtime_error("layer index out of range: " + std::to_string(index));
    const PreviewLayer &layer = g_preview[size_t(index)];
    json kinds = json::array();
    for (const uint8_t kind : layer.kinds)
        kinds.push_back(int(kind));
    json result;
    result["index"]    = index;
    result["z"]        = layer.z;
    result["segments"] = layer.segments;
    result["kinds"]    = std::move(kinds);
    return result;
}

// ── M2.3 切片 ───────────────────────────────────────────────────────────────

json slice_model()
{
    if (!g_model)
        throw std::runtime_error("no model loaded");
    if (g_model->objects.empty())
        throw std::runtime_error("模型里没有可打印对象");
    for (const Slic3r::ModelObject *object : g_model->objects) {
        if (object->volumes.empty())
            throw std::runtime_error("对象没有实体几何：" + object->name);
        if (object->instances.empty())
            throw std::runtime_error("对象没有实例：" + object->name);
    }
    if (g_slice_running.load())
        throw std::runtime_error("a slice is already running");

    const Slic3r::DynamicPrintConfig config = effective_config();
    const fs::path gcode_dir = fs::path(Slic3r::data_dir()) / "gcode";
    std::error_code ec;
    fs::create_directories(gcode_dir, ec);
    const fs::path gcode_path = gcode_dir / "snapmaker.gcode";

    g_slice_percent.store(0);
    g_slice_running.store(true);
    set_stage("准备切片");

    json             payload;
    std::exception_ptr failure;
    bool             canceled = false;

    run_with_large_stack([&] {
        const char *phase = "apply";
        try {
            Slic3r::Print print;
            print.set_status_callback([](const Slic3r::PrintBase::SlicingStatus &status) {
                g_slice_percent.store(status.percent);
                set_stage(status.text);
            });
            print.is_BBL_printer() = false;
            print.apply(*g_model, config);

            // Global tables the toolpath generator reads; the perf test sets them the same way. The option
            // is absent for a filament preset without a diameter, and dereferencing null there is a SIGSEGV.
            const auto *diameters = config.option<Slic3r::ConfigOptionFloats>("filament_diameter");
            Slic3r::Model::setExtruderParams(config, diameters != nullptr ? int(diameters->values.size()) : 1);
            Slic3r::Model::setPrintSpeedTable(config, print.config());

            phase = "validate";
            const Slic3r::StringObjectException validation = print.validate();
            if (!validation.string.empty())
                throw std::runtime_error("切片前校验失败：" + validation.string);

            phase = "process";
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "slice: process start, objects=%zu",
                                g_model->objects.size());
            g_running_print.store(&print);
            print.process();
            g_running_print.store(nullptr);
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG, "slice: process done");

            phase = "export";
            set_stage("导出 G-code");
            Slic3r::GCodeProcessorResult result{};
            const std::string gcode_file = print.export_gcode(gcode_path.string(), &result, nullptr);
            // Folded into the preview buffer here, then the (large) move list dies with `result`.
            build_preview(result, bed_of(config));

            const auto &statistics = result.print_statistics;
            const float seconds =
                statistics.modes[size_t(Slic3r::PrintEstimatedStatistics::ETimeMode::Normal)].time;
            double grams = 0.0;
            json per_filament = json::array();
            for (const auto &entry : statistics.total_volumes_per_extruder) {
                const double density = entry.first < result.filament_densities.size()
                                           ? result.filament_densities[entry.first]
                                           : 1.24;
                const double filament_grams = entry.second * density / 1000.0;
                grams += filament_grams;
                per_filament.push_back({{"index", int(entry.first)}, {"grams", filament_grams}});
            }

            payload["gcode"]          = gcode_file;
            payload["bytes"]          = int64_t(fs::file_size(gcode_file, ec));
            payload["moves"]          = int(result.moves.size());
            payload["layers"]         = int(result.layer_endpoints.size());
            payload["preview_layers"] = int(g_preview.size());
            payload["seconds"]        = double(seconds);
            payload["grams"]          = grams;
            payload["per_filament"]   = std::move(per_filament);
            json warnings             = json::array();
            for (const auto &warning : result.warnings)
                warnings.push_back(warning.msg);
            payload["warnings"] = std::move(warnings);
        } catch (const Slic3r::CanceledException &) {
            canceled = true;
        } catch (...) {
            __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "slice: failed in phase %s", phase);
            failure = std::current_exception();
        }
    });

    g_running_print.store(nullptr);
    g_slice_running.store(false);
    if (canceled) {
        set_stage("已取消");
        return json{{"canceled", true}};
    }
    if (failure)
        std::rethrow_exception(failure);
    set_stage("完成");
    return payload;
}

// Called from the UI thread while slice_model() holds the engine mutex: reads atomics only.
json slice_status()
{
    json result;
    result["running"] = g_slice_running.load();
    result["percent"] = g_slice_percent.load();
    {
        std::lock_guard<std::mutex> lock(g_stage_mutex);
        result["stage"] = g_slice_stage;
    }
    return result;
}

json cancel_slice()
{
    Slic3r::Print *print = g_running_print.load();
    if (print != nullptr)
        print->cancel();
    return json{{"accepted", print != nullptr}};
}

json startup(const std::string &resources_dir, const std::string &data_dir)
{
    const fs::path profiles = fs::path(resources_dir) / "profiles";
    if (!fs::is_regular_file(profiles / "Snapmaker.json"))
        throw std::runtime_error("resources do not contain profiles/Snapmaker.json: " + resources_dir);

    Slic3r::set_resources_dir(resources_dir);
    Slic3r::set_data_dir(data_dir);
    // The engine opens TemporaryFile objects next to the data dir; /tmp does not exist on Android.
    std::error_code ec;
    fs::create_directories(fs::path(data_dir) / "temporary", ec);
    Slic3r::set_temporary_dir((fs::path(data_dir) / "temporary").string());
    const std::size_t mirrored = mirror_vendor_presets(profiles, fs::path(data_dir) / "system");

    auto app    = std::make_unique<Slic3r::AppConfig>();
    auto bundle = std::make_unique<Slic3r::PresetBundle>();
    bundle->setup_directories();

    Slic3r::PresetBundle::PresetPreferences preferred;
    preferred.printer_model_id = PREFERRED_MODEL;
    preferred.printer_variant  = PREFERRED_VARIANT;
    const Slic3r::PresetsConfigSubstitutions substitutions =
        bundle->load_presets(*app, Slic3r::ForwardCompatibilitySubstitutionRule::EnableSilent, preferred);

    // The first start has no vendor section in AppConfig, and a printer without an enabled
    // model/variant is invisible (Preset::set_visible_from_appconfig). Enable what the profiles
    // declare so the catalog is complete, then select again.
    for (const Slic3r::Preset &printer : bundle->printers) {
        const std::string model   = printer.config.opt_string("printer_model");
        const std::string variant = printer.config.opt_string("printer_variant");
        if (printer.vendor == nullptr || model.empty() || variant.empty())
            continue;
        app->set_variant(printer.vendor->id, model, variant, true);
    }
    bundle->load_selections(*app, preferred);

    json result;
    result["version"]       = Slic3r::header_slic3r_generated();
    result["resources"]     = Slic3r::resources_dir();
    result["data"]          = Slic3r::data_dir();
    result["vendor_files"]  = mirrored;
    result["substitutions"] = substitutions.size();
    result["printer"]       = bundle->printers.get_selected_preset().name;

    g_app    = std::move(app);
    g_bundle = std::move(bundle);
    return result;
}

// Runs body under the engine lock and turns C++ exceptions into {"error": ...}: nothing may unwind
// through the JNI frame.
template<typename Body>
jstring guarded(JNIEnv *env, Body &&body)
{
    json payload;
    try {
        std::lock_guard<std::mutex> lock(g_mutex);
        payload        = body();
        payload["ok"] = true;
    } catch (const std::exception &error) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "%s", error.what());
        payload = json{{"ok", false}, {"error", error.what()}};
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, "unknown error");
        payload = json{{"ok", false}, {"error", "unknown error"}};
    }
    return make_string(env, payload.dump());
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_init(JNIEnv *env, jobject, jstring resources_dir, jstring data_dir)
{
    return guarded(env, [&] { return startup(to_std(env, resources_dir), to_std(env, data_dir)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_presets(JNIEnv *env, jobject)
{
    return guarded(env, [] { return catalog(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_selectPreset(JNIEnv *env, jobject, jstring kind, jstring name)
{
    return guarded(env, [&] { return select_preset(to_std(env, kind), to_std(env, name)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_config(JNIEnv *env, jobject)
{
    return guarded(env, [] { return config_snapshot(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_setConfig(JNIEnv *env, jobject, jstring key, jstring value)
{
    return guarded(env, [&] { return set_config_value(to_std(env, key), to_std(env, value)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_importModel(JNIEnv *env, jobject, jstring path)
{
    return guarded(env, [&] { return import_model(to_std(env, path)); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_model(JNIEnv *env, jobject)
{
    return guarded(env, [] { return describe_model(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_clearModel(JNIEnv *env, jobject)
{
    return guarded(env, [] { return clear_model(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_bedFit(JNIEnv *env, jobject)
{
    return guarded(env, [] { return bed_fit(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_transformModel(
    JNIEnv *env, jobject, jint index, jdouble dx, jdouble dy, jdouble dz, jdouble rotate, jdouble scale)
{
    return guarded(env, [&] { return transform_model(index, dx, dy, dz, rotate, scale); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_arrange(JNIEnv *env, jobject)
{
    return guarded(env, [] { return arrange_model(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_previewInfo(JNIEnv *env, jobject)
{
    return guarded(env, [] { return preview_info(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_previewLayer(JNIEnv *env, jobject, jint index)
{
    return guarded(env, [&] { return preview_layer(index); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_slice(JNIEnv *env, jobject)
{
    return guarded(env, [] { return slice_model(); });
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_sliceStatus(JNIEnv *env, jobject)
{
    // Deliberately not guarded: slice_model() holds the engine mutex for the whole run and the UI polls
    // this while it waits. Everything read here is atomic or behind g_stage_mutex.
    return make_string(env, slice_status().dump());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_snapmaker_orca_mobile_engine_Native_cancelSlice(JNIEnv *env, jobject)
{
    // Also unguarded: it must reach the running Print while the engine mutex is held by slice_model().
    return make_string(env, cancel_slice().dump());
}
