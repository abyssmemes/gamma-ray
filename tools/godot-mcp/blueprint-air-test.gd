extends SceneTree
const Air = preload("res://addons/gamma_core/r4_air.gd")
const Portal = preload("res://addons/gamma_core/air_portal.gd")
var world: GammaR4World
var air: Air
var states := {}
var failed := {}
var applied := false
var captured := false
var restored := false

func _initialize():
    go.call_deferred()

func result(token: int) -> Array:
    var start := Time.get_ticks_msec()
    while token and not states.has(token) and not failed.has(token) and Time.get_ticks_msec()-start<4000:
        await process_frame
    print("AIR ",token," ",states.get(token,failed.get(token,"timeout")))
    return states.get(token,[])

func picture(name: String):
    if DisplayServer.get_name() == "headless":
        captured = true
        return
    await create_timer(0.45).timeout
    await RenderingServer.frame_post_draw
    var image := root.get_texture().get_image()
    if image and not image.is_empty():
        captured = image.save_png("res://"+name+".png")==OK
    if not captured:
        failed[-1]="No rendered frame"

func exercise(saves: GammaR4Save, cold: bool) -> bool:
    var start := Time.get_ticks_msec()
    while (not applied or (cold and not restored)) and failed.is_empty() and Time.get_ticks_msec()-start<60000:
        await process_frame
    if not applied or not failed.is_empty():
        return false
    if cold:
        var resumed := await result(air.request_air())
        return restored and resumed and resumed[2]>=1 and resumed[3]==3 and resumed[4]==1
    await picture("before_air")
    var seed := Vector3(255.92,21.35,-547.25)
    var initial := await result(air.emit_smoke(seed,1))
    await create_timer(0.3).timeout
    var closed := await result(air.request_air())
    if not initial or not closed or closed[3]!=3 or closed[4]!=1 or (closed[5]&3)!=1:
        return false
    var opened := await result(air.set_portal(0,1,1.5))
    await create_timer(0.4).timeout
    var flow := await result(air.request_air())
    if not opened or not flow or flow[2]<2 or (flow[5]&3)!=3:
        return false
    var dust := await result(air.emit_dust(seed+Vector3(1,0,0),0.42))
    var sand := await result(air.emit_sand(seed-Vector3(1,0,0),0.51))
    var wave := await result(air.pressure_wave(seed,4))
    if not dust or not sand or not wave or wave[0]<1 or wave[1]<1:
        return false
    var center := world.eye_position()+world.look_direction()*2.8
    for i in 3:
        await result(air.emit_smoke(center+Vector3(0.4*i-0.4,-0.1,0),1))
    await picture("after_air")
    if not saves.save_world(52):
        return false
    while saves.is_busy():
        await process_frame
    var far: int = air.emit_smoke(seed+Vector3(100,0,0),0.5)
    var distant := await result(far)
    return captured and distant.is_empty() and failed.has(far) and not failed.has(-1)

func go():
    world=GammaR4World.new()
    world.filesystem=OS.get_cmdline_user_args()[0]
    world.take_input=false
    var cold := OS.get_cmdline_user_args().has("resume")
    var p := GammaProgress.new()
    p.campaign="gre_air_lab"
    var saves := GammaR4Save.new()
    saves.progress=p
    if cold:
        saves.resume_slot=52
    saves.operation_failed.connect(func(_s,reason): failed[-1]=reason)
    world.world_restored.connect(func(_slot): restored=true)
    air=Air.new()
    air.rooms.append(AABB(Vector3(248,18,-555),Vector3(8,8,14)))
    air.rooms.append(AABB(Vector3(256,18,-555),Vector3(8,8,14)))
    var door := Portal.new()
    door.opening=AABB(Vector3(256,19,-549),Vector3(0,5,4))
    door.openness=0
    air.portals.append(door)
    air.layout_applied.connect(func(_t): applied=true)
    air.air_state.connect(func(t,d,s,m,r,doors,mask): states[t]=[d,s,m,r,doors,mask])
    air.failed.connect(func(t,why): failed[t]=why)
    world.add_child(p)
    world.add_child(air)
    world.add_child(saves)
    root.add_child(world)
    var ok := await exercise(saves,cold)
    print("AIR DONE ",ok," ",failed," resume ",cold)
    world.shutdown()
    if ok:
        print("GRE AIR OK")
    quit(0 if ok else 2)
