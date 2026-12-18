extends Node

var items := []

func _ready():
    var stage := load("res://author.tscn").instantiate() as Node3D
    var world := stage.get_node("World") as GammaR4World
    var panel := world.get_node("Dialogue") as GammaDialogue
    world.take_input = false
    world.filesystem = OS.get_cmdline_user_args()[0]
    var service := world.get_node("Gameplay2") as GammaR4Gameplay
    service.item_given.connect(func(_t,s,id): items.append([s,id]))
    add_child(stage)
    var start := Time.get_ticks_msec()
    while Time.get_ticks_msec()-start<45000 and not panel.is_open():
        await get_tree().process_frame
    var ok := panel.choose(0)
    while Time.get_ticks_msec()-start<50000 and items.is_empty():
        await get_tree().process_frame
    ok = ok and not OS.has_feature("editor") and items.size()==1 and items[0][0]=="medkit" and items[0][1]>0
    world.shutdown()
    if ok:
        print("GRE PLAYER OK ",items)
    get_tree().quit(0 if ok else 3)
