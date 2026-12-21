"""Convert Space Lab settings into a ZTPP --view-profile file (no ROM data)."""
import argparse
import json
from pathlib import Path
import re

CHOICES = {
    "shade_mode": {"original": 0, "clut": 11, "gouraud": 11, "half": 11, "material": 11, "none": 9},
    "fog_mode": {"none": 0, "clut": 2, "mesh": 3, "half": 4},
    "distance_curve": {"linear": 0, "square": 1, "smooth": 2},
}


def settings(source, fields):
    values = {"background": 1, "fog_mode": 0, "shade_mode": 0, "flashlight": 0}
    for key, value in source.items():
        if key in fields:
            if key in CHOICES:
                value = CHOICES[key][value]
            values[key] = value
    for surface in ("floor", "ceiling"):
        mode = int(bool(source.get("solid_planes")))
        if source.get("textured_planes"):
            color = source.get(surface + "_color_source", "texture")
            mode = {"texture": 2, "gradient": 3, "solid": 4}[color]
        values[surface + "_mode"] = mode
    for name, value in values.items():
        if isinstance(value, str) and value.startswith("#"):
            values[name] = int(value[1:], 16)
        elif isinstance(value, bool):
            values[name] = int(value)
        elif not isinstance(value, (int, float)):
            raise ValueError(f"Bad value for {name}")
    return values


def convert(path, output):
    doc = json.loads(path.read_text(encoding="utf-8"))
    if doc.get("format") != "bzt-space-lab-v1":
        raise ValueError("Expected bzt-space-lab-v1")
    schema = Path(__file__).resolve().parents[1] / "src/render/custom_fields.inc"
    fields = set(re.findall(r"FIELD\(-?\d+, (\w+),", schema.read_text(encoding="utf-8")))
    lines = []
    source = doc["settings"]
    values = settings(source, fields)
    for surface in ("floor", "ceiling"):
        image = source.get(surface + "_texture_path")
        if not image or not source.get("textured_planes"):
            continue
        from PIL import Image
        dest = output.with_suffix(f".{surface}.ppm").resolve()
        with Image.open(path.parent / image) as im:
            im.convert("RGB").resize((128, 128), Image.Resampling.NEAREST).save(dest)
        lines.append(f"custom.{surface}_image={dest}")
        values[surface + "_texture"] = -1
    lines.extend(f"custom.{k}={v}" for k, v in values.items())
    output.write_text("\n".join(lines)+"\n", encoding="utf-8")


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    if args.source.resolve() == args.output.resolve() or args.output.suffix.lower() != ".ini":
        cli.error("Choose a separate .ini output file")
    convert(args.source, args.output)
