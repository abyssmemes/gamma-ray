#if RENDER==R_R4
#include <unordered_set>

namespace GammaModelAudit {
// Walk only template-owned children. Other hierarchies can contain links
// into the level visual table, which is already gone at this boundary.
struct Meshes {
    std::unordered_set<dxRender_Visual*> visited;
    std::unordered_set<ID3D11Buffer*> buffers;
    unsigned long long bytes=0;
    unsigned linked=0;
    void include(ID3D11Buffer* buffer){
        if(!buffer||!buffers.insert(buffer).second)return;
        D3D11_BUFFER_DESC desc{};
        buffer->GetDesc(&desc);
        bytes+=desc.ByteWidth;
    }
    void mesh(IRender_Mesh* part){
        if(!part)return;
        include(part->p_rm_Vertices);
        include(part->p_rm_Indices);
    }
    void visit(dxRender_Visual* visual){
        if(!visual||!visited.insert(visual).second)return;
        if(auto* geometry=dynamic_cast<Fvisual*>(visual)){
            mesh(geometry);
            mesh(geometry->m_fast);
        }
        if(auto* hierarchy=dynamic_cast<FHierrarhyVisual*>(visual)){
            if(hierarchy->bDontDelete){++linked;return;}
            for(auto* child:hierarchy->children)visit(child);
        }
    }
};
}

void CModelPool::auditMenu() const
{
    // With live roots first, the second pass adds only buffers exclusive
    // to zero-reference templates within this pool.
    GammaModelAudit::Meshes meshes;
    unsigned idle=0,invalid=0;
    unsigned long long refs=0,rigs=0,idleRigs=0;
    for(const auto& entry:Models){
        if(!entry.model){++invalid;continue;}
        refs+=entry.refs;
        if(auto* skeleton=PCKinematics(entry.model)){
            const auto size=skeleton->mem_usage(false);
            rigs+=size;
            if(!entry.refs)idleRigs+=size;
        }
        if(entry.refs)meshes.visit(entry.model);
        else ++idle;
    }
    const auto busyBytes=meshes.bytes;
    for(const auto& entry:Models)if(!entry.refs)meshes.visit(entry.model);
    std::unordered_set<dxRender_Visual*> unused;
    for(const auto& pair:Pool){
        const auto it=Registry.find(pair.second);
        if(!pair.second||it==Registry.end()||it->second!=pair.first||!unused.insert(pair.second).second)++invalid;
    }
    Msg("* Gamma models: bases %u idle %u refs %llu registered %zu pooled %zu queued %u invalid %u",
        Models.size(),idle,refs,Registry.size(),Pool.size(),ModelsToDelete.size(),invalid);
    Msg("* Gamma meshes: buffers %zu bytes %llu idle %llu rigs %llu idle_rigs %llu linked %u",
        meshes.buffers.size(),meshes.bytes,meshes.bytes-busyBytes,rigs,idleRigs,meshes.linked);
}
#endif
