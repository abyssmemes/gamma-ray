extends SceneTree

var result := ""
var amount := -1
var signals_seen := 0
var started := 0
var restored := -1
var spawned := 0
var bound := -1

func _initialize():
    go.call_deferred()

func wait_done(saves: GammaR4Save) -> String:
    while saves.is_busy():
        await process_frame
    print("SAVE PHASE ",result)
    return result

func go():
    var world := GammaR4World.new()
    world.filesystem = OS.get_cmdline_user_args()[0]
    world.take_input = false
    var progress := GammaProgress.new()
    progress.campaign = "gre_lab_pair"
    var saves := GammaR4Save.new()
    saves.progress = progress
    var cold := OS.get_cmdline_user_args().has("resume")
    var marker := GammaR4Spawn.new()
    marker.name = "TestNpc"
    marker.section = "sim_default_stalker_1"
    marker.position = Vector3(258.04,20.01,-550.824)
    marker.spawned.connect(func(_id): spawned+=1)
    marker.restored.connect(func(id): bound=id)
    world.add_child(marker)
    var link := GammaR4Object.new()
    link.follow_spawn(marker)
    world.add_child(link)
    world.world_ready.connect(func(): started+=1)
    world.world_restored.connect(func(slot): restored=slot)
    if cold:
        saves.resume_slot = 58
    var game := GammaR4Gameplay.new()
    world.add_child(progress)
    world.add_child(saves)
    world.add_child(game)
    game.wallet_changed.connect(func(_token,b): amount=b)
    progress.objective_completed.connect(func(_key): signals_seen+=1)
    saves.world_saved.connect(func(_slot): result="saved")
    saves.world_loaded.connect(func(_slot): result="loaded")
    saves.operation_failed.connect(func(_slot,why): result=why)
    root.add_child(world)
    if cold:
        var start := Time.get_ticks_msec()
        while restored<0 and result in ["","loaded"] and started==0 and Time.get_ticks_msec()-start<60000:
            await process_frame
        if restored==58:
            game.change_money(0)
            await game.wallet_changed
        for i in 120:
            if link.online:
                break
            await process_frame
        print("SPAWN LINK ",link.tracked_id()," ",link.online," ",link.section)
        var ok := link.tracked_id()==bound and link.online and link.section==marker.section and restored==58 and result=="loaded" and started==0 and spawned==0 and bound>0 and bound==marker.spawned_id and bound==progress.counter("npc") and amount==progress.counter("wallet") and signals_seen==0 and progress.objective_state("trader")==2 and world.active_object_section(bound)==marker.section
        print("BOOT ",result," ",restored," starter ",started," spawned ",spawned," bound ",bound," stored ",progress.counter("npc")," balance ",amount," section ",world.active_object_section(bound))
        world.shutdown()
        if ok:
            print("GRE RESUME OK")
        quit(0 if ok else 2)
        return
    await world.world_ready
    await marker.activated
    await create_timer(0.5).timeout
    game.change_money(18)
    await game.wallet_changed
    var saved := amount
    progress.start_objective("trader",1)
    progress.advance_objective("trader",1)
    progress.add_to_counter("runs",3)
    progress.add_to_counter("npc",marker.spawned_id)
    progress.add_to_counter("wallet",saved)
    saves.save_world(58)
    var ok := await wait_done(saves)=="saved"
    if ok:
        game.change_money(15)
        await game.wallet_changed
        progress.add_to_counter("runs",1)
        print("PRELOAD ",saved," ",amount)
        ok = amount==saved+15 and not progress.load_checkpoint(58)
        saves.load_world(58)
        var loaded := await wait_done(saves)
        game.change_money(0)
        await game.wallet_changed
        print("RESTORE ",amount," ",progress.counter("runs")," ",signals_seen)
        ok = ok and loaded=="loaded" and amount==saved and progress.counter("runs")==3 and signals_seen==1
        var bad := progress._read_slot(58)
        var previous: String = bad.world_sha256
        bad.world_sha256 = "damaged"
        progress._write_slot(58,bad,bad.world_tag)
        saves.load_world(58)
        ok = await wait_done(saves)=="Native checkpoint missing or altered" and ok
        bad.world_sha256 = previous
        progress._write_slot(58,bad,bad.world_tag)
    world.shutdown()
    if ok:
        print("GRE SAVE OK")
    quit(0 if ok else 2)
