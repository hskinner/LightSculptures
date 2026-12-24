"""Run from any directory. Pass the simulator checkout as the optional argument."""
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
SIM = Path(sys.argv[1]) if len(sys.argv)>1 else HERE.parents[2] / "LEDRoomSimulator"
sys.path.insert(0, str(SIM))
from simulator.engine import Engine
from simulator.project import load

def check(path, exe):
    project = load(path)
    engine = Engine(project)
    # Sample one minute, backwards seeks, long uptimes and individual ms around flashes.
    times = list(range(0,60000,97)) + list(range(5050,3000,-1)) + [
        0,1,49,50,499,500,501,999,1000,2250,2**32+79,10**11,10**12]
    lines = [json.dumps(json.loads(path.read_text())), *map(str,times), "end"]
    result = subprocess.check_output([exe],input="\n".join(lines)+"\n",text=True).splitlines()
    assert list(map(int,result[0].split())) == engine.starts, result[0]
    assert len(result)==len(times)+1
    for t,line in zip(times,result[1:]):
        expected = [c for rgb in engine.frame(t) for c in rgb]
        got = list(map(int,line.split()))
        assert got==expected, (path,t,got,expected)
    print(f"{path.name}: {len(times)} frames × {len(engine.starts)} bulbs")

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp)/"sample"
    subprocess.run([os.getenv("CXX","c++"),"-std=c++17","-Wall","-Wextra","-Werror",
                    "-O2","-ffp-contract=off",HERE/"sample.cpp",HERE.parent/"Room.cpp",
                    HERE.parent/"Project.cpp","-o",exe],check=True)
    examples = sorted((SIM/"examples").glob("*.json"))
    assert examples, "Missing simulator examples"
    examples.extend(sorted((HERE.parent/"examples").glob("*.json")))
    for path in examples:
        check(path,exe)
    path = Path(tmp)/"boundary.json"
    for obj in [
        {"bulbs":[{}],"groups":[{}]},
        {"bulbs":[{"group":1,"x":1e-5},{}]*32,"groups":[
          {"name":"α💡","timing":"Random","seed":4294967295,"delay_ms":3600000,
           "flashes":True,"flash_ms":10,"min_gap_ms":10,"max_gap_ms":11},
          {"name":"B","timing":"Staggered","delay_ms":3600000,"pre_roll":True,
           "flashes":True,"flash_ms":45,"min_gap_ms":10,"max_gap_ms":27,
           "flash_shape":"Fade","seed":0,"flash_colors":["#abcdef","#123456"]}]},
    ]:
        path.write_text(json.dumps(obj))
        check(path,exe)
    bad = ["{}",'{"groups":[{}],"bulbs":[]}', '{"version":1,"version":1}',
           '{"bulbs":[{}],"groups":[{}]}junk','{"bulbs":[{"x":2}],"groups":[{}]}',
           '{"groups":[{"name":" Room "},{"name":"room"}],"bulbs":[{}]}',
           '{"groups":[{}],"bulbs":[{"group":1}]}','{"groups":[{}],"bulbs":[{},]}',
           '{"groups":[{}],"bulbs":['+','.join(['{}']*65)+']}',' '*32769]
    for group in [{"timing":"bad"},{"flashes":1},{"seed":2**32},{"seed":1.0},{"wave":"sine"},
                  {"pulse_ms":499},{"delay_ms":-1},{"name":" "},{"name":"a"*49},{"bogus":0},
                  {"minimum":40,"maximum":20},{"max_gap_ms":20},{"flash_colors":[]},
                  {"colors":["#123456"]*33},{"colors":["#xxxxxx"]},{"colors":["red"]}]:
        bad.append(json.dumps({"groups":[group],"bulbs":[{}]}))
    lines = subprocess.check_output([exe],text=True,input="\n".join(bad)+"\n").splitlines()
    assert len(lines)==len(bad) and all(s.startswith("ERROR ") for s in lines),lines
    print(f"Rejected {len(bad)} malformed or out-of-range projects")
    subprocess.run([os.getenv("CXX","c++"),"-std=c++17","-Wall","-Wextra","-Werror","-O2",
                    "-I",HERE/"fakes",HERE/"lan.cpp",HERE.parent/"Lamps.cpp",HERE.parent/"Room.cpp",
                    HERE.parent/"Project.cpp","-o",exe],check=True)
    subprocess.run([exe],check=True)
