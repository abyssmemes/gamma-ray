@tool
extends Node3D
class_name GammaSkeletalModel3D

## Reads local originals at the author's request. Generated resources belong
## to this instance. A packed scene needs no archive for its included clips.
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
var _missing:=PackedStringArray()

func _ready():
    if auto_start and not Engine.is_editor_hint() and not _model and (not visual.is_empty() or not model_file.is_empty()):
        load_model.call_deferred()

func _fail(reason:String) -> bool:
    failed.emit(reason)
    return false

func clear_model():
    if is_instance_valid(_model):_model.free()
    _model=null
    _skeleton=null
    _player=null
    _library=null
    _database=null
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

func load_model() -> bool:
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
    var source:=_motion(index)
    return source.clip_names() if source else PackedStringArray()

func release_bank(index:int):
    _banks.erase(index)

func load_selected_clip() -> bool:
    return select_clip(initial_clip,motion_bank,looping,play_on_load)

func select_clip(clip:String,index:int=0,repeat:bool=true,play:bool=true) -> bool:
    if not _library or clip.is_empty() or index<0 or index>=_references.size():return _fail("clip")
    var key:=str(index)+"_"+clip.to_lower().validate_node_name().replace("[","_").replace("]","_")
    if not _library.has_animation(key):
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
    if not _model:return null
    var scene:=PackedScene.new()
    return scene if scene.pack(_model)==OK else null

func play_motion(clip:String,bank:int) -> bool:
    if clip.is_empty():return load_selected_clip() if not initial_clip.is_empty() else false
    return select_clip(clip,bank,looping,true)
