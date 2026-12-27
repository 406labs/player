#!/usr/bin/env python3
"""Build the landing page for the latest stable Player release.

Fills the {{...}} fields in site/index.html from GitHub's latest release (which
excludes drafts, betas and release candidates) and writes the page with its
assets to the output folder. Fails when a package the page links to is missing
from the release, so a broken download link is never published.

    python3 site/build.py [--out _site] [--release release.json]

--release reads a saved `gh api repos/406labs/player/releases/latest` response
instead of calling the API, for building offline. GITHUB_TOKEN, when set, is sent
to avoid the anonymous rate limit. GOATCOUNTER, when set to a GoatCounter site
code, adds its cookieless visit counter and the page's note about it. In GitHub
Actions, the version is also written to the step's outputs.
"""

import argparse
import datetime
import html
import json
import os
import re
import shutil
import sys
import urllib.request
from pathlib import Path

REPO = "406labs/player"
SITE = Path(__file__).resolve().parent
# Files copied next to the page. Everything else in site/ is source.
ASSETS = ["style.css", "platform.js", "media", "fonts"]


def latest_release(path):
    if path:
        return json.loads(Path(path).read_text())
    request = urllib.request.Request(f"https://api.github.com/repos/{REPO}/releases/latest",
                                     headers={"Accept": "application/vnd.github+json"})
    if os.environ.get("GITHUB_TOKEN"):
        request.add_header("Authorization", f"Bearer {os.environ['GITHUB_TOKEN']}")
    with urllib.request.urlopen(request, timeout=30) as response:
        return json.load(response)


def size(n):
    return f"{n / 1e6:.0f} MB"


def fields(release):
    tag = release["tag_name"]
    version = tag.removeprefix("v")
    if release.get("draft") or release.get("prerelease") or not re.fullmatch(r"\d+\.\d+\.\d+", version):
        sys.exit(f"{tag} is not a stable release")
    published = datetime.date.fromisoformat(release["published_at"][:10])
    values = {
        "version": version,
        # The site can deploy before the new stable packages are published.
        "glibc-x64": "2.35" if tuple(map(int, version.split("."))) >= (1, 4, 0) else "2.39",
        "tag": tag,
        "notes": release["html_url"],
        "date": f"{published:%B} {published.day}, {published.year}",
        "date-iso": published.isoformat(),
    }
    prefix = f"Player-{version}-"
    for asset in release["assets"]:
        name = asset["name"]
        if not name.startswith(prefix) or name.endswith(".sha256"):
            continue
        # For example "macOS-arm64.dmg" or "Linux-x86_64.AppImage".
        key = name.removeprefix(prefix)
        values[f"url:{key}"] = asset["browser_download_url"]
        values[f"size:{key}"] = size(asset["size"])
        values[f"name:{key}"] = name
    return values


def render(template, values):
    missing = set()

    def fill(match):
        key = match.group(1)
        if key not in values:
            missing.add(key)
            return match.group(0)
        return html.escape(values[key], quote=True)

    page = re.sub(r"\{\{([^{}]+)\}\}", fill, template)
    if missing:
        sys.exit("The release has nothing for: " + ", ".join(sorted(missing)))
    return page


def handset(page):
    """Set each display heading letter by letter, so the caps sit slightly off the
    baseline like hand-set title cards. The heading keeps its words as its label."""

    def setting(match):
        tag, kind, attrs, inner = match.groups()
        words = html.unescape(re.sub(r"<[^>]+>", "", inner)).split()
        if "aria-label=" not in attrs:
            attrs += f' aria-label="{html.escape(" ".join(words), quote=True)}"'
        letters = " ".join(
            '<span class="w" aria-hidden="true">'
            + "".join(f'<span class="ch">{html.escape(c)}</span>' for c in word) + "</span>"
            for word in words)
        return f'<{tag} class="{kind}"{attrs}>{letters}</{tag}>'

    return re.sub(r'<(h[12]) class="(display|title)"([^>]*)>(.*?)</\1>', setting, page, flags=re.S)


def analytics(page, code):
    """Keep the privacy note that matches whether visits are counted."""
    keep, drop = ("on", "off") if code else ("off", "on")
    page = re.sub(rf"\s*<!--privacy:{drop}-->.*?<!--/privacy:{drop}-->", "", page, flags=re.S)
    page = re.sub(rf"<!--/?privacy:{keep}-->", "", page)
    snippet = ""
    if code:
        if not re.fullmatch(r"[a-z0-9-]+", code):
            sys.exit(f"GOATCOUNTER must be a GoatCounter site code, not {code!r}")
        endpoint = f"https://{code}.goatcounter.com/count"
        snippet = (f'<script data-goatcounter="{endpoint}" async src="https://gc.zgo.at/count.js"></script>\n'
                   f'<noscript><img src="{endpoint}?p=/player/" alt="" width="1" height="1" style="position:absolute"></noscript>')
    return page.replace("<!-- analytics -->", snippet)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", default="_site")
    parser.add_argument("--release")
    args = parser.parse_args()

    values = fields(latest_release(args.release))
    page = render((SITE / "index.html").read_text(), values)
    page = handset(page)
    page = analytics(page, os.environ.get("GOATCOUNTER", "").strip())
    out = Path(args.out)
    if out.exists():
        shutil.rmtree(out)
    out.mkdir(parents=True)
    (out / "index.html").write_text(page)
    for name in ASSETS:
        source = SITE / name
        if source.is_dir():
            shutil.copytree(source, out / name)
        elif source.exists():
            shutil.copy2(source, out / name)
    (out / ".nojekyll").write_text("")
    print(f"Built Player {values['version']} into {out}")
    if os.environ.get("GITHUB_OUTPUT"):
        with open(os.environ["GITHUB_OUTPUT"], "a") as output:
            output.write(f"version={values['version']}\n")


if __name__ == "__main__":
    main()
