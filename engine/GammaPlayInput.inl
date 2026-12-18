// Input arrives from GRE's viewport. Respect the active X-Ray receiver
// (menus, inventory, dialogs and actor) and release keys on focus loss.
if(GammaPlayActive){
    if(cbStack.empty())return;
    GammaPlay::Input in{};
    GammaPlayActive->input(GammaPlayActive->self,&in);
    for(int k=1;k<COUNT_KB_BUTTONS;k++){
        const bool was=KBState[k]!=0,down=in.keys[k]!=0;
        KBState[k]=down?0x80:0;
        if(down&&!was)cbStack.back()->IR_OnKeyboardPress(k);
        if(!down&&was)cbStack.back()->IR_OnKeyboardRelease(k);
        if(down&&was)cbStack.back()->IR_OnKeyboardHold(k);
    }
    for(int b=0;b<3;b++){
        const bool was=mouseState[b]!=0,down=(in.buttons&(1u<<b))!=0;
        mouseState[b]=down;
        if(down&&!was)cbStack.back()->IR_OnMousePress(b);
        if(!down&&was)cbStack.back()->IR_OnMouseRelease(b);
        if(down&&was)cbStack.back()->IR_OnMouseHold(b);
    }
    if(in.dx||in.dy)cbStack.back()->IR_OnMouseMove(in.dx,in.dy);
    if(in.wheel)cbStack.back()->IR_OnMouseWheel(in.wheel);
    return;
}
