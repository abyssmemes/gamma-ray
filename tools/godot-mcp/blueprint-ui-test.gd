@tool
extends EditorPlugin

func _enter_tree():
    check.call_deferred()

func check():
    for i in 16:
        await get_tree().process_frame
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
