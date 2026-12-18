extends SceneTree
const Squad = preload("res://addons/gamma_core/r4_squad.gd")
var bad := ""
var action := ""
var created := 0
var rebound := 0
var loaded := false
var saved := false
var unit: Squad
var leader: GammaR4Object
var leader_ready := false
var ordered := false
func _initialize():
    go.call_deferred()

func settle():
    var start := Time.get_ticks_msec()
    while unit.is_busy() and Time.get_ticks_msec()-start<4000:
        await process_frame
    print("SQUAD ",unit.squad_id," ",unit.commander_id," ",unit.members()," ",unit.terrain_id," ",unit.assigned_target," ",unit.route_target," ",action," ",bad)
    return not unit.is_busy() and bad==""

func exercise(p: GammaProgress, saves: GammaR4Save, cold: bool) -> bool:
    if cold:
        var start := Time.get_ticks_msec()
        while not rebound and not bad and Time.get_ticks_msec()-start<50000:
            await process_frame
        for i in 180:
            if loaded and leader_ready:
                break
            await process_frame
        print("LEADER ",leader.tracked_id()," ",leader.section," ",leader_ready," ",ordered)
        print("RESTORED SQUAD ",rebound," ",loaded," ",unit.members()," ",unit.route_target," ",bad)
        print("MEMORY ",p.encounter_count("rangers","rescue")," ",p.last_choice("rangers","rescue")," ",p.trust_score("rangers","rescue"))
        return ordered and leader_ready and leader.tracked_id()==unit.commander_id and p.encounter_count("rangers","rescue")==2 and p.last_choice("rangers","rescue")==0 and p.trust_score("rangers","rescue")==21 and loaded and created==0 and rebound==p.counter("group") and unit.route_target==p.counter("goal") and unit.members().has(p.counter("leader"))
    if leader.tracked_id()!=-1 or not unit.deploy() or not await settle():
        return false
    if unit.members().size()<2 or not unit.members().has(unit.commander_id):
        return false
    if not unit.order_move("gre_missing_place") or await settle() or not bad.contains("Unknown smart"):
        return false
    bad=""
    if not unit.set_relation_to_player("friend") or not await settle():
        return false
    if not unit.order_route(PackedStringArray(["zat_sim_12","zat_sim_13"]),true) or not await settle():
        return false
    var goal := unit.route_target
    var assigned := false
    for i in 50:
        await create_timer(0.4).timeout
        if not unit.inspect_squad() or not await settle():
            return false
        if unit.assigned_target==goal and goal>0:
            assigned = true
            break
    if not assigned:
        return false
    if not p.remember_encounter("rangers","rescue",2,25) or not p.remember_encounter("rangers","rescue",0,-4):
        return false
    p.add_to_counter("group",unit.squad_id)
    p.add_to_counter("leader",unit.commander_id)
    p.add_to_counter("goal",goal)
    if not saves.save_world(42):
        return false
    while saves.is_busy():
        await process_frame
    if not saved:
        return false
    return unit.return_to_simulation() and await settle() and unit.route_target==-1

func go():
    var world := GammaR4World.new()
    world.take_input=false
    world.filesystem=OS.get_cmdline_user_args()[0]
    var cold := OS.get_cmdline_user_args().has("resume")
    var p := GammaProgress.new()
    p.campaign="gre_squad_lab"
    unit=Squad.new()
    unit.name="Rangers"
    unit.poll_seconds=0
    unit.failed.connect(func(reason): bad=reason)
    unit.status.connect(func(_i,_o,_t,_a,_r,name): action=name)
    unit.deployed.connect(func(id): created=id)
    unit.rebound.connect(func(id): rebound=id)
    var saves := GammaR4Save.new()
    saves.progress=p
    if cold:
        saves.resume_slot=42
    saves.operation_failed.connect(func(_s,reason): bad=reason)
    saves.world_loaded.connect(func(_s):
        loaded=true
        ordered=rebound>0 and unit.route_target>0 and not unit.is_busy())
    leader = GammaR4Object.new()
    leader.follow_commander(unit)
    leader.server_updated.connect(func(data): leader_ready=not data.is_empty() and leader.tracked_id()==unit.commander_id)
    saves.world_saved.connect(func(_s): saved=true)
    world.add_child(p)
    world.add_child(unit)
    world.add_child(leader)
    world.add_child(saves)
    root.add_child(world)
    if not cold:
        await world.world_ready
    var ok := await exercise(p,saves,cold)
    print("SQUAD DONE ",ok," ",bad)
    world.shutdown()
    if ok:
        print("GRE SQUAD OK")
    quit(0 if ok else 2)
