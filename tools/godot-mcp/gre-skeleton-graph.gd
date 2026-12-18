extends SceneTree

func _initialize():
    for i in Engine.get_script_language_count():
        var lang:=Engine.get_script_language(i)
        if not lang.has_method("get_blueprint_templates"):continue
        for template in lang.get_blueprint_templates("Node"):
            if template.name!="Gamma Animation":continue
            var text:String=template.content.replace('"dv": ""','"dv": "norm_walk_fwd_1"')
            var graph:Script=lang.make_blueprint(text,"Rules","Node")
            if not graph or ResourceSaver.save(graph,"res://motion.torch")!=OK:break
            if not text.contains('&"set_ragdoll"'):break
            text=text.replace('"dv": false','"dv": true').replace("Vector3(0, 0, 0)","Vector3(1.5, 0, 0)")
            var active:Script=lang.make_blueprint(text,"Fall","Node")
            if active and ResourceSaver.save(active,"res://fall.torch")==OK:
                quit(0)
                return
    quit(2)
