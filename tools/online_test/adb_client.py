"""One game client of a scenario on an Android device (run.py --android-client NAME): the PC client's arguments and test
switches mapped onto the app's test run (docs/ANDROID.md "dw4args": a debuggable APK with files/dw4args.allow).

run.py writes NAME.android.json into the scenario's folder ({"argv": the PC client's arguments without the program,
"env": the test switches it would set, "https": the API port, "relay": the relay port (or the client's proxy), "timeout":
seconds}) and starts this script in the client's place; its standard output is the client's log (NAME.log): the app's
own lines from logcat (tag DW4, `logcat -v raw`), so the scenario's evaluation reads them as a PC client's.

What it does, in this order:
- the device folder files/dw4test/RUN in the app's internal storage (run-as: a debuggable APK only): the client's script
  (its epoch conditions moved by the device clock's offset from the PC's), its campaign card's files (--online-card) and its empty card folder (--card-dir); --online-folder and
  DW4_ONLINE_LOG go there too. The disc is the app's own copy (read only), unless --device-data names another.
- `adb reverse` of the API's and the relay's loopback ports, so the device's 127.0.0.1 reaches the PC's test server;
- `am start` with the arguments as the dw4args extra (--mute always; every switch as --env NAME=VALUE; no value may
  contain white space, the extra is split at it);
- waits for SDL's "Finished main function", the app's exit or the timeout, then removes files/dw4args.allow, force-stops
  the app (this run's own start), copies NAME.online.log and the card folder back, removes the tunnels and the device
  folder (all of it also when the run stops early: nothing of a run stays on the device).
Exit 0 when the game's main function returned, 1 otherwise.

The app's lifecycle (the spec's "lifecycle", a scenario client's "android_lifecycle"; on an emulator only: a device's HOME
and power keys are its owner's): a list of steps {"after": REGEX, "do": [ACTION, ...]}, each run once, in order, when a
line of the client's log after the previous step's matches REGEX. Actions: "home" (KEYCODE_HOME), "front" (am start of
the app's activity: singleInstance, so the running one comes back), "screen_off" (KEYCODE_SLEEP), "screen_on"
(KEYCODE_WAKEUP, then the emulator's keyguard dismissed), "switcher" (KEYCODE_APP_SWITCH), "wait SECONDS". Each is
logged as "adb-client: lifecycle: ACTION", so the expectations can order the app's own lifecycle lines after it.

Usage: adb_client.py --adb ADB --serial SERIAL [--package P] [--device-data PATH] SPEC.json
"""
import argparse
import json
import os
import posixpath
import re
import subprocess
import sys
import threading
import time

DEFAULT_PACKAGE = "org.dw4pc.game"
LIFECYCLE_KEYS = {"home": "KEYCODE_HOME", "screen_off": "KEYCODE_SLEEP", "screen_on": "KEYCODE_WAKEUP", "switcher": "KEYCODE_APP_SWITCH"}


def lifecycle_problem(steps, serial):
    """Why the spec's lifecycle steps cannot run (None: they can, or there are none)."""
    if not steps:
        return None
    if not serial.startswith("emulator-"):
        return "lifecycle steps run on an emulator only (a device's HOME and power keys are its owner's)"
    for step in steps:
        if not isinstance(step, dict) or not isinstance(step.get("after"), str) or not isinstance(step.get("do"), list):
            return "a lifecycle step is {\"after\": REGEX, \"do\": [ACTION, ...]}: %r" % (step,)
        re.compile(step["after"])
        for action in step["do"]:
            words = str(action).split()
            if not words or not (words[0] in LIFECYCLE_KEYS and len(words) == 1 or words == ["front"] or
                                 words[0] == "wait" and len(words) == 2 and re.fullmatch(r"\d+(\.\d+)?", words[1])):
                return "unknown lifecycle action %r" % (action,)
    return None


class Device:
    def __init__(self, adb, serial, package):
        self.base = [adb, "-s", serial]
        self.package = package

    def run(self, *args, data=None, check=True, timeout=120):
        r = subprocess.run(self.base + list(args), input=data, capture_output=True, timeout=timeout)
        if check and r.returncode != 0:
            raise RuntimeError("adb %s: %s" % (" ".join(args)[:120], (r.stderr or r.stdout).decode("utf-8", "replace").strip()[:300]))
        return r.stdout.decode("utf-8", "replace")

    def shell(self, command, **kw):
        return self.run("shell", command, **kw)

    def as_app(self, command, **kw):
        # (run-as: the app's own user and internal folder; the command in one pair of single quotes.)
        if "'" in command:
            raise ValueError("no single quote in a run-as command")
        return self.shell("run-as %s sh -c '%s'" % (self.package, command), **kw)

    # (adb joins exec-in's / exec-out's words into one line for the device's shell: the inner command in its own quotes;
    # a space in a path is written "\ ".)
    def push_file(self, local, remote):
        with open(local, "rb") as f:
            data = f.read()
        self.run("exec-in", "run-as %s sh -c 'cat > %s'" % (self.package, remote), data=data)

    def pull_file(self, remote, local):
        r = subprocess.run(self.base + ["exec-out", "run-as %s cat %s" % (self.package, remote)], capture_output=True, timeout=120)
        if r.returncode == 0:
            with open(local, "wb") as f:
                f.write(r.stdout)
        return r.returncode == 0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--adb", required=True)
    ap.add_argument("--serial", required=True)
    ap.add_argument("--package", default=DEFAULT_PACKAGE)
    ap.add_argument("--device-data", default="")
    ap.add_argument("spec")
    a = ap.parse_args()
    spec = json.load(open(a.spec, encoding="utf-8"))
    out = os.path.dirname(os.path.abspath(a.spec))
    name = spec["name"]
    dev = Device(a.adb, a.serial, a.package)
    run_id = spec["run_id"]
    rel = "files/dw4test/" + run_id  # (relative to the app's internal folder: run-as starts there)
    internal = "/data/user/0/%s/%s" % (a.package, rel)
    data = a.device_data or "/storage/emulated/0/Android/data/%s/files/data/dw4.iso" % a.package
    log = sys.stdout
    log_lock = threading.Lock()  # (the logcat reader, the lifecycle steps and the main thread write the client's log)
    lifecycle_stop = threading.Event()

    def say(text):
        with log_lock:
            log.write("adb-client: %s\n" % text)
            log.flush()

    lifecycle = spec.get("lifecycle") or []
    problem = lifecycle_problem(lifecycle, a.serial)
    if problem:
        say(problem + ": not started")
        return 2
    if dev.shell("pidof %s" % a.package, check=False).strip():
        say("the app runs already (not this run's): not started")
        return 2
    # Everything this run puts on the device goes again in the finally below, also when it stops early (an argument
    # the extra cannot carry, an adb error): the device folder, the tunnels, and files/dw4args.allow, which opens the
    # exported launcher activity of a debuggable build to any app's dw4args (DW4Activity.getArguments) while it is there.
    code = 1
    started = time.time()
    ports, reversed_ports = [], []
    cat = None
    app_started = False
    argv = list(spec["argv"])
    try:
        dev.as_app("rm -rf %s && mkdir -p %s/card/Card\\ A %s/card/Card\\ B %s/src %s/online" % (rel, rel, rel, rel, rel))

        # The arguments: the PC client's, its local paths mapped onto the device folder.
        mapped = []
        i = 0
        while i < len(argv):
            arg = argv[i]
            value = argv[i + 1] if i + 1 < len(argv) else None
            if arg == "--data":
                mapped += [arg, data]
                i += 2
            elif arg == "--card-dir":
                mapped += [arg, internal + "/card"]
                i += 2
            elif arg == "--online-script":
                # The script's epoch conditions (run.py's @N: the scenario's start + N on the PC's clock) on the device's
                # clock: its offset from the PC's (the sample with the shortest round trip) added.
                samples = []
                for _ in range(3):
                    t0 = time.time()
                    device = int(dev.shell("date +%s%N").strip()) / 1e9
                    t1 = time.time()
                    samples.append((t1 - t0, device - (t0 + t1) / 2))
                rtt, offset = min(samples)
                text = open(value, encoding="utf-8").read()
                text = re.sub(r"(epoch\s*(?:>=|<=|>|<|=)\s*)(\d+(?:\.\d+)?)", lambda m: "%s%.1f" % (m.group(1), float(m.group(2)) + offset), text)
                local = os.path.join(out, name + ".device.script")
                with open(local, "w", encoding="utf-8") as f:
                    f.write(text)
                say("the device's clock is %+.2f s off the PC's (round trip %.2f s): the script's epochs moved by it" % (offset, rtt))
                dev.push_file(local, rel + "/client.script")
                mapped += [arg, internal + "/client.script"]
                i += 2
            elif arg == "--online-folder":
                mapped += [arg, internal + "/online"]
                i += 2
            elif arg == "--online-card":
                for root, _dirs, files in os.walk(value):
                    sub = os.path.relpath(root, value).replace("\\", "/")
                    target = rel + "/src" + ("" if sub == "." else "/" + sub)
                    if sub != ".":
                        dev.as_app("mkdir -p %s" % target.replace(" ", "\\ "))
                    for f in files:
                        dev.push_file(os.path.join(root, f), posixpath.join(target, f).replace(" ", "\\ "))
                mapped += [arg, internal + "/src"]
                i += 2
            elif arg == "--screenshot":
                say("--screenshot is not mapped (the device draws its own window): not started")
                return 1
            else:
                mapped.append(arg)
                i += 1
        env = dict(spec["env"])
        if "DW4_ONLINE_LOG" in env:
            env["DW4_ONLINE_LOG"] = internal + "/client.online.log"
        if env.get("DW4_TRACE_TICKSTATE_DUMP"):
            # (The tick states of the STATEHASH ticks, tools/online/tickstate_diff.py: written on the device, copied back.)
            env["DW4_TRACE_TICKSTATE_DUMP"] = internal + "/tickstate"
            dev.as_app("mkdir -p %s/tickstate" % rel)
        words = ["--mute"] + mapped
        for k, v in sorted(env.items()):
            words += ["--env", "%s=%s" % (k, v)]
        for w in words:
            if not w or any(c.isspace() for c in w) or "'" in w or '"' in w:
                say("the argument %r cannot pass the dw4args extra (white space or quotes): not started" % w)
                return 1
        shown = " ".join("DW4_ONLINE_PASSWORD=..." if w.startswith("DW4_ONLINE_PASSWORD=") else w for w in words)
        say("device %s, folder %s, arguments: %s" % (a.serial, internal, shown))

        ports = sorted({int(spec["https"]), int(spec["relay"])})
        for p in ports:
            dev.run("reverse", "tcp:%d" % p, "tcp:%d" % p)
            reversed_ports.append(p)
        say("adb reverse tcp:%s" % ", tcp:".join(str(p) for p in ports))
        dev.as_app("touch files/dw4args.allow")

        finished = threading.Event()
        since = dev.shell("date +'%m-%d %H:%M:%S.000'").strip()
        cat = subprocess.Popen(dev.base + ["logcat", "-v", "raw", "-T", since, "DW4:V", "SDL:V", "AndroidRuntime:E", "DEBUG:V", "libc:F", "*:S"],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

        seen = []  # (the app's lines so far: the lifecycle steps' triggers)
        seen_changed = threading.Condition()

        def reader():
            for raw in cat.stdout:
                line = raw.decode("utf-8", "replace").rstrip("\r\n")
                if line.startswith("--------- beginning of"):
                    continue
                with log_lock:
                    log.write(line + "\n")
                with seen_changed:
                    seen.append(line)
                    seen_changed.notify_all()
                if "Finished main function" in line:
                    finished.set()
            with log_lock:
                log.flush()
        threading.Thread(target=reader, daemon=True).start()

        def lifecycle_steps():
            # Each step once, in order, at the first line after the previous step's trigger that matches its REGEX.
            at = 0
            for step in lifecycle:
                rx = re.compile(step["after"])
                with seen_changed:
                    while True:
                        hit = next((k for k in range(at, len(seen)) if rx.search(seen[k])), None)
                        if hit is not None:
                            at = hit + 1
                            break
                        if finished.is_set() or lifecycle_stop.is_set():
                            return
                        seen_changed.wait(1)
                for action in step["do"]:
                    if finished.is_set() or lifecycle_stop.is_set():
                        return
                    words = action.split()
                    say("lifecycle: %s" % action)
                    if words[0] == "wait":
                        lifecycle_stop.wait(float(words[1]))
                    elif words[0] == "front":
                        dev.shell("am start -n %s/.DW4Activity" % a.package, check=False)
                    else:
                        dev.shell("input keyevent %s" % LIFECYCLE_KEYS[words[0]], check=False)
                        if words[0] == "screen_on":
                            dev.shell("wm dismiss-keyguard", check=False)
        if lifecycle:
            threading.Thread(target=lifecycle_steps, daemon=True).start()

        app_started = True
        r = dev.shell("am start -W -n %s/.DW4Activity --es dw4args '%s'" % (a.package, " ".join(words)), check=False)
        say("am start: %s" % " | ".join(l.strip() for l in r.splitlines() if l.strip())[:300])
        time.sleep(5)
        limit = float(spec.get("timeout", 1200))
        while not finished.is_set():
            if not dev.shell("pidof %s" % a.package, check=False).strip():
                say("the app's process ended")
                break
            if time.time() - started > limit:
                say("timeout after %d s" % limit)
                break
            finished.wait(2)
        if finished.is_set():
            code = 0
        time.sleep(2)
    finally:
        lifecycle_stop.set()  # (no lifecycle step after the run: its "front" would start the app again)
        # (Closed first: no app can hand the activity arguments from here on.)
        dev.as_app("rm -f files/dw4args.allow", check=False)
        if app_started:
            dev.shell("am force-stop %s" % a.package, check=False)
            time.sleep(1)
        if cat is not None:
            cat.terminate()
            try:
                cat.wait(10)
            except subprocess.TimeoutExpired:
                cat.kill()
        say("ended after %.0f s (main %s)" % (time.time() - started, "returned" if code == 0 else "did not return"))
        if "DW4_ONLINE_LOG" in spec["env"]:
            dev.pull_file(rel + "/client.online.log", spec["env"]["DW4_ONLINE_LOG"])
        if spec["env"].get("DW4_TRACE_TICKSTATE_DUMP"):
            target = spec["env"]["DW4_TRACE_TICKSTATE_DUMP"]
            os.makedirs(target, exist_ok=True)
            names = dev.as_app("ls %s/tickstate" % rel, check=False).split()
            for f in names:
                dev.pull_file("%s/tickstate/%s" % (rel, f), os.path.join(target, f))
            say("%d tick states copied back" % len(names))
        # The online folder (the online card cache, round G-core's own story checks) back where the PC client's would be.
        folder = next((argv[k + 1] for k in range(len(argv) - 1) if argv[k] == "--online-folder"), None)
        if folder:
            listing = dev.as_app("cd %s/online && find . -type f" % rel, check=False).split()
            for f in listing:
                sub = f[2:] if f.startswith("./") else f
                if not sub or " " in sub:
                    continue
                os.makedirs(os.path.dirname(os.path.join(folder, sub)) or folder, exist_ok=True)
                dev.pull_file("%s/online/%s" % (rel, sub), os.path.join(folder, sub))
            say("%d files of the online folder copied back" % len(listing))
        # The card folder back where the PC client's would be (the own story checks read it).
        card = next((argv[k + 1] for k in range(len(argv) - 1) if argv[k] == "--card-dir"), None)
        if card:
            for slot in ("Card A", "Card B"):
                listing = dev.as_app("ls %s/card/%s" % (rel, slot.replace(" ", "\\ ")), check=False)
                os.makedirs(os.path.join(card, slot), exist_ok=True)
                for f in listing.split():
                    if f.endswith(".gci") or f.endswith(".dat"):
                        dev.pull_file("%s/card/%s/%s" % (rel, slot.replace(" ", "\\ "), f), os.path.join(card, slot, f))
        for p in reversed_ports:
            dev.run("reverse", "--remove", "tcp:%d" % p, check=False)
        # (The run's folder, and files/dw4test when no other run's is left in it.)
        dev.as_app("rm -rf %s; rmdir files/dw4test 2>/dev/null; true" % rel, check=False)
        log.flush()
    return code


if __name__ == "__main__":
    sys.exit(main())
