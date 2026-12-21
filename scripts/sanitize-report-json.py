"""Copy a probe capabilities JSON into docs/ with machine-specific paths removed.
usage: python -I scripts/sanitize-report-json.py <in.json> <out.json>"""
import json
import re
import sys

c = json.load(open(sys.argv[1], encoding="utf-8"))
c["engineLog"] = [re.sub(r"[A-Za-z]:\\[^ \t]*\\(?=[^\\ \t]+\.dll)", "<stage>\\\\", l) for l in c["engineLog"]]
text = json.dumps(c, indent=1)
if re.search(r"[A-Za-z]:\\\\Users", text):
    sys.exit("personal path still present")
open(sys.argv[2], "w", encoding="utf-8").write(text)
