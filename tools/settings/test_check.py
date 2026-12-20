# SPDX-License-Identifier: GPL-2.0-or-later
import json
import pathlib
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import check

PLACES = {"keymap, start": "41", "knob, start": "941", "layout option at bit 0, choices": "a | b"}
SAVED = check.save("000002", None, PLACES)


class Check(unittest.TestCase):
    def test_same(self):
        self.assertIn("all 3 places", check.check("000002", SAVED, PLACES))

    def test_moved_under_the_same_version(self):
        for new in ({**PLACES, "knob, start": "1091"}, {**PLACES, "more": "1"}, {k: PLACES[k] for k in list(PLACES)[:2]}):
            with self.assertRaisesRegex(check.Problem, "next would be 000003"):
                check.check("000002", SAVED, new)
            with self.assertRaisesRegex(check.Problem, "read wrongly"):
                check.save("000002", SAVED, new)

    def test_new_version(self):
        new = {**PLACES, "knob, start": "1091"}
        with self.assertRaisesRegex(check.Problem, "--save-settings"):
            check.check("000003", SAVED, new)
        self.assertIn("version 000003", check.check("000003", check.save("000003", SAVED, new), new))

    def test_old_version_again(self):
        with self.assertRaisesRegex(check.Problem, "went back"):
            check.check("000001", SAVED, PLACES)
        with self.assertRaisesRegex(check.Problem, "went back"):
            check.save("000001", SAVED, PLACES)

    def test_version_number(self):
        self.assertEqual(check.version("00000A\n"), "00000A")
        for bad in ("", "2", "0000020", "00000g", "000000", "FFFFFF", "0x0002", "00000a"):
            with self.assertRaises(check.Problem):
                check.version(bad)

    def test_choices_count_but_not_their_title(self):
        compiled = "".join(f"place {i} = {i}\n" for i in range(50)) + "keymap, start = 41\n"
        def vial(*label):
            return check.built(compiled, json.dumps({"layouts": {"labels": [label]}}))
        self.assertEqual(vial("Hold", "a", "b"), vial("Hold after", "a", "b"))
        self.assertNotEqual(vial("Hold", "a", "b"), vial("Hold", "b", "a"))

    def test_choices_are_named_by_their_bits(self):
        compiled = "".join(f"place {i} = {i}\n" for i in range(50)) + "keymap, start = 41\nlayout options, bytes = 1\n"
        def vial(*labels):
            return check.built(compiled, json.dumps({"layouts": {"labels": labels}}))
        old, new = vial(["A", *"abcde"], ["B", *"xyz"]), vial("New", ["A", *"abcde"], ["B", *"xyz"])
        self.assertEqual(new, {**old, "layout option at bit 5, choices": "off | on"})
        self.assertEqual(old["layout option at bit 2, choices"], "a | b | c | d | e")
        self.assertNotEqual(vial(["B", *"xyz"], ["A", *"abcde"]), old)
        with self.assertRaisesRegex(check.Problem, "don't fit"):
            vial(*[["C", *"abcde"]] * 3)

    def test_incomplete_list(self):
        with self.assertRaisesRegex(check.Problem, "incomplete"):
            check.built("keymap, start = 41\n", "{}")


if __name__ == "__main__":
    unittest.main()
