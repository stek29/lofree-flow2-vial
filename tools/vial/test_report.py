# SPDX-License-Identifier: GPL-2.0-or-later
import pathlib
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import report


class Report(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.repo = pathlib.Path(folder.name)
        report.git(self.repo, "init", "-q")
        self.old = self.commit(a="1", b="1", c="1")
        self.new = self.commit(a="1", b="2", c=None)

    def commit(self, **files):
        for name, text in files.items():
            (self.repo / name).write_text(text) if text else (self.repo / name).unlink()
        report.git(self.repo, "add", "-A")
        subprocess.run(["git", "-C", str(self.repo), "-c", "user.name=test", "-c", "user.email=test@example.invalid", "commit", "-q", "-m", "x"],
                       check=True)
        return report.git(self.repo, "rev-parse", "HEAD")

    def test_changed(self):
        rows = [("ours", name, self.old) for name in "abc"]
        self.assertEqual([(r[1], r[3]) for r in report.changed(self.repo, rows, self.new)], [("b", "changed"), ("c", "gone")])
        self.assertEqual(report.changed(self.repo, rows, self.old), [])

    def test_original_must_exist(self):
        with self.assertRaises(SystemExit):
            report.changed(self.repo, [("ours", "nothing", self.old)], self.new)

    def test_our_list(self):
        rows = report.entries(report.LIST.read_text())
        self.assertGreater(len(rows), 5)
        for line in report.LIST.read_text().splitlines():
            if line and not line.startswith("#"):
                ours, _, _, commit = (part.strip() for part in line.split("|"))
                self.assertTrue((report.ROOT / ours).exists(), ours)
                self.assertRegex(commit, "^[0-9a-f]{40}$")


if __name__ == "__main__":
    unittest.main()
