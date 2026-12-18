"""Check out the same public sources locally and on GitHub Actions."""
import subprocess
from build import BASE, DOCS, L10N, pinned

BASE.mkdir(parents=True, exist_ok=True)
for name, project, commit in [("src", "godot-docs", DOCS), ("l10n", "godot-docs-l10n", L10N)]:
    path = BASE / name
    def git(*args):
        subprocess.run(["git", "-C", path, *args], check=True)
    if not path.exists():
        path.mkdir()
        git("init", "-q")
        git("remote", "add", "origin", "https://github.com/godotengine/" + project + ".git")
        if name == "l10n":
            git("sparse-checkout", "set", "--cone", "classes/ru", "sphinx/po/ru")
            git("config", "remote.origin.promisor", "true")
            git("config", "remote.origin.partialclonefilter", "blob:none")
        git("fetch", "--depth=1", "origin", commit)
        git("checkout", "--detach", commit)
    pinned(name, commit)
