"""Writes the app's screen themes (src/gp100mods/screen_themes.py) as a C header: theme_header.py <repo> <out.h>."""
import sys
import types
from pathlib import Path

repo, out = Path(sys.argv[1]), Path(sys.argv[2])
sys.dont_write_bytecode = True
# Only screen_themes.py and no more of the app: a build machine needs no Qt for this.
package = types.ModuleType("gp100mods")
package.__path__ = [str(repo / "src" / "gp100mods")]
i18n = types.ModuleType("gp100mods.i18n")
i18n.tr = lambda text: text
sys.modules.update({"gp100mods": package, "gp100mods.i18n": i18n})
from gp100mods import screen_themes  # noqa: E402

lines = ["/* Made by theme_header.py from screen_themes.py. */",
         "static const struct { const char *name; uint8_t block[48]; } themes[] = {"]
for theme in screen_themes.THEMES:
    lines.append('    {"%s", {%s}},' % (theme.id, ", ".join(map(str, screen_themes.pack(theme)))))
out.write_text("\n".join(lines) + "\n};\n", encoding="utf-8")
