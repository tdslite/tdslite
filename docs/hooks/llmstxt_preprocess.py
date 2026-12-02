# _______________________________________________________
# HTML preprocessing for the Markdown copies of the pages
# (llms.txt, llms-full.txt, <page>/index.md)
#
# The llmstxt plugin's own cleanup removes the labels of content
# tabs, which leaves e.g. the Arduino, PlatformIO and ESP-IDF
# install steps run together with nothing to tell them apart. It
# also turns admonition titles into stray lines. This runs instead
# of that cleanup (autoclean: false in mkdocs.yml): it labels each
# tab and keeps admonition and <details> titles, then applies the
# plugin's cleanup.
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

from __future__ import annotations

from bs4 import BeautifulSoup, Tag

# The plugin's cleanup: removes images, permalinks, emojis, tab
# labels and line numbers. (mkdocs-llmstxt is pinned in
# docs/requirements.txt; this is not part of its public API.)
from mkdocs_llmstxt._internal.preprocess import autoclean


def _bold_paragraph(soup: BeautifulSoup, text: str) -> Tag:
    p = soup.new_tag("p")
    strong = soup.new_tag("strong")
    strong.string = text
    p.append(strong)
    return p


def _label_tabs(soup: BeautifulSoup) -> None:
    """Start each tab's content with its label, e.g. "PlatformIO:"."""
    for tabbed_set in soup.select("div.tabbed-set"):
        labels = [label.get_text(strip=True) for label in tabbed_set.select("div.tabbed-labels > label")]
        blocks = tabbed_set.select("div.tabbed-content > div.tabbed-block")
        for label, block in zip(labels, blocks):
            block.insert(0, _bold_paragraph(soup, f"{label}:"))


def _keep_admonition_titles(soup: BeautifulSoup) -> None:
    """Turn admonitions into blockquotes that start with "Note: <title>"."""
    for admonition in soup.select("div.admonition"):
        kinds = [c for c in admonition.get("class", []) if c != "admonition"]
        kind = kinds[0].capitalize() if kinds else "Note"
        title = admonition.select_one("p.admonition-title")
        text = title.get_text(strip=True) if title else ""
        heading = f"{kind}: {text}" if text and text.lower() != kind.lower() else kind
        if title:
            title.replace_with(_bold_paragraph(soup, heading))
        else:
            admonition.insert(0, _bold_paragraph(soup, heading))
        admonition.name = "blockquote"
        admonition.attrs = {}


def _keep_details_summaries(soup: BeautifulSoup) -> None:
    """Turn collapsible blocks into a bold title followed by their content."""
    for details in soup.select("details"):
        summary = details.find("summary")
        if summary:
            summary.replace_with(_bold_paragraph(soup, summary.get_text(strip=True)))
        details.name = "div"
        details.attrs = {}


def preprocess(soup: BeautifulSoup, output: str) -> None:  # noqa: ARG001
    _label_tabs(soup)
    _keep_admonition_titles(soup)
    _keep_details_summaries(soup)
    autoclean(soup)
