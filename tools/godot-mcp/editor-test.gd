func verify_undo():
    if FileAccess.file_exists(folder.path_join("check.exit")):
        get_tree().quit()
        return
    if not FileAccess.file_exists(folder.path_join("check.undo")):
        return
    DirAccess.remove_absolute(folder.path_join("check.undo"))
    var root := EditorInterface.get_edited_scene_root()
    var item = Rules.survey(root).get_node("Zone_test_shelter")
    var undo := get_undo_redo()
    var history := undo.get_history_undo_redo(undo.get_object_history_id(root))
    assert(not item.connected)
    assert(history.undo())
    assert(item.connected)
    assert(history.redo())
    assert(not item.connected)
    refresh()
    assert(graph.is_node_connected("Inside",0,"Speed",0))
    disconnect_rule("Inside",0,"Speed",0)
    assert(not graph.is_node_connected("Inside",0,"Speed",0))
    assert(history.undo())
    refresh()
    assert(graph.is_node_connected("Inside",0,"Speed",0))
    # Exercise the controls, selection, undo and the very same curve used for the 3D ribbon.
    var road = Rules.survey(root).get_node("Road")
    road_controls.select_id("614")
    var old_hash: String = road.result.hash
    road_controls.x.value = -95.5
    assert(road.result.hash!=old_hash)
    assert(road.result.curve[614-348].x==-95.5)
    assert(history.undo() and road.result.hash==old_hash)
    assert(history.redo() and road.result.hash!=old_hash)
    assert(history.undo() and road.result.hash==old_hash)
    refresh()
    # The dock is hidden in a headless run, give it a real viewport extent.
    preview.size = Vector2(930,270)
    road_controls.view.item_selected.emit(1)
    assert(preview.profile)
    var press := InputEventMouseButton.new()
    press.button_index = MOUSE_BUTTON_LEFT
    press.pressed = true
    press.position = preview.project_knot(614,-94,47.2)
    preview._gui_input(press)
    assert(not preview.drag.is_empty())
    var cancel := InputEventKey.new()
    cancel.keycode = KEY_ESCAPE
    cancel.pressed = true
    preview._gui_input(cancel)
    assert(preview.drag.is_empty())
    road_controls.view.item_selected.emit(0)
    press.position = preview.project_knot(614,-94,47.2)
    preview._gui_input(press)
    press.pressed = false
    press.position.y -= 4
    preview._gui_input(press)
    assert(road.result.curve[614-348].x < -94,str([preview.size,preview.station]))
    assert(history.undo() and road.result.hash==old_hash)
    refresh()
    var dump := FileAccess.open(folder.path_join("curve.json"),FileAccess.WRITE)
    var samples := []
    for p in road.result.curve:
        samples.append([p.x,p.y])
    dump.store_string(JSON.stringify(samples))
    dump.close()
    road_controls.add.pressed.emit()
    assert(Rules.survey(root).get_node("Zone_zone_614").position==Vector3(-94,47.2,614))
    assert(history.undo())
    assert(not Rules.survey(root).has_node("Zone_zone_614"))
    refresh()
    var done := FileAccess.open(folder.path_join("undo.ok"),FileAccess.WRITE)
    done.store_string("OK")
    done.close()
