import os
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, ".."))
import check_link_cycles as c  # noqa: E402

SCRIPT = os.path.join(HERE, "..", "check_link_cycles.py")

# Shape of `cmake --graphviz` output (header, node lines, edge lines with a trailing comment, dashed = PRIVATE/INTERFACE link).
HEAD = 'digraph "Mithnah" {\nnode [ fontsize = "8" ];\n\n'


def dot(nodes, edges):
    ids = {n: "node%d" % i for i, n in enumerate(nodes)}
    out = HEAD
    for n, i in ids.items():
        out += '    "%s" [ label = "%s", shape = egg ];\n' % (i, n)
    for a, b in edges:
        out += '    "%s" -> "%s" [ style = dashed ] // %s -> %s\n' % (ids[a], ids[b], a, b)
    return out + "}\n"


NODES = ["mithnah_core", "mithnah_common", "mithnah_version", "mithnah_update", "mithnah_prayer", "mithnah_storage", "Qt5::Core", "test_x"]
# After the change: core is an aggregate, update links the version leaf only.
GOOD = [("mithnah_core", "mithnah_common"), ("mithnah_core", "mithnah_version"), ("mithnah_core", "mithnah_update"),
        ("mithnah_core", "mithnah_prayer"), ("mithnah_core", "mithnah_storage"), ("mithnah_core", "Qt5::Core"),
        ("mithnah_update", "mithnah_version"), ("mithnah_update", "mithnah_prayer"), ("mithnah_update", "mithnah_storage"),
        ("mithnah_update", "mithnah_common"), ("mithnah_prayer", "mithnah_common"), ("mithnah_storage", "mithnah_common"),
        ("test_x", "mithnah_core")]
# The 1.0.2 graph: update links core, core links update.
CYCLE = [e for e in GOOD if e != ("mithnah_update", "mithnah_version")] + [("mithnah_update", "mithnah_core")]


def run(text, *extra):
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "deps.dot")
        with open(p, "w", encoding="utf-8") as f:
            f.write(text)
        r = subprocess.run([sys.executable, "-I", SCRIPT, p, *extra], capture_output=True, text=True)
        return r.returncode, r.stdout + r.stderr


class Parse(unittest.TestCase):
    def test_labels_and_comments(self):
        nodes, edges = c.parse_dot(dot(NODES, GOOD))
        self.assertEqual(nodes, set(NODES))
        self.assertIn(("mithnah_update", "mithnah_version"), edges)
        self.assertEqual(len(edges), len(GOOD))

    def test_unquoted_ids_and_no_attributes(self):
        nodes, edges = c.parse_dot('digraph g {\n a [label="mithnah_a"];\n b [label="mithnah_b"];\n a -> b;\n}\n')
        self.assertEqual((nodes, edges), ({"mithnah_a", "mithnah_b"}, {("mithnah_a", "mithnah_b")}))


REAL_SHAPE = '''digraph "Mithnah" {
node [
  fontsize = "12"
];
    subgraph clusterLegend {
        label = "Legend";
        color = black;
        edge [ style = invis ];
        legendNode0 [ label = "Executable", style = filled, fillcolor = "#ffffff", shape = egg ];
        legendNode1 [ label = "Static Library", style = filled, fillcolor = "#ffffff", shape = octagon ];
        legendNode0 -> legendNode1 [ style = invis ];
    }
    "node0" [ label = "mithnah_core", shape = pentagon ];
    "node1" [ label = "mithnah_update\\n(alias)", shape = egg ];
    "node2" [ label = "Qt5::Core", shape = pentagon ];
    "node0" -> "node1"  // mithnah_core -> mithnah_update
    "node0" -> "node2" [ style = dashed ]
    "node1" -> "node0" [ style = dashed ]  // the 1.0.2 cycle
}
'''


class Check(unittest.TestCase):
    def test_real_cmake_shape_legend_alias_and_multiline_header(self):
        nodes, edges = c.parse_dot(REAL_SHAPE)
        self.assertIn("mithnah_update", nodes)
        self.assertEqual({e for e in edges if "Executable" not in e}, {("mithnah_core", "mithnah_update"), ("mithnah_core", "Qt5::Core"),
                                                                           ("mithnah_update", "mithnah_core")})
        problems = c.check(nodes, edges)
        self.assertTrue(any(p.startswith("link cycle:") for p in problems), problems)
        self.assertTrue(any("module mithnah_update links mithnah_core" in p for p in problems), problems)

    def test_dag_passes(self):
        self.assertEqual(c.check(*c.parse_dot(dot(NODES, GOOD))), [])

    def test_the_1_0_2_cycle_is_found(self):
        problems = c.check(*c.parse_dot(dot(NODES, CYCLE)))
        self.assertTrue(any(p.startswith("link cycle:") and "mithnah_core" in p and "mithnah_update" in p for p in problems), problems)
        self.assertTrue(any("module mithnah_update links mithnah_core" in p for p in problems), problems)

    def test_longer_cycle_without_core(self):
        problems = c.check(*c.parse_dot(dot(NODES, GOOD + [("mithnah_prayer", "mithnah_storage"), ("mithnah_storage", "mithnah_update"),
                                                           ("mithnah_update", "mithnah_prayer")])))
        self.assertTrue(any(p.startswith("link cycle:") and "mithnah_prayer" in p and "mithnah_storage" in p and "mithnah_update" in p
                            for p in problems), problems)

    def test_self_edge(self):
        problems = c.check(*c.parse_dot(dot(NODES, GOOD + [("mithnah_prayer", "mithnah_prayer")])))
        self.assertEqual(problems, ["target links itself: mithnah_prayer"])

    def test_module_linking_core_without_a_cycle(self):
        # a module that core does not link (so no cycle) but that the source tree names a module
        nodes = NODES + ["mithnah_orphan"]
        edges = GOOD + [("mithnah_orphan", "mithnah_core")]
        self.assertEqual(c.check(*c.parse_dot(dot(nodes, edges))), [])
        problems = c.check(*c.parse_dot(dot(nodes, edges)), source_modules={"mithnah_orphan"})
        self.assertEqual(len(problems), 1)
        self.assertIn("module mithnah_orphan links mithnah_core", problems[0])

    def test_a_source_module_missing_from_the_graph_is_a_problem(self):
        nodes, edges = {"mithnah_core", "mithnah_time"}, {("mithnah_core", "mithnah_time")}
        self.assertEqual(c.check(nodes, edges, source_modules={"mithnah_time"}), [])
        problems = c.check(nodes, edges, source_modules={"mithnah_time", "mithnah_update"})
        self.assertEqual(len(problems), 1, problems)
        self.assertIn("mithnah_update", problems[0])

    def test_consumers_of_the_aggregate_are_fine(self):
        nodes = NODES + ["mithnah_app_shell", "mithnah_remote_server", "mithnah"]
        edges = GOOD + [("mithnah_app_shell", "mithnah_core"), ("mithnah_remote_server", "mithnah_core"), ("mithnah", "mithnah_core"),
                        ("mithnah", "mithnah_app_shell")]
        self.assertEqual(c.check(*c.parse_dot(dot(nodes, edges))), [])

    def test_nothing_read_is_a_failure_not_a_pass(self):
        self.assertTrue(c.check(*c.parse_dot("")))
        self.assertTrue(c.check(*c.parse_dot(dot(["a", "b"], []))))
        self.assertTrue(c.check(*c.parse_dot(dot(["a", "b"], [("a", "b")]))))      # a DAG, but no mithnah_core in it


class Cli(unittest.TestCase):
    def test_exit_codes(self):
        self.assertEqual(run(dot(NODES, GOOD))[0], 0)
        code, out = run(dot(NODES, CYCLE))
        self.assertEqual(code, 1)
        self.assertIn("link cycle", out)
        self.assertEqual(run("")[0], 1)
        self.assertEqual(subprocess.run([sys.executable, "-I", SCRIPT, "/nonexistent.dot"], capture_output=True).returncode, 2)

    def test_source_root_names_the_modules(self):
        with tempfile.TemporaryDirectory() as root:
            for d in ("common", "orphan", "include", "third_party"):
                os.makedirs(os.path.join(root, "core", d))
                open(os.path.join(root, "core", d, "CMakeLists.txt"), "w").close()
            os.makedirs(os.path.join(root, "core", "nocmake"))
            self.assertEqual(c.modules_from_source(root), {"mithnah_common", "mithnah_orphan"})
            nodes = NODES + ["mithnah_orphan"]
            code, out = run(dot(nodes, GOOD + [("mithnah_orphan", "mithnah_core")]), "--source-root", root)
            self.assertEqual(code, 1)
            self.assertIn("module mithnah_orphan links mithnah_core", out)

    def test_real_repo_modules_are_found(self):
        # the repository's own core/: every directory with a CMakeLists.txt, vendored code excluded
        found = c.modules_from_source(os.path.join(HERE, "..", "..", ".."))
        self.assertTrue({"mithnah_common", "mithnah_update", "mithnah_prayer", "mithnah_storage"} <= found, found)
        self.assertNotIn("mithnah_fdlibm", found)


class RedEvidence(unittest.TestCase):
    """The graph of 47d329b (before the fix): the script must fail on it, and pass once the cycle is cut as 1.0.3 does."""
    FIXTURE = os.path.join(HERE, "fixtures", "link_graph_47d329b.dot")

    def test_base_graph_is_red_through_the_cli(self):
        r = subprocess.run([sys.executable, "-I", SCRIPT, self.FIXTURE], capture_output=True, text=True)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("link cycle: mithnah_core <-> mithnah_update", r.stdout)
        self.assertIn("module mithnah_update links mithnah_core", r.stdout)

    def test_base_graph_with_the_fix_is_green(self):
        with open(self.FIXTURE, encoding="utf-8") as f:
            nodes, edges = c.parse_dot(f.read())
        self.assertTrue(c.check(nodes, edges))
        edges = (edges - {("mithnah_update", "mithnah_core")}) | {("mithnah_update", "mithnah_version"), ("mithnah_core", "mithnah_version")}
        nodes = nodes | {"mithnah_version"}
        self.assertEqual(c.check(nodes, edges), [])


if __name__ == "__main__":
    unittest.main()
