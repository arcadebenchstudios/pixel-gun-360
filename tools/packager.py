#!/usr/bin/env python3
"""Pixel Gun 3D Xbox 360 — Companion Data Packager & FTP Deployer.

Builds an Aurora-ready folder:
  <out>/pixelgun360.xex   (copied automatically if found beside the tool or in build/x360/)
  <out>/data/*.bin        (converted from the user's own local PG3D-2.7 + optional 2.8 / extra weapons)

Usage:
  GUI mode:  python3 tools/packager.py
  CLI mode:  python3 tools/packager.py --cli --pg27 /path/to/PG3D-2.7 [--pg28 ...] [--extra-weapons ...] [--out dist/pixelgun360] [--ftp IP]
"""
import argparse
import ftplib
import os
import queue
import shutil
import sys
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def find_default_xex() -> Path | None:
    candidates = [
        Path.cwd() / "pixelgun360.xex",
        ROOT / "pixelgun360.xex",
        ROOT / "build" / "x360" / "pixelgun360.xex",
    ]
    for c in candidates:
        if c.is_file():
            return c
    return None


def resolve_assets_dir(p: Path) -> Path:
    return (p / "Assets") if (p / "Assets").is_dir() else p


def validate_pg27(p: Path) -> tuple[bool, str]:
    if not p or not str(p).strip():
        return False, "Please select your PG3D-2.7 folder."
    ad = resolve_assets_dir(p)
    if not ad.is_dir():
        return False, f"Folder does not exist:\n{ad}"
    missing = []
    for rel in ("Resources/Weapons", "GameObject", "Texture2D/player.png"):
        if not (ad / rel).exists():
            missing.append(rel)
    if missing:
        return False, (
            f"Incomplete PG3D-2.7 Assets folder:\n{ad}\n\n"
            f"Missing: {', '.join(missing)}\n"
            "Select an extracted PG3D-2.7 Unity project root (or its Assets/ folder)."
        )
    return True, f"Valid PG3D-2.7 Assets: {ad}"


def check_ffmpeg() -> tuple[bool, str]:
    if shutil.which("ffmpeg"):
        return True, "ffmpeg found"
    return False, (
        "ffmpeg was not found on PATH.\n\n"
        "Install ffmpeg before converting assets (needed for audio & .exr lightmaps):\n"
        "  • Linux (Debian/Ubuntu/Mint): sudo apt install ffmpeg\n"
        "  • macOS (Homebrew):           brew install ffmpeg\n"
        "  • Windows (winget):           winget install Gyan.FFmpeg"
    )


def run_build(pg27: Path, pg28: Path | None, extra_wpn: Path | None, xex_path: Path | None, out_dir: Path, log_fn):
    ok_ff, msg_ff = check_ffmpeg()
    if not ok_ff:
        raise RuntimeError(msg_ff)
    ok, msg = validate_pg27(pg27)
    if not ok:
        raise RuntimeError(msg)

    out_dir = out_dir.resolve()
    data_dir = out_dir / "data"
    data_dir.mkdir(parents=True, exist_ok=True)

    argv = ["--pg27", str(pg27), "--out", str(data_dir)]
    if pg28 and str(pg28).strip() and pg28.exists():
        argv += ["--pg28", str(pg28)]
    else:
        argv.append("--no-pg28")
    if extra_wpn and str(extra_wpn).strip() and extra_wpn.exists():
        argv += ["--extra-weapons", str(extra_wpn)]
    else:
        argv.append("--no-extra-weapons")

    # Import converter in-process and capture stdout into log_fn
    sys.path.insert(0, str(ROOT / "tools"))
    import pg3d_convert_v2 as conv

    class _Writer:
        def __init__(self):
            self.buf = ""

        def write(self, s):
            self.buf += s
            while "\n" in self.buf:
                line, self.buf = self.buf.split("\n", 1)
                if line.strip():
                    log_fn(line)

        def flush(self):
            if self.buf.strip():
                log_fn(self.buf.strip())
                self.buf = ""

    old_out, old_err = sys.stdout, sys.stderr
    emit = (lambda s: old_out.write(s + "\n")) if log_fn is print else log_fn
    w = _Writer()
    if log_fn is not print:
        sys.stdout = w
        sys.stderr = w
    try:
        emit(f"Starting asset conversion -> {data_dir}")
        conv.main(argv)
        if log_fn is not print:
            w.flush()
    except SystemExit as e:
        if log_fn is not print:
            w.flush()
        if e.code not in (None, 0):
            raise RuntimeError(f"Converter exited with code {e.code}")
    finally:
        sys.stdout, sys.stderr = old_out, old_err

    if xex_path and xex_path.is_file():
        dst = out_dir / "pixelgun360.xex"
        shutil.copy2(xex_path, dst)
        emit(f"Copied executable -> {dst}")
    else:
        emit("NOTE: No pixelgun360.xex selected/found — copy pixelgun360.xex into the output folder before transferring to Xbox 360.")

    emit(f"DONE! Aurora-ready folder: {out_dir}")
    return out_dir


def _ftp_ensure_dir(ftp: ftplib.FTP, remote_dir: str):
    ftp.cwd("/")
    for part in [p for p in remote_dir.replace("\\", "/").split("/") if p]:
        try:
            ftp.cwd(part)
        except ftplib.error_perm:
            ftp.mkd(part)
            ftp.cwd(part)


def upload_ftp(out_dir: Path, host: str, port: int, user: str, password: str, remote_dir: str, log_fn):
    xex = out_dir / "pixelgun360.xex"
    data_dir = out_dir / "data"
    if not (data_dir / "manifest.bin").is_file():
        raise RuntimeError(f"Missing {data_dir / 'manifest.bin'} — build the data pack first.")

    log_fn(f"Connecting to ftp://{host}:{port}/{remote_dir} ...")
    with ftplib.FTP() as ftp:
        ftp.connect(host.strip(), port, timeout=15)
        ftp.login(user, password)
        ftp.set_pasv(True)

        _ftp_ensure_dir(ftp, remote_dir)
        if xex.is_file():
            with xex.open("rb") as f:
                ftp.storbinary("STOR pixelgun360.xex", f)
            log_fn("Uploaded pixelgun360.xex")
        else:
            log_fn("WARN: pixelgun360.xex not in output folder — skipped executable upload.")

        _ftp_ensure_dir(ftp, f"{remote_dir.rstrip('/')}/data")
        bins = sorted(data_dir.glob("*.bin"))
        for idx, bf in enumerate(bins, 1):
            with bf.open("rb") as f:
                ftp.storbinary(f"STOR {bf.name}", f)
            log_fn(f"[{idx}/{len(bins)}] Uploaded data/{bf.name}")

    log_fn("FTP upload complete! Launch pixelgun360.xex from Aurora.")


def launch_gui():
    try:
        import tkinter as tk
        from tkinter import filedialog, messagebox, scrolledtext
    except ImportError:
        print("ERROR: tkinter is not installed. Use --cli mode or install python3-tk.", file=sys.stderr)
        sys.exit(1)

    app = tk.Tk()
    app.title("Pixel Gun 3D — Xbox 360 Packager")
    app.geometry("700x560")
    app.minsize(640, 480)

    q: queue.Queue[tuple[str, str]] = queue.Queue()

    def_xex = find_default_xex()
    v_pg27 = tk.StringVar(value=str(ROOT / "upstream" / "PG3D-2.7") if (ROOT / "upstream" / "PG3D-2.7").is_dir() else "")
    v_pg28 = tk.StringVar(value=str(ROOT / "upstream" / "PG3D-2.8") if (ROOT / "upstream" / "PG3D-2.8").is_dir() else "")
    v_ewpn = tk.StringVar(value=str(ROOT / "upstream" / "extra_weapons") if (ROOT / "upstream" / "extra_weapons").is_dir() else "")
    v_xex = tk.StringVar(value=str(def_xex) if def_xex else "")
    v_out = tk.StringVar(value=str(ROOT / "dist" / "pixelgun360"))
    v_ip = tk.StringVar(value="192.168.1.")
    v_user = tk.StringVar(value="xboxftp")
    v_pass = tk.StringVar(value="xboxftp")
    v_rdir = tk.StringVar(value="Hdd1/Games/PixelGun360")
    v_status = tk.StringVar(value="Ready. Select your PG3D-2.7 folder and click Build Data Pack.")

    frm = tk.Frame(app, padx=12, pady=10)
    frm.pack(fill="both", expand=True)

    def add_row(row, label, var, is_file=False):
        tk.Label(frm, text=label, anchor="w", width=22).grid(row=row, column=0, sticky="w", pady=3)
        tk.Entry(frm, textvariable=var).grid(row=row, column=1, sticky="ew", padx=6, pady=3)

        def browse():
            if is_file:
                p = filedialog.askopenfilename(title=label, filetypes=[("Xbox 360 Executable", "*.xex"), ("All Files", "*.*")])
            else:
                p = filedialog.askdirectory(title=label)
            if p:
                var.set(p)

        tk.Button(frm, text="Browse...", command=browse, width=10).grid(row=row, column=2, pady=3)

    frm.columnconfigure(1, weight=1)
    add_row(0, "PG3D-2.7 Folder (req):", v_pg27)
    add_row(1, "PG3D-2.8 Folder (opt):", v_pg28)
    add_row(2, "Extra Weapons (opt):", v_ewpn)
    add_row(3, "pixelgun360.xex (opt):", v_xex, is_file=True)
    add_row(4, "Output Folder:", v_out)

    ftp_box = tk.LabelFrame(frm, text="Xbox 360 Aurora FTP (Optional)", padx=8, pady=6)
    ftp_box.grid(row=5, column=0, columnspan=3, sticky="ew", pady=(10, 6))
    ftp_box.columnconfigure(1, weight=1)
    ftp_box.columnconfigure(3, weight=1)
    tk.Label(ftp_box, text="Console IP:").grid(row=0, column=0, sticky="w")
    tk.Entry(ftp_box, textvariable=v_ip, width=18).grid(row=0, column=1, sticky="ew", padx=4)
    tk.Label(ftp_box, text="Remote Dir:").grid(row=0, column=2, sticky="w", padx=(8, 0))
    tk.Entry(ftp_box, textvariable=v_rdir, width=24).grid(row=0, column=3, sticky="ew", padx=4)
    tk.Label(ftp_box, text="FTP User:").grid(row=1, column=0, sticky="w", pady=(4, 0))
    tk.Entry(ftp_box, textvariable=v_user, width=18).grid(row=1, column=1, sticky="ew", padx=4, pady=(4, 0))
    tk.Label(ftp_box, text="FTP Password:").grid(row=1, column=2, sticky="w", padx=(8, 0), pady=(4, 0))
    tk.Entry(ftp_box, textvariable=v_pass, width=24).grid(row=1, column=3, sticky="ew", padx=4, pady=(4, 0))

    btns = tk.Frame(frm)
    btns.grid(row=6, column=0, columnspan=3, sticky="ew", pady=6)

    log_box = scrolledtext.ScrolledText(frm, height=13, state="disabled", font=("Courier", 9))
    log_box.grid(row=7, column=0, columnspan=3, sticky="nsew", pady=(4, 4))
    frm.rowconfigure(7, weight=1)

    tk.Label(frm, textvariable=v_status, anchor="w").grid(row=8, column=0, columnspan=3, sticky="ew")

    def append_log(line: str):
        log_box.configure(state="normal")
        log_box.insert("end", line + "\n")
        log_box.see("end")
        log_box.configure(state="disabled")

    def poll():
        try:
            while True:
                kind, payload = q.get_nowait()
                if kind == "log":
                    append_log(payload)
                elif kind == "done":
                    btn_build.configure(state="normal")
                    btn_ftp.configure(state="normal")
                    v_status.set(payload)
                elif kind == "err":
                    btn_build.configure(state="normal")
                    btn_ftp.configure(state="normal")
                    v_status.set("Error — see log.")
                    messagebox.showerror("Error", payload)
        except queue.Empty:
            pass
        app.after(80, poll)

    def start_build():
        pg27 = Path(v_pg27.get().strip())
        pg28 = Path(v_pg28.get().strip()) if v_pg28.get().strip() else None
        ewpn = Path(v_ewpn.get().strip()) if v_ewpn.get().strip() else None
        xex = Path(v_xex.get().strip()) if v_xex.get().strip() else None
        out = Path(v_out.get().strip() or (ROOT / "dist" / "pixelgun360"))
        btn_build.configure(state="disabled")
        btn_ftp.configure(state="disabled")
        v_status.set("Converting assets...")

        def worker():
            try:
                run_build(pg27, pg28, ewpn, xex, out, lambda s: q.put(("log", s)))
                q.put(("done", f"Done! Output ready at {out}"))
            except Exception as ex:
                q.put(("err", str(ex)))

        threading.Thread(target=worker, daemon=True).start()

    def start_ftp():
        out = Path(v_out.get().strip() or (ROOT / "dist" / "pixelgun360"))
        host = v_ip.get().strip()
        if not host or host.endswith("."):
            messagebox.showerror("FTP", "Please enter your Xbox 360's IP address.")
            return
        btn_build.configure(state="disabled")
        btn_ftp.configure(state="disabled")
        v_status.set(f"Uploading to {host}...")

        def worker():
            try:
                upload_ftp(out, host, 21, v_user.get().strip(), v_pass.get(), v_rdir.get().strip(), lambda s: q.put(("log", s)))
                q.put(("done", f"Uploaded to ftp://{host}/{v_rdir.get().strip()}"))
            except Exception as ex:
                q.put(("err", str(ex)))

        threading.Thread(target=worker, daemon=True).start()

    btn_build = tk.Button(btns, text="1. Build Data Pack", command=start_build, width=20, height=2)
    btn_build.pack(side="left", padx=(0, 8))
    btn_ftp = tk.Button(btns, text="2. Send to Xbox 360 (FTP)", command=start_ftp, width=24, height=2)
    btn_ftp.pack(side="left")

    app.after(80, poll)
    app.mainloop()


def main():
    ap = argparse.ArgumentParser(description="Pixel Gun 3D Xbox 360 companion data packager & FTP uploader.")
    ap.add_argument("--cli", action="store_true", help="Run without GUI.")
    ap.add_argument("--pg27", type=Path, help="PG3D-2.7 root or Assets/ directory.")
    ap.add_argument("--pg28", type=Path, default=None, help="Optional PG3D-2.8 root or Assets/ directory.")
    ap.add_argument("--extra-weapons", type=Path, default=None, help="Optional extra OBJ weapons directory.")
    ap.add_argument("--xex", type=Path, default=None, help="Optional path to pixelgun360.xex.")
    ap.add_argument("--out", type=Path, default=ROOT / "dist" / "pixelgun360", help="Output Aurora-ready folder.")
    ap.add_argument("--ftp", type=str, default=None, help="Optional Xbox 360 FTP IP to upload to after building.")
    ap.add_argument("--ftp-port", type=int, default=21)
    ap.add_argument("--ftp-user", type=str, default="xboxftp")
    ap.add_argument("--ftp-pass", type=str, default="xboxftp")
    ap.add_argument("--ftp-dir", type=str, default="Hdd1/Games/PixelGun360")
    args = ap.parse_args()

    if not args.cli and args.pg27 is None:
        launch_gui()
        return

    if not args.pg27:
        ap.error("--pg27 is required in --cli mode.")

    xex = args.xex or find_default_xex()
    out_dir = run_build(args.pg27, args.pg28, args.extra_weapons, xex, args.out, print)
    if args.ftp:
        upload_ftp(out_dir, args.ftp, args.ftp_port, args.ftp_user, args.ftp_pass, args.ftp_dir, print)


if __name__ == "__main__":
    main()
