void moving_objects::releaseLevelIndex()
{
    const size_t live=m_tree?m_tree->size():0;
    if(!live){
        xr_delete(m_tree);
        NEAREST_STATIC().swap(m_nearest_static);
        NEAREST_MOVING().swap(m_nearest_moving);
        NEAREST_MOVING().swap(m_collision_emitters);
        NEAREST_MOVING().swap(m_visited_emitters);
        COLLISIONS().swap(m_collisions);
        COLLISIONS().swap(m_previous_collisions);
        Spatials().swap(m_spatial_objects);
    }
    if(strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke"))
        Msg("* Gamma indices: moving live %zu retained %u",live,
            unsigned(m_tree||m_nearest_static.capacity()||m_nearest_moving.capacity()||
                m_collision_emitters.capacity()||m_visited_emitters.capacity()||m_collisions.capacity()||
                m_previous_collisions.capacity()||m_spatial_objects.capacity()));
}
