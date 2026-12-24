#!/usr/bin/env python3
"""Builds the Kar98k's sights, content/models/kar98k_sights.glb (ROADMAP GPM9).

    tools/kar98k_sights.py [OUT.glb]

The player's Kar98k is the enemies' model (game/weapons/NewGuns.cpp), which has no
sights: nobody was meant to look down it. These are a rear one with a notch, on its
handguard, and a front one's blade on its muzzle. The game draws them with the rifle,
unless there's a kar98k.glb, which has its own.

Places are in the "Weapon" joint's space, in meters, as in Blender (+y along the barrel,
+z up, +x to the right), with the rifle where the game puts it, 13.5 cm forward. The
line over them is the Kar98k's in game/weapons/IronSights.cpp: change both together.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from carrot_rifle import Mesh, cross, glb  # noqa: E402

OUT = Path(__file__).resolve().parent.parent / "content/models/kar98k_sights.glb"
STEEL = (34, 34, 37)  # (the game lights what he holds twice over)

REAR, FRONT = (0.278, 0.0676), (0.680, 0.0702)  # y and z: the notch's shoulders, the blade's tip


def bar(mesh, outline, back, front):
    """A convex outline (x, z), counterclockwise as seen from behind, from `back` to `front`."""
    near = [(x, back, z) for x, z in outline]
    far = [(x, front, z) for x, z in outline]

    def face(corners):
        a, b, c = corners[:3]
        n = cross(tuple(q - p for p, q in zip(a, b)), tuple(q - p for p, q in zip(a, c)))
        v = [mesh.vertex(p, n, (0.5, 0.5)) for p in corners]
        for i in range(1, len(v) - 1):
            mesh.order += [v[0], v[i], v[i + 1]]

    face(near)
    face(far[::-1])
    for i in range(len(outline)):
        k = (i + 1) % len(outline)
        face([near[k], near[i], far[i], far[k]])


def main():
    out = Path(sys.argv[1]) if len(sys.argv) > 1 else OUT
    mesh = Mesh()
    y, top = REAR
    for side in (1, -1):  # the notch is between its two halves
        half = [(0.0, 0.050), (0.0065, 0.050), (0.0065, top - 0.001), (0.0055, top), (0.0029, top), (0.0, top - 0.0048)]
        bar(mesh, half if side > 0 else [(-x, z) for x, z in half[::-1]], y, y + 0.005)
    bar(mesh, [(-0.0055, 0.050), (0.0055, 0.050), (0.0055, top - 0.0045), (-0.0055, top - 0.0045)], y + 0.005, y + 0.040)
    y, tip = FRONT
    bar(mesh, [(-0.0045, 0.056), (0.0045, 0.056), (0.0035, tip - 0.0055), (-0.0035, tip - 0.0055)], y - 0.012, y + 0.012)
    bar(mesh, [(-0.0024, tip - 0.0056), (0.0024, tip - 0.0056), (0.0015, tip), (-0.0015, tip)], y, y + 0.006)
    data = glb([("Weapon", (0.0, 0.0, 0.0), [(mesh, "steel")])], {"steel": STEEL}, "tools/kar98k_sights.py")
    out.write_bytes(data)
    print(f"{out}: {len(data)} bytes")


if __name__ == "__main__":
    main()
