extends SceneTree

func _initialize():
    var saved:=0
    for i in Engine.get_script_language_count():
        var lang:=Engine.get_script_language(i)
        if not lang.has_method("get_blueprint_templates"):continue
        for template in lang.get_blueprint_templates("Node"):
            if template.name=="Gamma Weapon":
                var setup:String=template.content.replace('"dv": -1','"dv": 2').replace('"dv": 0','"dv": 1')
                var weapon_graph:Script=lang.make_blueprint(setup,"Rules","Node")
                if weapon_graph and ResourceSaver.save(weapon_graph,"res://weapon.torch")==OK:saved+=1
            if template.name=="Gamma Player":
                var controls:String=template.content.replace('"dv": -1.0','"dv": 0.7')
                var player_graph:Script=lang.make_blueprint(controls,"Rules","Node")
                if player_graph and ResourceSaver.save(player_graph,"res://player.torch")==OK:saved+=1
            if template.name=="Gamma Inventory":
                var starter:String=template.content.replace('"dv": ""','"dv": "bandage"')
                var item_graph:Script=lang.make_blueprint(starter,"Rules","Node")
                if item_graph and ResourceSaver.save(item_graph,"res://inventory.torch")==OK:saved+=1
            if template.name!="Gamma Routes":continue
            var body:String=template.content
            for pin in ["id","destination"]:
                var old:String='{"pin_name": &"'+pin+'", "type": 2, "flags": 2, "dv": -1}'
                var value:=982 if pin=="id" else 868
                body=body.replace(old,old.replace("-1",str(value)))
            var graph:Script=lang.make_blueprint(body,"Rules","Node")
            if graph and ResourceSaver.save(graph,"res://routes.torch")==OK:
                print("ROUTE TEMPLATE SAVED")
                saved+=1
    quit(0 if saved==4 else 2)
