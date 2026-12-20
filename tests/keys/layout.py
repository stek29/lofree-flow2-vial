# SPDX-License-Identifier: GPL-2.0-or-later
# Prints the layout macro that QMK makes from keyboard.json, so that the tests see the real keymap in the real matrix.
import json, sys

kb = json.load(open(sys.argv[1]))
assert kb["diode_direction"] == "ROW2COL"
for name, layout in kb["layouts"].items():
    places = [tuple(key["matrix"]) for key in layout["layout"]]
    rows, cols = len(kb["matrix_pins"]["rows"]), len(kb["matrix_pins"]["cols"])
    args = ", ".join(f"k{r}_{c}" for r, c in places)
    body = ", ".join("{" + ", ".join(f"k{r}_{c}" if (r, c) in places else "KC_NO" for c in range(cols)) + "}" for r in range(rows))
    print(f"#define {name}({args}) {{{body}}}")
