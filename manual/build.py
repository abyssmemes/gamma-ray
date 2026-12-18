"""Build the English and Russian GRE manuals from pinned, licensed sources."""
import argparse
from pathlib import Path
import shutil
import os
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
BASE = ROOT / ".build" / "gre-docs"
HERE = ROOT / "manual"
OUT = BASE / "site"
DOCS = "c82889b34184d838c6a6a5361ffb7809099d3fe8"
L10N = "a6c8724535f1502558606dc29923f2d645177b50"
LANGS = ("en", "ru")


def pinned(name, revision):
    folder = BASE / name
    commit = subprocess.check_output(["git", "-C", folder, "rev-parse", "HEAD"], text=True).strip()
    if commit != revision:
        raise ValueError(f"Unexpected revision for {name}: {commit}")
    return folder


def correct_translation(work, translations):
    # Only this pinned translation snapshot. Keep valid reference targets unchanged.
    import re
    corrections = {
        "_property_radia_": "_property_radial_", "_signal_release": "_signal_released",
        "class_transform2d_constant_transform2d":"class_transform2d",
        "class_project settings_member_rendering/global lighting/sdfgi/":"class_projectsettings_property_rendering/global_illumination/sdfgi/",
        "_method_encludes": "_method_encloses", "_property_assignment_animation": "_property_assigned_animation",
        "_property_dialog_mode": "_property_diagonal_mode", "_property_visible_layer": "_property_visibility_layer",
        "_property_vision_layer": "_property_visibility_layer", "_property_parts_animation": "_property_particles_animation",
        "_property_columns_layer": "_property_collision_layer", "_method_erasure_section": "_method_erase_section",
        "_property_partial_flag_": "_property_particle_flag_", "_property_interface/editor/single_window_mode": "_property_interface/editor/display/single_window_mode",
        "_method_draw multiline string": "_method_draw_multiline_string", "_method_is_polygon_clock": "_method_is_polygon_clockwise",
        "_property_transparent": "_property_transparency", "_property_vision_range": "_property_visibility_range",
        "_property_indexes": "_property_indices", "_property_variation_type": "_property_variant_type",
        "_property_visible_aabb": "_property_visibility_aabb", "_property_relation": "_property_relative",
        "_method_unique_name_in_owner": "_property_unique_name_in_owner", "_property_basic": "_property_basis",
        "_method_instanceiate": "_method_instantiate", "_property_life_randomness": "_property_lifetime_randomness",
        "_method_spheric_cubic_interpolate": "_method_spherical_cubic_interpolate", "_method_reflect_probe_": "_method_reflection_probe_",
        "_property_sleep": "_property_sleeping", "_signal_press": "_signal_pressed", "_property_selection_enabled": "_property_selecting_enabled",
        "_property_radia_center_offset": "_property_radial_center_offset", "_method_translate": "_method_translated",
        "_method_moved": "_method_translated", "_property_asked_reference_space_types": "_property_requested_reference_space_types",
        "_property_visible_state": "_property_visibility_state", "class_magetexturelayered": "class_imagetexturelayered",
        "characterbody2d_property_speed": "characterbody2d_property_velocity", "characterbody3d_property_speed": "characterbody3d_property_velocity",
    }
    pages = list((work/"classes").glob("*.rst"))
    labels = {}
    for page in pages:
        for key in re.findall(r"^\.\. _([^:\n]+):", page.read_text(encoding="utf-8"), re.M):
            labels[key.lower()] = key
    def target(match):
        old = match[1].lower()
        if old not in labels:
            for a, b in corrections.items():
                new = old.replace(a, b)
                if new in labels:
                    return "<" + labels[new] + ">"
        return match[0]
    for page in pages:
        old = page.read_text(encoding="utf-8")
        text = re.sub(r"<(class_[^<>\n]+)>", target, old, flags=re.I)
        if page.stem in ("class_@globalscope", "class_@gdscript"):
            text = text.replace("::\n.\n    ", "::\n\n    ").replace('«bar»','"bar"')
        if page.stem == "class_richtextlabel":
            text = text.replace("[codeblocks]\n[gdscript]\n", "::\n\n").replace("[/gdscript]\n\n[/codeblocks]", "")
        for a,b in [("**Примечание: **", "**Примечание:**"),("~~ LEFT~~", "~~LEFT~~"),
                    ("~~RIGHT ~~","~~RIGHT~~"),("~~x < y ~~","~~x < y~~"),("~~Color ~~","~~Color~~"),
                    ("~~ 0 ~~","~~0~~"),("~~ 30 ~~","~~30~~"),(" *всегда * "," *всегда* "),
                    ("--debug-canvas-item-redraw~~ ~.", "--debug-canvas-item-redraw~~."),
                    ("**Particles → Generate AABB\\ ~~[/b~~","**Particles → Generate AABB**")]:
            text = text.replace(a.replace("~",chr(96)), b.replace("~",chr(96)))
        if page.stem in ("class_renderingdevice","class_animatablebody3d"):
            text = text.replace(" **** ", " ")
        if old != text:
            page.write_text(text, encoding="utf-8")
    # Fix the malformed link in the isolated build clone, never the upstream branch.
    po = translations/"sphinx/po/ru/LC_MESSAGES/tutorials/platform/android/android_plugin.po"
    old = po.read_text(encoding="utf-8")
    text = old.replace("GodotPlugin::emitSignal(...)<https:", "GodotPlugin::emitSignal(...) <https:")
    if old != text:
        po.write_text(text, encoding="utf-8")


def build(lang):
    source = pinned("src", DOCS)
    translations = pinned("l10n", L10N)
    work = BASE / ("work-" + lang)
    shutil.copytree(source, work, dirs_exist_ok=True, ignore=shutil.ignore_patterns(".git", ".github", "__pycache__"))
    if lang == "ru":
        shutil.copytree(translations / "classes/ru", work / "classes", dirs_exist_ok=True)
        correct_translation(work, translations)
    shutil.copytree(HERE / lang, work / "gre", dirs_exist_ok=True)
    shutil.copytree(HERE / "site/theme", work / "_gre", dirs_exist_ok=True)
    shutil.copyfile(ROOT / "branding/gamma-ray.png", work / "_static/gamma-ray.png")
    shutil.copyfile(HERE / "site/gre.css", work / "_static/gre.css")
    home = work / "index.rst"
    original = home.read_text(encoding="utf-8-sig")
    # Keep every upstream toctree and replace the upstream landing page.
    toc = original[original.index(".. toctree::"):]
    if lang == "ru":
        for en, ru in zip(("About", "Getting started", "Manual", "Engine details", "Community", "Class reference"),
                          ("О движке", "Первые шаги", "Руководство", "Устройство движка", "Сообщество", "Справочник классов")):
            toc = toc.replace(":caption: " + en, ":caption: " + ru)
    home.write_text((HERE / "site" / (lang+".rst")).read_text(encoding="utf-8") + "\n\n" + toc, encoding="utf-8")
    with (work / "conf.py").open("a", encoding="utf-8") as f:
        f.write("\n" + (HERE / "site/config.py").read_text(encoding="utf-8"))
    env = os.environ.copy()
    env.update(READTHEDOCS_LANGUAGE=lang, SPHINX_NO_DESCRIPTIONS="1", PYTHONUTF8="1")
    subprocess.run([sys.executable, "-m", "sphinx", "-q", "-b", "html", "-d", BASE / ("cache-" + lang),
                    "-w", BASE / (lang+".warnings"), work, OUT / lang], env=env, check=True)
    print(lang, len(list((OUT / lang).rglob("*.html"))), "HTML files")


def finish():
    source = pinned("src", DOCS)
    pages = {p.relative_to(source).with_suffix(".html") for p in source.rglob("*.rst")}
    for lang in LANGS:
        expected = pages | {Path("gre") / p.with_suffix(".html").name for p in (HERE/lang).glob("*.rst")}
        missing = [str(p) for p in expected if not (OUT/lang/p).is_file()]
        if missing:
            raise RuntimeError(f"{lang} pages missing: {missing[:10]}")
        for page in ["search.html", "searchindex.js", "gre/start.html", "gre/world.html", "gre/runtime.html", "gre/credits.html"]:
            if not (OUT/lang/page).is_file():
                raise RuntimeError(lang + " missing " + page)
    for name in ["index.html", "landing.css"]:
        shutil.copyfile(HERE/"site"/name, OUT/name)
    shutil.copyfile(ROOT/"branding/gamma-ray.png", OUT/"gamma-ray.png")
    shutil.copyfile(source/"LICENSE.txt", OUT/"CC-BY-3.0.txt")
    shutil.copyfile(HERE/"MIT-Godot.txt", OUT/"MIT-Godot.txt")
    (OUT/".nojekyll").touch()
    import imageio_ffmpeg
    for clip in list(OUT.rglob("*.webm")):
        dest = clip.with_suffix(".silent.webm")
        subprocess.run([imageio_ffmpeg.get_ffmpeg_exe(), "-loglevel", "error", "-y", "-i", clip,
                        "-map", "0:v:0", "-c:v", "copy", "-an", dest], check=True)
        dest.replace(clip)
    for lang in LANGS:
        issues = (BASE/(lang+".warnings")).read_text(encoding="utf-8")
        if ": ERROR:" in issues or ": CRITICAL:" in issues:
            raise RuntimeError(f"Invalid page markup in {lang}")
        for name in ("start","runtime","world","alife","render","build","credits"):
            text = (OUT/lang/"gre"/(name+".html")).read_text(encoding="utf-8")
            if "Gamma Ray Engine" not in text or 'class="gre-lang"' not in text:
                raise RuntimeError(f"Missing GRE page header: {lang}/{name}")
    size = sum(p.stat().st_size for p in OUT.rglob("*") if p.is_file())
    print(f"Verified both languages, {len(pages)} upstream pages each. Size {size:,} bytes")
    if size > 990000000:
        raise RuntimeError("Pages site exceeds size budget")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("mode", choices=["en","ru","finish"])
    mode = parser.parse_args().mode
    finish() if mode == "finish" else build(mode)
