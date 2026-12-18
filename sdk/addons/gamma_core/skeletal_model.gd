@tool
extends Node3D
class_name GammaSkeletalModel3D

## Reads local originals at the author's request. Generated resources belong
## to this instance. A packed scene needs no archive for its included clips.
## A scene saved by this component takes precedence over the source archive.
@export var packed_model:PackedScene
@export_global_dir var archive_root:String
@export_file("*.ogf") var model_file:String
## Mesh path inside the mounted database. Accepts paths relative to meshes/.
@export var visual:String
@export var load_textures:=true
@export var auto_start:=true
@export_range(0,63,1) var motion_bank:=0
@export var initial_clip:String
@export var looping:=true
@export var play_on_load:=true
@export_tool_button("Load model") var load_action:=load_model
@export_tool_button("Load animation") var clip_action:=load_selected_clip
@export_tool_button("Clear preview") var clear_action:=clear_model
@export_group("Ragdoll")
## Optional condition. Its death signal starts physics on the next safe tick.
@export var death_source:GammaActorCondition
## Hide the direct parent character's collision layer while the rig is active.
@export var replace_character_layer:=true
@export_flags_3d_physics var ragdoll_layer:=4
@export_flags_3d_physics var ragdoll_mask:=1
signal ragdoll_changed(active:bool)
signal model_ready
signal clip_loaded(clip:String)
signal failed(reason:String)
var _database:RefCounted
var _model:Node3D
var _skeleton:Skeleton3D
var _player:AnimationPlayer
var _names:=PackedStringArray()
var _references:=PackedStringArray()
var _banks:Dictionary={}
var _embedded:=PackedByteArray()
var _folder:String
var _library:AnimationLibrary
var _packed:=false
var _missing:=PackedStringArray()

const PhysicsRig=preload("res://addons/gamma_core/skeletal_physics.gd")
var _rig:PhysicsRig

func _ready():
    set_physics_process(false)
    if not Engine.is_editor_hint() and death_source:
        death_source.died.connect(_on_death,CONNECT_DEFERRED)
    if auto_start and not Engine.is_editor_hint() and not _model and (packed_model or not visual.is_empty() or not model_file.is_empty()):
        load_model.call_deferred()

func _fail(reason:String) -> bool:
    failed.emit(reason)
    return false

func _exit_tree():
    _stop_physics()

func _stop_physics():
    if _rig:
        _rig.stop(_skeleton,_player)
        _rig=null
        set_physics_process(false)

func clear_model():
    _stop_physics()
    if is_instance_valid(_model):_model.free()
    _model=null
    _skeleton=null
    _player=null
    _library=null
    _database=null
    _packed=false
    _banks.clear()
    _references=PackedStringArray()
    _embedded=PackedByteArray()
    _names=PackedStringArray()
    _missing=PackedStringArray()

func get_skeleton() -> Skeleton3D:return _skeleton
func get_player() -> AnimationPlayer:return _player
func motion_references() -> PackedStringArray:return _references.duplicate()
func missing_textures() -> PackedStringArray:return _missing.duplicate()

static func _relative(path:String) -> String:
    var text:=path.strip_edges().replace("\\","/").to_lower()
    if text.is_empty() or text.is_absolute_path() or text.contains(":"):return ""
    for part in text.split("/"):
        if part in ["",".",".."]:return ""
    return text

static func _local(path:String) -> PackedByteArray:
    if not FileAccess.file_exists(path):return PackedByteArray()
    var file:=FileAccess.open(path,FileAccess.READ)
    if not file or file.get_length()>(128<<20):return PackedByteArray()
    return file.get_buffer(file.get_length())

func _resource(path:String) -> PackedByteArray:
    if _database:return _database.read_file(path,128<<20)
    return _local(_folder.path_join(path))

func load_packed(scene:PackedScene) -> bool:
    if not scene or not scene.can_instantiate():return _fail("packed")
    var instance:=scene.instantiate()
    if not instance:return _fail("packed")
    var rig:=instance.get_node_or_null("Skeleton3D") as Skeleton3D
    var player:=instance.get_node_or_null("AnimationPlayer") as AnimationPlayer
    if not instance is Node3D or not rig or not player or not player.has_animation_library("") or not rig.get_node_or_null("Skin") is MeshInstance3D:
        instance.free()
        return _fail("packed")
    # Do not change the loop mode on shared resources of another instance.
    var library:=AnimationLibrary.new()
    var original:=player.get_animation_library("")
    for key in original.get_animation_list():
        library.add_animation(key,original.get_animation(key).duplicate())
    player.remove_animation_library("")
    player.add_animation_library("",library)
    clear_model()
    _model=instance
    _skeleton=rig
    _player=player
    _library=library
    _packed=true
    _references=_model.get_meta(&"gamma_banks",PackedStringArray()).duplicate()
    add_child(_model)
    if not initial_clip.is_empty() and not load_selected_clip():return false
    model_ready.emit()
    return true

func load_model() -> bool:
    if packed_model:return load_packed(packed_model)
    if not model_file.is_empty():
        var directory:=model_file.get_base_dir()
        var marker:=directory.to_lower().rfind("/meshes")
        var folder:=directory.left(marker) if marker>=0 else directory
        return build(_local(model_file),null,folder)
    if not ClassDB.class_exists(&"GammaXRayDatabase"):return _fail("archive_platform")
    var db:RefCounted=ClassDB.instantiate(&"GammaXRayDatabase")
    if archive_root.is_empty() or not db.mount(archive_root):return _fail("database")
    return load_visual(db,visual)

func load_visual(database:RefCounted,path:String) -> bool:
    var relative:=_relative(path).trim_prefix("meshes/").trim_suffix(".ogf")
    if not database or relative.is_empty():return _fail("visual")
    return build(database.read_file("meshes/"+relative+".ogf",128<<20),database)

func load_section(database:RefCounted,settings:GammaSettings,section:String,first_person:bool=false) -> bool:
    if not settings:return false
    if first_person:
        var hud:=settings.get_text(section,"hud")
        if not hud.is_empty():section=hud
    return load_visual(database,settings.get_text(section,"item_visual" if first_person else "visual"))

func _material(surface:Dictionary,cache:Dictionary) -> StandardMaterial3D:
    var material:=StandardMaterial3D.new()
    var file:=_relative(surface.texture)
    material.resource_name=file.get_file()
    material.set_meta("gamma_shader",surface.shader)
    material.set_meta("gamma_texture",file)
    if load_textures and not file.is_empty():
        if not cache.has(file):
            var source:=_resource("textures/"+file.trim_suffix(".dds")+".dds")
            var image:=Image.new()
            if not source.is_empty() and image.load_dds_from_buffer(source)==OK:
                cache[file]=ImageTexture.create_from_image(image)
            else:
                _missing.append(file)
                cache[file]=null
        material.albedo_texture=cache[file]
    if "aref" in surface.shader or "atest" in surface.shader:
        material.transparency=BaseMaterial3D.TRANSPARENCY_ALPHA_SCISSOR
    return material

func build(bytes:PackedByteArray,database:RefCounted=null,folder:String="") -> bool:
    var data:=GammaSkeletonAsset.decode_model(bytes)
    if data.is_empty():return _fail("ogf")
    clear_model()
    _folder=folder
    _database=database
    _model=Node3D.new()
    _model.name="Model"
    _skeleton=Skeleton3D.new()
    _skeleton.name="Skeleton3D"
    _model.add_child(_skeleton)
    _skeleton.owner=_model
    for b in data.bones:
        _skeleton.add_bone(b.name)
        _names.append(b.name)
    for i in _names.size():
        var b:Dictionary=data.bones[i]
        _skeleton.set_bone_parent(i,b.parent)
        _skeleton.set_bone_rest(i,b.rest)
        _skeleton.set_bone_meta(i,&"gamma_joint",b)
    _skeleton.reset_bone_poses()
    var skin:=_skeleton.create_skin_from_rest_transforms()
    var mesh:=ArrayMesh.new()
    var cache:={}
    for part in data.surfaces:
        var index:=mesh.get_surface_count()
        mesh.add_surface_from_arrays(Mesh.PRIMITIVE_TRIANGLES,part.arrays)
        if mesh.get_surface_count()!=index+1:
            clear_model()
            return _fail("surface")
        mesh.surface_set_material(index,_material(part,cache))
    var instance:=MeshInstance3D.new()
    instance.name="Skin"
    instance.mesh=mesh
    instance.skin=skin
    instance.skeleton=NodePath("..")
    _skeleton.add_child(instance)
    instance.owner=_model
    _player=AnimationPlayer.new()
    _player.name="AnimationPlayer"
    _library=AnimationLibrary.new()
    _player.add_animation_library("",_library)
    _model.add_child(_player)
    _player.owner=_model
    _references=data.banks
    if data.embedded:
        _embedded=bytes
        _references.append("@embedded")
    _model.set_meta(&"gamma_banks",_references.duplicate())
    add_child(_model)
    if not initial_clip.is_empty() and not load_selected_clip():return false
    model_ready.emit()
    return true

func _motion(index:int) -> GammaSkeletonAsset:
    if index<0 or index>=_references.size():return null
    if _banks.has(index):return _banks[index]
    var file:=_references[index]
    var bytes:=_embedded if file=="@embedded" else PackedByteArray()
    if file!="@embedded":
        var relative:=_relative(file).trim_prefix("meshes/").trim_suffix(".omf")
        if relative.is_empty():return null
        bytes=_resource("meshes/"+relative+".omf")
    var bank:=GammaSkeletonAsset.new()
    if not bank.open_motions(bytes,_names):return null
    _banks[index]=bank
    return bank

func available_clips(index:int=0) -> PackedStringArray:
    if _packed:
        var result:=PackedStringArray()
        for key in _library.get_animation_list():
            if String(key).begins_with(str(index)+"_"):
                result.append(_library.get_animation(key).get_meta(&"gamma_clip",""))
        return result
    var source:=_motion(index)
    return source.clip_names() if source else PackedStringArray()

func release_bank(index:int):
    _banks.erase(index)

func load_selected_clip() -> bool:
    return select_clip(initial_clip,motion_bank,looping,play_on_load)

func select_clip(clip:String,index:int=0,repeat:bool=true,play:bool=true) -> bool:
    if (_rig and play) or not _library or clip.is_empty() or index<0 or (not _packed and index>=_references.size()):return _fail("clip")
    var key:=str(index)+"_"+clip.to_lower().validate_node_name().replace("[","_").replace("]","_")
    if not _library.has_animation(key):
        if _packed:return _fail("clip")
        var bank:=_motion(index)
        if not bank:return _fail("bank")
        var animation:=bank.animation(clip)
        if not animation:return _fail("animation")
        animation.set_meta("gamma_clip",clip.to_lower())
        if _library.add_animation(key,animation)!=OK:return _fail("library")
        clip_loaded.emit(key)
    if not _library or not _library.has_animation(key):return false
    var resource:=_library.get_animation(key)
    if resource.get_meta("gamma_clip")!=clip.to_lower():return _fail("clip_name")
    resource.loop_mode=Animation.LOOP_LINEAR if repeat else Animation.LOOP_NONE
    if play:
        _player.play(key)
        _player.seek(0,true)
    return true

func pack_model() -> PackedScene:
    if not _model or _rig:return null
    var scene:=PackedScene.new()
    return scene if scene.pack(_model)==OK else null

func play_motion(clip:String,bank:int) -> bool:
    if clip.is_empty():return load_selected_clip() if not initial_clip.is_empty() else false
    return select_clip(clip,bank,looping,true)

func _on_death():
    if not is_inside_tree() or not death_source or death_source.health>0 or _rig:return
    var character:=get_parent() as CharacterBody3D
    set_ragdoll(true,character.velocity if character else Vector3.ZERO)

func ragdoll_active() -> bool:return _rig!=null

func set_ragdoll(enabled:bool,velocity:Vector3=Vector3.ZERO) -> bool:
    if enabled==ragdoll_active():return true
    if enabled:
        if Engine.is_editor_hint() or not _skeleton or not _player:return false
        var next:=PhysicsRig.new()
        var controller:=get_parent() as CharacterBody3D if replace_character_layer else null
        if not next.start(_skeleton,_player,velocity,ragdoll_layer,ragdoll_mask,controller):return _fail("ragdoll")
        _rig=next
        set_physics_process(true)
    else:
        _stop_physics()
    ragdoll_changed.emit(enabled)
    return true

func bone_body(bone:String) -> RigidBody3D:
    if not _rig:return null
    return _rig.bodies.get(_skeleton.find_bone(bone)) as RigidBody3D

func bone_joint(bone:String) -> Joint3D:
    if not _rig:return null
    return _rig.joints.get(_skeleton.find_bone(bone)) as Joint3D

func push_bone(bone:String,impulse:Vector3) -> bool:
    var body:=bone_body(bone)
    if not body or not impulse.is_finite():return false
    body.apply_central_impulse(impulse)
    return true

func _physics_process(_delta:float):
    if _rig and not _rig.sync(_skeleton):set_ragdoll(false)
