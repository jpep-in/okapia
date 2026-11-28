#!/usr/bin/env python3
# Copyright (C) 2026  Jonathan Pepin
# SPDX-License-Identifier: MIT
"""Run OkapiaBench, or read its result files, and compare.

Three ways in:

  run.py [options] <BasiliskII binary> <rom> <boot image> <workdir> [config ...]
      Boot a desktop Basilisk II once per config with OkapiaBench in Startup
      Items, collect each run's file from the shared folder, compare.
      A config is  name=prefs  or  name=binary|prefs : a name for the column,
      the binary to run when it is not the default one, and preference lines
      separated by ';'. Without configs: interp="jit false" and jit="jit true".
      Each run boots a fresh copy of the image (cp -c), with any old MacBench
      removed from Startup Items.

  run.py okapia [options] <okapia binary> <boot image> <workdir> [config ...]
      The same with desktop Okapia (make -C src/hosts/desktop): one card
      folder per run, its Okapia_Prefs holding disk, romppc (--romppc or
      OKAPIA_PPC_ROM, linked into the card), rom (--rom), the engine line
      (--engine, powerpc by default), extfs /shared, extfsname Okapia,
      nosound true and the config's lines; okapia --headless --quiet
      --work-dir runs it on its own copy, and the result is read from the
      copy's shared/. Without configs: interp="jitppc false" and
      jit="jitppc true". With an OkapiaBench built -DSHUTDOWN, say --shutdown:
      the run then waits for the Mac to shut down and refuses it unless okapia
      exits with code 3 (Shut Down); without, okapia is killed at END.

  run.py report [options] <result file or saved JSON> ...
      No boot: the files a Pi, SheepShaver or a period Macintosh wrote
      ("OkapiaBench 2026-11-27 1432"), one column each.

Booting, the emulator is killed once the results file is complete (with
--shutdown, okapia ends by itself), or after OKAPIABENCH_TIMEOUT seconds
(1800). OkapiaBench comes from OKAPIABENCH_BIN (build/okapiabench/
OkapiaBench.bin) and Retro68's hfsutils from RETRO68_BIN (~/github-
repositories/Retro68-build/toolchain/bin); the binary's sha256 is printed and
saved with every column.

options:
  --repeat N         run every config N times and keep each test's median (boot only)
  --romppc FILE      okapia: the PowerMac ROM (default $OKAPIA_PPC_ROM)
  --rom FILE         okapia: a 68k ROM as well, for --engine 68k
  --engine E         okapia: powerpc (default) or 68k, the engine line for the volume
  --shutdown         okapia: OkapiaBench was built -DSHUTDOWN; exit code 3 or refused
  --allow-incomplete read a result file without END (a run that died) instead of refusing it
  --only PREFIX      show only the tests whose name starts with PREFIX (fpu_, qd_...)
  --save FILE        write the results as JSON
  --compare FILE     add a column per config: its time against the same config in FILE
  --reference FILE   a result file or JSON: every column gets a score against it, per
                     test and per family (geometric mean over the tests both ran)
  --emit-header FILE write the reference (or the first column) as a C header for
                     OkapiaBench's recap: build with -DREFERENCE='\"FILE\"'
  --mhz N            a period machine's clock: Embench's score per MHz as well

Example, three native builds of the same Basilisk II, the FPU tests alone:
  run.py --repeat 3 --only fpu_ build/native/mpfr/BasiliskII okapia.rom sys755.img /tmp/mb \\
         mpfr="jit true" "softfloat=build/native/softfloat/BasiliskII|jit true" \\
         "interp=build/native/softfloat/BasiliskII|jit false"

A PowerPC engine, the 9500 ROM and 7.6.1, the processor tests alone, twice:
  scripts/build-okapiabench.sh -- -DFAMILY=cpu_ -DSHUTDOWN
  run.py okapia --shutdown --romppc 9500.rom build/desktop/okapia sys761.img /tmp/ob \\
         a="perfreport false" b="perfreport true"

Times are the Time Manager's microseconds. The column "same work" says
whether every column computed the same thing (the check: a hash, or
Embench's and CoreMark's own verdict; with --compare, the saved columns'
checks too): "yes", "NO" with the checks, or "MISSING" with the columns that
lack the test (one ran it, another did not). Embench's score is Embench's own
definition, reference time / time * gsf, geometric mean, against
external/embench-iot/baseline-data/speed.json (16 for its reference, a
Cortex-M4 at 16 MHz).
"""
import argparse, hashlib, json, math, os, shutil, statistics, subprocess, sys, time

here = os.path.dirname(os.path.abspath(__file__))
root = os.path.join(here, "..", "..")
FAMILIES = [("cpu_", "processor"), ("tb_", "Toolbox"), ("qd_", "QuickDraw"), ("cqd_", "Color QuickDraw"),
            ("fp_", "double"), ("fpu_", "68881"), ("app_", "real work"), ("emb_", "Embench")]
TICK_USEC = 1e6 / 60.15


def parse_file(text):
    """A result file: its header and its tests."""
    lines = [l for l in text.replace("\r", "\n").splitlines() if l]
    if not lines or not lines[0].startswith("OkapiaBench "):
        raise ValueError("not an OkapiaBench result file")
    if lines[0].split()[1] != "2":
        raise ValueError(f"{lines[0]}: format 1 (MacBench) is not comparable with OkapiaBench 2; run it again")
    header, tests = {}, {}
    for l in lines[1:]:
        if l == "END":
            break
        if l.startswith("# "):
            k, _, v = l[2:].partition(" ")
            header[k] = v
            continue
        f = l.split()
        if len(f) >= 2 and f[1] == "skip":
            tests[f[0]] = {"skip": " ".join(f[2:])}
        elif len(f) >= 4:
            tests[f[0]] = {"usec": int(f[1]), "ticks": int(f[2]), "check": f[3], "extra": " ".join(f[4:])}
    return {"header": header, "tests": tests, "complete": "END" in lines}


def merge(runs):
    """Several runs of one config: each test's median, its checks."""
    out = {"header": runs[0]["header"], "tests": {}}
    for test in dict.fromkeys(t for r in runs for t in r["tests"]):
        rows = [r["tests"][test] for r in runs if test in r["tests"]]
        if "skip" in rows[0]:
            out["tests"][test] = rows[0]; continue
        rows = [r for r in rows if "usec" in r]
        checks = sorted({r["check"] for r in rows})
        if len(rows) < len(runs):	# not the same work in every run: never "yes"
            checks = [f"missing-in-{len(runs) - len(rows)}-of-{len(runs)}-runs"]
        out["tests"][test] = {"usec": statistics.median(r["usec"] for r in rows), "all": [r["usec"] for r in rows],
                              "ticks": statistics.median(r["ticks"] for r in rows), "extra": rows[-1]["extra"],
                              "check": checks[0] if len(checks) == 1 else "unstable:" + ",".join(checks)}
    return out


def load(path, allow_incomplete=False):
    """A result file, or a JSON saved by --save (its first config). A file
    without END, a run that died or was cut, is refused unless allowed."""
    data = open(path, "rb").read()
    if data[:1] == b"{":
        j = json.loads(data)
        if "results" in j:
            name = next(iter(j["results"]))
            return j["results"][name]
        return j
    res = parse_file(data.decode("mac_roman"))
    if not res["complete"] and not allow_incomplete:
        sys.exit(f"{path}: no END, the run did not finish (--allow-incomplete reads it anyway)")
    return res


def sha256(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for block in iter(lambda: f.read(1 << 20), b""):
            h.update(block)
    return h.hexdigest()


def extra(t, key):
    for f in t.get("extra", "").split():
        if f.startswith(key + "="):
            return f[len(key) + 1:]
    return None


def embench_score(res, baseline):
    logs = []
    for name, t in res["tests"].items():
        if not name.startswith("emb_") or "usec" not in t or t["check"] != "ok":
            continue
        b, gsf = baseline.get(name[4:]), extra(t, "gsf")
        if b and gsf and t["usec"]:
            logs.append(math.log(b / (t["usec"] / 1000) * int(gsf)))
    if not logs:
        return None
    mean = sum(logs) / len(logs)
    sd = math.sqrt(sum((x - mean) ** 2 for x in logs) / len(logs))
    return math.exp(mean), math.exp(sd), len(logs)


def family_of(test):
    if "@" in test:
        return "depth sweep"
    for prefix, label in FAMILIES:
        if test.startswith(prefix):
            return label
    return "other"


def ap_common(ap):
    ap.add_argument("--only", default="")
    ap.add_argument("--save")
    ap.add_argument("--compare")
    ap.add_argument("--reference")
    ap.add_argument("--emit-header")
    ap.add_argument("--mhz", type=float)
    ap.add_argument("--allow-incomplete", action="store_true")


# ---- booting: a desktop Basilisk II, or desktop Okapia ----

def boot_all(args, okapia=False):
    tools = os.environ.get("RETRO68_BIN", os.path.expanduser("~/github-repositories/Retro68-build/toolchain/bin"))
    app = os.path.abspath(os.environ.get("OKAPIABENCH_BIN", os.path.join(root, "build", "okapiabench", "OkapiaBench.bin")))
    app_sha = sha256(app)
    print(f"OkapiaBench {app} sha256 {app_sha}", flush=True)
    defaults = ["interp=jitppc false", "jit=jitppc true"] if okapia else ["interp=jit false", "jit=jit true"]
    configs = []
    for a in args.configs or defaults:
        name, rest = a.split("=", 1)
        binary, prefs = rest.split("|", 1) if "|" in rest else (args.binary, rest)
        configs.append((name, os.path.abspath(binary), prefs))
    args.work = os.path.abspath(args.work)
    os.makedirs(args.work, exist_ok=True)
    timeout = float(os.environ.get("OKAPIABENCH_TIMEOUT", "1800"))
    # Retro68's hfsutils keep their current volume in $HOME/.hcwd
    hfs_env = dict(os.environ, HOME=args.work)
    if okapia:
        romppc = args.romppc or os.environ.get("OKAPIA_PPC_ROM")
        if not romppc and args.engine == "powerpc":
            sys.exit("okapia: no PowerPC ROM (--romppc or OKAPIA_PPC_ROM)")

    def hfs(*cmd):
        return subprocess.run([os.path.join(tools, cmd[0]).encode()] + [c if isinstance(c, bytes) else c.encode() for c in cmd[1:]],
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, env=hfs_env).returncode

    def prepare(disk):
        """The run's own copy of the image, OkapiaBench alone in its Startup Items."""
        if subprocess.run(["cp", "-c", args.image, disk], stderr=subprocess.DEVNULL).returncode != 0:
            shutil.copyfile(args.image, disk)	# not APFS: a plain copy
        if hfs("hmount", disk) != 0:
            sys.exit("hmount failed on a copy of " + args.image)
        # Startup Items, as an English or a French System names it
        for folder in (b":System Folder:Startup Items:", ":Dossier Système:Ouverture au démarrage:".encode("mac_roman")):
            for old in (b"MacBench", b"OkapiaBench"):	# prepared volumes carry MacBench v1
                hfs("hdel", folder + old)
            if hfs("hcopy", "-m", app, folder) == 0:
                break
        else:
            hfs("humount"); sys.exit("no Startup Items folder on " + args.image)
        hfs("humount")

    def basilisk_start(tag, binary, extra_prefs):
        disk = os.path.join(args.work, tag + ".dsk")
        share = os.path.join(args.work, tag + ".share")
        prepare(disk)
        shutil.rmtree(share, ignore_errors=True); os.makedirs(share)
        prefs = os.path.join(args.work, tag + ".prefs")
        with open(prefs, "w") as f:
            f.write(f"rom {os.path.abspath(args.rom)}\ndisk {disk}\nextfs {share}\nramsize 67108864\nscreen win/640/480\n"
                    "displaycolordepth 8\nmodelid 14\ncpu 4\nfpu true\nnocdrom true\nnosound true\nnogui true\nidlewait true\n"
                    + extra_prefs.replace(";", "\n") + "\n")
        env = dict(os.environ, SDL_AUDIODRIVER="dummy", HOME=args.work)
        log = open(os.path.join(args.work, tag + ".log"), "w")
        return subprocess.Popen([binary, "--config", prefs], env=env, stdout=subprocess.DEVNULL, stderr=log), share

    def okapia_start(tag, binary, extra_prefs):
        """A card folder, which okapia copies to <tag>.run and runs there."""
        card = os.path.join(args.work, tag + ".card")
        run_dir = os.path.join(args.work, tag + ".run")
        shutil.rmtree(card, ignore_errors=True); shutil.rmtree(run_dir, ignore_errors=True)
        os.makedirs(os.path.join(card, "shared"))
        img = os.path.basename(args.image)
        prepare(os.path.join(card, img))
        lines = [f"disk /{img}"]
        if romppc:
            os.symlink(os.path.abspath(romppc), os.path.join(card, "ppc.rom"))
            lines.append("romppc /ppc.rom")
        if args.rom:
            os.symlink(os.path.abspath(args.rom), os.path.join(card, "68k.rom"))
            lines.append("rom /68k.rom")
        lines += [f"engine /{img} {args.engine}", "extfs /shared", "extfsname Okapia", "nosound true"]
        lines += [l.strip() for l in extra_prefs.split(";") if l.strip()]
        with open(os.path.join(card, "Okapia_Prefs"), "w") as f:
            f.write("# written by tools/okapiabench/run.py\n" + "\n".join(lines) + "\n")
        env = dict(os.environ, SDL_AUDIODRIVER="dummy")
        log = open(os.path.join(args.work, tag + ".log"), "w")
        # --seconds: a deadline past ours, so that the harness, not okapia, calls time
        p = subprocess.Popen([binary, "--headless", "--quiet", "--work-dir", run_dir, "--seconds", str(int(timeout) + 60), card],
                             env=env, stdout=log, stderr=subprocess.STDOUT)
        return p, os.path.join(run_dir, "shared")

    def boot(tag, binary, extra_prefs):
        p, share = (okapia_start if okapia else basilisk_start)(tag, binary, extra_prefs)
        t0 = time.time(); text = None; refused = None
        try:
            while time.time() - t0 < timeout:
                time.sleep(0.5)
                exited = p.poll() is not None	# then the file once more: Shut Down follows END closely
                for n in os.listdir(share) if os.path.isdir(share) else []:
                    if n.startswith("OkapiaBench "):
                        data = open(os.path.join(share, n), "rb").read().decode("mac_roman")
                        if "\rEND\r" in data or data.endswith("END\r"):
                            text = data
                if text or exited:
                    break
            if okapia and args.shutdown:
                # the file is closed before Shut Down: let the Mac go down
                try:
                    code = p.wait(timeout=max(60.0, timeout - (time.time() - t0))) if text else p.poll()
                except subprocess.TimeoutExpired:
                    code = None
                if text and code != 3:
                    refused = f"okapia {'still running' if code is None else 'exited with code ' + str(code)} after END, not 3 (Shut Down)"
            if not text and p.poll() is not None:
                refused = f"exited with code {p.returncode} before END"
        finally:
            if p.poll() is None:
                p.kill()
            p.wait()
        return (None if refused else text), time.time() - t0, refused

    results = {}
    for name, binary, extra_prefs in configs:
        runs = []
        for r in range(args.repeat):
            text, wall, refused = boot(f"{name}.{r}", binary, extra_prefs)
            if text is None:
                print(f"{name} run {r + 1}: {refused or 'no result'} after {wall:.0f} s", flush=True); continue
            runs.append(parse_file(text))
            total = sum(t.get("usec", 0) for t in runs[-1]["tests"].values()) / 1e6
            print(f"{name} run {r + 1}: {len(runs[-1]['tests'])} tests, {total:.1f} s of tests, {wall:.1f} s wall"
                  + (", shut down (code 3)" if okapia and args.shutdown else ""), flush=True)
        if runs:
            results[name] = merge(runs)
            results[name]["okapiabench_sha256"] = app_sha
            results[name]["runs"] = len(runs)
    return results, [{"name": n, "binary": b, "prefs": p, "okapiabench": app, "okapiabench_sha256": app_sha}
                     for n, b, p in configs]


# ---- the table ----

def table(results, args):
    names = list(results)
    if not names:
        sys.exit("no results")
    baseline = {}
    if args.compare:
        baseline = json.load(open(args.compare))["results"]
    reference = load(args.reference, args.allow_incomplete) if args.reference else None
    speed = os.path.join(root, "external", "embench-iot", "baseline-data", "speed.json")
    emb_baseline = json.load(open(speed)) if os.path.exists(speed) else {}

    for n in names:
        h = results[n]["header"]
        ppc = h.get("sysarch") == "ppc"
        print(f"{n}: code {h.get('code', '?')} on {h.get('sysarch', '?')}, machine {h.get('machine', '?')}, "
              f"cpu {h.get('cpu', '?')}{' cput ' + h['cput'] if 'cput' in h and ppc else ''}"
              f"{' ppcf ' + h['ppcf'] if 'ppcf' in h and ppc else ''}, "
              f"System {h.get('system', '?')[-4:]}, screen {h.get('screen', '?')}, {h.get('date', '?')}, "
              f"OkapiaBench sha256 {results[n].get('okapiabench_sha256', '?')[:16]}"
              f"{'' if results[n].get('complete', True) else ', INCOMPLETE (no END)'}")

    tests = []
    for n in names:
        for t in results[n]["tests"]:
            if t.startswith(args.only) and t not in tests:
                tests.append(t)
    w = max([16] + [len(t) + 1 for t in tests])
    cols = [f"{n[:11]:>12s}" for n in names] + [f"{'x ' + n[:9]:>12s}" for n in names[1:]]
    cols += [f"{'vs saved ' + n:>16s}" for n in names if n in baseline]
    cols += [f"{'score ' + n[:6]:>13s}" for n in names] if reference else []
    print(f"\n{'test (ms)':{w}s}" + "".join(cols) + "  same work")
    clock_warnings = []
    for test in tests:
        row = [results[n]["tests"].get(test, {}) for n in names]
        ms = [r.get("usec", 0) / 1000 for r in row]
        line = f"{test:{w}s}" + "".join(f"{m:12.1f}" if m else f"{('skip' if 'skip' in r else '-'):>12s}" for m, r in zip(ms, row))
        line += "".join(f"{ms[0] / m:12.2f}" if m and ms[0] else f"{'-':>12s}" for m in ms[1:])
        for n, m in zip(names, ms):
            if n in baseline:
                old = baseline[n].get("tests", baseline[n]).get(test, {}).get("usec", 0) / 1000
                line += f"{old / m:16.2f}" if m and old else f"{'-':>16s}"
        if reference:
            ref = reference["tests"].get(test, {}).get("usec", 0) / 1000
            line += "".join(f"{ref / m:13.2f}" if m and ref else f"{'-':>13s}" for m in ms)
        # the work: every column's check, and with --compare the saved columns' too
        cols_rows = list(zip(names, row))
        cols_rows += [(f"saved {n}", baseline[n].get("tests", baseline[n]).get(test, {})) for n in names if n in baseline]
        missing = [n for n, r in cols_rows if not r]
        checks = {r.get("check", "?") for n, r in cols_rows if "usec" in r}
        if missing:
            line += "  MISSING " + " ".join(missing)
        elif len(checks) <= 1:
            line += "  yes"
        else:
            line += "  NO  " + " ".join(f"{n}:{r.get('check', '?')}" for n, r in cols_rows if "usec" in r)
        print(line)
        for n, r in zip(names, row):
            # 2 %, beyond the tick and a half either clock may lose to quantisation
            if r.get("ticks", 0) > 30 and abs(r["usec"] - r["ticks"] * TICK_USEC) > 0.02 * r["usec"] + 1.5 * TICK_USEC:
                clock_warnings.append(f"{n} {test}: {r['usec'] / 1000:.0f} ms by Microseconds, {r['ticks'] * TICK_USEC / 1000:.0f} ms by ticks")

    print()
    for label in [f for _, f in FAMILIES] + ["depth sweep"]:
        totals = []
        for n in names:
            ts = [t for k, t in results[n]["tests"].items() if family_of(k) == label and "usec" in t and k.startswith(args.only)]
            totals.append(sum(t["usec"] for t in ts) / 1e6 if ts else None)
        if not any(totals):
            continue
        line = f"{label + ' (s)':{w}s}" + "".join(f"{t:12.2f}" if t else f"{'-':>12s}" for t in totals)
        if reference:
            for n in names:
                logs = [math.log(reference["tests"][k]["usec"] / t["usec"]) for k, t in results[n]["tests"].items()
                        if family_of(k) == label and t.get("usec") and reference["tests"].get(k, {}).get("usec")]
                line += f"  {n}: score {math.exp(sum(logs) / len(logs)):.2f} over {len(logs)}" if logs else ""
        print(line)
    if reference:
        for n in names:
            common = [k for k, t in results[n]["tests"].items() if t.get("usec") and reference["tests"].get(k, {}).get("usec")]
            if common:
                g = math.exp(sum(math.log(reference["tests"][k]["usec"] / results[n]["tests"][k]["usec"]) for k in common) / len(common))
                print(f"overall {n}: {g:.2f} against the reference, over {len(common)} tests in common")
    print()
    for n in names:
        cm = results[n]["tests"].get("cpu_coremark")
        if cm and "usec" in cm:
            print(f"CoreMark {n}: {extra(cm, 'it/s') or '?'} iterations/s"
                  f"{'' if cm['check'] == 'ok' else ' (NOT validated)'}"
                  + (f", {float(extra(cm, 'it/s')) / args.mhz:.2f} /MHz" if args.mhz and extra(cm, 'it/s') else ""))
        e = embench_score(results[n], emb_baseline)
        if e:
            print(f"Embench-IoT {n}: speed {e[0]:.2f} (geometric sd {e[1]:.2f}, {e[2]} programs)"
                  + (f", {e[0] / args.mhz:.3f} /MHz" if args.mhz else ""))
    for wmsg in clock_warnings:
        print("clock:", wmsg)
    return names


def emit_header(path, res):
    with open(path, "w") as f:
        f.write("/* written by tools/okapiabench/run.py --emit-header: a reference for the recap */\n")
        f.write("static const RefTime reference[] = {\n")
        for k, t in res["tests"].items():
            if t.get("usec"):
                f.write(f'\t{{ "{k}", {int(t["usec"])} }},\n')
        f.write("};\n")
    print("reference header:", path)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "report":
        ap = argparse.ArgumentParser(prog="run.py report", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
        ap.add_argument("files", nargs="+"); ap_common(ap)
        args = ap.parse_args(sys.argv[2:])
        results, configs = {}, []
        for p in args.files:
            name = os.path.basename(p)
            name = name[len("OkapiaBench "):] if name.startswith("OkapiaBench ") else name
            with open(p, "rb") as f:
                if f.read(1) == b"{":	# a saved JSON: its first config's name, which --compare matches
                    f.seek(0); saved = json.load(f).get("results", {})
                    if saved and next(iter(saved)) not in results:
                        name = next(iter(saved))
            results[name] = load(p, args.allow_incomplete)
    elif len(sys.argv) > 1 and sys.argv[1] == "okapia":
        ap = argparse.ArgumentParser(prog="run.py okapia", description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
        ap.add_argument("binary"); ap.add_argument("image"); ap.add_argument("work")
        ap.add_argument("configs", nargs="*")
        ap.add_argument("--repeat", type=int, default=1)
        ap.add_argument("--romppc"); ap.add_argument("--rom")
        ap.add_argument("--engine", choices=["powerpc", "68k"], default="powerpc")
        ap.add_argument("--shutdown", action="store_true")
        ap_common(ap)
        args = ap.parse_args(sys.argv[2:])
        results, configs = boot_all(args, okapia=True)
    else:
        ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
        ap.add_argument("binary"); ap.add_argument("rom"); ap.add_argument("image"); ap.add_argument("work")
        ap.add_argument("configs", nargs="*")
        ap.add_argument("--repeat", type=int, default=1)
        ap_common(ap)
        args = ap.parse_args()
        results, configs = boot_all(args)
    if args.save:
        with open(args.save, "w") as f:
            json.dump({"configs": configs, "results": results}, f, indent=1)
    table(results, args)
    if args.emit_header:
        emit_header(args.emit_header, load(args.reference, args.allow_incomplete) if args.reference else results[next(iter(results))])


if __name__ == "__main__":
    main()
