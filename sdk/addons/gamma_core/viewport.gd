@tool
extends RefCounted

const Model = preload("res://addons/gamma_core/environment.gd")
const World = preload("res://addons/gamma_core/horizon_world.gd")
const RENDERER := "res://native/GammaStudio.exe"
var anchor: Node3D
var assets := PackedStringArray()
var scene_id := 0
var next_world := 0
enum { NATIVE, UNSHADED, LIGHTING, HORIZON }
const SIZE := Vector2i(1280,720)
var menu := OptionButton.new()
var camera_menu := MenuButton.new()
var cameras: Array[Node3D] = []
var shot: Node3D
var layer: CanvasLayer
var picture: TextureRect
var surface: MeshInstance3D
var image: ImageTexture
var viewport: SubViewport
var previous := -1
var suspended := false
var session := 0
var runtime: RefCounted
var pid := -1
var revision := ""
var video := PackedByteArray()
var last_frame := 0
var next_check := 0
var frames := 0
var directory := "viewport-"+str(OS.get_process_id())
var destination := ""

func world_anchor(root: Node3D) -> Node3D:
    if root is World:
        return root
    for child in root.get_tree().get_nodes_in_group(&"_gamma_worlds"):
        if child is World and child.owner==root:
            return child
    return null

func files(world: Node3D) -> PackedStringArray:
    return world.package_files()

func output_dir() -> String:
    return "user://horizon"

func prepare(_path: String) -> Dictionary:
    return {"ok":true}

func renderer() -> String:
    return RENDERER

func setup():
    for label in ["Godot","Без освещения","Без текстур","Horizon"]:
        menu.add_item(label)
    menu.fit_to_longest_item = false
    menu.select(HORIZON if OS.get_cmdline_user_args().has("--gamma-horizon") else NATIVE)
    menu.item_selected.connect(func(_index: int): stop())
    camera_menu.visible = false
    camera_menu.text = "Камера"
    camera_menu.get_popup().about_to_popup.connect(list_cameras)
    camera_menu.get_popup().id_pressed.connect(select_camera)

func phantom(node: Node3D) -> bool:
    return node.has_method("get_transform_output") and node.has_method("get_camera_3d_resource")

func perspective(node: Node3D) -> bool:
    if node is Camera3D:
        return node.projection==Camera3D.PROJECTION_PERSPECTIVE
    if not phantom(node):
        return false
    var optics: Resource = node.call("get_camera_3d_resource")
    return not optics or optics.projection==Camera3D.PROJECTION_PERSPECTIVE

func list_cameras():
    var popup := camera_menu.get_popup()
    popup.clear()
    popup.add_radio_check_item("Камера редактора",0)
    popup.set_item_checked(0,not is_instance_valid(shot))
    cameras.clear()
    var root := EditorInterface.get_edited_scene_root()
    if not root is Node3D:
        return
    var nodes := root.find_children("*","Node3D",true,true)
    nodes.push_front(root)
    for node in nodes:
        if node is Camera3D or phantom(node):
            cameras.append(node)
            var id := cameras.size()
            popup.add_radio_check_item(str(node.name),id)
            popup.set_item_checked(id,node==shot)
            popup.set_item_disabled(id,not perspective(node))

func select_camera(id: int):
    shot = cameras[id-1] if id>0 and id<=cameras.size() else null

func shot_lens(optics: Object) -> float:
    # Scene shots retain the renderer's 16:9 gate even in narrow editor panes.
    var lens := tan(deg_to_rad(float(optics.fov) if optics else 75.0)*0.5)
    if optics and optics.keep_aspect==Camera3D.KEEP_WIDTH:
        lens *= float(SIZE.y)/SIZE.x
    return lens

func stop():
    if runtime:
        runtime.stop()
        runtime = null
    elif session and not ClassDB.class_exists("GammaWorldRuntime"):
        ClassDB.class_call_static("GammaRuntime","view_exchange",PackedByteArray())
    session = 0
    pid = -1
    revision = ""
    frames = 0
    clear_picture()
    if previous!=-1 and is_instance_valid(viewport):
        viewport.debug_draw = previous
    previous = -1

func clear_picture():
    image = null
    if is_instance_valid(surface):
        surface.hide()
        surface.queue_free()
    surface = null
    if is_instance_valid(layer):
        layer.hide()
        layer.queue_free()
    layer = null
    if suspended and is_instance_valid(viewport):
        viewport.disable_3d = false
    suspended = false

func fail(reason: String):
    var sink := FileAccess.open("user://gamma-viewport.log",FileAccess.WRITE)
    if sink:
        sink.store_line(reason)
        sink.close()
    stop()
    menu.select(NATIVE)

func request(root: Node3D, camera: Camera3D) -> PackedByteArray:
    var survey := anchor
    if not survey:
        return PackedByteArray()
    var pose: Transform3D
    var lens: float
    if not is_instance_valid(shot) or (shot!=root and not root.is_ancestor_of(shot)) or not perspective(shot):
        shot = null
    if shot is Camera3D:
        pose = shot.get_camera_transform()
        lens = shot_lens(shot)
    elif shot:
        pose = shot.call("get_transform_output")
        if shot.has_method("get_follow_mode") and shot.has_method("get_look_at_mode") and shot.call("get_follow_mode")==0 and shot.call("get_look_at_mode")==0:
            pose = shot.global_transform
        lens = shot_lens(shot.call("get_camera_3d_resource"))
    else:
        if camera.projection!=Camera3D.PROJECTION_PERSPECTIVE:
            return PackedByteArray()
        pose = camera.get_camera_transform()
        var proj := camera.get_camera_projection()
        lens = maxf(1.0/absf(proj.y.y),float(SIZE.y)/SIZE.x/absf(proj.x.x))
    return World.camera_request(survey,pose,lens,session)

func configure(root: Node, now: int) -> bool:
    next_check = now+250
    if not Model.initialize() or (not ClassDB.class_exists("GammaWorldRuntime") and not ClassDB.class_has_method("GammaRuntime","view_exchange")):
        fail("GammaRuntime view_exchange unavailable")
        return false
    var info := Model.inspect(root)
    if not info.ok:
        fail(info.error)
        return false
    if info.revision==revision:
        return true
    var settings := Model.bytes(info.values,"video")
    if session and settings!=video:
        stop()
    var result := Model.publish(info,directory,output_dir())
    if not result.ok:
        fail(result.error)
        return false
    if not session:
        destination = result.directory
        var geometry := prepare(destination)
        if not geometry.ok:
            fail(geometry.error)
            return false
        session = randi_range(1,2147483646)
        last_frame = Time.get_ticks_msec()
    video = settings
    revision = info.revision
    return true

func present(data: PackedByteArray):
    var frame := Image.create_from_data(SIZE.x,SIZE.y,false,Image.FORMAT_RGBA8,data)
    if not image:
        image = ImageTexture.create_from_image(frame)
        layer = CanvasLayer.new()
        layer.layer = 1
        viewport.add_child(layer,false,Node.INTERNAL_MODE_BACK)
        picture = TextureRect.new()
        picture.mouse_filter = Control.MOUSE_FILTER_IGNORE
        picture.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
        layer.add_child(picture)
        picture.set_anchors_and_offsets_preset(Control.PRESET_FULL_RECT)
        picture.texture = image
        suspended = not viewport.disable_3d
        if suspended:
            viewport.disable_3d = true
    else:
        image.update(frame)
    picture.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED if is_instance_valid(shot) else TextureRect.STRETCH_KEEP_ASPECT_COVERED
    frames += 1
    last_frame = Time.get_ticks_msec()

func tick(root: Node, in_3d: bool):
    var available := in_3d and root is Node3D and DisplayServer.get_name()!="headless"
    menu.visible = available
    var id := root.get_instance_id() if available else 0
    var stamp := Time.get_ticks_msec()
    if id!=scene_id or stamp>=next_world:
        next_world = stamp+300
        var found := world_anchor(root) if available else null
        var paths := files(found) if found else PackedStringArray()
        if session and (id!=scene_id or paths!=assets or found!=anchor):
            stop()
        anchor = found
        scene_id = id
        assets = paths
    var supported := available and is_instance_valid(anchor) and assets.size()==2
    camera_menu.visible = supported and menu.selected==HORIZON
    if menu.is_item_disabled(HORIZON)!=(not supported):
        menu.set_item_disabled(HORIZON,not supported)
    if available and not supported and menu.selected==HORIZON:
        menu.select(NATIVE)
    if not available or menu.selected==NATIVE:
        if session or previous!=-1:
            stop()
        return
    var view := EditorInterface.get_editor_viewport_3d(0)
    if viewport!=view:
        stop()
        viewport = view
    if not is_instance_valid(viewport):
        return
    if menu.selected!=HORIZON:
        if previous==-1:
            previous = viewport.debug_draw
        viewport.debug_draw = Viewport.DEBUG_DRAW_UNSHADED if menu.selected==UNSHADED else Viewport.DEBUG_DRAW_LIGHTING
        return
    var camera := viewport.get_camera_3d()
    if not camera or (not is_instance_valid(shot) and camera.projection!=Camera3D.PROJECTION_PERSPECTIVE):
        if session:
            stop()
        if camera:
            menu.select(NATIVE)
        return
    var now := Time.get_ticks_msec()
    if (not session or now>=next_check) and not configure(root,now):
        return
    var pose := request(root,camera)
    if pose.is_empty():
        fail("Horizon camera outside supported region")
        return
    if ClassDB.class_exists("GammaWorldRuntime"):
        if not runtime:
            runtime = ClassDB.instantiate("GammaWorldRuntime")
            var models := "" if assets[0]=="-" else assets[0]
            if not runtime.start(destination,models,assets[1],pose):
                fail("Horizon native view could not start")
                return
        # A fixed shot uses a different projection from the editor camera.
        # Composite only when both renderers share the free camera.
        if not is_instance_valid(shot):
            var planes: Dictionary = runtime.exchange_layers(pose)
            if not planes.is_empty():
                if is_instance_valid(layer):
                    clear_picture()
                surface = World.present_layers(viewport,surface,planes)
                image = surface.get_meta(&"gamma_color")
                frames += 1
                last_frame = now
        else:
            var rgba: PackedByteArray = runtime.exchange(pose)
            if rgba.size()==SIZE.x*SIZE.y*4:
                if is_instance_valid(surface):
                    clear_picture()
                present(rgba)
        if not runtime.active() or now-last_frame>(30000 if frames else 240000):
            fail("Native view stopped. See horizon-error.log")
        return
    var data: PackedByteArray = ClassDB.class_call_static("GammaRuntime","view_exchange",pose)
    if pid<0:
        var exe := ProjectSettings.globalize_path(renderer()).simplify_path()
        var path := destination
        var args := PackedStringArray(["--studio-view",path,str(OS.get_process_id()),str(session)])
        if not assets[0].is_empty():
            args.append_array(assets)
        pid = OS.create_process(exe,args) if FileAccess.file_exists(exe) else -1
        if pid<=0:
            fail("Horizon viewport launch failed")
    elif data.size()==SIZE.x*SIZE.y*4:
        present(data)
    # A cold shader cache may take minutes. Keep the native viewport interactive.
    elif now-last_frame>(30000 if frames else 240000) or (now-last_frame>500 and not OS.is_process_running(pid)):
        fail("Horizon viewport stopped. See horizon-error.log")
