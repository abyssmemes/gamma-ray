extends SceneTree

func _initialize():
    var path := OS.get_cmdline_user_args()[0]
    var license := FileAccess.open(path.path_join("Godot-LICENSE.txt"),FileAccess.WRITE)
    license.store_string(Engine.get_license_text())
    license.close()
    var credits := FileAccess.open(path.path_join("Godot-THIRDPARTY.txt"),FileAccess.WRITE)
    for component in Engine.get_copyright_info():
        credits.store_line(component.name)
        for part in component.parts:
            for notice in part.copyright:
                credits.store_line("Copyright "+notice)
            credits.store_line(part.license+"\n")
    var texts := Engine.get_license_info()
    for name in texts:
        credits.store_line(name+"\n"+texts[name]+"\n")
    credits.close()
    quit()
