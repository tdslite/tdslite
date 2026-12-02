# _______________________________________________________
# Search engine metadata for the Doxygen API reference
#
# Doxygen's pages have no meta description, and every version
# of the site has its own copy of them. This adds, to each page
# in docs/reference/cpp-api/:
#
#  - <meta name="description">, from the page's title
#  - <link rel="canonical"> to the page in "latest", so search
#    engines index one copy
#
# Run after doxygen, from the repository root:
#   python docs/doxygen/postprocess.py
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

from __future__ import annotations

import html
import pathlib
import re

API_DIR = pathlib.Path("docs/reference/cpp-api")
BASE_URL = "https://tdslite.github.io/tdslite/latest/reference/cpp-api/"
SUFFIX = "in tdslite, the Microsoft SQL Server client library for Arduino, ESP32 and C++."

TITLE = re.compile(r"<title>(.*?)</title>", re.S)
KIND = re.compile(r"\s+(Struct|Class|Namespace|File|Union)( Template)? Reference$")


def describe(title: str) -> str:
    # e.g. "tdslite: tdsl::detail::tdsl_driver< NetImpl > Struct Template Reference"
    name = html.unescape(title).split(":", 1)[-1].strip()
    match = KIND.search(name)
    if match:
        symbol = KIND.sub("", name).replace("< ", "<").replace(" >", ">")
        return f"C++ API reference of the {symbol} {match.group(1).lower()} {SUFFIX}"
    return f"C++ API reference: {name} {SUFFIX}" if name else f"C++ API reference {SUFFIX}"


def main() -> None:
    pages = sorted(API_DIR.glob("*.html"))
    if not pages:
        raise SystemExit(f"no pages in {API_DIR}; run doxygen first")
    for page in pages:
        text = page.read_text(encoding="utf-8")
        if 'rel="canonical"' in text:
            continue
        match = TITLE.search(text)
        if page.name == "index.html":
            description = ("The C++ API reference of tdslite, the Microsoft SQL Server client "
                           "library for Arduino, ESP32 and C++: the driver, result rows, query "
                           "parameters, server messages and network backends.")
        else:
            description = describe(match.group(1) if match else "")
        tags = (
            f'<meta name="description" content="{html.escape(description)}"/>\n'
            f'<link rel="canonical" href="{BASE_URL}{page.name}"/>\n'
        )
        page.write_text(text.replace("</head>", tags + "</head>", 1), encoding="utf-8")
    print(f"postprocess: {len(pages)} pages")


if __name__ == "__main__":
    main()
