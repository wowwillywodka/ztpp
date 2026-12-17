"""Generate disposable tracks beside a test executable, with a different cwd."""
import math
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import wave


def fixtures(directory):
    zt, ztu = directory / "zt", directory / "ztu"
    zt.mkdir()
    ztu.mkdir()
    title = zt / "title.wav"
    with wave.open(str(title), "wb") as track:
        track.setparams((1, 2, 22050, 0, "NONE", ""))
        track.writeframes(b"".join(struct.pack("<h", int(12000 * math.sin(i * 2 * math.pi / 50)))
                                   for i in range(5000)))
    partial = directory / "work" / "partial"
    (partial / "zt").mkdir(parents=True)
    (partial / "ztu").mkdir()
    shutil.copyfile(title, partial / "zt" / "ep1.wav")
    shutil.copyfile(title, partial / "ztu" / "ep2.wav")
    # Try the other extensions even when the first matching file cannot play.
    (zt / "title.mp3").write_bytes(b"broken")
    (zt / "gameover.ogg").write_bytes(b"broken")
    for folder, stem in [(zt, "elevator"), (zt, "ending"), (zt, "ep3"),
                         (ztu, "title"), (ztu, "briefing"), (ztu, "ep1"),
                         (ztu, "elevator"), (ztu, "gameover"), (ztu, "ending")]:
        shutil.copyfile(title, folder / (stem + ".wav"))

    # FFmpeg is optional, only used for encoding the two compressed fixtures.
    ffmpeg = shutil.which("ffmpeg")
    codecs = subprocess.check_output([ffmpeg, "-hide_banner", "-encoders"], text=True) if ffmpeg else ""
    for stem, ext, encoder in [("ep1", "mp3", "libmp3lame"),
                               ("ep2", "ogg", "libvorbis" if "libvorbis" in codecs else "vorbis")]:
        if encoder in codecs:
            subprocess.run([ffmpeg, "-loglevel", "error", "-i", str(title), "-ar", "48000",
                            "-ac", "2", "-c:a", encoder, "-strict", "experimental",
                            str(zt / (stem + "." + ext))], check=True)
            print("Testing", ext, encoder, flush=True)
        else:
            shutil.copyfile(title, zt / (stem + ".wav"))


with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    fixtures(root)
    work = root / "work"
    exe = shutil.copy2(sys.argv[1], root)
    args = [exe, str(Path(sys.argv[2]).resolve())]
    if Path(sys.argv[3]).is_file():
        args.append(str(Path(sys.argv[3]).resolve()))
    subprocess.run(args, cwd=work, check=True)
