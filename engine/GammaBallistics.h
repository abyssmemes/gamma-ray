#pragma once
#include "core/templates/local_vector.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"

// Lives with the physics space. A shooter can switch weapons, leave the
// resident set or die before a projectile reaches the next region.
class GammaBallistics {
    struct Round {
        int64_t salvo = 0;
        int pellet = 0;
        ObjectID source;
        RID ignore;
        StringName key, ammo;
        int64_t item = -1;
        uint32_t mask = 0;
        Vector3 position, velocity, initial;
        real_t age = 0, distance = 0, range = 0, gravity = 0, drag = 0, minimum = 0;
        real_t power = 0, impulse = 0, pierce = 0;
    };
    LocalVector<Round> rounds;
    int64_t serial = 0;
    static constexpr uint32_t CAPACITY = 4096;

    static real_t number(const Dictionary &profile, const char *key, real_t fallback) {
        const Variant v = profile.get(key, fallback);
        if (v.get_type() != Variant::FLOAT && v.get_type() != Variant::INT) return -1;
        const real_t f = v;
        return Math::is_finite(f) ? f : -1;
    }

public:
    int count() const { return int(rounds.size()); }
    void clear() { rounds.clear(); }

    int64_t launch(const Vector3 &origin, const PackedVector3Array &velocities, const Dictionary &profile,
            CollisionObject3D *source, const StringName &key) {
        if (velocities.is_empty() || velocities.size() > 64 || !origin.is_finite() ||
                rounds.size() + velocities.size() > CAPACITY) return 0;
        Round r;
        r.position = origin;
        r.key = key;
        if (source) {
            r.ignore = source->get_rid();
            r.source = source->get_instance_id();
        }
        r.mask = uint32_t(int64_t(profile.get("mask", 1)));
        r.item = profile.get("weapon", -1);
        r.ammo = StringName(String(profile.get("ammo", "")));
        r.range = number(profile, "range", 0);
        r.minimum = number(profile, "minimum", 0);
        r.gravity = number(profile, "gravity", 9.81);
        r.drag = number(profile, "drag", 0);
        r.power = number(profile, "power", 0);
        r.impulse = number(profile, "impulse", 0);
        r.pierce = number(profile, "pierce", 0);
        if (!r.mask || r.range <= 0 || r.range > 100000 || r.minimum < 0 || r.gravity < 0 || r.gravity > 10000 ||
                r.drag < 0 || r.drag > 100 || r.power < 0 || r.impulse < 0 || r.impulse > 100000 || r.pierce < 0) return 0;
        for (const Vector3 &v : velocities) {
            if (!v.is_finite() || v.length_squared() < .0001f || v.length() < r.minimum || v.length() > 10000) return 0;
        }
        r.salvo = ++serial;
        for (const Vector3 &v : velocities) {
            r.velocity = r.initial = v;
            rounds.push_back(r);
            ++r.pellet;
        }
        return r.salvo;
    }

    // Acceleration agrees with the parabolic branch in xrGame. Once the
    // drag interval ends, continue with gravity and the remaining velocity.
    // Complete all queries before invoking scripts that can change the tree.
    template<class World>
    void step(World &world, real_t dt) {
        auto *space = world.get_world_3d()->get_direct_space_state();
        if (!space || dt <= 0) return;
        LocalVector<Dictionary> events;
        PS3DT::RayParameters ray;
        ray.hit_from_inside = true;
        uint32_t keep = 0;
        for (uint32_t i = 0; i < rounds.size(); ++i) {
            Round &r = rounds[i];
            ray.exclude.clear();
            if (r.ignore.is_valid()) ray.exclude.insert(r.ignore);
            ray.collision_mask = r.mask;
            real_t left = dt;
            const real_t end = r.drag > 0 ? MAX(real_t(0), real_t(1) / r.drag - real_t(.1)) : 0;
            while (left > 0) {
                const real_t h = MIN(left, real_t(1.0 / 60.0));
                left -= h;
                const real_t braking = CLAMP(end - r.age, real_t(0), h);
                const Vector3 gravity(0, -r.gravity, 0);
                Vector3 stride = r.velocity * h + gravity * (h * h * .5f)
                        - r.initial * (r.drag * braking * (h - braking * .5f));
                const real_t remaining = r.range - r.distance;
                const bool last = stride.length_squared() >= remaining * remaining;
                if (last) stride = stride.limit_length(remaining);
                ray.from = r.position;
                ray.to = ray.from + stride;
                PS3DT::RayResult contact;
                const bool covered = world.is_space_ready(ray.to);
                int64_t flags=-1, source_face=-1;
                const bool hit = !stride.is_zero_approx() && world.intersect(space,ray,contact,flags,source_face);
                const real_t fraction = hit && stride.length() > 0 ?
                        CLAMP(ray.from.distance_to(contact.position) / stride.length(), real_t(0), real_t(1)) : 1;
                const real_t t = h * fraction;
                r.velocity += gravity * t - r.initial * (r.drag * MIN(braking, t));
                r.position = hit ? contact.position : ray.to;
                r.distance += stride.length() * fraction;
                r.age += t;
                if (!hit && covered && !last && r.velocity.length() >= r.minimum && r.age < 30) continue;
                Dictionary event;
                event["salvo"] = r.salvo;
                event["pellet"] = r.pellet;
                event["position"] = r.position;
                event["velocity"] = r.velocity;
                event["distance"] = r.distance;
                event["age"] = r.age;
                event["weapon"] = r.item;
                event["ammo"] = r.ammo;
                event["source"] = r.source;
                event["source_key"] = r.key;
                event["hit"] = hit;
                if (hit) {
                    const real_t factor = MIN(real_t(1), r.velocity.length() / r.initial.length());
                    event["power"] = r.power * factor;
                    event["pierce"] = r.pierce;
                    event["impulse"] = r.impulse * factor;
                    event["object_id"] = contact.collider_id;
                    event["shape"] = contact.shape;
                    event["normal"] = contact.normal;
                    event["face"] = contact.face_index;
                    event["source_face"] = source_face;
                    event["flags"] = flags;
                } else {
                    event["reason"] = !covered ? "unloaded" : (last ? "range" : "spent");
                }
                events.push_back(event);
                left = -1;
            }
            if (left >= 0) {
                if (i != keep) rounds[keep] = r;
                ++keep;
            }
        }
        rounds.resize(keep);
        for (Dictionary &event : events) {
            if (!world.is_inside_world() || world.is_queued_for_deletion()) return;
            if (!bool(event["hit"])) {
                world.emit_signal(SNAME("projectile_expired"),event);
                continue;
            }
            auto *body = Object::cast_to<Node3D>(ObjectDB::get_instance(ObjectID(uint64_t(event["object_id"]))));
            world.describe_contact(event, body, int(event["face"]));
            world.describe_static(event,int64_t(event["flags"]),int64_t(event["source_face"]));
            event.erase("flags");
            if (body && !body->is_queued_for_deletion() && body->is_inside_world()) {
                auto *prop = Object::cast_to<RigidBody3D>(body);
                if (prop && !prop->is_freeze_enabled()) {
                    const Vector3 force = Vector3(event["velocity"]).normalized() * real_t(event["impulse"]);
                    prop->apply_impulse(force, Vector3(event["position"]) - prop->get_global_position());
                }
                for (Node *p = body; p && p != &world; p = p->get_parent()) {
                    if (!p->has_method(SNAME("gamma_projectile_hit"))) continue;
                    event["damage"] = p->call(SNAME("gamma_projectile_hit"), event);
                    break;
                }
            }
            world.emit_signal(SNAME("projectile_hit"),event);
        }
    }
};
