"""Unit test of adb_client.py's lifecycle steps (no device, no game): the steps are checked before anything touches the
device (an emulator serial only: a device's HOME and power keys are its owner's; the test AVD only: another emulator is
the owner's too; known actions only), and a fake adb shows that each step runs once, in order, at the first log line
after the previous step's trigger, that a "front" does not start an app whose process is gone (the run ends at once),
and that the run's end waits for a step's adb call under way and sends no step after it.

    python tools/online_test/test_adb_lifecycle.py        (or python -m unittest discover -s tools/online_test -p "test_*.py")
"""
import json
import os
import subprocess
import sys
import tempfile
import textwrap
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import adb_client  # noqa: E402

STEPS = [{"after": "log: together", "do": ["home", "wait 0.2", "front"]},
         {"after": "log: back", "do": ["screen_off", "screen_on"]}]

# A fake adb: logs every call; `emu avd name` answers FAKE_AVD (dw4cux33); `pidof` answers a pid until the app's
# "Finished" line was handed out (FAKE_MODE crash: no pid from the first step's trigger on, the app died); `logcat` prints
# the app's lines (the second trigger twice, once before the first: it must not fire the second step early; FAKE_MODE
# slow: one trigger, then the end while the step's key event, which takes 4 s here, is under way).
FAKE_ADB = textwrap.dedent(r'''
    import os, sys, time
    calls = os.environ["FAKE_ADB_CALLS"]
    mode = os.environ.get("FAKE_MODE", "steps")
    args = sys.argv[1:]
    with open(calls, "a") as f:
        f.write(" ".join(args) + "\n")
    rest = args[2:]  # (-s SERIAL)
    if rest[:1] == ["logcat"]:
        if mode == "slow":
            time.sleep(6)
            print("online-script: step 1 log: late", flush=True)
            time.sleep(0.5)
            open(calls + ".done", "w").close()
            print("Finished main function", flush=True)
            time.sleep(8)
        else:
            for line in ["online-script: step 1 log: back (too early)", "online-script: step 2 log: together",
                         "online-script: step 3 log: back", "online-script: step 4 log: back"]:
                print(line, flush=True)
                if mode == "crash" and "together" in line:
                    open(calls + ".crashed", "w").close()
                time.sleep(0.4)
            time.sleep(6)  # (time for the steps' own adb calls before the game ends)
            open(calls + ".done", "w").close()
            print("Finished main function", flush=True)
            time.sleep(5)  # (adb_client ends the reader; a stray fake goes by itself)
    elif rest[:3] == ["emu", "avd", "name"]:
        print(os.environ.get("FAKE_AVD", "dw4cux33"))
        print("OK")
    elif rest[:1] == ["shell"] and rest[1].startswith("pidof"):
        started = any("am start -W" in l for l in open(calls).read().splitlines())
        gone = os.path.exists(calls + ".done") or os.path.exists(calls + ".crashed")
        print("4242" if started and not gone else "")
    elif rest[:1] == ["shell"] and rest[1].startswith("input keyevent") and mode == "slow":
        time.sleep(4)
        with open(calls, "a") as f:
            f.write("end of " + " ".join(args) + "\n")
    elif rest[:1] == ["shell"] and rest[1].startswith("date +%s%N"):
        print("%d" % int(time.time() * 1e9))
    elif rest[:1] == ["shell"] and rest[1].startswith("date"):
        print("11-19 18:00:00.000")
''')


class LifecycleProblemTests(unittest.TestCase):
    def test_no_steps_are_no_problem(self):
        self.assertIsNone(adb_client.lifecycle_problem([], "R5CT000000"))

    def test_a_real_device_is_refused(self):
        self.assertIn("emulator only", adb_client.lifecycle_problem(STEPS, "R5CT000000"))

    def test_an_emulator_takes_the_steps(self):
        self.assertIsNone(adb_client.lifecycle_problem(STEPS, "emulator-5594"))

    def test_unknown_actions_and_shapes_are_refused(self):
        for bad in ([{"after": "x", "do": ["power"]}], [{"after": "x", "do": ["wait"]}], [{"after": "x", "do": ["home 3"]}],
                    [{"after": "x", "do": ["wait three"]}], [{"do": ["home"]}], ["home"]):
            self.assertIsNotNone(adb_client.lifecycle_problem(bad, "emulator-5594"), bad)


    def test_only_the_test_avd_takes_them(self):
        self.assertIsNone(adb_client.avd_problem("dw4cux33\r\nOK\r\n", "dw4cux33"))
        for answer in ("emusync33\r\nOK\r\n", "dw4thor33\nOK\n", "OK\n", "", "error: no emulator detected"):
            self.assertIn("test emulator dw4cux33 only", adb_client.avd_problem(answer, "dw4cux33"), answer)


class LifecycleRunTests(unittest.TestCase):
    def run_client(self, serial, steps=STEPS, **fake_env):
        with tempfile.TemporaryDirectory() as d:
            return self.run_client_in(d, serial, steps, **fake_env)

    def run_client_in(self, d, serial, steps=STEPS, **fake_env):
        fake = os.path.join(d, "fake_adb.py")
        with open(fake, "w") as f:
            f.write(FAKE_ADB)
        # (adb_client runs adb as one program: a .cmd on Windows that hands its arguments to the fake.)
        adb = os.path.join(d, "adb.cmd")
        with open(adb, "w") as f:
            f.write('@"%s" -I "%s" %%*\n' % (sys.executable, fake))
        spec = {"name": "b", "run_id": "t1b", "argv": [], "https": 61003, "relay": 61004, "timeout": 20, "env": {},
                "lifecycle": steps}
        path = os.path.join(d, "b.android.json")
        with open(path, "w") as f:
            json.dump(spec, f)
        env = dict(os.environ, FAKE_ADB_CALLS=os.path.join(d, "calls.txt"), **fake_env)
        r = subprocess.run([sys.executable, "-I", os.path.join(HERE, "adb_client.py"), "--adb", adb, "--serial", serial,
                            path], capture_output=True, text=True, env=env, timeout=90)
        calls = []
        if os.path.exists(env["FAKE_ADB_CALLS"]):
            with open(env["FAKE_ADB_CALLS"]) as f:
                calls = f.read().splitlines()
        return r, calls

    def test_a_device_serial_with_steps_touches_nothing(self):
        r, calls = self.run_client("R5CT000000")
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

    def test_another_emulator_touches_nothing_but_its_name(self):
        r, calls = self.run_client("emulator-5554", FAKE_AVD="emusync33")
        self.assertEqual(r.returncode, 2)
        self.assertIn("test emulator dw4cux33 only, this one is 'emusync33'", r.stdout)
        self.assertEqual(calls, ["-s emulator-5554 emu avd name"])

    def test_no_front_for_a_process_that_is_gone(self):
        # (The app died during the step's wait: "front" would launch it anew as a normal start; the run ends at once.)
        started = time.time()
        r, calls = self.run_client("emulator-5594", FAKE_MODE="crash")
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertIn("adb-client: lifecycle: front not sent: this run's app process 4242 is gone", r.stdout)
        self.assertIn("adb-client: the app's process ended", r.stdout)
        self.assertFalse([c for c in calls if " shell am start -n " in c and "dw4args" not in c], calls)
        self.assertLess(time.time() - started, 20)  # (not the spec's timeout)

    def test_the_end_waits_for_a_step_under_way(self):
        # (The game ends while the step's key event is under way: the force-stop comes after it, no later step is sent.)
        r, calls = self.run_client("emulator-5594", [{"after": "log: late", "do": ["home", "front"]}], FAKE_MODE="slow")
        self.assertEqual(r.returncode, 0, r.stdout)
        ends = [k for k, c in enumerate(calls) if c.startswith("end of ") and "KEYCODE_HOME" in c]
        stops = [k for k, c in enumerate(calls) if " shell am force-stop " in c]
        self.assertEqual(len(ends), 1, calls)
        self.assertEqual(len(stops), 1, calls)
        self.assertLess(ends[0], stops[0], calls)
        self.assertFalse([c for c in calls if " shell am start -n " in c and "dw4args" not in c], calls)
        self.assertNotIn("adb-client: lifecycle: front", r.stdout)


if __name__ == "__main__":
    unittest.main()
