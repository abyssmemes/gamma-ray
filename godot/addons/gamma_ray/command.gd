extends SceneTree
const Rules = preload("res://addons/gamma_ray/rules.gd")
const Ops = preload("res://addons/gamma_ray/operations.gd")

func _initialize():
    run.call_deferred()

func run():
    var args := OS.get_cmdline_user_args()
    var cmd = JSON.parse_string(Marshalls.base64_to_utf8(args[0])) if args.size()==1 else null
    if not cmd is Dictionary:
        finish(Rules.invalid("Expected one JSON request"))
        return
    var packed: PackedScene = load(Rules.SCENE)
    if not packed:
        finish(Rules.invalid("Unable to load scene"))
        return
    var scene := packed.instantiate()
    root.add_child(scene)
    var result := Ops.perform(scene,cmd)
    if result.ok and cmd.op in ["set","waypoint","reimport","set_environment"] and result.get("changed",true):
        var next := PackedScene.new()
        var tmp := Rules.SCENE.get_basename() + ".tmp.tscn"
        if next.pack(scene)!=OK or ResourceSaver.save(next,tmp)!=OK or DirAccess.rename_absolute(ProjectSettings.globalize_path(tmp),ProjectSettings.globalize_path(Rules.SCENE))!=OK:
            result = Rules.invalid("Failed to save scene")
        else:
            result.saved = true
    scene.free()
    finish(result)

func finish(result: Dictionary):
    result.mode = "headless"
    print("GAMMA_RESULT ",JSON.stringify(result))
    quit(0 if result.ok else 1)
