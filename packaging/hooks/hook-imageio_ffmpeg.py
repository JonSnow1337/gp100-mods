# In place of PyInstaller's own hook, which packs ffmpeg (over 100 MB): the app downloads it for the first video (src/gp100mods/video_support.py).
hiddenimports = ["imageio_ffmpeg.binaries"]
