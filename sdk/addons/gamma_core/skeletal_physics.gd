extends RefCounted

# The top-level holder keeps bodies independent of the animated transform.
# Only the roots of compounds drive the pose. Rigid children keep their local pose.
var holder:Node3D
var bodies:Dictionary={}
var joints:Dictionary={}
var _roots:Dictionary={}
var _before:Array[Transform3D]=[]
var _order:=PackedInt32Array()
var _active:=false
var _anchor:RigidBody3D
var _origin:Vector3
var _local:Transform3D
var _controller:CharacterBody3D
var _layer:int

static func _shape(b:Dictionary) -> CollisionShape3D:
    var offset:=Transform3D.IDENTITY
    var resource:Shape3D
    match b.shape:
        1:
            if b.size[b.size.min_axis_index()]<=0:return null
            offset=b.offset
            if absf(offset.basis.determinant())<.00001:return null
            offset.basis=offset.basis.orthonormalized()
            var box:=BoxShape3D.new()
            box.size=b.size
            resource=box
        2:
            if b.radius<=0:return null
            var ball:=SphereShape3D.new()
            ball.radius=b.radius
            resource=ball
            offset.origin=b.center
        3:
            if b.radius<=0 or b.height<=0 or b.axis.is_zero_approx():return null
            var cylinder:=CylinderShape3D.new()
            cylinder.radius=b.radius
            cylinder.height=b.height
            resource=cylinder
            offset=Transform3D(Basis(Quaternion(Vector3.UP,b.axis.normalized())),b.center)
        _:return null
    var part:=CollisionShape3D.new()
    part.shape=resource
    part.transform=offset
    part.set_meta(&"gamma_bone",b.name)
    part.set_meta(&"gamma_material",b.material)
    return part

static func _joint(b:Dictionary) -> Joint3D:
    if b.joint==1:return PinJoint3D.new()
    var joint:=Generic6DOFJoint3D.new()
    var limits:PackedFloat32Array=b.limits
    for axis in 3:
        var linear:bool=b.joint==5 and axis==0
        var slot:=4 if linear else axis*4
        var lo:=limits[slot]
        var hi:=limits[slot+1]
        # OGF stores negated, exchanged ODE endpoints. Mirroring Z reverses X and Y angles.
        if axis==2:
            lo=-limits[slot+1]
            hi=-limits[slot]
        if b.joint==5 and not linear:
            lo=0
            hi=0
        var suffix:=["x","y","z"][axis] as String
        joint.set("linear_limit_"+suffix+"/enabled",true)
        joint.set("linear_limit_"+suffix+"/lower_distance",limits[0] if linear else 0.0)
        joint.set("linear_limit_"+suffix+"/upper_distance",limits[1] if linear else 0.0)
        joint.set("angular_limit_"+suffix+"/enabled",hi-lo<TAU-.0001)
        joint.set("angular_limit_"+suffix+"/lower_angle",clampf(lo,-PI,PI))
        joint.set("angular_limit_"+suffix+"/upper_angle",clampf(hi,-PI,PI))
    if b.joint==5:joint.set_meta(&"gamma_guide",true)
    return joint

func _build(skel:Skeleton3D,layer:int,mask:int) -> bool:
    var ancestor:Dictionary={}
    var parent:Dictionary={}
    _order=skel.get_parentless_bones()
    _before.resize(skel.get_bone_count())
    # Breadth-first order also handles files with children ordered before parents.
    var cursor:=0
    while cursor<_order.size():
        var i:=_order[cursor]
        cursor+=1
        _order.append_array(skel.get_bone_children(i))
        _before[i]=skel.get_bone_pose(i)
        var upstream:int=ancestor.get(skel.get_bone_parent(i),-1)
        ancestor[i]=upstream
        if not skel.has_bone_meta(i,&"gamma_joint"):continue
        var b:Dictionary=skel.get_bone_meta(i,&"gamma_joint")
        if b.shape==0 or (int(b.flags)&4)!=0:continue
        if b.joint not in [0,1,2,4,5] or b.mass<0 or b.limits.size()!=12:return false
        var part:=_shape(b)
        if not part:return false
        var key:=upstream
        if upstream<0 or b.joint!=0:
            key=i
            var body:=RigidBody3D.new()
            body.name="Bone_%d"%i
            body.collision_layer=layer
            body.collision_mask=mask
            body.center_of_mass_mode=RigidBody3D.CENTER_OF_MASS_MODE_CUSTOM
            body.transform=skel.get_bone_global_rest(i)
            holder.add_child(body)
            _roots[i]=body
            if upstream>=0 and b.joint!=4:parent[i]=upstream
        ancestor[i]=key
        var root:RigidBody3D=_roots[key]
        var relative:=skel.get_bone_global_pose(key).affine_inverse()*skel.get_bone_global_pose(i)
        part.transform=relative*part.transform
        root.add_child(part)
        bodies[i]=root
        var old:=root.mass if key!=i else 0.0
        var added:=maxf(.001,b.mass)
        root.center_of_mass=(root.center_of_mass*old+(relative*b.center_of_mass)*added)/(old+added)
        root.mass=old+added
    if _roots.is_empty():return false
    for i in parent:
        var link:=_joint(skel.get_bone_meta(i,&"gamma_joint"))
        link.name="Joint_%d"%i
        link.transform=skel.get_bone_global_rest(i)
        link.node_a=NodePath("../Bone_%d"%parent[i])
        link.node_b=NodePath("../Bone_%d"%i)
        holder.add_child(link)
        joints[i]=link
    return true

func start(skel:Skeleton3D,player:AnimationPlayer,velocity:Vector3,layer:int,mask:int,controller:CharacterBody3D) -> bool:
    if not velocity.is_finite() or not skel.is_inside_tree():return false
    var frame:=skel.global_transform
    if not frame.is_finite() or not frame.basis.get_scale().is_equal_approx(Vector3.ONE):return false
    holder=Node3D.new()
    holder.name="Ragdoll"
    holder.top_level=true
    holder.transform=frame
    if not _build(skel,layer,mask):
        holder.free()
        return false
    _local=skel.transform
    _active=player.active
    _controller=controller
    if _controller:
        _layer=_controller.collision_layer
        _controller.collision_layer=0
    player.active=false
    # Register joint reference frames at bind pose before moving to the live animation.
    skel.add_child(holder)
    for i in _roots:
        var body:RigidBody3D=_roots[i]
        body.global_transform=frame*skel.get_bone_global_pose(i)
        body.linear_velocity=velocity
        if _controller:body.add_collision_exception_with(_controller)
        if not _anchor:
            _anchor=body
            _origin=skel.get_bone_global_pose(i).origin
    return true

func sync(skel:Skeleton3D) -> bool:
    if not is_instance_valid(holder) or _before.size()!=skel.get_bone_count():return false
    if not is_instance_valid(_anchor):return false
    # Move the mesh origin with the body so renderer bounds track large falls.
    skel.global_position=_anchor.global_position-skel.global_basis*_origin
    var to_local:=skel.global_transform.affine_inverse()
    for i in _order:
        if not _roots.has(i):continue
        var body:RigidBody3D=_roots[i]
        if not is_instance_valid(body) or not body.is_inside_tree():return false
        skel.set_bone_global_pose(i,to_local*body.global_transform)
    return true

func stop(skel:Skeleton3D,player:AnimationPlayer):
    if is_instance_valid(_controller) and _controller.collision_layer==0:_controller.collision_layer=_layer
    if is_instance_valid(holder):holder.free()
    if is_instance_valid(skel):skel.transform=_local
    if is_instance_valid(skel) and skel.get_bone_count()==_before.size():
        for i in _order:skel.set_bone_pose(i,_before[i])
    if is_instance_valid(player):
        player.active=_active
