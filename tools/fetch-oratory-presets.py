#!/usr/bin/env python3
"""Download every Oratory1990 preset PDF and write a SineFold profile for each.

The index lives at reddit.com/r/oratory1990/wiki/index/list_of_presets, which
serves a login/JS challenge to non-browser clients, so the index is taken from
the newest usable Wayback Machine snapshot (or a local copy passed with
--index). Each row links to one PDF on Dropbox; the PDFs are cached in
--pdf-dir and the profiles are written to --profiles by
extract-oratory-preset.py, with the preamp normalised the way the app's
Normalise button would.

Downloads are resumable: a cached PDF that still looks like a PDF is not
fetched again, so an interrupted run can simply be repeated.

    py tools/fetch-oratory-presets.py                 # everything
    py tools/fetch-oratory-presets.py --limit 20      # smoke test
    py tools/fetch-oratory-presets.py --jobs 4        # be gentler on Dropbox
"""

from __future__ import annotations

import argparse
import html
import importlib.util
import json
import re
import time
import urllib.parse
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

INDEX_URL = "https://www.reddit.com/r/oratory1990/wiki/index/list_of_presets/"
CDX_URL = (
    "http://web.archive.org/cdx/search/cdx?url=reddit.com/r/oratory1990/wiki/"
    "index/list_of_presets/&output=json&filter=statuscode:200&limit=-25"
)
USER_AGENT = (
    "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
    "(KHTML, like Gecko) Chrome/120.0 Safari/537.36"
)
MIN_INDEX_BYTES = 50_000
MIN_PDF_BYTES = 10_000
LINK_RE = re.compile(r'href="(https://www\.dropbox\.com/[^"]+)"')


def load_extractor():
    """Import tools/extract-oratory-preset.py (the file name has dashes)."""
    path = Path(__file__).with_name("extract-oratory-preset.py")
    spec = importlib.util.spec_from_file_location("oratory_extract", path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def get(url: str, timeout: int = 60) -> bytes:
    request = urllib.request.Request(url, headers={"User-Agent": USER_AGENT})
    with urllib.request.urlopen(request, timeout=timeout) as response:
        return response.read()


def looks_like_index(text: str) -> bool:
    return text.count("dropbox.com") > 100


def index_from_wayback() -> str:
    entries = json.loads(get(CDX_URL, timeout=120).decode("utf-8"))
    rows = entries[1:]  # first row is the header
    # Newest first; the challenge pages are a few KB.
    for row in reversed(rows):
        timestamp, original = row[1], row[2]
        try:
            text = get(f"https://web.archive.org/web/{timestamp}id_/{original}", timeout=180).decode(
                "utf-8", "replace"
            )
        except Exception as exc:  # noqa: BLE001 - any snapshot may be unusable
            print(f"  snapshot {timestamp} failed: {exc}")
            continue
        if len(text) >= MIN_INDEX_BYTES and looks_like_index(text):
            print(f"  using Wayback snapshot {timestamp}")
            return text
    raise SystemExit("no usable Wayback snapshot of the preset index")


def fetch_index(cache: Path) -> str:
    if cache.exists() and cache.stat().st_size >= MIN_INDEX_BYTES:
        text = cache.read_text(encoding="utf-8", errors="replace")
        if looks_like_index(text):
            print(f"index: {cache}")
            return text

    print("index: fetching")
    text = ""
    try:
        text = get(INDEX_URL, timeout=60).decode("utf-8", "replace")
    except Exception as exc:  # noqa: BLE001
        print(f"  live index unavailable: {exc}")

    if not looks_like_index(text):
        if text:
            print("  live index was a login/challenge page")
        text = index_from_wayback()

    cache.parent.mkdir(parents=True, exist_ok=True)
    cache.write_text(text, encoding="utf-8")
    print(f"index: cached {cache}")
    return text


def preset_links(index_html: str) -> list[tuple[str, str]]:
    """(pdf file name, dropbox url) for every preset row, in page order."""
    seen: set[str] = set()
    links: list[tuple[str, str]] = []
    for match in LINK_RE.finditer(index_html):
        url = with_direct_download(html.unescape(match.group(1)))
        if url in seen:
            continue
        seen.add(url)
        name = urllib.parse.unquote(urllib.parse.urlparse(url).path.rsplit("/", 1)[-1])
        if not name.lower().endswith(".pdf"):
            name = f"preset-{len(links):04d}.pdf"
        links.append((name, url))
    return links


def with_direct_download(url: str) -> str:
    parts = urllib.parse.urlsplit(url)
    query = urllib.parse.parse_qs(parts.query)
    query["dl"] = ["1"]
    return urllib.parse.urlunsplit(
        (parts.scheme, parts.netloc, parts.path, urllib.parse.urlencode(query, doseq=True), "")
    )


def cached_pdf(path: Path) -> bool:
    if not path.exists() or path.stat().st_size < MIN_PDF_BYTES:
        return False
    with path.open("rb") as handle:
        return handle.read(5).startswith(b"%PDF")


def download(name: str, url: str, pdf_dir: Path, attempts: int = 6) -> tuple[str, str]:
    target = pdf_dir / name
    if cached_pdf(target):
        return ("cached", "")

    last_error = ""
    for attempt in range(attempts):
        try:
            data = get(url, timeout=120)
            if not data.startswith(b"%PDF"):
                # Dropbox answers a plain page when it wants to slow us down.
                last_error = f"not a PDF ({len(data)} bytes)"
            else:
                target.write_bytes(data)
                return ("downloaded", "")
        except Exception as exc:  # noqa: BLE001 - network, 4xx and 5xx alike
            last_error = str(exc)
        time.sleep(min(2.0 * (2 ** attempt), 30.0))
    return ("failed", last_error)


def loose(text: str) -> str:
    return re.sub(r"[^a-z0-9]", "", text.lower())


def variant_suffix(entry: dict) -> str:
    """The part of a PDF's file name that tells it apart from the plain model."""
    model = entry["meta"]["model"]
    stem = Path(entry["pdf"]).stem
    target = loose(model)

    for split in range(len(stem) + 1):
        if loose(stem[:split]) == target:
            return slug(stem[split:])

    # The file name may be worded differently from the heading, so fall back to
    # the words it adds ("Samsung SM-R175 Galaxy Buds" -> "SM-R175").
    model_tokens = {token.lower() for token in re.findall(r"[A-Za-z0-9]+", model)}
    extra = [token for token in re.findall(r"[A-Za-z0-9]+", stem)
             if token.lower() not in model_tokens]
    return slug("-".join(extra))


def slug(text: str) -> str:
    return re.sub(r"[^A-Za-z0-9]+", "-", text).strip("-")


def assign_names(entries: list[dict]) -> None:
    """Name every profile after its model, disambiguating variants by file name.

    Several presets can share a heading ("EQ setting for Sennheiser HD660S");
    the plain PDF keeps the plain name and the others take whatever their file
    name adds, so "HD660S (linear subbass)" becomes "HD660S-linear-subbass"
    instead of an uninformative "-2".
    """
    groups: dict[str, list[dict]] = {}
    for entry in entries:
        groups.setdefault(entry["profile"]["name"].lower(), []).append(entry)

    taken: set[str] = set()
    for key in sorted(groups):
        group = sorted(groups[key], key=lambda e: e["pdf"].lower())
        plain = [e for e in group if loose(Path(e["pdf"]).stem) == loose(e["meta"]["model"])]
        primary = (plain or group)[0]
        taken.add(primary["profile"]["name"].lower())

        for entry in group:
            if entry is primary:
                continue
            base = entry["profile"]["name"]
            suffix = variant_suffix(entry)
            candidate = f"{base}-{suffix}" if suffix else base
            if candidate.lower() in taken:
                counter = 2
                while f"{candidate}-{counter}".lower() in taken:
                    counter += 1
                candidate = f"{candidate}-{counter}"
            entry["profile"]["name"] = candidate
            taken.add(candidate.lower())

            # Keep the display label readable: "Sennheiser HD660S (linear subbass)".
            if suffix:
                entry["profile"]["title"] = (
                    f'{entry["profile"]["title"]} ({suffix.replace("-", " ")})'
                )


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--index", type=Path, default=Path("out/oratory-index.html"))
    parser.add_argument("--pdf-dir", type=Path, default=Path("out/oratory-pdf"))
    parser.add_argument("--profiles", type=Path, default=Path("profiles"))
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--limit", type=int, default=0, help="only the first N presets")
    parser.add_argument(
        "--preamp",
        choices=("normalised", "published"),
        default="normalised",
        help="normalised (default) matches the app's Normalise button",
    )
    parser.add_argument(
        "--render",
        action="store_true",
        help="also write the PNG evidence crops into <pdf-dir>/crops",
    )
    parser.add_argument("--no-render", action="store_true", help=argparse.SUPPRESS)
    args = parser.parse_args(argv)
    render = args.render and not args.no_render

    extractor = load_extractor()
    index_html = fetch_index(args.index)
    links = preset_links(index_html)
    if args.limit:
        links = links[: args.limit]
    print(f"presets: {len(links)}")

    args.pdf_dir.mkdir(parents=True, exist_ok=True)
    args.profiles.mkdir(parents=True, exist_ok=True)
    crop_dir = args.pdf_dir / "crops"

    manifest_path = args.pdf_dir / "manifest.json"
    manifest: dict[str, dict] = {}

    failures: list[str] = []
    # Windows keeps the case of whichever file was created first, so clear any
    # case-variant of a name we are about to write.
    on_disk = {path.name.lower(): path for path in args.profiles.iterdir() if path.is_file()}
    counts = {"cached": 0, "downloaded": 0, "failed": 0}
    started = time.time()

    def handle(item: tuple[int, tuple[str, str]]) -> dict | None:
        position, (name, url) = item
        status, error = download(name, url, args.pdf_dir)
        counts[status] += 1
        if status == "failed":
            message = f"{name}: download failed: {error}"
            failures.append(message)
            print(f"[{position}] FAIL {message}")
            return None

        pdf = args.pdf_dir / name
        try:
            profile, meta, warnings, doc = extractor.extract(pdf, args.preamp)
        except (ValueError, OSError) as exc:
            message = f"{name}: {exc}"
            failures.append(message)
            print(f"[{position}] FAIL {message}")
            return None

        return {
            "position": position,
            "pdf": name,
            "url": url,
            "profile": profile,
            "meta": meta,
            "warnings": warnings,
        }

    positional = list(enumerate(links, start=1))
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        entries = [entry for entry in pool.map(handle, positional) if entry is not None]

    assign_names(entries)

    for entry in entries:
        profile, meta = entry["profile"], entry["meta"]
        stem = profile["name"]
        target = args.profiles / f"{stem}.json"

        stale = on_disk.get(target.name.lower())
        if stale is not None and stale.name != target.name:
            stale.unlink()
            on_disk.pop(target.name.lower(), None)

        target.write_text(extractor.to_json_text(profile), encoding="utf-8")
        on_disk[target.name.lower()] = target

        if render:
            crop_dir.mkdir(parents=True, exist_ok=True)
            with extractor.pymupdf.open(args.pdf_dir / entry["pdf"]) as doc:
                extractor.render_crops(doc, meta["model"], stem, crop_dir, 150)

        manifest[target.name] = {
            "model": meta["model"],
            "pdf": entry["pdf"],
            "url": entry["url"],
            "pdfVersion": meta["version"],
            "pdfDate": meta["date"],
            "publishedPreampDb": meta["publishedPreampDb"],
            "preampDb": profile["eq"]["preampDb"],
            "bands": len(profile["eq"]["bands"]),
            "warnings": entry["warnings"],
        }
        print(
            f"[{entry['position']}] {stem}  preamp {profile['eq']['preampDb']} dB "
            f"(PDF {meta['publishedPreampDb']})"
        )

    manifest_path.write_text(json.dumps(manifest, indent=2, sort_keys=True) + "\n",
                             encoding="utf-8")

    elapsed = time.time() - started
    print(
        f"\ndone in {elapsed / 60:.1f} min: {len(entries)} profiles, "
        f"{counts['downloaded']} downloaded, {counts['cached']} cached, "
        f"{len(failures)} failed"
    )
    print(f"manifest: {manifest_path}")

    if failures:
        report = args.pdf_dir / "failures.txt"
        report.write_text("\n".join(failures) + "\n", encoding="utf-8")
        print(f"failures: {report}")
        for message in failures[:20]:
            print(f"  {message}")
        if len(failures) > 20:
            print(f"  ... and {len(failures) - 20} more")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
