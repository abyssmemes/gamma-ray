func verify_undo():
    if FileAccess.file_exists(folder.path_join("check.exit")):
        get_tree().quit()
        return
    if not FileAccess.file_exists(folder.path_join("check.undo")):
        return
    DirAccess.remove_absolute(folder.path_join("check.undo"))
    var root := EditorInterface.get_edited_scene_root()
    var item = root.get_node("Zone_test_shelter")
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
    var done := FileAccess.open(folder.path_join("undo.ok"),FileAccess.WRITE)
    done.store_string("OK")
    done.close()
