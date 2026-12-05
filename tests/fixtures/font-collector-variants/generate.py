# SPDX-License-Identifier: CC0-1.0
"""Add typographic and Win32 name pairs to the CC0 GDI fixtures."""

from pathlib import Path

from fontTools.ttLib import TTFont

out = Path(__file__).resolve().parent
for source, weight, width, qualifier, style in (
    ("regular.ttf", 600, 5, "Semibold", "Regular"),
    ("regular.ttf", 400, 3, "Condensed", "Regular"),
    ("bold.ttf", 700, 3, "Condensed", "Bold"),
):
    font = TTFont(out.parent / "gdi-fonts" / source, recalcTimestamp=False)
    family = "Aegisub Export"
    variant = qualifier if style == "Regular" else f"{qualifier} {style}"
    full_name = f"{family} {variant}"
    names = {1: f"{family} {qualifier}", 2: style, 3: full_name, 4: full_name,
             6: full_name.replace(" ", ""), 16: family, 17: variant}
    for record in font["name"].names:
        if record.nameID in names:
            record.string = names[record.nameID].encode(record.getEncoding())
    font["OS/2"].usWeightClass = weight
    font["OS/2"].usWidthClass = width
    font.save(out / (variant.lower().replace(" ", "-") + ".ttf"))
