#!/usr/bin/env python3
"""Write the PlayStation 4 home-screen icon of the port.

    python tools/ps4_icon.py icon0.png

The application icon of tools/make_icon.py (an original drawing, no game
artwork) at the 512x512 pixels a PlayStation 4 package's sce_sys/icon0.png
has, as an opaque 24-bit PNG (needs Pillow: tools/requirements.txt).
"""
import argparse
import os
import sys

from PIL import Image

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import make_icon  # noqa: E402


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("output", help="the PNG to write")
    args = parser.parse_args()
    drawing = make_icon.render().resize((512, 512), Image.LANCZOS)
    icon = Image.new("RGB", drawing.size, (16, 12, 14))
    icon.paste(drawing, mask=drawing.split()[3] if drawing.mode == "RGBA" else None)
    icon.save(args.output, format="PNG")
    print(f"{args.output}: 512x512")
    return 0


if __name__ == "__main__":
    sys.exit(main())
