#pragma once
#include "GammaFrame12.h"
#include "GammaNative12.h"
#include "scene/3d/mesh_instance_3d.h"
#include "scene/3d/skeleton_3d.h"
#include "scene/resources/3d/skin.h"

// The GRE animation mixer remains the owner of all poses. Transfer bind
// meshes once and send only a palette and the world transform per frame.
class GammaGreSkins {
    struct Link {
        ObjectID mesh, skeleton;
        Ref<Skin> skin;
        Vector<int> joints;
        int handle=-1;
        real_t radius=0;
        Vector3 center;
    };
    LocalVector<Link> links;
    static void pack(float *out,const Transform3D &matrix){
        for(int col=0;col<4;++col){
            for(int row=0;row<3;++row)out[col*4+row]=col==3?matrix.origin[row]:matrix.basis[row][col];
            out[col*4+3]=col==3?1:0;
        }
    }
public:
    void clear(){links.clear();}
    bool add(GammaNative12::World *world,MeshInstance3D *mesh,const Array &arrays,const PackedByteArray &rgba,Vector2i size){
        if(!mesh||!mesh->is_inside_world()||mesh->get_skin().is_null()||arrays.size()!=Mesh::ARRAY_MAX)return false;
        Skeleton3D *skeleton=Object::cast_to<Skeleton3D>(mesh->get_node_or_null(mesh->get_skeleton_path()));
        if(!skeleton||!skeleton->is_inside_world()||skeleton->get_world_3d()!=mesh->get_world_3d())return false;
        Link link;
        link.mesh=mesh->get_instance_id();
        link.skeleton=skeleton->get_instance_id();
        link.skin=mesh->get_skin();
        const int count=link.skin->get_bind_count();
        if(count<1||count>256)return false;
        for(int i=0;i<count;++i){
            auto name=link.skin->get_bind_name(i);
            int joint=name==StringName()?link.skin->get_bind_bone(i):skeleton->find_bone(name);
            if(joint<0||joint>=skeleton->get_bone_count())return false;
            link.joints.push_back(joint);
        }
        const PackedVector3Array positions=arrays[Mesh::ARRAY_VERTEX], normals=arrays[Mesh::ARRAY_NORMAL];
        const PackedVector2Array uv=arrays[Mesh::ARRAY_TEX_UV];
        const PackedInt32Array bones=arrays[Mesh::ARRAY_BONES],indices=arrays[Mesh::ARRAY_INDEX];
        const PackedFloat32Array weights=arrays[Mesh::ARRAY_WEIGHTS];
        const auto n=positions.size();
        if(n<3||n>65536||normals.size()!=n||uv.size()!=n||bones.size()!=n*4||weights.size()!=n*4||
                indices.is_empty()||indices.size()>2000000||indices.size()%3||rgba.size()>(64<<20))return false;
        LocalVector<GammaFrame12::SkinVertex> data;
        LocalVector<unsigned short> faces;
        data.resize(n);
        faces.resize(indices.size());
        AABB bounds(positions[0],Vector3());
        for(int i=0;i<n;++i){
            auto &v=data[i];
            const auto &p=positions[i],&normal=normals[i];
            if(!p.is_finite()||!normal.is_finite()||!uv[i].is_finite())return false;
            bounds.expand_to(p);
            v.bind={p.x,p.y,p.z,normal.x,normal.y,normal.z,uv[i].x,uv[i].y};
            float sum=0;
            for(int j=0;j<4;++j){
                const int k=i*4+j;
                if(bones[k]<0||bones[k]>=count||!Math::is_finite(weights[k])||weights[k]<0)return false;
                v.joints[j]=uint16_t(bones[k]);
                v.weights[j]=weights[k];
                sum+=weights[k];
            }
            if(Math::abs(sum-1.f)>.005f)return false;
            for(auto &weight:v.weights)weight/=sum;
        }
        for(int j=0;j<indices.size();++j){
            if(indices[j]<0||indices[j]>=n)return false;
            faces[j]=uint16_t(indices[j]);
        }
        link.handle=GammaNative12::add_skin(world,data.ptr(),n,faces.ptr(),faces.size(),rgba.ptr(),rgba.size(),size.x,size.y,count);
        if(link.handle<0)return false;
        link.center=bounds.get_center();
        link.radius=bounds.size.length();
        links.push_back(link);
        return true;
    }
    bool update(GammaNative12::World *world,const Transform3D &camera,float tangent,float aspect,float distance,
            const Transform3D *to_level=nullptr){
        float palette[256*16],model[16],bounds[4]{};
        Skeleton3D *previous=nullptr;
        const Skin *last_skin=nullptr;
        const auto view=camera.inverse();
        for(const Link &link:links){
            auto *node=Object::cast_to<MeshInstance3D>(ObjectDB::get_instance(link.mesh));
            auto *skeleton=Object::cast_to<Skeleton3D>(ObjectDB::get_instance(link.skeleton));
            bool show=node&&skeleton&&node->is_inside_world()&&skeleton->is_inside_world()&&
                    !node->is_queued_for_deletion()&&!skeleton->is_queued_for_deletion()&&node->is_visible_in_tree();
            if(show){
                Transform3D pose=node->get_global_transform_interpolated();
                // The game camera is evaluated later, inside the same tick.
                // Convert the model once, keeping the local palette in GRE axes.
                if(to_level)pose=(*to_level)*pose;
                const Vector3 center=pose.xform(link.center);
                const Vector3 p=view.xform(center);
                const Vector3 scale=pose.basis.get_scale().abs();
                const real_t r=link.radius*scale[scale.max_axis_index()];
                const real_t depth=-p.z;
                bounds[0]=center.x;bounds[1]=center.y;bounds[2]=center.z;bounds[3]=r;
                // For shared frames R4 culls against the current game view.
                show=to_level||(depth+r>0 && depth-r<distance && Math::abs(p.y)<(depth+r)*tangent+r &&
                        Math::abs(p.x)<(depth+r)*tangent*aspect+r);
                if(show){
                    if(!pose.is_finite()||node->get_skin()!=link.skin||link.skin->get_bind_count()!=link.joints.size())return false;
                    pack(model,pose);
                    if(previous!=skeleton||last_skin!=link.skin.ptr()){
                        for(int j=0;j<link.joints.size();++j){
                            if(link.joints[j]>=skeleton->get_bone_count())return false;
                            const Transform3D bind=skeleton->get_bone_global_pose(link.joints[j])*link.skin->get_bind_pose(j);
                            if(!bind.is_finite())return false;
                            pack(palette+j*16,bind);
                        }
                        previous=skeleton;
                        last_skin=link.skin.ptr();
                    }
                }
            }
            if(!GammaNative12::pose_skin(world,link.handle,show?model:nullptr,palette,link.joints.size(),bounds))return false;
        }
        return true;
    }
};
