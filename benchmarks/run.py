#!/usr/bin/env python3
"""Reproducible WobbleScript CPU benchmark on macOS.

One bounded int64 recurrence is executed in each language. Compilation is outside
the timed region; process startup and runtime/JIT startup are included. Results
are machine-specific and are not a general language ranking.
"""
from __future__ import annotations
import csv, json, math, os, pathlib, statistics, subprocess, sys, tempfile, time

ROOT = pathlib.Path(__file__).resolve().parents[1]
OUT = ROOT / "benchmarks" / "results"
WOBBLE_CLI = pathlib.Path(os.environ.get("WOBBLE_BENCH_CLI", ROOT / "build/Compiler/WobbleScript"))
N = int(os.environ.get("WOBBLE_BENCH_ITERATIONS", "250000"))
REPEATS = int(os.environ.get("WOBBLE_BENCH_REPEATS", "5"))
LIMIT = 2_147_483_647
STEP = 48_271
EXPECTED = 1
for _ in range(N):
    EXPECTED += STEP
    if EXPECTED > LIMIT:
        EXPECTED -= LIMIT


def write(base: pathlib.Path, name: str, content: str) -> pathlib.Path:
    p = base / name
    p.parent.mkdir(parents=True, exist_ok=True)
    p.write_text(content)
    return p


def call(cmd, *, cwd=None, timeout=120):
    p = subprocess.run(cmd, cwd=cwd, text=True, capture_output=True, timeout=timeout)
    if p.returncode:
        raise RuntimeError(f"command failed ({p.returncode}): {' '.join(map(str,cmd))}\n{p.stdout}\n{p.stderr}")
    return p.stdout + p.stderr


def median_run(label, cmd, cwd=None):
    times, rss_values, outputs = [], [], []
    for _ in range(REPEATS):
        p = subprocess.run([sys.executable, str(ROOT / "benchmarks/measure_child.py"),
                            *map(str, cmd)], cwd=cwd, text=True, capture_output=True,
                           timeout=180)
        if p.returncode:
            raise RuntimeError(f"{label} failed ({p.returncode}):\n{p.stdout}\n{p.stderr}")
        marker = json.loads(p.stderr.strip().splitlines()[-1].removeprefix("@@BENCH@@"))
        times.append(marker["seconds"])
        rss_values.append(marker["peak_rss_bytes"])
        out = p.stdout.strip().splitlines()[-1].strip()
        outputs.append(out)
    if len(set(outputs)) != 1 or outputs[0] != str(EXPECTED):
        raise RuntimeError(f"{label}: wrong result {outputs}; expected {EXPECTED}")
    return {"language": label, "median_seconds": statistics.median(times),
            "min_seconds": min(times), "max_seconds": max(times),
            "median_peak_rss_bytes": statistics.median(rss_values) if rss_values else None,
            "repeats": REPEATS, "iterations": N, "result": outputs[0]}


def wobble_startup():
    times, rss_values, versions = [], [], []
    for _ in range(REPEATS):
        p = subprocess.run([sys.executable, str(ROOT / "benchmarks/measure_child.py"),
                            str(WOBBLE_CLI), "--version"], text=True, capture_output=True, timeout=30)
        if p.returncode:
            raise RuntimeError(f"WobbleScript startup probe failed:\n{p.stdout}\n{p.stderr}")
        marker = json.loads(p.stderr.strip().splitlines()[-1].removeprefix("@@BENCH@@"))
        times.append(marker["seconds"])
        rss_values.append(marker["peak_rss_bytes"])
        versions.append(p.stdout.strip())
    if len(set(versions)) != 1:
        raise RuntimeError(f"WobbleScript startup probe returned inconsistent versions: {versions}")
    return {"command": "WobbleScript --version", "median_seconds": statistics.median(times),
            "min_seconds": min(times), "max_seconds": max(times),
            "median_peak_rss_bytes": statistics.median(rss_values), "repeats": REPEATS,
            "note": "Standalone CLI process startup probe; excludes the benchmark workload."}


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    measured, unavailable = [], []
    with tempfile.TemporaryDirectory(prefix="wobble-bench-") as td:
        d = pathlib.Path(td)
        programs: list[tuple[str, str, list[str], pathlib.Path | None]] = []
        c = write(d,"c/main.c",f'''#include <stdint.h>\n#include <stdio.h>\nint main(void) {{ int64_t x=1; for (int64_t i=0;i<{N};++i) {{ x+=48271; if(x>2147483647) x-=2147483647; }} printf("%lld\\n",(long long)x); }}\n''')
        cpp = write(d,"cpp/main.cpp",f'''#include <cstdint>\n#include <cstdio>\nint main() {{ std::int64_t x=1; for (std::int64_t i=0;i<{N};++i) {{ x+=48271; if(x>2147483647) x-=2147483647; }} std::printf("%lld\\n",(long long)x); }}\n''')
        rust = write(d,"rust/main.rs",f'''fn main() {{ let mut x:i64=1; for _ in 0..{N} {{ x+=48271; if x>2147483647 {{ x-=2147483647; }} }} println!("{{}}",x); }}\n''')
        java = write(d,"java/Main.java",f'''public class Main {{ public static void main(String[] a) {{ long x=1; for(long i=0;i<{N};i++) {{ x+=48271; if(x>2147483647L)x-=2147483647L; }} System.out.println(x); }} }}\n''')
        csdir=d/"csharp"; csdir.mkdir()
        write(csdir,"main.csproj","<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net9.0</TargetFramework><Optimize>true</Optimize></PropertyGroup></Project>")
        cs=write(csdir,"Program.cs",f'''using System; class Program {{ static void Main() {{ long x=1; for(long i=0;i<{N};i++) {{ x+=48271; if(x>2147483647L)x-=2147483647L; }} Console.WriteLine(x); }} }}\n''')
        vbdir=d/"vb"; vbdir.mkdir()
        write(vbdir,"main.vbproj","<Project Sdk=\"Microsoft.NET.Sdk\"><PropertyGroup><OutputType>Exe</OutputType><TargetFramework>net9.0</TargetFramework><RootNamespace>WobbleBench</RootNamespace><OptionStrict>On</OptionStrict></PropertyGroup></Project>")
        vb=write(vbdir,"Program.vb",f'''Module Program\nSub Main()\nDim x As Long = 1\nFor i As Long = 0 To {N-1}\nx += 48271\nIf x > 2147483647L Then x -= 2147483647L\nNext\nConsole.WriteLine(x)\nEnd Sub\nEnd Module\n''')
        js=write(d,"js/main.js",f'''let x=1; for(let i=0;i<{N};i++){{x+=48271;if(x>2147483647)x-=2147483647;}} console.log(x);\n''')
        ts=write(d,"ts/main.ts",f'''let x: number = 1; for(let i: number=0;i<{N};i++){{x+=48271;if(x>2147483647)x-=2147483647;}} console.log(x);\n''')
        py=write(d,"python/main.py",f'''x=1\nfor _ in range({N}):\n    x+=48271\n    if x>2147483647: x-=2147483647\nprint(x)\n''')
        ruby=write(d,"ruby/main.rb",f'''x=1\n{N}.times {{ x += 48271; x -= 2147483647 if x > 2147483647 }}\nputs x\n''')
        swift=write(d,"swift/main.swift",f'''var x: Int64 = 1\nfor _ in 0..<{N} {{ x += 48271; if x > 2147483647 {{ x -= 2147483647 }} }}\nprint(x)\n''')
        perl=write(d,"perl/main.pl",f'''use strict; use warnings; use integer; my $x=1; for (1..{N}) {{ $x+=48271; $x-=2147483647 if $x>2147483647; }} print "$x\\n";\n''')
        tcl=write(d,"tcl/main.tcl",f'''set x 1\nfor {{set i 0}} {{$i < {N}}} {{incr i}} {{ incr x 48271; if {{$x > 2147483647}} {{ incr x -2147483647 }} }}\nputs $x\n''')
        awk=write(d,"awk/main.awk",f'''BEGIN {{ x=1; for(i=0;i<{N};i++) {{ x+=48271; if(x>2147483647)x-=2147483647 }} printf "%.0f\\n",x }}\n''')
        wobble=write(d,"wobble/main.wbs",f'''namespace Main {{ class Program {{ void Main() {{ int64 x=1; int64 i=0; while(i<{N}) {{ x+=48271; if(x>2147483647) {{ x-=2147483647; }} i++; }} print(x); }} }} }}\n''')
        bins=d/"bin"; bins.mkdir()
        # Compile every compiled language before measuring. Keep flags in output metadata.
        sdk = subprocess.run(["xcrun", "--show-sdk-path"], text=True, capture_output=True).stdout.strip()
        libcxx = str(pathlib.Path(sdk) / "usr/include/c++/v1")
        compilers = [
          ("C", ["clang", "-O3", "-DNDEBUG", str(c), "-o", str(bins/"c")]),
          ("C++", ["clang++", "-O3", "-DNDEBUG", "-std=c++20", "-isystem", libcxx, str(cpp), "-o", str(bins/"cpp")]),
          ("Rust", ["rustc", "-O", str(rust), "-o", str(bins/"rust")]),
          ("Java", ["javac", "-d", str(bins), str(java)]),
          ("C#", ["dotnet", "build", str(csdir/"main.csproj"), "-c", "Release", "-o", str(bins/"cs")]),
          ("Visual Basic .NET", ["dotnet", "build", str(vbdir/"main.vbproj"), "-c", "Release", "-o", str(bins/"vb")]),
          ("TypeScript", [str(ROOT/"EditorSupport/vscode/node_modules/.bin/tsc"), str(ts), "--target", "ES2020", "--outDir", str(bins/"ts")]),
          ("Swift", ["swiftc", "-O", str(swift), "-o", str(bins/"swift")]),
          ("WobbleScript", [str(WOBBLE_CLI), "compile", str(wobble), "-o", str(bins/"wobble.wbc"), "-O2"]),
        ]
        for lang, cmd in compilers:
            try:
                call(cmd, cwd=d)
            except Exception as e:
                unavailable.append({"language":lang,"reason":str(e).splitlines()[0]})
        runs = [
          ("C", [str(bins/"c")], None), ("C++",[str(bins/"cpp")],None),
          ("Rust",[str(bins/"rust")],None), ("Java",["java","-cp",str(bins),"Main"],None),
          ("C#",["dotnet",str(bins/"cs/main.dll")],None),
          ("Visual Basic .NET",["dotnet",str(bins/"vb/main.dll")],None),
          ("JavaScript",["node",str(js)],None),
          ("TypeScript",["node",str(bins/"ts/main.js")],None),
          ("Python",["python3",str(py)],None), ("Ruby",["ruby",str(ruby)],None),
          ("Swift",[str(bins/"swift")],None), ("Perl",["perl",str(perl)],None),
          ("Tcl",["tclsh",str(tcl)],None), ("AWK",["awk","-f",str(awk)],None),
          ("WobbleScript",[str(WOBBLE_CLI),"run",str(bins/"wobble.wbc")],None),
        ]
        for lang, cmd, cwd in runs:
            if any(x["language"]==lang for x in unavailable): continue
            try:
                measured.append(median_run(lang,cmd,cwd))
                print(f"{lang}: {measured[-1]['median_seconds']:.6f}s, peak RSS {measured[-1]['median_peak_rss_bytes']} B", flush=True)
            except Exception as e:
                unavailable.append({"language":lang,"reason":str(e).splitlines()[0]})
        startup = wobble_startup()
        profile_path = OUT / "profiler.json"
        profile_run = subprocess.run([str(WOBBLE_CLI), "run", str(bins/"wobble.wbc"),
                                      "--profile-all", "--profile-json", str(profile_path)],
                                    text=True, capture_output=True, timeout=180)
        if profile_run.returncode or profile_run.stdout.strip().splitlines()[-1] != str(EXPECTED):
            raise RuntimeError(f"WobbleScript profiler run failed or returned the wrong checksum:\n{profile_run.stdout}\n{profile_run.stderr}")
        profiler = json.loads(profile_path.read_text())
    metadata={"machine":subprocess.run(["uname","-a"],text=True,capture_output=True).stdout.strip(),
              "date_utc":time.strftime("%Y-%m-%dT%H:%M:%SZ",time.gmtime()),
              "iterations":N,"repeats":REPEATS,
              "workload":f"{N} bounded int64 add/branch recurrence iterations; same expected final value",
              "compiler_flags":"C/C++ -O3; Rust -O; Swift -O; .NET Release; WobbleScript -O2; Java JIT; others interpreted/runtime defaults",
              "timing":"child process wall clock includes runtime startup; compilation excluded; median of repeated runs",
              "toolchain_versions":toolchain_versions(),
              "wobblescript_startup":startup,
              "profile_run":{"file":"profiler.json","instruction_count":profiler["instructionCount"],
                             "measured_runtime_nanoseconds":profiler["totalRuntimeNanoseconds"],
                             "checksum":profile_run.stdout.strip().splitlines()[-1]},
              "comparison_set":["Python","C","Java","C++","C#","JavaScript","Go","Rust","PHP","Fortran","Perl","Swift","Visual Basic .NET","R","Dart","Julia","Ruby","Lua","Kotlin","Scala","Haskell","TypeScript","Tcl","AWK"],
              "unavailable_languages":unavailable,"results":measured}
    installed={row["language"] for row in measured}
    metadata["not_measured"]=[
      {"language":language,
       "reason":next((entry["reason"] for entry in unavailable if entry["language"]==language),
                     "Toolchain is not installed on this machine.")}
      for language in metadata["comparison_set"] if language not in installed]
    (OUT/"results.json").write_text(json.dumps(metadata,indent=2)+"\n")
    with (OUT/"results.csv").open("w",newline="") as f:
        w=csv.DictWriter(f,fieldnames=["language","median_seconds","min_seconds","max_seconds","median_peak_rss_bytes","repeats","iterations","result"],lineterminator="\n"); w.writeheader(); w.writerows(measured)
    render_svg(measured,OUT/"runtime.svg")
    render_svg(measured,OUT/"memory.svg",memory=True)
    write_report(metadata,OUT/"README.md")


def render_svg(rows,path,memory=False):
    rows=sorted(rows,key=lambda r: (r["median_peak_rss_bytes"] or 0) if memory else r["median_seconds"])
    width,height=1100, max(360,100+len(rows)*29)
    left,top,barw=205,55,650
    vals=[(r["median_peak_rss_bytes"] or 0) if memory else r["median_seconds"] for r in rows]
    minv=min((v for v in vals if v>0),default=1)
    maxv=max(vals) if vals else 1
    mx=math.log10(maxv/minv) if maxv>minv else 1
    def scale(v): return (math.log10(max(v,minv)/minv) / mx if mx else 0)*barw
    title="Peak memory (RSS) — lower is better" if memory else "CPU workload runtime — lower is better"
    unit=" MiB" if memory else " s"
    parts=[f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">',
           '<style>text{font-family:Arial,sans-serif;fill:#1f2937}.title{font-size:20px;font-weight:bold}.label{font-size:13px}.value{font-size:12px}.grid{stroke:#d1d5db;stroke-width:1}.bar{fill:#2677c9}.wobble{fill:#e89723}.note{font-size:11px;fill:#4b5563}</style>',
           f'<text x="24" y="30" class="title">{title}</text>']
    for j in range(5):
        x=left+barw*j/4
        parts.append(f'<line x1="{x:.1f}" y1="45" x2="{x:.1f}" y2="{height-35}" class="grid"/>')
    for i,row in enumerate(rows):
        y=top+i*29
        v=(row["median_peak_rss_bytes"] or 0)/(1024*1024) if memory else row["median_seconds"]
        raw=(row["median_peak_rss_bytes"] or 0) if memory else row["median_seconds"]
        xw=scale(raw)
        color="wobble" if row["language"]=="WobbleScript" else "bar"
        parts.append(f'<text x="{left-12}" y="{y+15}" text-anchor="end" class="label">{row["language"]}</text>')
        parts.append(f'<rect x="{left}" y="{y}" width="{max(xw,1):.2f}" height="19" class="{color}"/>')
        parts.append(f'<text x="{left+xw+7:.1f}" y="{y+14}" class="value">{v:.2f}{unit}</text>')
    parts.append(f'<text x="24" y="{height-13}" class="note">{REPEATS} runs; logarithmic bar scale. Runtime includes process startup; compile time excluded.</text>')
    parts.append('</svg>')
    path.write_text("\n".join(parts)+"\n")


def write_report(m,path):
    w=next((r for r in m["results"] if r["language"]=="WobbleScript"),None)
    lines=["# WobbleScript language benchmark", "", f"Date: {m['date_utc']}",f"Machine: `{m['machine']}`",f"Workload: {m['iterations']:,} recurrence iterations; {m['repeats']} runs (median).", "",
      "## Results", "", "![Runtime chart](runtime.svg)", "", "![Peak memory chart](memory.svg)", "",
      "| Language | Median runtime (s) | Median peak RSS (MiB) | Speed comparison |", "|---|---:|---:|---|"]
    for r in sorted(m["results"],key=lambda x:x["median_seconds"]):
        rss=r["median_peak_rss_bytes"]
        rss_text=f"{rss/1048576:.2f}" if rss else "n/a"
        if not w or r["language"]=="WobbleScript":
            rel_text="baseline"
        elif r["median_seconds"]<w["median_seconds"]:
            rel_text=f"{w['median_seconds']/r['median_seconds']:.2f}× faster than WobbleScript"
        else:
            rel_text=f"WobbleScript {r['median_seconds']/w['median_seconds']:.2f}× faster"
        lines.append(f"| {r['language']} | {r['median_seconds']:.6f} | {rss_text} | {rel_text} |")
    lines += ["", "## Method", "", m["workload"], "",m["timing"], "",m["compiler_flags"], "",
      "The WVM quickens guarded int64 local arithmetic, increment, and compare/branch sequences during execution. Non-int64 values fall back to the original bytecode, and debugger runs retain single-instruction stepping.", "",
      "Every implementation must print the same final checksum; a mismatched result is rejected. The measured process wall time includes runtime startup. C/C++/Rust/Swift/.NET/WobbleScript are compiled before timing; JVM warm-up is included. Peak resident set size uses each child process's OS resource usage report and includes runtime baseline.", "",
      f"A separate `{m['wobblescript_startup']['command']}` process-startup probe measured {m['wobblescript_startup']['median_seconds']:.6f} s median over {m['wobblescript_startup']['repeats']} runs. This CLI startup probe does not replace the workload timing, which still includes startup.", "",
      f"The profiler observed {m['profile_run']['instruction_count']:,} bytecode dispatches for the same checksum. The instrumented profiler run took {m['profile_run']['measured_runtime_nanoseconds']/1e6:.3f} ms; do not compare that instrumented duration with the unprofiled language benchmark. Raw function/opcode/pair data is in `profiler.json`.", "",
      "## Limitations", "", "This is one small integer-loop workload on one Intel Mac. It does not measure compilation speed, allocation-heavy programs, concurrency, I/O, graphics, or cross-machine performance. Different compilers and runtimes have different versions and optimization strategies. Treat this as a reproducible local comparison, not a general language ranking.", "",
      "## The 24-language comparison set", "",
      "The comparison set is drawn from widely used languages listed in the current TIOBE top 50 and next 50. Of those 24, only languages with measured rows above have local results. The rest are listed as not measured in `results.json`; no estimates are charted as results.", "",
      "Homebrew did not install the missing toolchains on this Intel Mac: its current setup reports Intel macOS as unsupported, the batch install encountered an ARM-only OpenJDK requirement, and the proposed install also involved many dependency upgrades. No packages were installed. Swift was also skipped because its compiler and installed SDK versions do not match.", ""]
    lines.append("| Language | Status |")
    lines.append("|---|---|")
    measured={row["language"] for row in m["results"]}
    for language in m.get("comparison_set",[]):
        lines.append(f"| {language} | {'measured' if language in measured else 'not measured'} |")
    lines += ["", "## Reproduce", "", "Build the compiler first if `build/Compiler/WobbleScript` does not exist:", "", "```sh", "cmake -S . -B build", "cmake --build build", "python3 benchmarks/run.py", "```", ""]
    path.write_text("\n".join(lines))


def toolchain_versions():
    commands={"clang":["clang","--version"],"clang++":["clang++","--version"],
      "Rust":["rustc","--version"],"Java":["java","-version"],".NET":["dotnet","--version"],
      "Node.js":["node","--version"],"Python":["python3","--version"],"Ruby":["ruby","--version"],
      "Swift":["swiftc","--version"],"Perl":["perl","-v"],
      "WobbleScript":[str(WOBBLE_CLI),"--version"]}
    versions={}
    for name,cmd in commands.items():
        try:
            p=subprocess.run(cmd,text=True,capture_output=True,timeout=5)
            lines=(p.stdout or p.stderr).strip().splitlines()
            if lines: versions[name]=lines[0]
        except Exception:
            pass
    return versions

if __name__=="__main__": main()
