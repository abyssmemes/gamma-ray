// Called while the old level graph is still present, after the game
// objects have been removed. The manager itself lives across worlds.
void CCoverManager::releaseLevelIndex()
{
    const size_t points=m_covers?m_covers->size():0;
    clear();
    const size_t scratch=m_nearest.capacity()*sizeof(CCoverPoint*);
    xr_delete(m_covers);
    PointVector().swap(m_nearest);
    SmartCovers().swap(m_smart_covers);
    xr_vector<bool>().swap(m_temp);
    m_smart_covers_actual=false;
    if(strstr(Core.Params,"-gamma_cycles ")&&strstr(Core.Params,"-gamma_smoke"))
        Msg("* Gamma indices: cover points %zu scratch %zu retained %u",points,scratch,
            unsigned(m_covers||m_smart_covers_storage||m_nearest.capacity()||m_temp.capacity()||m_smart_covers.capacity()));
}
