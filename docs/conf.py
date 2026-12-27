project = "Cairn"
copyright = "2026, Raja Babu"
author = "Raja Babu"
release = "0.1.0"

html_theme = "furo"
html_title = "Cairn " + release
html_baseurl = "https://cairn-sys.github.io/cairn/"
exclude_patterns = ["requirements.txt"]
primary_domain = "c"
highlight_language = "c"
nitpick_ignore = [("c:identifier", name) for name in ("uint32_t", "uint64_t", "size_t")]
linkcheck_anchors = False
