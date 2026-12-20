#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copyright 2026 Patrick Baumgartner
# Turns the manual (README.md in this folder) into a page for the browser: make_html.py <output.html>
# Pictures stay in bilder/ next to it. Needs python3-markdown; used by release.sh and win/package.sh.
import pathlib
import re
import sys

import markdown


def slug(text, sep):  # same anchors as GitHub
    return re.sub(r"[^\w\- ]", "", text.strip().lower()).replace(" ", sep)


src = pathlib.Path(__file__).with_name("README.md").read_text(encoding="utf-8")
body = markdown.markdown(src, extensions=["tables", "toc", "sane_lists"], extension_configs={"toc": {"slugify": slug}})
pathlib.Path(sys.argv[1]).write_text(f"""<!doctype html>
<html lang="de"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>VisualTV – Handbuch</title><style>
body {{ font: 16px/1.6 system-ui, "Segoe UI", sans-serif; max-width: 900px; margin: 0 auto; padding: 24px; color: #222; background: #fff; }}
h1, h2, h3 {{ line-height: 1.25; }} h2 {{ margin-top: 2em; }} a {{ color: #b0128a; }}
img {{ max-width: 100%; border-radius: 10px; }} hr {{ border: 0; border-top: 1px solid #ddd; margin: 2em 0; }}
table {{ border-collapse: collapse; }} th, td {{ border: 1px solid #ddd; padding: 6px 10px; text-align: left; vertical-align: top; }}
blockquote {{ margin: 1em 0; padding: .2em 1em; border-left: 4px solid #ff3fc5; background: #faf3f8; }}
code {{ background: #f2f2f2; padding: 1px 5px; border-radius: 4px; }}
@media (prefers-color-scheme: dark) {{ body {{ color: #eee; background: #15101d; }} a {{ color: #ff7ad6; }} th, td, hr {{ border-color: #443a52; }}
 blockquote {{ background: #241a30; }} code {{ background: #2b2238; }} }}
</style></head><body>
{body}
</body></html>
""", encoding="utf-8")
