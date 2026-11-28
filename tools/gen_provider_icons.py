"""Compile the Agent provider marks in design/icons/providers.

Each mark keeps its own colors: a path's `fill` is its light-theme color and
`data-dark` its dark-theme color; `currentColor` follows the text color. The
viewBox origin is kept so the native view can offset the paths.

Usage: gen_provider_icons.py <design/icons/providers> <output.hpp>
"""

from pathlib import Path
import sys
import xml.etree.ElementTree as ET

from gen_icon_packs import normalize

MARKS = ("claude", "openai", "opencode", "cursor", "acp")


def color(value: str | None) -> str:
    if value is None or value == "currentColor":
        return "0u"
    digits = value.lstrip("#")
    if len(digits) != 6:
        raise ValueError(f"Unsupported color {value!r}")
    return f"0xFF{digits.upper()}u"


def main() -> None:
    source, output = map(Path, sys.argv[1:])
    blocks, entries = [], []
    for name in MARKS:
        svg = "\n".join(
            line for line in (source / f"{name}.svg").read_text(encoding="utf-8").splitlines()
            if not line.startswith("#")
        )
        root = ET.fromstring(svg)
        x, y, width, height = map(float, root.attrib["viewBox"].split())
        layers = []
        for element in root:
            if element.tag.rsplit("}", 1)[-1] != "path" or "transform" in element.attrib:
                raise ValueError(f"Unsupported SVG element in {name}")
            fill = element.get("fill")
            dark = element.get("data-dark", fill)
            evenodd = element.get("fill-rule") == "evenodd"
            data = normalize(element.attrib["d"])
            layers.append(
                f'    {{LR"(F{0 if evenodd else 1} {data})", {color(fill)}, {color(dark)}}},'
            )
        identifier = "k" + "".join(part.title() for part in name.split("-")) + "Layers"
        blocks.append(f"inline constexpr Layer {identifier}[] = {{\n" + "\n".join(layers) + "\n};")
        entries.append(f'    {{"{name}", {x:g}, {y:g}, {width:g}, {height:g}, {identifier}}},')
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(
        "// Generated from design/icons/providers; do not edit. The marks come from\n"
        "// T3 Code (MIT); see design/icons/providers/LICENSE.t3code.\n"
        "#pragma once\n#include <cstdint>\n#include <span>\n#include <string_view>\n"
        "namespace kr::design::provider_icons {\n"
        "// A color of 0 follows the text color.\n"
        "struct Layer { std::wstring_view data; std::uint32_t light; std::uint32_t dark; };\n"
        "struct Mark { std::string_view key; double x, y, width, height; std::span<const Layer> layers; };\n"
        + "\n".join(blocks)
        + "\ninline constexpr Mark kMarks[] = {\n" + "\n".join(entries) + "\n};\n"
        "}  // namespace kr::design::provider_icons\n",
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
