#!/usr/bin/env python3
"""Isolated Snapmaker OEM 2.4.1 CLI null-vector diagnosis.

The official process preset stays immutable. A temporary process copy receives
only nozzle_diameter copied from its compatible machine preset. This tests the
pinned OEM normalize_fdm() path when wipe_tower_filament exists but
nozzle_diameter is absent. No OEM binary/profile is modified; G-code is never
rewritten or normalized. Diagnostic only: not Filuna parity or homologation.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import zipfile

from portable_first_qa import OFFICIAL, digest, obtain, extract_executable
from snapmaker_u1_inherit import build_effective_original_presets
# Fixture helper is imported lazily in main to avoid the existing reverse import.

ROOT = Path(__file__).resolve().parents[1]
ACCESS_VIOLATION = {3221225477, -1073741819}


def list_gcodes(folder: Path):
    return [p for p in folder.rglob("*") if p.is_file()
            and p.suffix.lower() in (".gcode", ".gco") and p.stat().st_size > 0]


def run_cli(exe, machine, process, filament, cube, out, label, timeout=120, arrange=None):
    target=out/label
    if target.exists():
        shutil.rmtree(target)
    target.mkdir()
    log=out/(label+".log")
    settings=str(machine)+";"+str(process)
    filaments=";".join([str(filament)]*4)
    argv=["--debug","3","--slice","0","--load-settings",settings,
          "--load-filaments",filaments,
          "--outputdir",str(target),str(cube.resolve())]
    if arrange is not None:
        argv=["--arrange",str(arrange),*argv]
    command=[str(exe),*argv]
    with log.open("w",encoding="utf-8",errors="replace") as fp:
        fp.write("COMMAND_JSON="+json.dumps(command,ensure_ascii=False)+"\n")
        fp.flush()
        try:
            code=subprocess.run(command,cwd=exe.parent,stdout=fp,
                                stderr=subprocess.STDOUT,timeout=timeout,
                                check=False).returncode
        except subprocess.TimeoutExpired:
            code=124
            fp.write("\nTIMEOUT\n")
    gcodes=list_gcodes(target)
    inventory={"case":label,"exit_code":code,
               "access_violation":code in ACCESS_VIOLATION,
               "gcodes":[{"path":str(p.relative_to(out)),"bytes":p.stat().st_size,
                          "sha256":digest(p)} for p in gcodes],
               "log":log.name}
    (out/(label+"-inventory.json")).write_text(json.dumps(inventory,indent=2)+"\n")
    return inventory


def main():
    ap=argparse.ArgumentParser()
    ap.add_argument("--cache",type=Path,default=Path(".oem-portable-cache"))
    ap.add_argument("--out",type=Path,default=Path("qa-snapmaker-u1-guard-probe"))
    args=ap.parse_args();cache=args.cache.resolve();out=args.out.resolve()
    cache.mkdir(parents=True,exist_ok=True);out.mkdir(parents=True,exist_ok=True)
    rows=[]
    def add(stage,status,detail,evidence=""):
        assert status in ("PASS","FAIL","PENDING")
        rows.append(dict(stage=stage,status=status,detail=detail,evidence=evidence))
        print("SNAPMAKER_GUARD",stage,status,detail,flush=True)
    try:
        cfg=OFFICIAL["snapmaker"]
        archive,url=obtain(cfg,cache)
        add("ZIP_ORIGINAL","PASS","sha256="+digest(archive),url)
        exe=extract_executable(archive,cfg["exe"],cache/"snapmaker-portable-extracted").resolve()
        add("BINARIO_ORIGINAL","PASS",str(exe.relative_to(cache)))
        effective=build_effective_original_presets(out)
        add("HERANCA_VERIFICADA","PASS","12 official blobs; original effective presets are immutable inputs",
            "effective-profile-derivation.json")
        orig=effective["process"]

        # Import only after run_cli has been defined: the guard helper reuses it.
        from snapmaker_runtime_nozzle_guard_qa import guarded_runtime_process
        guarded=out/"diagnostic-process-nozzle-guard.json"
        guard_lock=guarded_runtime_process(effective["machine"],orig,guarded)
        (out/"nozzle-guard-change.lock.json").write_text(
            json.dumps(guard_lock,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
        add("NOZZLE_GUARD_COPY","PASS",
            "only added machine-derived nozzle_diameter; official source presets unchanged",
            "nozzle-guard-change.lock.json")

        from snapmaker_u1_fourtool_original_qa import build_minimal_core_3mf, build_four_from_core_3mf
        seed=out/"core-single-cube.3mf"
        cube=out/"four-tools.3mf"
        build_minimal_core_3mf(seed)
        build_four_from_core_3mf(seed,cube)
        add("FOUR_TOOL_FIXTURE","PASS","sha256="+digest(cube),"four-tools.3mf")

        baseline_a=run_cli(exe,effective["machine"],orig,effective["filament"],cube,out,
                           "baseline-original-effective-A",arrange=0)
        if baseline_a["access_violation"] and not baseline_a["gcodes"]:
            add("CONTROL_ORIGINAL_A","PASS",
                "unmodified effective process reproduces OEM 0xC0000005",
                "baseline-original-effective-A.log")
        else:
            add("CONTROL_ORIGINAL_A","FAIL",
                "expected access violation; exit="+str(baseline_a["exit_code"])+
                " gcode_count="+str(len(baseline_a["gcodes"])),
                "baseline-original-effective-A.log")

        guarded_runs=[]
        for letter in ("A","B"):
            run=run_cli(exe,effective["machine"],guarded,effective["filament"],cube,out,
                        "nozzle-guard-"+letter,arrange=0)
            if run["exit_code"]!=0 or len(run["gcodes"])!=1:
                add("NOZZLE_GUARD_"+letter,"FAIL",
                    "exit="+str(run["exit_code"])+" generated="+str(len(run["gcodes"])),
                    run["log"])
                continue
            guarded_runs.append(run)
            item=run["gcodes"][0]
            add("NOZZLE_GUARD_"+letter,"PASS",
                "generated bytes="+str(item["bytes"])+" raw_sha256="+item["sha256"],
                run["log"])

        baseline_b=run_cli(exe,effective["machine"],orig,effective["filament"],cube,out,
                           "baseline-original-effective-B",arrange=0)
        if baseline_b["access_violation"] and not baseline_b["gcodes"]:
            add("CONTROL_ORIGINAL_B","PASS",
                "independent unmodified effective process reproduces OEM 0xC0000005",
                "baseline-original-effective-B.log")
        else:
            add("CONTROL_ORIGINAL_B","FAIL",
                "expected access violation; exit="+str(baseline_b["exit_code"])+
                " gcode_count="+str(len(baseline_b["gcodes"])),
                "baseline-original-effective-B.log")

        if len(guarded_runs)==2:
            a=guarded_runs[0]["gcodes"][0]
            b=guarded_runs[1]["gcodes"][0]
            raw_equal=a["sha256"]==b["sha256"]
            add("NOZZLE_GUARD_AB","PASS",
                "both independent guarded runs generated one G-code; raw_sha_equal="+str(raw_equal)+
                "; no timestamp normalization or G-code rewrite",
                "nozzle-guard-A/B-inventory.json")
        else:
            add("NOZZLE_GUARD_AB","FAIL","TWO_GUARDED_OUTPUTS_REQUIRED")

        causal=(baseline_a["access_violation"] and baseline_b["access_violation"] and
                not baseline_a["gcodes"] and not baseline_b["gcodes"] and len(guarded_runs)==2)
        add("NOZZLE_DIAMETER_CAUSALITY","PASS" if causal else "FAIL",
            "same OEM binary and fixture: original A/B access-violate; adding only the machine nozzle vector makes guarded A/B generate G-code")

        add("OFFICIAL_UNMODIFIED_AB","PENDING",
            "the official CLI still fails with the immutable original process preset; guarded outputs are diagnostic only")
        add("FILUNA_PARITY","PENDING","No separately executing Filuna motor proof in this OEM-only diagnostic")
        add("NETWORK","PENDING","No model-specific simulated device contract")
        add("PHYSICAL_BETA","PENDING","Only after all internal QA and final Filuna compilation")
    except Exception as err:
        add("RUNNER","FAIL",type(err).__name__+": "+str(err))
    (out/"results.json").write_text(json.dumps(rows,ensure_ascii=False,indent=2)+"\n",encoding="utf-8")
    (out/"RESUMO.md").write_text(
        "# Snapmaker U1 v2.4.1 — nozzle_diameter-only null-vector diagnosis\n\n"
        "The original official preset remains immutable. A temporary process copy receives only "
        "the machine's nozzle_diameter vector. No OEM binary/profile modification, no G-code "
        "normalization, and no Filuna parity claim.\n\n"
        "| Gate | State | Detail |\n|---|---|---|\n"
        + "".join("| "+r["stage"]+" | "+r["status"]+" | "+r["detail"].replace("|","/")+" |\n"
                  for r in rows),encoding="utf-8")
    return 1 if any(x["status"]=="FAIL" for x in rows) else 0



if __name__=="__main__":
    raise SystemExit(main())
