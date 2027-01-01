"""Sync the marked README block with the newest published build, including alphas."""
import html
import json
import os
from pathlib import Path
import subprocess
import time

START = "<!-- platform-downloads -->"
END = "<!-- /platform-downloads -->"
# Release filename suffix, button image stem and accessible label, in display order.
PLATFORMS = [
    ("win64.zip", "download", "Windows x64 (AVX2)"),
    ("linux-x86_64.tar.gz", "download-linux", "Linux x86-64 and Steam Deck (AVX2)"),
    ("macos-arm64.zip", "download-macos", "macOS on Apple silicon"),
    ("android-arm64.apk", "download-android", "Android ARM64 (experimental)"),
    ("ps5.zip", "download-ps5", "PS5 homebrew (experimental)"),
    ("win64-NoAVX2.zip", "download-windows-noavx2", "Windows x64 without AVX2"),
    ("linux-x86_64-NoAVX2.tar.gz", "download-linux-noavx2", "Linux x86-64 without AVX2"),
]


def latest():
    # /releases/latest excludes prereleases. Sort by publication, not tag or commit date.
    repo = os.environ["GITHUB_REPOSITORY"]
    pages = json.loads(subprocess.check_output([
        "gh", "api", "--paginate", "--slurp", f"repos/{repo}/releases?per_page=100"
    ]))
    return max(
        (r for page in pages for r in page if not r["draft"] and r["published_at"]),
        key=lambda r: (r["published_at"], r["id"]),
        default=None,
    )


def render(release):
    tag = release["tag_name"]
    base = "https://github.com/" + os.environ["GITHUB_REPOSITORY"] + "/releases"
    rows = {42: [], 38: []}
    for suffix, icon, label in PLATFORMS:
        matches = [
            a for a in release["assets"]
            if a["state"] == "uploaded" and a["size"] > 0
            and a["name"].startswith("dod3-recomp-") and a["name"].endswith("-" + suffix)
        ]
        if not matches:
            continue
        if len(matches) != 1:
            raise ValueError(f"Multiple builds match {suffix} in {tag}")
        url = matches[0]["browser_download_url"]
        if not url.startswith(base + "/download/"):
            raise ValueError(f"Unexpected download URL for {suffix}")
        image = f".github/buttons/{icon}.svg"
        if not Path(image).is_file():
            raise FileNotFoundError(image)
        height = 38 if "noavx2" in icon else 42
        rows[height].append(
            f'  <a href="{html.escape(url)}"><img src="{image}" height="{height}" '
            f'alt="Download for {html.escape(label)}"></a>'
        )

    if not any(rows.values()):
        return None
    caption = (
        '<p align="center">\n  <strong>Downloads</strong> &nbsp; '
        f'<a href="{html.escape(release["html_url"])}">{html.escape(tag)}</a>'
        f' &nbsp; · &nbsp; <a href="{base}">All releases</a>\n</p>'
    )
    blocks = [caption]
    for links in rows.values():
        if links:
            blocks.append('<p align="center">\n' + '\n  &nbsp;\n'.join(links) + '\n</p>')
    return "\n\n".join(blocks)


def update(path, block):
    original = path.read_bytes()
    text = original.decode("utf-8")
    if text.count(START) != 1 or text.count(END) != 1 or text.index(START) > text.index(END):
        raise ValueError("Expected exactly one platform-downloads section in README.md")
    newline = "\r\n" if "\r\n" in text else "\n"
    replacement = (START + "\n" + block + "\n" + END).replace("\n", newline)
    new = text.split(START)[0] + replacement + text.split(END)[1]
    if new != text:
        path.write_bytes(new.encode("utf-8"))


def main():
    # Some publishers upload files immediately after publishing the tag.
    for attempt in range(5):
        release = latest()
        if release is None:
            raise SystemExit("No public release available. README unchanged.")
        block = render(release)
        if block and not any(a["state"] != "uploaded" for a in release["assets"]):
            print("Using", release["tag_name"], "with", block.count("<img "), "downloads")
            update(Path("README.md"), block)
            return
        if attempt < 4:
            time.sleep(15)
    raise SystemExit("No matching builds or incomplete upload. README unchanged. Check release assets.")


if __name__ == "__main__":
    main()

