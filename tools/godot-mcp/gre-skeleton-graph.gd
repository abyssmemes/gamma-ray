extends SceneTree

func _initialize():
    for i in Engine.get_script_language_count():
        var lang:=Engine.get_script_language(i)
        if not lang.has_method("get_blueprint_templates"):continue
        for template in lang.get_blueprint_templates("Node"):
            if template.name!="Gamma Animation":continue
            var text:String=template.content.replace('"dv": ""','"dv": "norm_walk_fwd_1"')
            var graph:Script=lang.make_blueprint(text,"Rules","Node")
            if graph and ResourceSaver.save(graph,"res://motion.torch")==OK:
                quit(0)
                return
    quit(2)
