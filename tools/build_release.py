"""Assemble the RandomSounds release: icons, demo sounds, ADF and LHA.

Run after the executable has been compiled (see build.sh). Everything it
produces is verified by reading it back out and comparing hashes.
"""

import hashlib
import os
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import amigaicon as A          # noqa: E402
import lhawrite                # noqa: E402
import mk8svx                  # noqa: E402

VOLUME = "RandomSounds"

# PLAYATSTART and LOG are deliberately ON in the shipped icon. Without them a
# fresh double-click is silent for the first 60-300 seconds, which reads as "it
# does nothing". Put either in brackets to switch it off.
TOOLTYPES = [
    "SOUNDDIR=PROGDIR:Sounds",
    "MINDELAY=60",
    "MAXDELAY=300",
    "VOLUME=64",
    "QUITKEY=ctrl alt s",
    "NEXTKEY=ctrl alt n",
    "PATTERN=#?",
    "PLAYATSTART=YES",
    "LOG=RAM:RandomSounds.log",
    "(PRECEDENCE=0)",
    "(CX_PRIORITY=0)",
    "DONOTWAIT",
]


def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


def xdf(adf, *cmd):
    r = subprocess.run([sys.executable, "-m", "amitools.tools.xdftool", adf] + list(cmd),
                       capture_output=True, text=True)
    if r.returncode != 0:
        raise SystemExit("xdftool %s failed:\n%s%s" % (list(cmd), r.stdout, r.stderr))
    return r.stdout


def amiga_text(src, dest):
    """Copy a text file with LF-only line endings (Amiga editors choke on CR)."""
    with open(src, "r", encoding="utf-8", errors="replace") as f:
        body = f.read()
    body = body.replace("\r\n", "\n").replace("\r", "\n")
    with open(dest, "w", encoding="latin-1", errors="replace", newline="") as f:
        f.write(body)


def build_stage(exe, stage):
    """Lay the release out on disk exactly as it should appear on the Amiga."""
    os.makedirs(stage)
    os.makedirs(os.path.join(stage, "Sounds"))
    os.makedirs(os.path.join(stage, "Source"))

    shutil.copy2(exe, os.path.join(stage, "RandomSounds"))

    tn, ts = A.tool_images()
    dn, ds = A.drawer_images()

    with open(os.path.join(stage, "RandomSounds.info"), "wb") as f:
        # 8 KB rather than the 4 KB minimum: NewDTObject() can be stack-hungry,
        # and a Workbench-launched tool gets exactly what the icon asks for.
        f.write(A.build_icon(A.WBTOOL, A.W, A.H, tn, ts,
                             tooltypes=TOOLTYPES, stack=8192))
    with open(os.path.join(stage, "Sounds.info"), "wb") as f:
        f.write(A.build_icon(A.WBDRAWER, A.W, A.H, dn, ds, drawer=True))
    with open(os.path.join(stage, "Source.info"), "wb") as f:
        f.write(A.build_icon(A.WBDRAWER, A.W, A.H, dn, ds, drawer=True))
    with open(os.path.join(stage, "Disk.info"), "wb") as f:
        f.write(A.build_icon(A.WBDISK, A.W, A.H, dn, ds, drawer=True))

    mk8svx.write_demos(os.path.join(stage, "Sounds"))

    amiga_text(os.path.join(ROOT, "README.md"),
               os.path.join(stage, "RandomSounds.readme"))
    amiga_text(os.path.join(ROOT, "RandomSounds.c"),
               os.path.join(stage, "Source", "RandomSounds.c"))
    amiga_text(os.path.join(ROOT, "RandomSounds.rexx"),
               os.path.join(stage, "Source", "RandomSounds.rexx"))


def stage_entries(stage):
    """(amiga_path, host_path), directories before the files they contain."""
    order = ["Disk.info",
             "RandomSounds", "RandomSounds.info", "RandomSounds.readme",
             "Sounds.info", "Sounds/Blip.iff", "Sounds/Chirp.iff", "Sounds/Ping.iff",
             "Source.info", "Source/RandomSounds.c", "Source/RandomSounds.rexx"]
    out = [(p, os.path.join(stage, p.replace("/", os.sep))) for p in order]
    missing = [p for p, h in out if not os.path.exists(h)]
    if missing:
        raise SystemExit("staging incomplete: %s" % missing)
    return out


def build_adf(stage, out_adf):
    if os.path.exists(out_adf):
        try:
            os.remove(out_adf)
        except OSError:
            raise SystemExit("ERROR: %s is locked (eject it in WinUAE) " % out_adf)

    xdf(out_adf, "create")
    xdf(out_adf, "format", VOLUME, "ofs")
    for d in ("Sounds", "Source"):
        xdf(out_adf, "makedir", d)
    for amiga_path, host in stage_entries(stage):
        xdf(out_adf, "write", host, amiga_path)

    # verify: pull every file back out and compare
    with tempfile.TemporaryDirectory() as tmp:
        for amiga_path, host in stage_entries(stage):
            back = os.path.join(tmp, "x.bin")
            xdf(out_adf, "read", amiga_path, back)
            if sha(back) != sha(host):
                raise SystemExit("ADF verify failed for %s" % amiga_path)
    return out_adf


def build_lha(stage, out_lha):
    entries = [("RandomSounds/" + p, h) for p, h in stage_entries(stage)
               if p != "Disk.info"]
    # Level-0 headers written by Amiga LhA use a backslash as the path separator
    # (checked against vbcc_target_m68k-amigaos.lha and other Amiga archives).
    entries = [(n.replace("/", "\\"), h) for n, h in entries]
    lhawrite.write_archive(out_lha, entries)

    # verify: 7-Zip can read LZH, so use it as an independent check
    with tempfile.TemporaryDirectory() as tmp:
        r = subprocess.run(["7z", "x", "-y", "-o" + tmp, out_lha],
                           capture_output=True, text=True)
        if r.returncode != 0:
            raise SystemExit("7z could not read the archive:\n%s%s" % (r.stdout, r.stderr))
        for name, host in entries:
            back = os.path.join(tmp, name.replace("\\", os.sep))
            if not os.path.exists(back):
                raise SystemExit("LHA verify: %s missing after extraction" % name)
            if sha(back) != sha(host):
                raise SystemExit("LHA verify failed for %s" % name)
    return out_lha


def main():
    exe = os.path.join(ROOT, "RandomSounds")
    if not os.path.exists(exe):
        raise SystemExit("executable not found - compile it first (build.sh)")

    stage = os.path.join(ROOT, "_stage")
    shutil.rmtree(stage, ignore_errors=True)
    build_stage(exe, stage)

    adf = build_adf(stage, os.path.join(ROOT, "RandomSounds.adf"))
    lha = build_lha(stage, os.path.join(ROOT, "RandomSounds.lha"))

    print("verified: every file in the ADF and the LHA matches the staged copy")
    for p in (exe, adf, lha):
        print("  %-28s %7d bytes" % (os.path.basename(p), os.path.getsize(p)))
    shutil.rmtree(stage, ignore_errors=True)


if __name__ == "__main__":
    main()
