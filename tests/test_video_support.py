"""Video support for the packaged app (video_support.py): ffmpeg is downloaded for the first video, against a server on this computer that stands in
for PyPI (the one of test_web_engine.py)."""
import hashlib
import io
import json
import os
import shutil
import threading
import zipfile
from pathlib import Path

import pytest

pytest.importorskip("PySide6")
from conftest import themed_app                                                      # noqa: E402
from test_studio import wait                                                         # noqa: E402
from test_web_engine import pypi                                                     # noqa: E402,F401
from PIL import Image                                                                # noqa: E402
from PySide6.QtCore import QSettings, QThreadPool                                    # noqa: E402

from gp100mods import video_support as V, web_engine as W                            # noqa: E402

BINARY = "imageio_ffmpeg/binaries/ffmpeg-linux-x86_64-v7.0.2"


@pytest.fixture
def ffmpeg(pypi, tmp_path, monkeypatch):                                                                                          # noqa: F811
    """The packaged app without ffmpeg. `offer(files)` puts a wheel with {name: bytes} on the fake PyPI."""
    app, _, asked = pypi
    answers = pypi[1].answers
    monkeypatch.setattr(W, "packaged", lambda: True)
    monkeypatch.setattr(V, "user_data_dir", lambda: tmp_path / "data")
    monkeypatch.setenv("IMAGEIO_FFMPEG_EXE", "")                  # prepare() sets it: it is put back after the test

    def offer(files=None, damage=lambda data: data):
        buffer = io.BytesIO()
        with zipfile.ZipFile(buffer, "w") as z:
            for name, data in ({BINARY: b"a program" * 100, "imageio_ffmpeg/__init__.py": b""} if files is None else files).items():
                z.writestr(name, data)
        data = buffer.getvalue()
        name = f"imageio_ffmpeg-{V.VERSION}-py3-none-manylinux2014_x86_64.whl"
        answers[f"/packages/{name}"] = damage(data)
        answers[f"/pypi/{V.PACKAGE}/{V.VERSION}/json"] = json.dumps({"urls": [
            {"filename": name, "url": f"https://files.pythonhosted.org/packages/{name}", "size": len(data),
             "digests": {"sha256": hashlib.sha256(data).hexdigest()}}]}).encode()
    offer.answers = answers
    return app, offer, asked


def left():
    folder = V.program().parent
    return sorted(p.relative_to(folder).as_posix() for p in folder.rglob("*")) if folder.exists() else []


def test_download_keeps_only_the_program(ffmpeg):
    _, offer, asked = ffmpeg
    offer()
    assert not V.available()
    with pytest.raises(RuntimeError, match="one more part"):
        V.prepare()
    seen = []
    V.install(lambda _text, part: seen.append(part))
    assert V.available() and left() == [V.program().name] and V.program().read_bytes() == b"a program" * 100
    assert os.name == "nt" or V.program().stat().st_mode & 0o111
    assert seen == sorted(seen) and seen[-1] < 1
    V.prepare()
    assert os.environ["IMAGEIO_FFMPEG_EXE"] == str(V.program())
    asked.clear()
    V.install()                                                     # a second time asks nothing
    assert asked == []


@pytest.mark.parametrize("damage", [lambda d: d[:-10], lambda d: d[:60] + b"x" + d[61:]])
def test_a_damaged_download_installs_nothing(ffmpeg, damage):
    _, offer, _ = ffmpeg
    offer(damage=damage)
    with pytest.raises(RuntimeError, match="not complete"):
        V.install()
    assert not V.available() and left() == []


def test_a_broken_connection_goes_on(ffmpeg):
    _, offer, _ = ffmpeg
    offer()
    offer.answers.update(breaks=3)
    V.install()
    assert V.program().read_bytes() == b"a program" * 100


def test_failures_say_what_to_do(ffmpeg, monkeypatch):
    _, offer, _ = ffmpeg
    with pytest.raises(RuntimeError, match="internet connection"):
        V.install()                                                 # 404
    offer({"imageio_ffmpeg/__init__.py": b""})
    with pytest.raises(RuntimeError, match="expected files"):
        V.install()
    offer({BINARY: b"one", BINARY + "-other": b"two"})
    with pytest.raises(RuntimeError, match="expected files"):
        V.install()
    monkeypatch.setattr(W.shutil, "disk_usage", lambda _p: type("U", (), {"free": 10}))
    with pytest.raises(RuntimeError, match="space"):
        V.install()
    assert not V.available() and left() == []


def test_from_source_and_packaged_with_ffmpeg_need_nothing(ffmpeg, monkeypatch):
    app, _, _ = ffmpeg
    inside = app / "imageio_ffmpeg" / "binaries"
    inside.mkdir(parents=True)
    assert not V.available()                                        # the folder alone is not enough
    (inside / "ffmpeg-macos").write_bytes(b"")
    assert V.available()
    V.prepare()
    assert os.environ["IMAGEIO_FFMPEG_EXE"] == ""                   # imageio-ffmpeg finds its own
    monkeypatch.setattr(W, "packaged", lambda: False)
    (inside / "ffmpeg-macos").rename(inside / "other")
    assert V.available()


def make_apng(path):
    frames = [Image.new("RGB", (64, 48), (i * 80, 0, 200)) for i in range(3)]
    frames[0].save(path, format="PNG", save_all=True, append_images=frames[1:], duration=60, loop=0)


@pytest.mark.parametrize("suffix", [".gif", ".apng"])
def test_the_stock_page_reads_moving_pictures_without_ffmpeg(ffmpeg, tmp_path, suffix):
    from gp100mods.stock import boot_gif
    path = tmp_path / f"a{suffix}"
    if suffix == ".gif":
        frames = [Image.new("RGB", (64, 48), (i * 80, 0, 200)) for i in range(3)]
        frames[0].save(path, save_all=True, append_images=frames[1:], duration=60)
    else:
        make_apng(path)
    assert [ms for _, ms in boot_gif.load_frames(path, "contain", 15)] == [60, 60, 60]
    with pytest.raises(RuntimeError, match="one more part"):
        boot_gif.load_frames(tmp_path / "a.mp4", "contain", 15)


@pytest.fixture
def media(ffmpeg, tmp_path):
    """media(kind) -> the Boot animation card of the packaged app without ffmpeg."""
    themed_app()
    from gp100mods.app.pages import MediaCard
    made = []

    def make(kind):
        made.append(MediaCard(kind, QSettings(str(tmp_path / f"{kind}.ini"), QSettings.IniFormat)))
        return made[-1]
    yield make
    for card in made:
        card.cancel()
    QThreadPool.globalInstance().waitForDone(10000)


@pytest.mark.parametrize("kind", ["gpba", "gif"])
def test_a_video_asks_for_the_part_and_pictures_do_not(media, tmp_path, kind):
    card = media(kind)
    for name in ("a.gif", "a.png", "a.apng"):
        card.media, card.mode = str(tmp_path / name), "custom"
        assert not card.needs_video_part(), name
    card.media = str(tmp_path)                                      # a folder of pictures
    assert not card.needs_video_part()
    card.set_media(str(tmp_path / "a.mp4"))
    assert card.needs_video_part() and not card.need.isHidden() and card.video_cancel.isHidden()
    assert not card.ready and not card.encoding and not card.broken
    card.set_mode("default")
    wait(lambda: card.ready)                                        # the default is not held back


def test_the_line_under_generate_names_the_download(media, tmp_path):
    from types import SimpleNamespace as N
    from gp100mods.app.pages import BasePage
    card = media("gpba")
    card.set_media(str(tmp_path / "a.mp4"))
    assert BasePage.hint_text(N(get_parts=lambda: 1, media=card), "ready") == "Download video support first, under Boot animation."


def test_after_the_download_the_video_is_converted_by_itself(ffmpeg, media, tmp_path):
    import imageio_ffmpeg
    os.environ["IMAGEIO_FFMPEG_EXE"] = ""
    real = Path(imageio_ffmpeg.get_ffmpeg_exe())
    video = tmp_path / "a.mp4"
    writer = imageio_ffmpeg.write_frames(str(video), (64, 48), fps=10)
    writer.send(None)
    for i in range(5):
        writer.send(bytes([i * 50, 0, 200]) * (64 * 48))
    writer.close()
    _, offer, _ = ffmpeg
    offer({BINARY: real.read_bytes()})
    card = media("gpba")
    card.set_media(str(video))
    card.video_btn.click()
    assert card.video_btn.isHidden() and not card.video_cancel.isHidden()
    wait(lambda: card.ready, 60)
    assert card.need.isHidden() and card.video_job is None and card.animation.frames
    assert os.environ["IMAGEIO_FFMPEG_EXE"] == str(V.program())     # the downloaded one did the work


def test_the_download_can_fail_and_be_cancelled(ffmpeg, media, tmp_path, monkeypatch):
    _, offer, _ = ffmpeg
    card = media("gpba")
    card.set_media(str(tmp_path / "a.mp4"))
    card.video_btn.click()                                          # nothing offered: 404
    wait(lambda: card.video_job is None)
    assert "internet connection" in card.video_text.text() and not card.video_btn.isHidden() and card.video_cancel.isHidden()
    offer()
    go, real = threading.Event(), W._download
    monkeypatch.setattr(W, "_download", lambda *a: (go.wait(10), real(*a)))
    card.video_btn.click()
    card.video_cancel.click()
    assert card.video_text.text() == "Cancelled." and not card.video_btn.isHidden() and card.video_cancel.isHidden()
    go.set()
    assert QThreadPool.globalInstance().waitForDone(10000)
    assert not V.available() and left() == [] and not card.need.isHidden()


def test_a_new_version_of_the_app_needs_no_new_download(ffmpeg, tmp_path, monkeypatch):
    app, offer, asked = ffmpeg
    offer()
    V.install()
    asked.clear()
    shutil.rmtree(app)                                              # the user deletes the old app and unpacks the new one elsewhere
    new = tmp_path / "new app"
    new.mkdir()
    monkeypatch.setattr(W.sys, "_MEIPASS", str(new))
    assert V.available()
    V.prepare()
    V.install()
    assert os.environ["IMAGEIO_FFMPEG_EXE"] == str(V.program()) and V.program().read_bytes() == b"a program" * 100
    assert asked == [] and list(new.iterdir()) == []
