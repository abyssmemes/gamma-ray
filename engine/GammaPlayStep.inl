// GRE owns the OS message queue, clock and lifetime. Yield only after
// on_idle has joined the secondary frame jobs. No gameplay runs between ticks.
if(auto *host=GammaPlayActive){
    host->owner=GetCurrentThreadId();
    bool closing=false;
    while(!host->exiting){
        host->residents=nullptr;host->script=nullptr;host->body=nullptr;host->dynamics=nullptr;host->entity=nullptr;
        host->controller=nullptr;host->rig=nullptr;
        if(!closing && host->stopping(host->self) && g_loading_events.empty()){
            closing=true;
            Engine.Event.Defer("KERNEL:disconnect");
            Engine.Event.Defer("KERNEL:quit");
        }
        on_idle();
        host->gameFrame=dwFrame;
        host->gameTime=dwTimeGlobal;
        if(!host->exiting&&!host->stopping(host->self))host->finishStep(host->self);
    }
    return;
}
