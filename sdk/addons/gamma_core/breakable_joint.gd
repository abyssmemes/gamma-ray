extends Node
class_name GammaBreakableJoint3D

## Attach to a Joint3D authored in GRE. For adopted X-Ray skeletons use the
## original break limits and GammaR4World.rig_fractured instead.
@export var joint: Joint3D
@export_range(0,1000000,1,"or_greater","suffix:N") var break_force := 0.0
@export_range(0,1000000,1,"or_greater","suffix:N·m") var break_torque := 0.0
@export_range(1,120,1) var consecutive_ticks := 1
@export var enabled := true

signal broken(force:float, torque:float)
signal restored

var _ticks := 0
var _broken := false
var _last_load := Vector2.ZERO
var _detached: WeakRef
var _a: NodePath
var _b: NodePath
var _body_a: WeakRef
var _body_b: WeakRef

func _ready():
    if not joint:joint=get_parent() as Joint3D

func is_broken() -> bool:
    return _broken

func current_load() -> Vector2:
    return _last_load

func set_limits(force:float, torque:float, ticks:int=1) -> bool:
    if not is_finite(force) or not is_finite(torque) or force<0 or torque<0 or ticks<1 or ticks>120:
        return false
    break_force=force
    break_torque=torque
    consecutive_ticks=ticks
    _ticks=0
    return true

func _physics_process(_delta:float):
    if _broken or not enabled or not is_instance_valid(joint) or not joint.is_inside_tree():
        _ticks=0
        return
    var load_now:=GammaR4Runtime.joint_load(joint)
    if not load_now.is_finite() or load_now.x<0:
        _ticks=0
        return
    _last_load=load_now
    var exceeded:bool=(break_force>0 and load_now.x>break_force) or (break_torque>0 and load_now.y>break_torque)
    _ticks=_ticks+1 if exceeded else 0
    if _ticks>=consecutive_ticks:break_joint()

func break_joint() -> bool:
    if _broken or not is_instance_valid(joint) or not joint.is_inside_tree():return false
    _a=joint.node_a
    _b=joint.node_b
    if _a.is_empty() and _b.is_empty():return false
    var a:=joint.get_node_or_null(_a) if not _a.is_empty() else null
    var b:=joint.get_node_or_null(_b) if not _b.is_empty() else null
    if (not _a.is_empty() and not a) or (not _b.is_empty() and not b):return false
    _body_a=weakref(a) if a else null
    _body_b=weakref(b) if b else null
    _detached=weakref(joint)
    _broken=true
    joint.node_a=NodePath()
    joint.node_b=NodePath()
    for part in [a,b]:
        if part is RigidBody3D:part.sleeping=false
    broken.emit(_last_load.x,_last_load.y)
    return true

func restore_joint() -> bool:
    if not _broken or not is_instance_valid(joint) or not joint.is_inside_tree() or joint!=_detached.get_ref():
        return false
    if not joint.node_a.is_empty() or not joint.node_b.is_empty():return false
    if _body_a and (not _body_a.get_ref() or _body_a.get_ref()!=joint.get_node_or_null(_a)):return false
    if _body_b and (not _body_b.get_ref() or _body_b.get_ref()!=joint.get_node_or_null(_b)):return false
    joint.node_a=_a
    joint.node_b=_b
    _ticks=0
    _last_load=Vector2.ZERO
    _broken=false
    restored.emit()
    return true
