@tool
extends EditorPlugin

func _enter_tree():
    check.call_deferred()

func check():
    for i in 16:
        await get_tree().process_frame
    if not await check_creation():
        push_error("Blueprint creation failed")
        get_tree().quit(4)
        return
    var dock := EditorInterface.get_dock_by_name("Блюпринты")
    var script := load("res://rules.torch") as Script
    if not dock or not script:
        push_error("Missing Orchestrator dock or script")
        get_tree().quit(2)
        return
    EditorInterface.edit_resource(script)
    dock.make_visible()
    for i in 35:
        await get_tree().process_frame
    var nodes := dock.find_children("*","GraphNode",true,false)
    var count := 0
    for node in nodes:
        if node.is_visible_in_tree():
            count += 1
    print("BLUEPRINT EDITOR visible nodes ",count)
    for panel in dock.find_children("*","GraphEdit",true,false):
        if panel.is_visible_in_tree():
            panel.zoom = clampf(panel.size.x/2110.0,0.35,1.0)
            panel.scroll_offset = Vector2(0,-maxf(0.0,(panel.size.y-820.0*panel.zoom)*0.4))
    for i in 4:
        await get_tree().process_frame
    if DisplayServer.get_name()!="headless":
        await RenderingServer.frame_post_draw
        get_viewport().get_texture().get_image().save_png("res://graph.png")
    get_tree().quit(0 if count==9 else 3)

# Isolated disposable project only. No author scenes are loaded.
func check_creation() -> bool:
    var factory = load("res://addons/gamma_core/blueprint_factory.gd")
    var scene := Node3D.new()
    scene.name = "Test"
    for pair in [["Weather",factory.Climate],["World",factory.R4],["Routes",factory.Routes]]:
        var host := Node3D.new()
        host.name = pair[0]
        host.set_script(pair[1])
        scene.add_child(host)
        host.owner = scene
    var inventory:=Node.new()
    inventory.name="Inventory"
    inventory.set_script(factory.Bag)
    scene.add_child(inventory)
    inventory.owner=scene
    var weapon:=Node.new()
    weapon.name="Weapon"
    weapon.set_script(factory.Weapon)
    scene.add_child(weapon)
    weapon.owner=scene
    var model:=Node3D.new()
    model.name="ActorModel"
    model.set_script(factory.Skeletal)
    scene.add_child(model)
    model.owner=scene
    var player:=GammaCharacterBody3D.new()
    player.name="Player"
    player.set_script(factory.Player)
    # Keep the controller out of the independent outpost trigger at the origin.
    player.position=Vector3(50,0,50)
    player.set("local_input",false)
    scene.add_child(player)
    player.owner=scene
    var packed := PackedScene.new()
    var err := packed.pack(scene)
    scene.free()
    if err!=OK or ResourceSaver.save(packed,"res://author.tscn")!=OK:
        return false
    EditorInterface.get_resource_filesystem().update_file("res://author.tscn")
    EditorInterface.open_scene_from_path("res://author.tscn")
    for i in 12:
        await get_tree().process_frame
    var root := EditorInterface.get_edited_scene_root()
    if not root or not root.has_node("Weather"):
        return false
    for host_name in ["Weather","World","Routes","Inventory","Player","Weapon","ActorModel"]:
        var selected := root.get_node(host_name)
        EditorInterface.inspect_object(selected)
        for i in 6:
            await get_tree().process_frame
        var actions := []
        for button in EditorInterface.get_inspector().find_children("*","Button",true,false):
            if button.text.begins_with("Блюпринт "):
                actions.append(button.text)
        print("ACTIONS ",host_name," ",actions)
        if actions.size()!={"Weather":2,"World":9,"Routes":1,"Inventory":1,"Player":1,"Weapon":1,"ActorModel":1}[host_name]:
            return false
    var h := get_undo_redo()
    var undo := h.get_history_undo_redo(h.get_object_history_id(root))
    for entry in [["Weather","Gamma Outpost"],["Weather","Gamma Atmosphere"],["World","Gamma Stalker"],["World","Gamma R4"],["World","Gamma Dialogue"],["World","Gamma Outpost"],["World","Gamma Rangers"],["World","Gamma Air"],["World","Gamma Optics"],["World","Gamma Simulation"],["World","Gamma Dynamics"],["Routes","Gamma Routes"],["Inventory","Gamma Inventory"],["Player","Gamma Player"],["Weapon","Gamma Weapon"],["ActorModel","Gamma Animation"]]:
        var host := root.get_node(entry[0])
        var count := host.get_child_count()
        var file := "res://attempt_%d_"%OS.get_process_id()+str(entry[0])+"_"+str(entry[1]).to_snake_case()+".torch"
        var g: Script = factory.create(host,entry[1],file,h)
        if not g or host.get_child_count()<=count:
            return false
        print("CREATED ",entry[1])
        if not undo.undo() or host.get_child_count()!=count or not undo.redo():
            return false
    EditorInterface.save_scene_as("res://author.tscn",false)
    var check_scene := ResourceLoader.load("res://author.tscn","",ResourceLoader.CACHE_MODE_IGNORE) as PackedScene
    var restored := check_scene.instantiate()
    var ok: bool = restored.has_node("ActorModel/GammaAnimationRules") and restored.has_node("Weapon/GammaWeaponRules") and restored.has_node("Player/GammaPlayerRules") and restored.has_node("Inventory/GammaInventoryRules") and restored.has_node("Routes/GammaRoutesRules") and restored.has_node("Weather/Trigger/Bounds") and restored.has_node("World/Stalker") and restored.has_node("World/Gameplay") and restored.has_node("World/Supply") and restored.has_node("World/PlayerLink") and restored.has_node("World/Dialogue") and restored.has_node("World/WorldSave") and restored.has_node("World/Rangers") and restored.has_node("World/Emitter") and restored.get_node("World/Emitter").get("air")==restored.get_node("World/Air")
    if ok:
        ok = restored.get_node("World/Dialogue").get("progress")==restored.get_node("World/WorldSave").get("progress")
    if ok:
        ok = restored.get_node("Weather/Progress").get("patrol")==restored.get_node("Weather/Patrol") and restored.get_node("World/Stalker").get("section")=="sim_default_stalker_1"
    if ok:
        for key in ["Stalker","Stalker2","Rangers"]:
            var link := restored.get_node("World/"+("CommanderLink" if key=="Rangers" else str(key).replace("Stalker","StalkerLink")))
            ok = ok and link.get("squad" if key=="Rangers" else "marker")==restored.get_node("World/"+key)
    restored.free()
    print("BLUEPRINT AUTHOR ",ok)
    return ok
