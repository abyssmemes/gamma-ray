@tool
extends Resource
class_name GammaEnvironmentPreset

@export_storage var version := 1
@export_storage var parameters: Dictionary = {}:
    set(value):
        parameters = value.duplicate()
        emit_changed()
