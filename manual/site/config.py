project = "Gamma Ray Engine"
html_title = "Gamma Ray Editor · " + ("Документация" if language == "ru" else "Documentation")
html_short_title = "Gamma Ray Engine"
templates_path = ["_gre"]
html_logo = None
html_favicon = "_static/gamma-ray.png"
html_show_sourcelink = False
html_copy_source = False
html_extra_path = []
html_show_sphinx = False
html_show_copyright = False
html_css_files = ["css/custom.css", "gre.css"]
html_js_files = []
html_theme_options = {"collapse_navigation": True, "navigation_depth": 3, "includehidden": True}
extensions = [x for x in extensions if x not in ("notfound.extension","sphinxext.opengraph")]
locale_dirs = [os.path.abspath("../l10n/sphinx/po")] if language=="ru" else []
html_context = {"display_github": False}
