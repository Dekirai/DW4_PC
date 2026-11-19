"""Unit test of adb_client.py's lifecycle steps (no device, no game): the steps are checked before anything touches the
device (an emulator serial only: a device's HOME and power keys are its owner's; known actions only), and a fake adb
shows that each step runs once, in order, at the first log line after the previous step's trigger.

    python tools/online_test/test_adb_lifecycle.py        (or python -m unittest discover -s tools/online_test -p "test_*.py")
"""
import json
import os
import subprocess
import sys
import tempfile
import textwrap
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import adb_client  # noqa: E402

STEPS = [{"after": "log: together", "do": ["home", "wait 0.2", "front"]},
         {"after": "log: back", "do": ["screen_off", "screen_on"]}]

# A fake adb: logs every call; `pidof` answers a pid until the app's "Finished" line was handed out; `logcat` prints the
# app's lines (the second trigger twice, once before the first: it must not fire the second step early).
FAKE_ADB = textwrap.dedent(r'''
    import os, sys, time
    calls = os.environ["FAKE_ADB_CALLS"]
    args = sys.argv[1:]
    with open(calls, "a") as f:
        f.write(" ".join(args) + "\n")
    rest = args[2:]  # (-s SERIAL)
    if rest[:1] == ["logcat"]:
        for line in ["online-script: step 1 log: back (too early)", "online-script: step 2 log: together",
                     "online-script: step 3 log: back", "online-script: step 4 log: back"]:
            print(line, flush=True)
            time.sleep(0.4)
        time.sleep(6)  # (time for the steps' own adb calls before the game ends)
        open(calls + ".done", "w").close()
        print("Finished main function", flush=True)
        time.sleep(5)  # (adb_client ends the reader; a stray fake goes by itself)
    elif rest[:1] == ["shell"] and rest[1].startswith("pidof"):
        started = any("am start -W" in l for l in open(calls).read().splitlines())
        print("4242" if started and not os.path.exists(calls + ".done") else "")
    elif rest[:1] == ["shell"] and rest[1].startswith("date +%s%N"):
        print("%d" % int(time.time() * 1e9))
    elif rest[:1] == ["shell"] and rest[1].startswith("date"):
        print("11-19 18:00:00.000")
''')


class LifecycleProblemTests(unittest.TestCase):
    def test_no_steps_are_no_problem(self):
        self.assertIsNone(adb_client.lifecycle_problem([], "1f22804e"))

    def test_a_real_device_is_refused(self):
        self.assertIn("emulator only", adb_client.lifecycle_problem(STEPS, "1f22804e"))

    def test_an_emulator_takes_the_steps(self):
        self.assertIsNone(adb_client.lifecycle_problem(STEPS, "emulator-5594"))

    def test_unknown_actions_and_shapes_are_refused(self):
        for bad in ([{"after": "x", "do": ["power"]}], [{"after": "x", "do": ["wait"]}], [{"after": "x", "do": ["home 3"]}],
                    [{"after": "x", "do": ["wait three"]}], [{"do": ["home"]}], ["home"]):
            self.assertIsNotNone(adb_client.lifecycle_problem(bad, "emulator-5594"), bad)


class LifecycleRunTests(unittest.TestCase):
    def run_client(self, serial):
        with tempfile.TemporaryDirectory() as d:
            return self.run_client_in(d, serial)

    def run_client_in(self, d, serial):
        fake = os.path.join(d, "fake_adb.py")
        with open(fake, "w") as f:
            f.write(FAKE_ADB)
        # (adb_client runs adb as one program: a .cmd on Windows that hands its arguments to the fake.)
        adb = os.path.join(d, "adb.cmd")
        with open(adb, "w") as f:
            f.write('@"%s" -I "%s" %%*\n' % (sys.executable, fake))
        spec = {"name": "b", "run_id": "t1b", "argv": [], "https": 61003, "relay": 61004, "timeout": 20, "env": {},
                "lifecycle": STEPS}
        path = os.path.join(d, "b.android.json")
        with open(path, "w") as f:
            json.dump(spec, f)
        env = dict(os.environ, FAKE_ADB_CALLS=os.path.join(d, "calls.txt"))
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "adb_client.py"), "--adb", adb, "--serial", serial,
                            path], capture_output=True, text=True, env=env, timeout=90)
        calls = []
        if os.path.exists(env["FAKE_ADB_CALLS"]):
            with open(env["FAKE_ADB_CALLS"]) as f:
                calls = f.read().splitlines()
        return r, calls

    def test_a_device_serial_with_steps_touches_nothing(self):
        r, calls = self.run_client("1f22804e")
        self.assertEqual(r.returncode, 2)
        self.assertIn("emulator only", r.stdout)
        self.assertEqual(calls, [])

    def test_the_steps_run_once_in_order_at_their_lines(self):
        r, calls = self.run_client("emulator-5594")
        actions = [c.split(" ", 3)[3] for c in calls if " shell input keyevent " in c or " shell am start -n " in c
                   and "dw4args" not in c or " shell wm dismiss-keyguard" in c]
        self.assertEqual(actions, ["input keyevent KEYCODE_HOME", "am start -n org.dw4pc.game/.DW4Activity",
                                   "input keyevent KEYCODE_SLEEP", "input keyevent KEYCODE_WAKEUP", "wm dismiss-keyguard"],
                         r.stdout)
        said = [l for l in r.stdout.splitlines() if l.startswith("adb-client: lifecycle: ")]
        self.assertEqual(said, ["adb-client: lifecycle: " + x for x in ("home", "wait 0.2", "front", "screen_off", "screen_on")])
        # (The second step's trigger came once before the first step's: only the line after it fired it.)
        out = r.stdout.splitlines()
        self.assertLess(out.index("online-script: step 2 log: together"), out.index("adb-client: lifecycle: home"))
        self.assertLess(out.index("online-script: step 3 log: back"), out.index("adb-client: lifecycle: screen_off"))


if __name__ == "__main__":
    unittest.main()
