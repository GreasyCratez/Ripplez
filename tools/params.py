"""params.py - the parameter list for the skin, read from the plugin's own dump (build/params.json, written by the SDK build)."""
import json
import os

PATH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "build", "params.json")
with open(PATH, encoding="utf-8") as f:
    PARAMS = json.load(f)["params"]
NAMES = [p["name"] for p in PARAMS]
CHOICES = {p["name"]: p["choices"] for p in PARAMS if p["kind"] == "choice"}
BOOLS = [p["name"] for p in PARAMS if p["kind"] == "bool"]
DEFAULTS = {p["name"]: p["default"] for p in PARAMS}
TEXTS = {p["name"]: p["display"] for p in PARAMS}

# Q-Link columns, top to bottom: PEDAL, MORE (BENT's are in bent_spec)
COLUMNS = [["Taps", "Length", "Spread", "Taper"], ["Chop", "Speed", "Predelay", "Feedback"], ["Slurm", "Tone", "Width", "Mix"]]
MORE = [["Sens", "Low Cut", "Duck", "Level"], ["Sync", "Freeze", "Engage"], ["Tails", "Kill Dry"]]
