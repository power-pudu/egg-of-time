"""Prints the recompiler's project model (dsdconfig.Project and the overrides), for tools/gen_test.c's `project` check
of runtime/recomp_project.c, which must load the same.

Usage: python -I tools/recomp/dump_project.py <project_root> <extract dir> <region>
"""

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from dsdconfig import Project  # noqa: E402
from recomp import load_overrides  # noqa: E402


def main():
    root, extract, region = sys.argv[1], sys.argv[2], sys.argv[3]
    p = Project(root, extract, region)
    out = [f"entry {p.entry:08x} region {p.region}"]
    for m in p.modules.values():
        ov = "-" if m.overlay_id is None else str(m.overlay_id)
        out.append(f"module {m.name} {m.base:08x} {len(m.data)} {ov} {int(m.whole)}")
        for f in m.functions.values():
            out.append(f"  f {f.addr:08x} {f.size} {int(f.thumb)} {int(f.unknown)} {f.cname}")
        for a in sorted(m.labels):
            out.append(f"  l {a:08x} {int(m.labels[a])}")
        for a in sorted(m.relocs):
            r = m.relocs[a]
            out.append(f"  r {a:08x} {r.kind} {r.to:08x} {','.join(r.modules)}")
    overrides, wrapped = load_overrides(os.path.join(os.path.dirname(os.path.abspath(__file__)), "overrides.txt"),
                                        p.region)
    for (mod, addr), name in overrides.items():
        out.append(f"o {mod} {addr:08x} {name} {int((mod, addr) in wrapped)}")
    sys.stdout.buffer.write(("\n".join(out) + "\n").encode())


if __name__ == "__main__":
    main()
