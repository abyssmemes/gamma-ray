#pragma once
#include "core/config/engine.h"
#include "scene/3d/physics/rigid_body_3d.h"
#include "scene/3d/physics/character_body_3d.h"
#include "servers/physics_3d/direct_states/physics_direct_space_state_3d.h"

// Both xrGame-owned characters and independent GRE actors advance through
// the same Jolt space. The node origin of an independent actor is its feet.
class GammaCharacterBody3D : public CharacterBody3D {
    GDCLASS(GammaCharacterBody3D, CharacterBody3D);
public:
    struct StepSupport {
        RID collider;
        Vector3 point;
        real_t radius = 0;
        bool active() const { return collider.is_valid(); }
        // The rounded foot is momentarily clear of both surfaces after a
        // lift. Only bridge that gap while advancing toward the same tread.
        bool follows(CharacterBody3D *body, const Vector3 &feet, const Vector3 &up, const Vector3 &v) const {
            const Vector3 offset = point - feet;
            if (Math::abs(offset.dot(up)) > .02f || offset.slide(up).length() > radius ||
                    offset.slide(up).dot(v) <= 0 || body->is_on_wall()) return false;
            auto *server = PhysicsServer3D::get_singleton();
            auto *space = server->space_get_direct_state(server->body_get_space(body->get_rid()));
            PS3DT::RayParameters ray;
            ray.from = point + up * .025f;
            ray.to = point - up * .025f;
            ray.exclude.insert(body->get_rid());
            ray.collision_mask = body->get_collision_mask();
            PS3DT::RayResult hit;
            return space && space->intersect_ray(ray, hit) && hit.rid == collider;
        }
    };
    struct ContactState {
        ObjectID collider;
        Vector3 normal, point;
        bool touching=false;
    };

    static real_t resolve_contacts(CharacterBody3D *body, ContactState &state, const Vector3 &incoming, real_t mass) {
        real_t peak=0;
        ObjectID touched;
        Vector3 point,normal;
        for(int i=0;i<body->get_slide_collision_count();++i){
            const auto hit=body->get_slide_collision(i);
            for(int j=0;j<hit.collision_count;++j){
                const auto& contact=hit.collisions[j];
                const real_t closing=(contact.collider_velocity-incoming).dot(contact.normal);
                if(closing>peak){
                    peak=closing;point=contact.position;normal=contact.normal;
                    touched=contact.collider_id;
                }
            }
        }
        if(peak<.5f){state.touching=false;return 0;}
        const bool fresh=!state.touching||state.collider!=touched||normal.dot(state.normal)<.8f;
        state.touching=true;
        state.collider=touched;
        state.normal=normal;
        state.point=point;
        auto* prop=Object::cast_to<RigidBody3D>(ObjectDB::get_instance(touched));
        if(prop&&!prop->is_freeze_enabled()&&!prop->is_queued_for_deletion()&&mass>0){
            // Include angular response at the contact. Using just the two masses
            // accelerates a light prop twice when it pivots into the capsule.
            const Vector3 arm=point-prop->to_global(prop->get_center_of_mass());
            const Vector3 axis=arm.cross(normal);
            const real_t spin=axis.dot(prop->get_inverse_inertia_tensor().xform(axis));
            const real_t inverse_mass=1.f/mass+1.f/prop->get_mass()+MAX(real_t(0),spin);
            const real_t impulse=MIN(peak/inverse_mass,real_t(500));
            prop->apply_impulse(-normal*impulse,point-prop->get_global_position());
        }
        return fresh?peak:0;
    }

private:
    ContactState contact;
    real_t push_mass = 80;
    StepSupport support;
    uint64_t last_tick = UINT64_MAX;
    Vector3 incoming_velocity;
    bool gravity_enabled=true;

    // Probe only after a grounded wall contact. The ordinary movement sweep
    // still owns the horizontal displacement, gravity and the landing.
    static void step_up(StepSupport &tread,CharacterBody3D* body,const Vector3& feet,real_t step_height,const Vector3& velocity,const Vector3& up,double dt){
        if(step_height<=0||!body->is_on_wall()||!body->is_on_floor()||body->is_on_ceiling())return;
        const Vector3 stride=velocity.slide(up)*dt;
        if(velocity.dot(up)>0||stride.length_squared()<1e-8f)return;
        auto* server=PhysicsServer3D::get_singleton();
        const RID rid=body->get_rid();
        const auto start=body->get_global_transform();
        const real_t margin=body->get_safe_margin();
        auto* space=server->space_get_direct_state(server->body_get_space(rid));
        if(!space)return;
        PS3DT::MotionResult wall;
        if(!server->body_test_motion(rid,{start,stride,margin},&wall)||!wall.collision_count)return;
        const auto& hit=wall.collisions[0];
        if(hit.normal.dot(stride)>=0||hit.normal.dot(up)>=Math::cos(body->get_floor_max_angle())||
           server->body_get_mode(hit.collider)!=PS3DE::BODY_MODE_STATIC)return;
        const Vector3 probe=feet+(hit.position-feet).slide(up)+stride.normalized()*.035f;
        PS3DT::RayParameters ray;
        ray.from=probe+up*(step_height+.01f);
        ray.to=probe;
        ray.exclude.insert(rid);
        ray.collision_mask=body->get_collision_mask();
        ray.hit_from_inside=true;
        PS3DT::RayResult top;
        if(!space->intersect_ray(ray,top)||top.rid!=hit.collider||
           top.normal.dot(up)<Math::cos(body->get_floor_max_angle()))return;
        const real_t rise=(top.position-feet).dot(up);
        if(rise<=margin||rise>step_height+margin)return;
        const Vector3 lift=up*(rise+2*margin);
        auto raised=start;
        raised.origin+=lift;
        if(server->body_test_motion(rid,{start,lift,margin})||
           server->body_test_motion(rid,{raised,stride,margin}))return;
        body->set_global_transform(raised);
        tread.collider=top.rid;
        tread.point=top.position;
        tread.radius=(top.position-feet).slide(up).length()+margin;
    }

protected:
    static void _bind_methods() {
        ClassDB::bind_method(D_METHOD("advance_motion", "target_velocity", "acceleration", "jump_speed", "step_height"),
                &GammaCharacterBody3D::advance_motion);
        ClassDB::bind_method(D_METHOD("set_push_mass", "kg"), &GammaCharacterBody3D::set_push_mass);
        ClassDB::bind_method(D_METHOD("is_gravity_enabled"), &GammaCharacterBody3D::is_gravity_enabled);
        ClassDB::bind_method(D_METHOD("set_gravity_enabled","enabled"), &GammaCharacterBody3D::set_gravity_enabled);
        ADD_PROPERTY(PropertyInfo(Variant::BOOL,"gravity_enabled"),"set_gravity_enabled","is_gravity_enabled");
        ClassDB::bind_method(D_METHOD("get_push_mass"), &GammaCharacterBody3D::get_push_mass);
        ADD_PROPERTY(PropertyInfo(Variant::FLOAT, "push_mass", PROPERTY_HINT_RANGE, "0,1000,0.1,suffix:kg"),"set_push_mass","get_push_mass");
        ADD_SIGNAL(MethodInfo("contact_started", PropertyInfo(Variant::FLOAT, "speed"),
                PropertyInfo(Variant::VECTOR3, "point"), PropertyInfo(Variant::VECTOR3, "normal")));
        ClassDB::bind_method(D_METHOD("is_supported"), &GammaCharacterBody3D::is_supported);
        ClassDB::bind_method(D_METHOD("get_incoming_velocity"), &GammaCharacterBody3D::get_incoming_velocity);
    }

public:
    static Vector3 move_body(CharacterBody3D *body, const Vector3 &feet, const Vector3 &target,
            const Vector3 &up, real_t dt, real_t acceleration, real_t jump, real_t step, bool grounded, StepSupport &tread, Vector3 delta_velocity = Vector3(), bool apply_gravity = true) {
        const Vector3 before = body->get_velocity();
        Vector3 v = before.slide(up).move_toward(target.slide(up), acceleration * dt);
        if (grounded && jump > 0) {
            v += up * jump;
        } else {
            const real_t vertical = before.dot(up);
            if (!grounded || vertical > 0) v += up * vertical;
            if (apply_gravity) v += body->get_gravity() * dt;
        }
        // Apply impacts after steering so an idle input cannot cancel a small
        // impulse before the first sweep. A launch breaks stair support.
        v += delta_velocity;
        if (delta_velocity.dot(up) > 0) {
            tread = {};
            step = 0;
        }
        if (tread.active() && (step <= 0 || jump > 0 || !tread.follows(body, feet, up, v))) tread = {};
        if (!tread.active()) step_up(tread, body, feet, step, v, up, dt);
        if (tread.active()) v = v.slide(up);
        body->set_velocity(v);
        body->move_and_slide();
        if (body->is_on_floor() || body->is_on_wall()) tread = {};
        return v;
    }

    bool is_gravity_enabled() const { return gravity_enabled; }
    void set_gravity_enabled(bool value) { gravity_enabled=value; }
    real_t get_push_mass() const { return push_mass; }
    void set_push_mass(real_t kg) { if (Math::is_finite(kg) && kg >= 0) push_mass = kg; }
    bool is_supported() const { return is_on_floor() || support.active(); }
    Vector3 get_incoming_velocity() const { return incoming_velocity; }
    bool advance_motion(const Vector3 &target, real_t acceleration, real_t jump, real_t step) {
        auto *engine = Engine::get_singleton();
        if (!is_inside_tree() || !engine->is_in_physics_frame() || last_tick == engine->get_physics_frames() ||
                !target.is_finite() || !Math::is_finite(acceleration) || !Math::is_finite(jump) ||
                !Math::is_finite(step) || acceleration < 0 || jump < 0 || step < 0) return false;
        last_tick = engine->get_physics_frames();
        incoming_velocity = move_body(this, get_global_position(), target, get(SNAME("up_direction")),
                get_physics_process_delta_time(), acceleration, jump, step, is_supported(), support, Vector3(), gravity_enabled);
        const real_t speed = resolve_contacts(this, contact, incoming_velocity, push_mass);
        if (speed > 0) emit_signal(SNAME("contact_started"), speed, contact.point, contact.normal);
        return true;
    }
};
