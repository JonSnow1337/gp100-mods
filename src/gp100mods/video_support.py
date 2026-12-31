"""Video support for the packaged app: ffmpeg, downloaded when the player picks a video as boot animation.

Only videos need it, and it was the largest part of the package. `install` gets it from the package imageio-ffmpeg on PyPI and keeps the one
program in the user's data folder, where every later version of the app finds it. Run from source, pip has installed it already."""
from __future__ import annotations

import os
import shutil
import sys
import zipfile
from pathlib import Path

from gp100mods import web_engine
from gp100mods.i18n import tr
from gp100mods.valeton import user_data_dir

PACKAGE, VERSION = "imageio-ffmpeg", "0.8.2"
DOWNLOAD_MB = 39 if sys.platform == "win32" else 68
ROOM = 250 * 10 ** 6                                   # the download and the program, both there for a moment


def program() -> Path:
    return user_data_dir() / "video-support" / ("ffmpeg.exe" if sys.platform == "win32" else "ffmpeg")


def _in_the_app() -> bool:
    """Someone packaged the app with ffmpeg inside (docs/developers.md, macOS)."""
    return any((web_engine.folder() / "imageio_ffmpeg/binaries").glob("ffmpeg-*"))


def available() -> bool:
    return not web_engine.packaged() or program().is_file() or _in_the_app()


def prepare():
    """Before imageio_ffmpeg is used: tell it where the program is."""
    if not available():
        raise RuntimeError(tr("Videos need one more part. Download it under Boot animation."))
    if web_engine.packaged() and program().is_file():
        os.environ["IMAGEIO_FFMPEG_EXE"] = str(program())


def install(progress=lambda text, part: None):
    """Download and unpack it. RuntimeError tells the user what to do. It works at once, without a new start of the app."""
    with web_engine.one_at_a_time:
        if program().is_file():
            return
        new = web_engine.new_folder(program().parent / "download")
        try:
            web_engine.fetch_package(PACKAGE, VERSION, new / "package.zip", ROOM, progress)
            progress(tr("Unpacking…"), .96)
            with zipfile.ZipFile(new / "package.zip") as z:
                names = [n for n in z.namelist() if n.startswith("imageio_ffmpeg/binaries/ffmpeg-")]
                if len(names) != 1:
                    raise RuntimeError(tr("The download does not have the expected files. Tell us about it on GitHub."))
                with z.open(names[0]) as source, open(new / "ffmpeg", "wb") as out:
                    shutil.copyfileobj(source, out, 1 << 20)
            (new / "ffmpeg").chmod(0o755)
            os.replace(new / "ffmpeg", program())      # last: it is there only when it is complete
        finally:
            shutil.rmtree(new, ignore_errors=True)
