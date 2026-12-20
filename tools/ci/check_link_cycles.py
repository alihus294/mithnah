#!/usr/bin/env python3
"""Link-graph gate: the target graph must be a DAG, and no core module may link mithnah_core.

  check_link_cycles.py <deps.dot> [--source-root <repo>]

<deps.dot> is the output of `cmake --graphviz=<deps.dot> -S . -B <build>` (every target, one node each; an edge A -> B is "A links B").
The script reads node labels and `->` edges only and ignores comments and attributes, so it does not depend on the CMake version.
It fails (exit 1) on

  * a strongly connected component of more than one target, or a target that links itself (Tarjan): a link cycle. Static libraries
    tolerate a cycle (CMake repeats them on the link line) and so hide undeclared dependencies; GCC/MinGW and the module tests differ.
  * an edge mithnah_<module> -> mithnah_core. A module is every target mithnah_core links directly and, with --source-root, every
    core/<dir>/CMakeLists.txt (target mithnah_<dir>). mithnah_core is the aggregate that the app and the tests link; a module that links
    it points back up the layering (this was the mithnah_update -> mithnah_core cycle of 1.0.2).
  * a graph that has no mithnah_core node or no edges: a gate that read nothing proves nothing.

Self-test: tools/ci/test/test_check_link_cycles.py. Exit 0 = clean, 1 = a cycle, a forbidden edge or nothing to check, 2 = usage.
"""
import argparse
import os
import re
import sys

CORE = "mithnah_core"
NOT_MODULE_DIRS = ("include", "src", "third_party")   # core/ children that are not modules (core/CMakeLists.txt)

_NODE = re.compile(r'^\s*"?([^"\s\[\]]+)"?\s*\[[^\]]*?\blabel\s*=\s*"([^"]*)"')
_EDGE = re.compile(r'^\s*"?([^"\s\[\]]+)"?\s*->\s*"?([^"\s\[\];]+)"?')


def parse_dot(text):
    """-> (set of names, set of (from, to) edges). Node ids (node0, ...) are mapped to their labels; an unlabelled id is its own name."""
    labels = {}
    raw_edges = []
    for line in text.splitlines():
        line = re.sub(r"//.*$", "", line)
        m = _EDGE.match(line)
        if m:
            raw_edges.append((m.group(1), m.group(2)))
            continue
        m = _NODE.match(line)
        if m:
            labels[m.group(1)] = m.group(2).split("\\n")[0].strip()   # newer CMake: "name\n(alias)"
    name = lambda i: labels.get(i, i)
    edges = {(name(a), name(b)) for a, b in raw_edges}
    nodes = set(labels.values())
    for a, b in edges:
        nodes.update((a, b))
    return nodes, edges


def sccs(nodes, edges):
    """Strongly connected components (Tarjan, iterative), each a sorted list of names."""
    succ = {n: [] for n in nodes}
    for a, b in sorted(edges):
        succ[a].append(b)
    index, low, on_stack, stack, out = {}, {}, set(), [], []
    counter = 0
    for root in sorted(nodes):
        if root in index:
            continue
        work = [(root, iter(succ[root]))]
        index[root] = low[root] = counter
        counter += 1
        stack.append(root)
        on_stack.add(root)
        while work:
            v, it = work[-1]
            advanced = False
            for w in it:
                if w not in index:
                    index[w] = low[w] = counter
                    counter += 1
                    stack.append(w)
                    on_stack.add(w)
                    work.append((w, iter(succ[w])))
                    advanced = True
                    break
                if w in on_stack:
                    low[v] = min(low[v], index[w])
            if advanced:
                continue
            work.pop()
            if work:
                low[work[-1][0]] = min(low[work[-1][0]], low[v])
            if low[v] == index[v]:
                comp = []
                while True:
                    w = stack.pop()
                    on_stack.discard(w)
                    comp.append(w)
                    if w == v:
                        break
                out.append(sorted(comp))
    return out


def modules_from_source(source_root):
    """Target names mithnah_<dir> of every core/<dir>/CMakeLists.txt (common included, vendored third_party not)."""
    core = os.path.join(source_root, "core")
    found = set()
    for d in sorted(os.listdir(core)):
        if d in NOT_MODULE_DIRS or not os.path.isfile(os.path.join(core, d, "CMakeLists.txt")):
            continue
        found.add("mithnah_" + d)
    return found


def check(nodes, edges, source_modules=()):
    """-> list of problem strings (empty = clean)."""
    problems = []
    if CORE not in nodes:
        problems.append("no %s node in the graph: nothing to check (is this the real --graphviz output?)" % CORE)
    if not edges:
        problems.append("the graph has no edges: nothing to check")
    for m in sorted(set(source_modules) - set(nodes)):
        problems.append("module %s has a core/ folder but is not in the graph: it was not checked" % m)
    for comp in sccs(nodes, edges):
        if len(comp) > 1:
            problems.append("link cycle: " + " <-> ".join(comp))
        elif (comp[0], comp[0]) in edges:
            problems.append("target links itself: " + comp[0])
    modules = {b for a, b in edges if a == CORE and b.startswith("mithnah_")} | set(source_modules)
    modules.discard(CORE)
    for a, b in sorted(edges):
        if b == CORE and a in modules:
            problems.append("module %s links %s (modules link only the modules they use, never the aggregate)" % (a, CORE))
    return problems


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("dot", help="the file written by cmake --graphviz=<file>")
    ap.add_argument("--source-root", help="repository root: core/<dir>/CMakeLists.txt also names modules")
    args = ap.parse_args(argv)
    try:
        with open(args.dot, encoding="utf-8") as f:
            text = f.read()
        extra = modules_from_source(args.source_root) if args.source_root else ()
    except OSError as e:
        print("check_link_cycles: %s" % e, file=sys.stderr)
        return 2
    nodes, edges = parse_dot(text)
    problems = check(nodes, edges, extra)
    for p in problems:
        print("::error::" + p if os.environ.get("GITHUB_ACTIONS") else "ERROR: " + p)
    if problems:
        return 1
    print("link graph: %d targets, %d edges, no cycle, no module links %s" % (len(nodes), len(edges), CORE))
    return 0


if __name__ == "__main__":
    sys.exit(main())
