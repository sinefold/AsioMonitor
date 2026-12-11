#!/usr/bin/env python3
"""Extract a SineFold EQ profile from an Oratory1990 preset PDF.

Oratory1990 publishes one PDF per headphone. Each PDF contains a "Filter
Settings" table (10 bands of type / frequency / gain / Q / BW) and a title of
the form "EQ setting for <make> <model>". This script turns such a PDF into the
`sinefold-eq` JSON that the Monitor app loads (see Source/config/Settings.cpp),
and optionally renders two PNG crops so the source of every field is visible:

  <name>.json                 the profile
  <name>-title.png            the "EQ setting for ..." heading
  <name>-filter-settings.png  the Filter Settings table

Requires PyMuPDF (`py -m pip install pymupdf`).

Usage:
    py tools/extract-oratory-preset.py preset.pdf [more.pdf ...]
    py tools/extract-oratory-preset.py --out out/presets --no-render preset.pdf

Values are read, not recomputed: gains, frequencies and Q come from the table
verbatim. The BW column is ignored because the SineFold bands are Q-based.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import sys
from pathlib import Path

import pymupdf

BAND_COUNT = 10

TYPE_NAMES = {
    "PEAK": "peak",
    "LOW_SHELF": "lowShelf",
    "HIGH_SHELF": "highShelf",
}

# "Band 4 PEAK 335 Hz 5,7 dB 1,3 1,08"
BAND_RE = re.compile(
    r"Band\s+(\d+)\s+([A-Z_]+)\s*([0-9][0-9.,]*)\s*Hz\s*(-?[0-9][0-9.,]*)\s*dB"
    r"\s*([0-9][0-9.,]*)",
    re.IGNORECASE,
)

# The oldest sheets put the columns the other way round:
# "Band 1 8,5 Hz 0,5 10,0 dB PEAK".
LEGACY_BAND_RE = re.compile(
    r"Band\s+(\d+)\s+([0-9][0-9.,]*)\s*Hz\s+([0-9][0-9.,]*)\s+(-?[0-9][0-9.,]*)\s*dB"
    r"\s+([A-Z_]+)",
    re.IGNORECASE,
)

TITLE_RE = re.compile(r"EQ setting for[ \t]*(?P<same>[^\n]*)", re.IGNORECASE)
PREAMP_RE = re.compile(
    r"(?:Preamp gain|Preamp|Pre-gain(?: to avoid clipping)?)\s*:\s*(-?[0-9][0-9.,]*)\s*dB",
    re.IGNORECASE,
)


def parse_number(text: str) -> float:
    """Oratory1990 writes decimals with a comma ("-4,6", "0,71")."""
    return float(text.replace(",", "."))


def json_number(value: float) -> int | float:
    """Emit 40 rather than 40.0, matching the hand-written profiles."""
    return int(value) if float(value).is_integer() else value


BAND_LINE_RE = re.compile(
    r'\{\s*"type": "(?P<type>\w+)",\s*"frequency": (?P<frequency>[\d.]+),\s*'
    r'"gainDb": (?P<gainDb>-?[\d.]+),\s*"q": (?P<q>[\d.]+)\s*\}'
)


# --- Preamp normalisation -------------------------------------------------
#
# A direct port of Source/dsp/Eq.cpp, so a generated profile carries the same
# preamp the Normalise button would set at 48 kHz. Keep these in step if the
# DSP constants change.

SAMPLE_RATE = 48000.0
PEAK_GRID_POINTS = 1024
DISPLAY_MIN_HZ = 20.0
DISPLAY_MAX_HZ = 20000.0
MIN_FREQ_HZ = 10.0
MAX_FREQ_HZ = 30000.0
MIN_GAIN_DB = -30.0
MAX_GAIN_DB = 30.0
MIN_Q = 0.05
MAX_Q = 20.0
MIN_PREAMP_DB = -48.0
MAX_PREAMP_DB = 24.0
NEUTRAL_GAIN_DB = 1.0e-4


def _clamp(value: float, low: float, high: float) -> float:
    return max(low, min(high, value))


def band_coefficients(band: dict) -> tuple[float, float, float, float, float]:
    """b0, b1, b2, a1, a2 for one band (RBJ cookbook, as the app implements it)."""
    sample_rate = SAMPLE_RATE
    frequency = _clamp(band["frequency"], MIN_FREQ_HZ,
                       min(MAX_FREQ_HZ, sample_rate * 0.49))
    q = _clamp(band["q"], MIN_Q, MAX_Q)
    gain_db = _clamp(band["gainDb"], MIN_GAIN_DB, MAX_GAIN_DB)
    amplitude = 10.0 ** (gain_db / 40.0)

    w0 = 2.0 * math.pi * frequency / sample_rate
    cos_w0 = math.cos(w0)
    alpha = math.sin(w0) / (2.0 * q)

    if band["type"] == "lowShelf":
        sqrt_a = math.sqrt(amplitude)
        b0 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cos_w0 + 2.0 * sqrt_a * alpha)
        b1 = 2.0 * amplitude * ((amplitude - 1.0) - (amplitude + 1.0) * cos_w0)
        b2 = amplitude * ((amplitude + 1.0) - (amplitude - 1.0) * cos_w0 - 2.0 * sqrt_a * alpha)
        a0 = (amplitude + 1.0) + (amplitude - 1.0) * cos_w0 + 2.0 * sqrt_a * alpha
        a1 = -2.0 * ((amplitude - 1.0) + (amplitude + 1.0) * cos_w0)
        a2 = (amplitude + 1.0) + (amplitude - 1.0) * cos_w0 - 2.0 * sqrt_a * alpha
    elif band["type"] == "highShelf":
        sqrt_a = math.sqrt(amplitude)
        b0 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cos_w0 + 2.0 * sqrt_a * alpha)
        b1 = -2.0 * amplitude * ((amplitude - 1.0) + (amplitude + 1.0) * cos_w0)
        b2 = amplitude * ((amplitude + 1.0) + (amplitude - 1.0) * cos_w0 - 2.0 * sqrt_a * alpha)
        a0 = (amplitude + 1.0) - (amplitude - 1.0) * cos_w0 + 2.0 * sqrt_a * alpha
        a1 = 2.0 * ((amplitude - 1.0) - (amplitude + 1.0) * cos_w0)
        a2 = (amplitude + 1.0) - (amplitude - 1.0) * cos_w0 - 2.0 * sqrt_a * alpha
    else:
        b0 = 1.0 + alpha * amplitude
        b1 = -2.0 * cos_w0
        b2 = 1.0 - alpha * amplitude
        a0 = 1.0 + alpha / amplitude
        a1 = -2.0 * cos_w0
        a2 = 1.0 - alpha / amplitude

    if abs(a0) < 1.0e-12:
        return (1.0, 0.0, 0.0, 0.0, 0.0)

    return (b0 / a0, b1 / a0, b2 / a0, a1 / a0, a2 / a0)


def magnitude_db(coefficients, frequency_hz: float) -> float:
    frequency = _clamp(frequency_hz, 0.0, SAMPLE_RATE * 0.5)
    w = 2.0 * math.pi * frequency / SAMPLE_RATE
    return magnitude_db_at(coefficients, math.cos(w), math.sin(w))


def magnitude_db_at(coefficients, cos_w: float, sin_w: float) -> float:
    b0, b1, b2, a1, a2 = coefficients
    cos_2w = 2.0 * cos_w * cos_w - 1.0
    sin_2w = 2.0 * sin_w * cos_w

    num_real = b0 + b1 * cos_w + b2 * cos_2w
    num_imag = -(b1 * sin_w + b2 * sin_2w)
    den_real = 1.0 + a1 * cos_w + a2 * cos_2w
    den_imag = -(a1 * sin_w + a2 * sin_2w)

    num_power = num_real * num_real + num_imag * num_imag
    den_power = den_real * den_real + den_imag * den_imag
    return 10.0 * math.log10(max(num_power / max(den_power, 1.0e-30), 1.0e-24))


def peak_db(bands: list[dict]) -> float:
    prepared = [band_coefficients(band) for band in bands
                if abs(band["gainDb"]) >= NEUTRAL_GAIN_DB]
    if not prepared:
        return 0.0

    def response(cos_w: float, sin_w: float) -> float:
        return sum(magnitude_db_at(coefficients, cos_w, sin_w) for coefficients in prepared)

    upper = min(DISPLAY_MAX_HZ, SAMPLE_RATE * 0.5 * 0.999)
    peak = -math.inf
    for i in range(PEAK_GRID_POINTS):
        t = i / (PEAK_GRID_POINTS - 1)
        w = 2.0 * math.pi * (DISPLAY_MIN_HZ * (upper / DISPLAY_MIN_HZ) ** t) / SAMPLE_RATE
        peak = max(peak, response(math.cos(w), math.sin(w)))

    # A high-Q peak can fall between two log-spaced points.
    for band in bands:
        if abs(band["gainDb"]) < NEUTRAL_GAIN_DB:
            continue
        frequency = _clamp(band["frequency"], DISPLAY_MIN_HZ, upper)
        w = 2.0 * math.pi * frequency / SAMPLE_RATE
        peak = max(peak, response(math.cos(w), math.sin(w)))

    return peak if math.isfinite(peak) else 0.0


def normalised_preamp_db(bands: list[dict]) -> float:
    """The preamp that aims the highest point at 0 dB, floored to 0.1 dB."""
    target = _clamp(-peak_db(bands), MIN_PREAMP_DB, MAX_PREAMP_DB)
    return _clamp(math.floor(target * 10.0) / 10.0, MIN_PREAMP_DB, MAX_PREAMP_DB)


def to_json_text(profile: dict) -> str:
    """Pretty JSON with one band per line, as in profiles/Oratory1990-ATH-M50X.json."""
    text = json.dumps(profile, indent=2)
    text = BAND_LINE_RE.sub(
        lambda m: (
            '{{ "type": "{type}", "frequency": {frequency}, '
            '"gainDb": {gainDb}, "q": {q} }}'
        ).format(**m.groupdict()),
        text,
    )
    return text + "\n"


def clean_title(raw: str) -> str:
    """Collapse the heading's whitespace; keep make, model and variant notes."""
    return " ".join(raw.split())


def file_stem(model: str) -> str:
    """'Audio Technica ATH-M50x (Dekoni pads)' -> 'Oratory1990-...-Dekoni-pads'.

    The whole "EQ setting for ..." heading becomes the file name, so variants
    stay distinct; only characters Windows rejects are replaced.
    """
    model = re.sub(r"[^A-Za-z0-9._-]+", "-", model.strip()).strip("-")
    return f"Oratory1990-{model}"


def band_matches(text: str):
    """(match, modern-layout?) pairs; older sheets list Q before gain."""
    matches = [(match, True) for match in BAND_RE.finditer(text)]
    if not matches:
        matches = [(match, False) for match in LEGACY_BAND_RE.finditer(text)]
    return matches


def clamp_to_app_range(band: dict, index: int, warnings: list[str]) -> dict:
    """Keep stored values inside the range the app accepts, so the JSON played
    back is exactly the JSON written (see clampedEqBand in Settings.cpp)."""
    limits = {
        "frequency": (MIN_FREQ_HZ, MAX_FREQ_HZ),
        "gainDb": (MIN_GAIN_DB, MAX_GAIN_DB),
        "q": (MIN_Q, MAX_Q),
    }
    for key, (low, high) in limits.items():
        value = band[key]
        clamped = _clamp(value, low, high)
        if clamped != value:
            warnings.append(f"band {index}: {key} {value} clamped to {clamped}")
            band[key] = json_number(clamped) if key == "frequency" else clamped
    return band


def model_of(text: str, pdf: Path, warnings: list[str]) -> str:
    """The headphone name from "EQ setting for ...".

    Older presets draw that heading as outlines, so it has no extractable text;
    those fall back to the PDF's own file name, which is the same model name.
    """
    match = TITLE_RE.search(text)
    if match and match.group("same").strip():
        return clean_title(match.group("same"))

    # The heading may be laid out on the line below, but never follow it into
    # the preamp value that sits under it.
    marker = text.find("EQ setting for")
    if marker >= 0:
        following = text[marker + len("EQ setting for"):].split("\n")[1:2]
        if following:
            candidate = following[0].strip()
            if candidate and not candidate.lower().startswith(("pre", "-", "0", "1", "2", "3",
                                                               "4", "5", "6", "7", "8", "9")):
                return clean_title(candidate)

    warnings.append(f"heading has no text; named after the file ({pdf.stem})")
    return clean_title(humanise_stem(pdf.stem))


def humanise_stem(stem: str) -> str:
    """'AKG-K812-diffuse-field' -> 'AKG-K812 diffuse field' for display.

    Dashes that introduce a lowercase word become spaces; dashes inside a model
    code (AKG-K812, ATH-M50x, HD25-1) stay. The slug used for the file name is
    unchanged either way.
    """
    return re.sub(r"-(?=[a-z])", " ", stem)


def extract(pdf: Path, preamp_mode: str = "normalised") -> tuple[dict, dict, list[str], pymupdf.Document]:
    warnings: list[str] = []
    doc = pymupdf.open(pdf)
    text = "\n".join(page.get_text() for page in doc)

    model = model_of(text, pdf, warnings)

    bands = []
    for match, modern in band_matches(text):
        index = int(match.group(1))
        if modern:
            raw_type, frequency, gain, q = (match.group(2), match.group(3),
                                            match.group(4), match.group(5))
        else:
            raw_type, frequency, q, gain = (match.group(5), match.group(2),
                                            match.group(3), match.group(4))
        raw_type = raw_type.upper()
        if raw_type not in TYPE_NAMES:
            warnings.append(f"band {index}: {raw_type} has no SineFold equivalent, left flat")
            continue
        band = {
            "type": TYPE_NAMES[raw_type],
            # Frequency is a whole Hz value; gains and Qs are floats so they
            # keep one decimal ("2.0"), as in the hand-written files.
            "frequency": json_number(parse_number(frequency)),
            "gainDb": parse_number(gain),
            "q": parse_number(q),
        }
        clamped = clamp_to_app_range(band, index, warnings)
        bands.append((index, clamped))

    bands.sort(key=lambda item: item[0])
    if not bands:
        raise ValueError(f"{pdf.name}: no filter bands found")
    if len(bands) > BAND_COUNT:
        raise ValueError(
            f"{pdf.name}: {len(bands)} bands, more than the {BAND_COUNT} the app has"
        )
    if len(bands) < BAND_COUNT:
        warnings.append(f"{BAND_COUNT - len(bands)} unused band slot(s), left flat")
    indices = [index for index, _ in bands]
    if indices != sorted(set(indices)) or indices[-1] > BAND_COUNT:
        raise ValueError(f"{pdf.name}: unexpected band numbering {indices}")

    preamp = PREAMP_RE.search(text)
    if preamp:
        published_preamp = json_number(parse_number(preamp.group(1)))
    else:
        published_preamp = None
        warnings.append("no preamp value in the PDF")

    profile = {
        "format": "sinefold-eq",
        "version": 1,
        "name": file_stem(model),
        "title": model,
        "eq": {
            "preampDb": json_number(normalised_preamp_db([band for _, band in bands])),
            "bands": [band for _, band in bands],
        },
    }

    if preamp_mode == "published":
        if published_preamp is None:
            warnings.append("published preamp requested but missing; normalised instead")
        else:
            profile["eq"]["preampDb"] = published_preamp

    meta = {
        "model": model,
        "version": version_of(text),
        "date": date_of(text),
        "publishedPreampDb": published_preamp,
    }
    return profile, meta, warnings, doc

def version_of(text: str) -> str | None:
    match = re.search(r"\bv(\d+(?:\.\d+)*)\b", text)
    return match.group(1) if match else None


def date_of(text: str) -> str | None:
    match = re.search(r"\b(\d{2}\.\d{2}\.\d{2,4})\b", text)
    return match.group(1) if match else None


def union(rects: list[pymupdf.Rect], pad: float) -> pymupdf.Rect | None:
    if not rects:
        return None
    rect = pymupdf.Rect(rects[0])
    for other in rects[1:]:
        rect |= other
    return rect + (-pad, -pad, pad, pad)


def render_crops(doc: pymupdf.Document, model: str, stem: str, out_dir: Path, dpi: int) -> list[Path]:
    """Crop the two regions the profile is read from, so the result is checkable."""
    page = doc[0]
    words = page.get_text("words")  # x0, y0, x1, y1, word, block, line, word_no
    written: list[Path] = []

    title_words = title_line_words(words)
    title_rect = union([pymupdf.Rect(w[:4]) for w in title_words], 6)
    if title_rect:
        path = out_dir / f"{stem}-title.png"
        page.get_pixmap(dpi=dpi, clip=title_rect).save(path)
        written.append(path)

    table_rect = table_region(words)
    if table_rect:
        path = out_dir / f"{stem}-filter-settings.png"
        page.get_pixmap(dpi=dpi, clip=table_rect).save(path)
        written.append(path)

    return written


def table_region(words) -> pymupdf.Rect | None:
    """Bounding box of the "Filter Settings" panel.

    The panel is recognised by its ten "Band" row labels; the column header row
    and the black title bar sit just above them. Words are clipped to the panel's
    column band so plot axis labels elsewhere on the page do not widen the crop.
    """
    labels = [w for w in words if w[4] == "Band"]
    if not labels:
        return None

    top = min(w[1] for w in labels)
    bottom = max(w[3] for w in labels)
    panel = [
        w for w in words
        if w[1] >= top - 25 and w[3] <= bottom + 2 and w[0] >= 50 and w[2] <= 270
    ]
    return union([pymupdf.Rect(w[:4]) for w in panel], 7)


def title_line_words(words, tolerance: float = 4.0) -> list:
    """Every word sharing a line with "EQ setting for", from the "EQ" onwards."""
    anchor = next((w for w in words if w[4].lower() == "setting"), None)
    if anchor is None:
        return []
    centre = (anchor[1] + anchor[3]) / 2
    line = [w for w in words if abs((w[1] + w[3]) / 2 - centre) <= tolerance]
    left = min(w[0] for w in line)
    return [w for w in line if w[2] >= left]


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("pdfs", nargs="+", type=Path)
    parser.add_argument("--out", type=Path, default=Path("out/oratory-presets"))
    parser.add_argument("--no-render", action="store_true", help="skip the PNG crops")
    parser.add_argument("--dpi", type=int, default=200)
    parser.add_argument(
        "--preamp",
        choices=("normalised", "published"),
        default="normalised",
        help="normalised (default): the app's Normalise value; published: as printed in the PDF",
    )
    args = parser.parse_args(argv)

    args.out.mkdir(parents=True, exist_ok=True)
    failures = 0
    written_stems: dict[str, int] = {}

    for pdf in args.pdfs:
        try:
            profile, meta, warnings, doc = extract(pdf, args.preamp)
        except (ValueError, OSError) as exc:
            print(f"FAIL {exc}", file=sys.stderr)
            failures += 1
            continue

        stem = profile["name"]
        if stem in written_stems:
            written_stems[stem] += 1
            stem = f"{stem}-{written_stems[stem]}"
            profile["name"] = stem
        else:
            written_stems[profile["name"]] = 1
        json_path = args.out / f"{stem}.json"
        json_path.write_text(to_json_text(profile), encoding="utf-8")

        print(f"OK   {pdf.name} -> {json_path}")
        print(f"     {meta['model']}  (v{meta['version']}, {meta['date']})")
        print(
            f"     preamp {profile['eq']['preampDb']} dB "
            f"(PDF prints {meta['publishedPreampDb']} dB), "
            f"{len(profile['eq']['bands'])} bands"
        )

        for warning in warnings:
            print(f"     warn: {warning}")

        if not args.no_render:
            for image in render_crops(doc, meta["model"], stem, args.out, args.dpi):
                print(f"     crop {image}")

    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
