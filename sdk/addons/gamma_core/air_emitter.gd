extends Marker3D
class_name GammaAirEmitter

## Place this marker in the GRE world. A zero interval emits only once.
@export var air: GammaR4Air
@export_enum("Smoke", "Dust", "Sand", "Pressure") var effect := 0
@export_range(0.01, 1.0, 0.01) var mass := 0.65
@export_range(0.1, 12.0, 0.1) var impulse := 4.0
@export_range(0.0, 120.0, 0.1, "suffix:s") var interval := 0.0
@export var restart_on_restore := false
signal emitted(token: int)
signal failed(reason: String)
var _pending := 0
var _elapsed := 0.0

func _ready():
    set_process(false)
    if not is_instance_valid(air):
        return
    air.air_state.connect(_confirmed)
    air.failed.connect(_failed)
    var world := air.world if air.world else air.get_parent() as GammaR4World
    if world:
        world.stopped.connect(_shutdown)
        world.world_restored.connect(_restore)

func _restore(_slot: int):
    _shutdown()
    if restart_on_restore and interval>0:
        start_emitting()

func _shutdown():
    stop_emitting()
    _pending = 0

func _confirmed(token: int, _dust: int, _sand: int, _smoke: int, _volumes: int, _doors: int, _mask: int):
    if token and token==_pending:
        _pending = 0
        emitted.emit(token)

func _failed(token: int, reason: String):
    if token and token==_pending:
        _pending = 0
        failed.emit(reason)

func burst() -> bool:
    if _pending or not is_instance_valid(air) or not is_inside_tree():
        return false
    match effect:
        0: _pending = air.emit_smoke(global_position,mass)
        1: _pending = air.emit_dust(global_position,mass)
        2: _pending = air.emit_sand(global_position,mass)
        3: _pending = air.pressure_wave(global_position,impulse)
    if not _pending:
        failed.emit("Air event unavailable")
    return _pending!=0

func start_emitting() -> bool:
    if not is_instance_valid(air) or not is_inside_tree():
        return false
    _elapsed = 0.0
    set_process(interval>0)
    return burst()

func stop_emitting():
    set_process(false)
    _elapsed = 0.0

func _process(delta: float):
    if interval<=0 or not is_instance_valid(air) or not is_instance_valid(air.world):
        stop_emitting()
        return
    _elapsed += delta
    if _elapsed<maxf(0.1,interval) or _pending or air.world._resuming or air.world.has_meta(&"gre_save_owner"):
        return
    _elapsed = 0.0
    if air.world.current.is_empty() or air.world.eye_position().distance_squared_to(global_position)>48.0*48.0:
        return
    burst()
