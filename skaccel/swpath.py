"""Where STARWAKE is (its c128sim.py, ref.py, gen.py, tests.py): $STARWAKE,
or the first starwake/ folder found going up from here (this repository
lives inside the C64AIToolChain one, which holds STARWAKE)."""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))


def find():
    env = os.environ.get("STARWAKE")
    if env:
        return env
    d = HERE
    while True:
        c = os.path.join(d, "starwake")
        if os.path.exists(os.path.join(c, "ref.py")):
            return c
        p = os.path.dirname(d)
        if p == d:
            raise SystemExit("STARWAKE not found: set $STARWAKE to its folder")
        d = p


SW = find()
if SW not in sys.path:
    sys.path.insert(0, SW)
