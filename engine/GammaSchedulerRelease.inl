// Called on the main thread after persistent effects and HUD shutdown.
// The menu does not run Update(). Apply the pending registry operations
// here, without advancing time or invoking a scheduled object's update.
void CSheduler::finishLevel(bool audit)
{
    if(m_processing_now||m_current_step_obj||!ItemsProcessed.empty()){
        if(audit)Msg("! Gamma scheduler: active update at disconnect");
        return;
    }
    const auto bytes=[this](){
        return (Items.capacity()+ItemsRT.capacity()+ItemsProcessed.capacity())*sizeof(Item)
            +Registration.capacity()*sizeof(ItemReg);
    };
    const size_t before=bytes();
    const unsigned pending=Registration.size();
    internal_Registration();

    // A deferred unregister nulls Object. Releasing a wholly inactive heap
    // also releases its shared names. Keep live queues in their original order.
    unsigned live=0;
    for(const auto& item:Items)if(item.Object)++live;
    const unsigned cancelled=Items.size()-live;
    if(!live)xr_vector<Item>().swap(Items);
    if(ItemsRT.empty())xr_vector<Item>().swap(ItemsRT);
    xr_vector<Item>().swap(ItemsProcessed);
    if(Registration.empty())xr_vector<ItemReg>().swap(Registration);

    if(audit)Msg("* Gamma scheduler: pending %u cancelled %u regular %u realtime %u left %u before %zu after %zu",
        pending,cancelled,live,ItemsRT.size(),Registration.size(),before,bytes());
}
