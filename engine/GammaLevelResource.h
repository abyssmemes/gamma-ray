#pragma once
#include "GammaXRayLevel.h"
#include "core/object/ref_counted.h"
#include <mutex>

class GammaXRayLevel : public RefCounted {
    GDCLASS(GammaXRayLevel, RefCounted);
    GammaCore::Level *level = nullptr;
    PackedByteArray source;
    std::mutex guard;

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("open", "path"), &GammaXRayLevel::open);
        ClassDB::bind_method(D_METHOD("open_memory", "bytes"), &GammaXRayLevel::open_memory);
        ClassDB::bind_method(D_METHOD("window", "cell"), &GammaXRayLevel::window);
    }

public:
    int open(const String &path) {
        std::lock_guard<std::mutex> lock(guard);
        if (level || path.is_empty()) return 0;
        level = GammaCore::open_level(reinterpret_cast<const wchar_t *>(path.utf16().get_data()));
        return GammaCore::level_faces(level);
    }
    int open_memory(const PackedByteArray &bytes) {
        std::lock_guard<std::mutex> lock(guard);
        if (level || bytes.is_empty()) return 0;
        source = bytes;
        level = GammaCore::open_memory(source.ptr(),source.size());
        if (!level) source.clear();
        return GammaCore::level_faces(level);
    }
    Dictionary window(const Vector2i &cell) {
        std::lock_guard<std::mutex> lock(guard);
        Dictionary value;
        GammaCore::FaceWindow data;
        if (!GammaCore::query_level(level, cell.x, cell.y, data)) return value;
        PackedVector3Array vertices;
        PackedInt32Array attributes;
        if (data.count) {
            vertices.resize(data.count * 3);
            attributes.resize(data.count);
            Vector3 *out = vertices.ptrw();
            for (uint32_t i = 0; i < data.count * 3; ++i) {
                out[i] = Vector3(data.xyz[i*3], data.xyz[i*3+1], data.xyz[i*3+2]);
            }
            memcpy(attributes.ptrw(), data.tags, data.count*sizeof(uint32_t));
        }
        value["vertices"] = vertices;
        value["flags"] = attributes;
        return value;
    }
    // Registered with the world only after the first completed window.
    // The immutable cells remain valid for the entire resource lifetime.
    bool trace(const Vector3 &from, const Vector3 &to, GammaCore::LevelContact &contact) const {
        float a[3] = {float(from.x),float(from.y),float(from.z)};
        float b[3] = {float(to.x),float(to.y),float(to.z)};
        return GammaCore::trace_level(level,a,b,contact);
    }
    ~GammaXRayLevel() { GammaCore::close_level(level); }
};
