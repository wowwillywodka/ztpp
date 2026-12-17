"""Exercise the launcher and the game in one disposable portable profile."""
import hashlib
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    helper, game, release, underground = map(Path, sys.argv[1:])
    with tempfile.TemporaryDirectory() as work:
        root = Path(work)
        (root / "ztpp_settings.ini").write_text("sound_vol=0.39\n")
        (root / "ztpp_quick.sav").write_text("legacy")
        data = bytearray(release.read_bytes())
        data[0x15BA0A] ^= 1
        first = hashlib.sha256(data).hexdigest()
        (root / "first.bin").write_bytes(data)
        (root / "renamed.bin").write_bytes(data)
        data[0x161D24] ^= 1
        second = hashlib.sha256(data).hexdigest()
        (root / "second.bin").write_bytes(data)
        damaged = data.copy()
        damaged[0x15B90A:0x15BA0A] = bytes(256)
        (root / "no-types.bin").write_bytes(damaged)
        data[0x166028] ^= 1  # Damaged third ZMAP, valid first episode.
        (root / "broken.bin").write_bytes(data)
        if underground.is_file():
            data = bytearray(underground.read_bytes())
            data[0x1736AE + 0x1904] ^= 1
            (root / "modified-ztu.bin").write_bytes(data)
        else:
            underground = Path("-")

        def launch(name, expected, *args):
            result = subprocess.run([game, name, *args, "--dump", "frame.ppm"],
                                    cwd=root, capture_output=True, timeout=15)
            if result.returncode != expected:
                raise RuntimeError((name, result.returncode, result.stderr))

        launch("first.bin", 1)
        launch("broken.bin", 1, "--level-hack")
        launch("no-types.bin", 1, "--level-hack")
        if underground.is_file():
            launch("modified-ztu.bin", 1, "--level-hack")
        subprocess.run([helper, release, first, second, underground], check=True, cwd=root)
        launch("renamed.bin", 0)
        launch("second.bin", 1)
        launch("second.bin", 0, "--level-hack")
        # A diagnostic dump does not count as starting a game.
        launch("second.bin", 1)
        (root / "first.bin").write_bytes((root / "second.bin").read_bytes())
        launch("first.bin", 1)


if __name__ == "__main__":
    main()
