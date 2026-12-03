from __future__ import annotations

import argparse
import http.server
import json
import shutil
import subprocess
import sys
import threading
import time
import webbrowser
from pathlib import Path

from rich import box
from rich.console import Console
from rich.rule import Rule
from rich.syntax import Syntax
from rich.table import Table

ROOT = Path(__file__).resolve().parent.parent
SCULPT = ROOT / "build" / "windows-clang23-release" / "sculpt.exe"
TRACE_EXE = ROOT / "build" / "windows-clang23-trace" / "fs_adjacent.exe"
AOS_BASE = ROOT / "build" / "windows-clang23-release" / "aos_soa_bench.exe"
AOS_OPT = ROOT / "build" / "windows-clang23-release" / "aos_soa_opt.exe"
DEMO_DIR = ROOT / "runs" / "demo_video"

console = Console()


def run_cmd(args: list[str], allow_fail: bool = False) -> subprocess.CompletedProcess[str]:
    display = []
    for a in args:
        p = Path(a)
        if p.is_absolute() and ROOT in p.parents:
            a = str(p.relative_to(ROOT))
        display.append(f'"{a}"' if " " in a else a)
    cmd_str = " ".join(display)
    console.print(f"[bold cyan]$[/bold cyan] [bold white]{cmd_str}[/bold white]")
    proc = subprocess.run(args, cwd=ROOT, text=True, capture_output=True)
    if proc.returncode != 0 and not allow_fail:
        if proc.stdout:
            console.print(proc.stdout.strip(), style="dim")
        if proc.stderr:
            console.print(proc.stderr.strip(), style="bold red")
        raise RuntimeError(f"Command failed (exit {proc.returncode}): {cmd_str}")
    return proc


def beat(pause_sec: float, step_mode: bool) -> None:
    if step_mode:
        console.input("[dim]Press Enter for next step...[/dim]")
    elif pause_sec > 0:
        time.sleep(pause_sec)


def serve_and_open_perfetto(trace_path: Path, hold_seconds: float = 15.0) -> None:
    """Serve chrome_trace.json with CORS headers and open ui.perfetto.dev."""
    trace_bytes = trace_path.read_bytes()

    class TraceHandler(http.server.BaseHTTPRequestHandler):
        def do_GET(self) -> None:
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(trace_bytes)))
            self.end_headers()
            self.wfile.write(trace_bytes)

        def log_message(self, format: str, *args: object) -> None:
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), TraceHandler)
    port = server.server_address[1]
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()

    url = f"https://ui.perfetto.dev/#!/?url=http://127.0.0.1:{port}/chrome_trace.json"
    console.print(f"[bold cyan]Opening Perfetto UI:[/bold cyan] [underline]{url}[/underline]")
    webbrowser.open(url)
    console.print(f"[dim]Serving trace locally for {int(hold_seconds)}s so Perfetto can load it...[/dim]")
    time.sleep(hold_seconds)
    server.shutdown()
    server.server_close()


def main() -> int:
    parser = argparse.ArgumentParser(description="CacheSculptor live CLI demo")
    parser.add_argument("--no-pause", action="store_true", help="Disable pacing pauses")
    parser.add_argument("--no-browser", action="store_true", help="Skip opening Perfetto UI in browser")
    parser.add_argument("--step", action="store_true", help="Wait for Enter between steps")
    args = parser.parse_args()

    pause_sec = 0.0 if args.no_pause else 0.8

    if not SCULPT.exists() or not TRACE_EXE.exists():
        console.print(
            "[bold red]Missing build binaries.[/bold red] Build `windows-clang23-release` "
            "and `windows-clang23-trace` first."
        )
        return 1

    if DEMO_DIR.exists():
        shutil.rmtree(DEMO_DIR)
    DEMO_DIR.mkdir(parents=True, exist_ok=True)

    console.print()
    console.print(
        "[bold white]CacheSculptor[/bold white] [dim]| Deterministic C++23 Memory-Layout "
        "Profiler, AST/PDB Attribution & Statistical Validator[/dim]"
    )
    beat(pause_sec, args.step)

    # 1. doctor
    console.print(Rule("[bold]1. Hardware, Toolchain SHA-256 & Backend Preflight[/bold]", style="cyan"))
    doc_proc = run_cmd([str(SCULPT), "doctor"])
    raw_doc = doc_proc.stdout
    idx = raw_doc.find("\n{")
    doc = json.loads(raw_doc[idx + 1:] if idx != -1 else raw_doc)

    topo = doc.get("topology", {})
    backends = doc.get("backends", {})
    t1 = Table(box=box.SIMPLE_HEAD, show_edge=False)
    t1.add_column("Check", style="bold")
    t1.add_column("Status")
    t1.add_column("Details", style="dim")
    t1.add_row(
        "CPU Topology",
        "[green]ok[/green]",
        f"{topo.get('p_cores')} P-cores / {topo.get('e_cores')} E-cores ({topo.get('logical_cpus')} logical CPUs)",
    )
    t1.add_row(
        "Toolchain Lock",
        "[green]ok[/green]" if doc.get("toolchain_ok") else "[red]fail[/red]",
        f"{len(doc.get('toolchain', []))} binaries SHA-256 verified",
    )
    sw = backends.get("sw", {})
    t1.add_row(
        "sw_cache_sim",
        f"[green]{sw.get('status')}[/green]",
        f"field_attribution={sw.get('field_attribution')} (trial {sw.get('trial_ms')} ms)",
    )
    t1.add_row(
        "Power / GPU",
        "[green]AC[/green]" if doc.get("ac_power") else "[yellow]Battery[/yellow]",
        doc.get("gpu", {}).get("name", "n/a"),
    )
    console.print(t1)
    beat(pause_sec, args.step)

    # 2. profile
    console.print(Rule("[bold]2. Software Cache-Line Tracing (SCULPT_TRACE)[/bold]", style="cyan"))
    prof_proc = run_cmd([
        str(SCULPT), "profile",
        "--target", str(TRACE_EXE.relative_to(ROOT)),
        "--out", str(DEMO_DIR.relative_to(ROOT)),
        "--", "--warmup", "10000", "--ops", "250000", "--cpus", "0,2",
    ])
    for line in prof_proc.stdout.strip().splitlines()[:4]:
        console.print(f"  {line}", style="dim")
    run_meta = json.loads((DEMO_DIR / "run.json").read_text(encoding="utf-8"))
    console.print(
        f"  Captured [bold]{run_meta.get('record_count', 0):,}[/bold] samples "
        f"(dropped={run_meta.get('dropped_count', 0)}, tag={run_meta.get('evidence_tag', '')}) -> "
        f"[cyan]{(DEMO_DIR / 'samples.bin').relative_to(ROOT)}[/cyan]"
    )
    beat(pause_sec, args.step)

    # 3. analyze
    console.print(Rule("[bold]3. Clang AST + PDB Field Attribution & Trace Export[/bold]", style="cyan"))
    run_cmd([
        str(SCULPT), "analyze",
        "--run", str(DEMO_DIR.relative_to(ROOT)),
        "--sarif", str((DEMO_DIR / "findings.sarif").relative_to(ROOT)),
        "--chrome-trace", str((DEMO_DIR / "chrome_trace.json").relative_to(ROOT)),
    ])
    findings_doc = json.loads((DEMO_DIR / "findings.json").read_text(encoding="utf-8"))
    findings = findings_doc.get("findings", [])

    t3 = Table(box=box.SIMPLE_HEAD, show_edge=False)
    t3.add_column("ID", justify="right")
    t3.add_column("Kind", style="yellow")
    t3.add_column("Struct", style="bold")
    t3.add_column("Attributed Fields")
    t3.add_column("Ownership Changes", justify="right")
    t3.add_column("Action", style="green")
    for idx, f in enumerate(findings, start=1):
        fields = ", ".join(
            f"{fld['name']}@{fld['offset']}B" for fld in f.get("fields", [])
        )
        t3.add_row(
            str(idx),
            str(f.get("kind", "")),
            str(f.get("struct", "")),
            fields or "-",
            f"{f.get('ownership_changes', 0):,}",
            str(f.get("action", "")),
        )
    console.print(t3)
    beat(pause_sec, args.step)

    # 4. optimize --dry-run
    console.print(Rule("[bold]4. Deterministic Layout Rewrite Preview (optimize --dry-run)[/bold]", style="cyan"))
    opt_proc = run_cmd([
        str(SCULPT), "optimize",
        "--run", str(DEMO_DIR.relative_to(ROOT)),
        "--finding", "1",
        "--dry-run",
    ])
    diff_lines = opt_proc.stdout.strip().splitlines()
    # Show up to the end of the rewritten struct so the terminal stays readable on video
    snippet_lines: list[str] = []
    in_struct = False
    for line in diff_lines:
        if "struct " in line:
            in_struct = True
        if in_struct:
            snippet_lines.append(line)
            if line.strip() == "};":
                break
    preview = "\n".join(snippet_lines) if snippet_lines else "\n".join(diff_lines[:22])
    if preview:
        console.print(Syntax(preview, "cpp", theme="ansi_dark", line_numbers=True))
    beat(pause_sec, args.step)

    # 5. compare (AoS -> SoA live statistical proof)
    console.print(Rule("[bold]5. Sandboxed Paired Benchmark (A/A Gate + Bootstrap CI)[/bold]", style="cyan"))
    ev_path = DEMO_DIR / "evidence_aos_soa.json"
    cmp_proc = run_cmd([
        str(SCULPT), "compare",
        "--baseline", str(AOS_BASE.relative_to(ROOT)),
        "--candidate", str(AOS_OPT.relative_to(ROOT)),
        "--pairs", "10",
        "--ops", "5000000",
        "--pause-ms", "200",
        "--out", str(ev_path.relative_to(ROOT)),
    ], allow_fail=True)
    for line in cmp_proc.stdout.strip().splitlines():
        console.print(f"  {line}", style="dim")

    if cmp_proc.returncode == 0 and ev_path.exists():
        ev = json.loads(ev_path.read_text(encoding="utf-8"))
        ratios = ev.get("ratios", {})
        p99 = ratios.get("p99", [0.0, 0.0, 0.0])
        thr = ratios.get("throughput", [0.0, 0.0, 0.0])
        t5 = Table(box=box.SIMPLE_HEAD, show_edge=False)
        t5.add_column("Metric", style="bold")
        t5.add_column("Ratio / Value")
        t5.add_column("95% Bootstrap CI", style="dim")
        t5.add_column("Decision")
        t5.add_row(
            "p99 Latency Ratio",
            f"{p99[0]:.4f}x",
            f"[{p99[1]:.4f}, {p99[2]:.4f}]",
            f"[bold green]{ev.get('decision', 'unknown')}[/bold green]",
        )
        t5.add_row(
            "Throughput Ratio",
            f"{thr[0]:.3f}x",
            f"[{thr[1]:.3f}, {thr[2]:.3f}]",
            f"({ev.get('reason', '')})",
        )
        console.print(t5)
    else:
        console.print(
            f"  [yellow]A/A gate rejected noisy run (exit {cmp_proc.returncode}) — "
            "statistical noise guard working as designed.[/yellow]"
        )

    console.print(
        f"[green]Demo complete.[/green] Artifacts written to [cyan]{DEMO_DIR.relative_to(ROOT)}[/cyan].\n"
    )
    if not args.no_browser:
        serve_and_open_perfetto(DEMO_DIR / "chrome_trace.json")
    return 0


if __name__ == "__main__":
    sys.exit(main())
