#!/usr/bin/env python3
"""Waits for a file to appear, then resizes the game's X window. Run inside the game's gamescope
session (it uses $DISPLAY). Usage: uw1_resize.py <wait_for_file> <width> <height>"""
import os
import sys
import time

from Xlib import X, display

wait_for, width, height = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
while not os.path.exists(wait_for):
    time.sleep(0.2)
time.sleep(1.0)  # let the shot finish writing
d = display.Display()

root = d.screen().root
game = None
for w in root.query_tree().children:
    if w.get_attributes().map_state == X.IsViewable:
        game = w  # top-level windows are listed bottom to top; the game is on top
if game is None:
    sys.exit("no game window")
g = game.get_geometry()
print(f"window {game.id:#x} {g.width}x{g.height}", flush=True)
game.configure(width=width, height=height)
d.sync()
time.sleep(2.0)
g = game.get_geometry()
print(f"resized to {g.width}x{g.height}", flush=True)
