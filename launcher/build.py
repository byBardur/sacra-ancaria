#!/usr/bin/env python3
"""build.py --manifest LIST.json --out Launcher.exe [--news PATCHNOTES.md] [--mods mods.json] [--version 1.0.0] [--test] - compiles the launcher into one .exe.
Needs the C# compiler of Visual Studio 2022 (or its Build Tools); the .exe needs only .NET Framework 4.8, part of Windows 10 and 11.
--test adds the switches the tests use (faults on purpose); never publish that one."""
import argparse, glob, os, re, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
FW = os.path.join(os.environ["WINDIR"], "Microsoft.NET", "Framework64", "v4.0.30319")


def compiler():
    roots = [os.environ.get("ProgramFiles", ""), os.environ.get("ProgramFiles(x86)", "")]
    found = [p for r in roots for p in glob.glob(os.path.join(r, "Microsoft Visual Studio", "*", "*", "MSBuild", "Current", "Bin", "Roslyn", "csc.exe"))]
    if not found:
        sys.exit("csc.exe not found: install Visual Studio 2022 Build Tools with the .NET desktop workload")
    return found[0]


def main():
    sys.stdout.reconfigure(errors="replace"); a = argparse.ArgumentParser(); a.add_argument("--manifest", required=True); a.add_argument("--out", required=True)
    a.add_argument("--news"); a.add_argument("--mods"); a.add_argument("--version", default="0.0.0"); a.add_argument("--test", action="store_true")
    o = a.parse_args()
    if not re.fullmatch(r"\d+\.\d+\.\d+(\.\d+)?", o.version):
        sys.exit("--version: like 1.0.0 or 0.9.4.1")
    out = os.path.abspath(o.out); info = out + ".version.cs"
    with open(info, "w") as f:
        f.write('[assembly: System.Reflection.AssemblyVersion("{0}")]\n[assembly: System.Reflection.AssemblyFileVersion("{0}")]\n'.format(o.version + ".0" * (3 - o.version.count("."))))
    refs = ["System.dll", "System.Core.dll", "System.Xaml.dll", "System.Web.Extensions.dll", "System.IO.Compression.dll", r"WPF\PresentationFramework.dll", r"WPF\PresentationCore.dll", r"WPF\WindowsBase.dll"]
    art = os.path.join(HERE, "art")
    res = {"manifest.json": os.path.abspath(o.manifest), "Launcher.xaml": os.path.join(HERE, "src", "Launcher.xaml")}
    res.update({f: os.path.join(art, f) for f in sorted(os.listdir(art)) if f.endswith((".jpg", ".png"))})
    res.update({"gui." + f: os.path.join(art, "gui", f) for f in sorted(os.listdir(os.path.join(art, "gui")))})
    res.update({f: os.path.join(HERE, "data", f) for f in ("entries.bin", "originals.txt")})
    if o.news:
        res["PATCHNOTES.md"] = os.path.abspath(o.news)
    if o.mods:
        res["mods.json"] = os.path.abspath(o.mods)
    cmd = [compiler(), "/nologo", "/target:winexe", "/platform:anycpu", "/optimize+", "/deterministic+", "/langversion:latest", "/codepage:65001", "/warn:4", "/debug-", "/pathmap:%s=." % HERE,
           "/out:" + out, "/win32icon:" + os.path.join(HERE, "art", "icon.ico"), "/win32manifest:" + os.path.join(HERE, "src", "app.manifest")]
    cmd += ["/define:TEST"] if o.test else []
    cmd += ["/r:" + os.path.join(FW, r) for r in refs] + ["/resource:%s,%s" % (p, n) for n, p in res.items()] + sorted(glob.glob(os.path.join(HERE, "src", "*.cs"))) + [info]
    r = subprocess.run(cmd, capture_output=True, text=True, encoding="utf-8", errors="replace"); os.remove(info)
    print((r.stdout + r.stderr).strip() or "compiled: %s, %d bytes" % (out, os.path.getsize(out)))
    sys.exit(r.returncode)


if __name__ == "__main__":
    main()
