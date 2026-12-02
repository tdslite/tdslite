# _______________________________________________________
# MkDocs hook: builds the sections of llms.txt from the nav
#
# The llmstxt plugin lists pages in sections, each with a short
# description. Instead of keeping a second copy of the nav and the
# page descriptions in mkdocs.yml, this hook derives them: every
# top-level nav entry becomes a section, and each page's
# `description` front matter (also its <meta name="description">)
# becomes its note in llms.txt.
#
# SPDX-License-Identifier:    MIT
# _______________________________________________________

from __future__ import annotations

import os

from mkdocs.config.defaults import MkDocsConfig
from mkdocs.utils import meta


def _pages(entry) -> list[str]:
    """The Markdown files under a nav entry, in nav order."""
    if isinstance(entry, str):
        # Skip external links, e.g. CONTRIBUTING.md on GitHub
        return [entry] if entry.endswith(".md") and "://" not in entry else []
    if isinstance(entry, list):
        return [page for item in entry for page in _pages(item)]
    if isinstance(entry, dict):
        return [page for value in entry.values() for page in _pages(value)]
    return []


def _description(docs_dir: str, page: str) -> str:
    with open(os.path.join(docs_dir, page), encoding="utf-8") as f:
        _, data = meta.get_data(f.read())
    return str(data.get("description", "")).strip()


def on_config(config: MkDocsConfig) -> MkDocsConfig:
    plugin = config.plugins.get("llmstxt")
    if plugin is None:
        return config

    sections: dict[str, list[dict[str, str]]] = {}
    for entry in config.nav or []:
        # A top-level page ("Home: index.md") goes into "Overview"
        if isinstance(entry, dict):
            title, value = next(iter(entry.items()))
            name = title if isinstance(value, list) else "Overview"
        else:
            name, value = "Overview", entry
        for page in _pages(value):
            sections.setdefault(name, []).append(
                {page: _description(config.docs_dir, page)})

    plugin.config["sections"] = sections
    return config


def on_page_markdown(markdown: str, *, page, **kwargs) -> str:
    """Use the page's last commit date as its <lastmod> in the sitemap.

    The git-revision-date-localized plugin (which runs before hooks)
    puts the date into the page's metadata; MkDocs' sitemap uses
    page.update_date, which is the build date otherwise.
    """
    date = page.meta.get("git_revision_date_localized_raw_iso_date")
    if date:
        page.update_date = date
    return markdown


def on_post_build(*, config: MkDocsConfig, **kwargs) -> None:
    """Add the Doxygen API reference's pages to the sitemap.

    MkDocs copies them as static files, so its sitemap leaves them out.
    Only the pages of classes, structs, namespaces and files are added,
    not Doxygen's member lists and search pages.
    """
    import gzip
    from xml.sax.saxutils import escape

    site = config.site_dir
    api_dir = os.path.join(site, "reference", "cpp-api")
    sitemap = os.path.join(site, "sitemap.xml")
    if not os.path.isdir(api_dir) or not os.path.isfile(sitemap):
        return

    kinds = ("class", "struct", "namespace", "union")
    names = sorted(
        name for name in os.listdir(api_dir)
        if name.endswith(".html") and not name.endswith("-members.html")
        and (name == "index.html" or name.startswith(kinds) or name.endswith("_8hpp.html")))
    if not names:
        return

    base = config.site_url.rstrip("/") + "/reference/cpp-api/"
    entries = "".join(
        f"    <url>\n         <loc>{escape(base + name)}</loc>\n    </url>\n" for name in names)
    with open(sitemap, encoding="utf-8") as f:
        xml = f.read()
    xml = xml.replace("</urlset>", entries + "</urlset>", 1)
    with open(sitemap, "w", encoding="utf-8") as f:
        f.write(xml)
    with gzip.open(sitemap + ".gz", "wb") as f:
        f.write(xml.encode("utf-8"))
