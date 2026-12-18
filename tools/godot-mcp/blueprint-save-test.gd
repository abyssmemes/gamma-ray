extends SceneTree

var result := ""
var amount := -1
var signals_seen := 0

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
    await world.world_ready
    await create_timer(0.5).timeout
    game.change_money(18)
    await game.wallet_changed
    var saved := amount
    progress.start_objective("trader",1)
    progress.advance_objective("trader",1)
    progress.add_to_counter("runs",3)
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
