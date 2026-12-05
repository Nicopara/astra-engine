#include "astra_mcp_abi.h"

#include "core/config/engine.h"
#include "core/io/image.h"
#include "core/math/math_funcs.h"
#include "core/object/object.h"
#include "core/os/memory.h"
#include "core/os/thread.h"
#include "core/templates/hash_map.h"
#include "core/templates/local_vector.h"
#include "scene/3d/node_3d.h"
#include "scene/main/canvas_item.h"
#include "scene/main/node.h"
#include "scene/main/viewport.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <cstring>

static_assert(sizeof(AstraMcpTelemetrySnapshot) == 120, "AstraMcpTelemetrySnapshot must be 120 bytes.");
static_assert(sizeof(AstraMcpClassHistogramEntry) == 72, "AstraMcpClassHistogramEntry must be 72 bytes.");
static_assert(sizeof(AstraMcpViewportCaptureInfo) == 24, "AstraMcpViewportCaptureInfo must be 24 bytes.");

namespace {

struct ObjectRecord {
    StringName class_name;
    bool is_node = false;
    bool is_orphan = false;
};

struct ObjectCounts {
    uint64_t node_count = 0;
    uint64_t orphan_node_count = 0;
};

struct ClassAgg {
    StringName class_name;
    uint32_t instance_count = 0;
    uint32_t orphan_count = 0;
};

void collect_object_counts_cb(Object *p_obj, void *p_user_data) {
    ObjectCounts *counts = static_cast<ObjectCounts *>(p_user_data);
    Node *node = Object::cast_to<Node>(p_obj);
    if (node) {
        counts->node_count++;
        if (!node->is_inside_tree()) {
            counts->orphan_node_count++;
        }
    }
}

void collect_object_records_cb(Object *p_obj, void *p_user_data) {
    LocalVector<ObjectRecord> *records = static_cast<LocalVector<ObjectRecord> *>(p_user_data);
    ObjectRecord rec;
    rec.class_name = p_obj->get_class_name();
    Node *node = Object::cast_to<Node>(p_obj);
    if (node) {
        rec.is_node = true;
        rec.is_orphan = !node->is_inside_tree();
    }
    records->push_back(rec);
}

} // namespace

uint32_t astra_mcp_abi_version(void) {
    return 1;
}

int32_t astra_mcp_get_telemetry(AstraMcpTelemetrySnapshot *out_snapshot) {
    if (!Thread::is_main_thread()) {
        return ASTRA_MCP_WRONG_THREAD;
    }
    if (!out_snapshot || out_snapshot->struct_size < sizeof(AstraMcpTelemetrySnapshot)) {
        return ASTRA_MCP_INVALID_ARGUMENT;
    }

    Engine *engine = Engine::get_singleton();
    RenderingServer *rs = RenderingServer::get_singleton();
    if (!engine) {
        return ASTRA_MCP_UNAVAILABLE;
    }

    ObjectCounts counts;
    ObjectDB::debug_objects(&collect_object_counts_cb, &counts);

    AstraMcpTelemetrySnapshot snap{};
    snap.struct_size = sizeof(AstraMcpTelemetrySnapshot);
    snap.reserved = 0;
    snap.fps = engine->get_frames_per_second();
    snap.process_frames = engine->get_process_frames();
    snap.physics_frames = engine->get_physics_frames();
    snap.object_count = ObjectDB::get_object_count();
    snap.node_count = counts.node_count;
    snap.orphan_node_count = counts.orphan_node_count;
    snap.static_mem_bytes = Memory::get_mem_usage();
    snap.static_mem_max_bytes = Memory::get_mem_max_usage();

    if (rs) {
        snap.draw_calls_in_frame = rs->get_rendering_info(RSE::RENDERING_INFO_TOTAL_DRAW_CALLS_IN_FRAME);
        snap.primitives_in_frame = rs->get_rendering_info(RSE::RENDERING_INFO_TOTAL_PRIMITIVES_IN_FRAME);
        snap.objects_in_frame = rs->get_rendering_info(RSE::RENDERING_INFO_TOTAL_OBJECTS_IN_FRAME);
        snap.video_mem_bytes = rs->get_rendering_info(RSE::RENDERING_INFO_VIDEO_MEM_USED);
        snap.texture_mem_bytes = rs->get_rendering_info(RSE::RENDERING_INFO_TEXTURE_MEM_USED);
        snap.buffer_mem_bytes = rs->get_rendering_info(RSE::RENDERING_INFO_BUFFER_MEM_USED);
    }

    *out_snapshot = snap;
    return ASTRA_MCP_OK;
}

int32_t astra_mcp_get_class_histogram(
        AstraMcpClassHistogramEntry *out_entries,
        int32_t max_entries,
        int32_t *out_written_count,
        uint64_t *out_total_objects) {
    if (!Thread::is_main_thread()) {
        return ASTRA_MCP_WRONG_THREAD;
    }
    if (!out_entries || max_entries <= 0 || !out_written_count) {
        return ASTRA_MCP_INVALID_ARGUMENT;
    }

    // Never allocate Godot Objects or touch ObjectDB APIs while spin_lock is held inside debug_objects.
    LocalVector<ObjectRecord> records;
    records.reserve(ObjectDB::get_object_count());
    ObjectDB::debug_objects(&collect_object_records_cb, &records);

    if (out_total_objects) {
        *out_total_objects = static_cast<uint64_t>(records.size());
    }

    HashMap<StringName, uint32_t> index_by_class;
    LocalVector<ClassAgg> aggregated;
    aggregated.reserve(256);

    for (const ObjectRecord &rec : records) {
        uint32_t *existing = index_by_class.getptr(rec.class_name);
        if (existing) {
            ClassAgg &agg = aggregated[*existing];
            agg.instance_count++;
            if (rec.is_orphan) {
                agg.orphan_count++;
            }
        } else {
            uint32_t idx = aggregated.size();
            index_by_class.insert(rec.class_name, idx);
            ClassAgg agg;
            agg.class_name = rec.class_name;
            agg.instance_count = 1;
            agg.orphan_count = rec.is_orphan ? 1 : 0;
            aggregated.push_back(agg);
        }
    }

    std::sort(aggregated.ptr(), aggregated.ptr() + aggregated.size(), [](const ClassAgg &a, const ClassAgg &b) {
        if (a.instance_count != b.instance_count) {
            return a.instance_count > b.instance_count;
        }
        return a.orphan_count > b.orphan_count;
    });

    const int32_t to_write = MIN(max_entries, static_cast<int32_t>(aggregated.size()));
    for (int32_t i = 0; i < to_write; ++i) {
        AstraMcpClassHistogramEntry &dst = out_entries[i];
        std::memset(&dst, 0, sizeof(dst));
        const CharString utf8 = String(aggregated[i].class_name).utf8();
        const int copy_len = MIN(utf8.length(), static_cast<int>(sizeof(dst.class_name) - 1));
        if (copy_len > 0) {
            std::memcpy(dst.class_name, utf8.get_data(), static_cast<size_t>(copy_len));
        }
        dst.class_name[copy_len] = '\0';
        dst.instance_count = aggregated[i].instance_count;
        dst.orphan_count = aggregated[i].orphan_count;
    }

    *out_written_count = to_write;
    return ASTRA_MCP_OK;
}

int32_t astra_mcp_capture_viewport(
        uint64_t viewport_instance_id,
        uint32_t format,
        float webp_quality,
        uint8_t *out_buffer,
        uint32_t buffer_capacity,
        AstraMcpViewportCaptureInfo *out_info) {
    if (!Thread::is_main_thread()) {
        return ASTRA_MCP_WRONG_THREAD;
    }
    if (!out_info || (format != 0 && format != 1)) {
        return ASTRA_MCP_INVALID_ARGUMENT;
    }

    Viewport *vp = Object::cast_to<Viewport>(ObjectDB::get_instance(ObjectID(viewport_instance_id)));
    if (!vp) {
        return ASTRA_MCP_INVALID_OBJECT;
    }

    Ref<ViewportTexture> tex = vp->get_texture();
    if (tex.is_null()) {
        return ASTRA_MCP_UNAVAILABLE;
    }

    Ref<Image> img = tex->get_image();
    if (img.is_null() || img->is_empty()) {
        return ASTRA_MCP_UNAVAILABLE;
    }

    Vector<uint8_t> encoded;
    if (format == 1) {
        const float q = CLAMP(webp_quality, 0.0f, 1.0f);
        encoded = img->save_webp_to_buffer(true, q);
    } else {
        encoded = img->save_png_to_buffer();
    }

    if (encoded.is_empty()) {
        return ASTRA_MCP_ENCODE_FAILED;
    }

    AstraMcpViewportCaptureInfo info{};
    info.width = img->get_width();
    info.height = img->get_height();
    info.byte_length = static_cast<uint32_t>(encoded.size());
    info.format = format;
    info.reserved = 0;
    *out_info = info;

    if (!out_buffer || buffer_capacity < info.byte_length) {
        return ASTRA_MCP_BUFFER_TOO_SMALL;
    }

    std::memcpy(out_buffer, encoded.ptr(), info.byte_length);
    return ASTRA_MCP_OK;
}

int32_t astra_mcp_get_node_subtree_stats(
        uint64_t root_node_instance_id,
        uint32_t *out_total_nodes,
        uint32_t *out_max_depth,
        uint32_t *out_hidden_nodes) {
    if (!Thread::is_main_thread()) {
        return ASTRA_MCP_WRONG_THREAD;
    }
    if (!out_total_nodes || !out_max_depth || !out_hidden_nodes) {
        return ASTRA_MCP_INVALID_ARGUMENT;
    }

    Node *root = Object::cast_to<Node>(ObjectDB::get_instance(ObjectID(root_node_instance_id)));
    if (!root) {
        return ASTRA_MCP_INVALID_OBJECT;
    }

    struct StackItem {
        Node *node;
        uint32_t depth;
    };

    LocalVector<StackItem> stack;
    stack.reserve(128);
    stack.push_back({ root, 0 });

    uint32_t total = 0;
    uint32_t max_depth = 0;
    uint32_t hidden = 0;

    while (!stack.is_empty()) {
        StackItem cur = stack[stack.size() - 1];
        stack.remove_at(stack.size() - 1);

        total++;
        if (cur.depth > max_depth) {
            max_depth = cur.depth;
        }

        if (Node3D *n3d = Object::cast_to<Node3D>(cur.node)) {
            if (!n3d->is_visible_in_tree()) {
                hidden++;
            }
        } else if (CanvasItem *ci = Object::cast_to<CanvasItem>(cur.node)) {
            if (!ci->is_visible_in_tree()) {
                hidden++;
            }
        }

        const int child_count = cur.node->get_child_count(false);
        for (int i = child_count - 1; i >= 0; --i) {
            Node *child = cur.node->get_child(i, false);
            if (child) {
                stack.push_back({ child, cur.depth + 1 });
            }
        }
    }

    *out_total_nodes = total;
    *out_max_depth = max_depth;
    *out_hidden_nodes = hidden;
    return ASTRA_MCP_OK;
}
