"""Compares docs/api.rst with include/cairn/replica.h. Everything public must be described, with the
same types, and nothing else."""
import pathlib
import re
import sys

root = pathlib.Path(__file__).resolve().parent.parent
header = (root / "include/cairn/replica.h").read_text()
page = (root / "docs/api.rst").read_text()


def tidy(text):
    text = re.sub(r"\s+", " ", text).strip(" ;")
    return re.sub(r"\s*([*(),])\s*", r"\1", text)


code = re.sub(r"/\*.*?\*/", "", header, flags=re.S).replace("\\\n", " ")
declared = set()
for name, args in re.findall(r"#define (CAIRN_\w+)(\([^)]*\))? .", code):
    declared.add(("macro", tidy(name + args)))
code = re.sub(r"^#.*$", "", code, flags=re.M)
for name, body in re.findall(r"\benum (\w*) ?\{(.*?)\}", code, flags=re.S):
    names = re.findall(r"\b(CAIRN_\w+)\s*(?:=|,|$)", body.strip(), flags=re.M)
    declared |= {("enumerator" if name else "macro", each) for each in names}
    if name:
        declared.add(("enum", name))
for name, body in re.findall(r"\bstruct (\w+) \{(.*?)\n\}", code, flags=re.S):
    declared.add(("struct", name))
    declared |= {("member", name + " " + tidy(each)) for each in body.split(";") if each.strip()}
rest = re.sub(r"\b(?:struct|enum) \w* ?\{.*?\n?\}", "", code, flags=re.S)
declared |= {("struct", each) for each in re.findall(r"^struct (\w+);", rest, flags=re.M)}
for each in re.findall(r"^\w[^;{}\"]*\bcairn_\w+\([^;{}]*\);", rest, flags=re.M):
    declared.add(("function", tidy(each)))

described, owner = set(), ""
for kind, text in re.findall(r"^ *\.\. c:(\w+):: (.*)$", page, flags=re.M):
    if kind == "struct":
        owner = text
    described.add((kind, owner + " " + tidy(text) if kind == "member" else tidy(text)))

for kind, text in sorted(declared - described):
    print(f"not described: {kind} {text}")
for kind, text in sorted(described - declared):
    print(f"not in the header: {kind} {text}")
if declared != described:
    sys.exit(1)
print(f"{len(declared)} names match the header")
