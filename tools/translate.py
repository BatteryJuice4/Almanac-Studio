#!/usr/bin/env python3
"""Studio's translations (src/studiolang.h).

    tools/translate.py          lupdate the sources into studio_<tag>.ts files (in a temporary
                                folder), fill them from i18n/strings.tsv, and lrelease them into
                                i18n/studio_<tag>.qm, the files Studio is built with
    tools/translate.py --check  only check strings.tsv: every %1 kept, at most one &, no row
                                twice; and say how much of Studio is translated

strings.tsv: a header "en<TAB>es<TAB>fr..." then a row per English text as the code writes it
(\\n for a line break). An empty cell leaves that text in English. A text the code no longer has
is reported and ignored. Needs Qt 6's lupdate and lrelease (LUPDATE, LRELEASE, or on PATH, or
in /usr/lib/qt6/bin).
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
I18N = os.path.join(ROOT, "i18n")
TSV = os.path.join(I18N, "strings.tsv")
TAGS = ["es", "fr", "de", "ja", "it", "pt_BR", "pl", "uk", "el"]


def tool(name, env):
    for p in (os.environ.get(env), shutil.which(name), shutil.which(name + "6"), "/usr/lib/qt6/bin/" + name):
        if p and os.path.exists(p):
            return p
    sys.exit(f"translate.py: no {name} (set {env})")


def unescape(s):
    return s.replace("\\n", "\n").replace("\\t", "\t")


def read_tsv():
    rows = {}
    problems = []
    with open(TSV, encoding="utf-8") as f:
        head = f.readline().rstrip("\n").split("\t")
        if head[0] != "en":
            sys.exit("strings.tsv: the first column is en")
        for n, line in enumerate(f, 2):
            line = line.rstrip("\n")
            if not line or line.startswith("#"):
                continue
            cells = [unescape(c) for c in line.split("\t")]
            en = cells[0]
            if en in rows:
                problems.append(f"strings.tsv:{n}: {en!r} twice")
            rows[en] = {head[i]: c for i, c in enumerate(cells) if i < len(head) and i > 0 and c}
            want = sorted(re.findall(r"%[0-9n]", en))
            for tag, t in rows[en].items():
                if sorted(re.findall(r"%[0-9n]", t)) != want:
                    problems.append(f"strings.tsv:{n}: {tag} {t!r} has not the same %1... as {en!r}")
                if t.replace("&&", "").count("&") > 1:
                    problems.append(f"strings.tsv:{n}: {tag} {t!r} has more than one &")
                if ("&" in en.replace("&&", "")) != ("&" in t.replace("&&", "")):
                    problems.append(f"strings.tsv:{n}: {tag} {t!r}: & in one and not the other")
    return rows, problems


def sources(ts):
    root = ET.parse(ts).getroot()
    return root, [m for m in root.iter("message")]


def main():
    check = "--check" in sys.argv
    rows, problems = read_tsv()
    for p in problems:
        print(p)
    if problems:
        sys.exit(1)
    if check:
        print(f"strings.tsv: {len(rows)} texts")
        return
    lupdate, lrelease = tool("lupdate", "LUPDATE"), tool("lrelease", "LRELEASE")
    tmp = tempfile.mkdtemp(prefix="studio-ts-")
    ts_files = [os.path.join(tmp, f"studio_{t}.ts") for t in TAGS]
    subprocess.run([lupdate, "-silent", "-no-obsolete", "-locations", "none", os.path.join(ROOT, "src"), "-ts"]
                   + ts_files, check=True)
    seen = set()
    for tag, ts in zip(TAGS, ts_files):
        root, msgs = sources(ts)
        root.set("language", tag)
        done = 0
        for m in msgs:
            src = m.find("source").text or ""
            seen.add(src)
            tr = m.find("translation")
            if m.get("numerus") == "yes":
                continue  # %n texts stay in English for now
            t = rows.get(src, {}).get(tag)
            if t:
                tr.text = t
                tr.attrib.pop("type", None)
                done += 1
            else:
                tr.text = None
                tr.set("type", "unfinished")
        ET.ElementTree(root).write(ts, encoding="utf-8", xml_declaration=True)
        print(f"{tag}: {done} of {len(msgs)} texts")
        subprocess.run([lrelease, "-silent", ts, "-qm", os.path.join(I18N, f"studio_{tag}.qm")], check=True)
    shutil.rmtree(tmp)
    for en in rows:
        if en not in seen:
            print(f"strings.tsv: no longer in the code: {en!r}")


if __name__ == "__main__":
    main()
