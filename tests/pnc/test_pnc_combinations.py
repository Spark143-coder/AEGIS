#!/usr/bin/env python3
"""Combinatorial tester for the AEGIS compiler.

Generates many small AEGIS programs from the language rules, compiles each one,
runs it, and compares the result with an exact reference model written in
Python. See tests/pnc/README.md for the details.

Run:
    python3 tests/pnc/test_pnc_combinations.py
    python3 tests/pnc/test_pnc_combinations.py --seed 7 --scale 3
    python3 tests/pnc/test_pnc_combinations.py --reproduce RAND-183
"""

from __future__ import annotations

import argparse
import datetime
import json
import os
import random
import re
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from pnc_generators import (ARRAY_SIZES, MISSING_CASES, POLICY_CASES, UNDECIDED_CASES, exhaustive_case, exhaustive_shift_cases, indexed_vectors, make_case, rule_cases, sample_inputs, sweep_cases, zeroize_cases)
from pnc_reference import expected_value, touches_oob, touches_undefined

REPO_ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))

PASS = "PASS"
BUG = "BUG"
MISSING = "MISSING"
POLICY = "POLICY"
HARNESS = "HARNESS"
SKIPPED = "SKIPPED"

STAGE_VALUE = "value"
STAGE_COMPILE = "compile"
STAGE_VERIFY = "verify"
STAGE_OPT = "opt_o2"
STAGE_SCRUB = "scrub"
STAGE_RULE = "rule"
STAGE_MISSING = "missing"
STAGE_IR_SHAPE = "ir_shape"

BATCH = 40
VECTORS = 16
TIMEOUT = -999
CASE_FIELDS = ("params", "expr", "wout", "fname", "exhaustive", "zero_check", "op")

CTYPE = {1: "bool", 8: "uint8_t", 16: "uint16_t", 32: "uint32_t",
         64: "uint64_t", 128: "unsigned __int128"}

VOLATILE_STORE = re.compile(r"store volatile i(\d+) 0, ptr")
VOLATILE_MEMSET = re.compile(r"llvm\.memset\.p0\.i64\(ptr [^,]+, i8 0, i64 (\d+), i1 true\)")


class SetupError(Exception):
    """The tester cannot run because a tool is missing or unusable."""


def resolve_tool(env_name, candidates, label):
    """Find a tool: the environment variable first, then the PATH."""
    explicit = os.environ.get(env_name)
    if explicit:
        if not (os.path.isfile(explicit) and os.access(explicit, os.X_OK)):
            raise SetupError(f"{env_name} does not point at an executable: {explicit}")
        return explicit
    for name in candidates:
        found = shutil.which(name)
        if found:
            return found
    raise SetupError(f"{label} is required (set {env_name})")


def resolve_compiler():
    explicit = os.environ.get("AEGIS_BIN")
    if explicit:
        if not (os.path.isfile(explicit) and os.access(explicit, os.X_OK)):
            raise SetupError(f"AEGIS_BIN does not point at an executable: {explicit}")
        return explicit
    default = os.path.join(REPO_ROOT, "build-qa-rel", "aegis")
    if os.path.isfile(default) and os.access(default, os.X_OK):
        return default
    raise SetupError(f"the compiler was not found at {default} (set AEGIS_BIN)")


def load_tools():
    """Find the compiler and the LLVM tools, or say why that is not possible."""
    global COMPILER, OPT, CLANG
    COMPILER = resolve_compiler()
    OPT = resolve_tool("OPT_BIN", ["opt-18", "opt"], "LLVM opt")
    CLANG = resolve_tool("CLANG_BIN", ["clang"], "clang")


def safe_name(text):
    """A file name that is safe to build from text that came from a report."""
    cleaned = re.sub(r"[^A-Za-z0-9_.-]", "_", str(text))[:80]
    return cleaned or "case"


def run(command, cwd, timeout=300):
    try:
        finished = subprocess.run(command, cwd=cwd, capture_output=True, text=True, timeout=timeout)
        return finished.returncode, finished.stdout, finished.stderr
    except subprocess.TimeoutExpired:
        return TIMEOUT, "", "timeout"


def describe_signal(code):
    if code < 0 and code != TIMEOUT:
        try:
            return signal.Signals(-code).name
        except ValueError:
            return f"signal {-code}"
    if code == TIMEOUT:
        return "timeout"
    return f"exit {code}"


def case_snapshot(case):
    """The parts of a case that are needed to run it again later."""
    return {key: case[key] for key in CASE_FIELDS if key in case}


def make_result(program, status, reason, detail, stage=None, **extra):
    record = {"id": program["id"], "category": program.get("category", "random"), "status": status,
              "reason": reason, "detail": detail, "source": program.get("source", "")}
    if stage:
        record["stage"] = stage
    if status in (BUG, HARNESS, MISSING, SKIPPED):
        record.update(extra)
    return record


def print_value(width):
    if width == 1:
        return 'printf("%d\\n", (int)r);'
    if width == 128:
        return 'pr(r); printf("\\n");'
    return 'printf("%llu\\n", (unsigned long long)r);'


def driver_for(cases, vectors_by_case):
    """Write the C driver that calls each compiled function and prints the result.

    A marker line is printed and flushed before every call. If the program
    crashes, the marker is the last thing that reached the output, so the
    tester knows which input caused it.
    """
    lines = ["#include <stdint.h>", "#include <stdio.h>", "#include <stdbool.h>"]
    lines.append("static void pr(unsigned __int128 v){ char b[48]; int n=0; if(!v){ putchar(48); return; }"
                 " while(v){ b[n++]=(char)(48+(int)(v%10)); v/=10; } while(n) putchar(b[--n]); }")
    body = []
    for case in cases:
        name = case["fname"]
        result_type = CTYPE[case["wout"]]
        arguments = []
        for p in case["params"]:
            if p["kind"] == "arr":
                arguments.append(f"{CTYPE[p['e']]} *")
            else:
                arguments.append(CTYPE[p["w"]] if p["kind"] == "int" else "bool")
        lines.append(f"{result_type} {name}({', '.join(arguments)});")

        vectors = vectors_by_case[case["id"]]
        if case.get("exhaustive"):
            skip = "if (b == 0) continue; " if case.get("op") in ("/", "%") else ""
            body.append(f"  for (unsigned a = 0; a < 256; ++a) for (unsigned b = 0; b < 256; ++b) {{ "
                        f"{skip}printf(\"{case['id']} %u\\n\", a*256+b); fflush(stdout); "
                        f"{result_type} r = {name}((uint8_t)a, (uint8_t)b); "
                        f"printf(\"{case['id']} %u \", a*256+b); {print_value(case['wout'])} }}")
            continue

        for vector_index, values in vectors:
            call_arguments = []
            setup = []
            for position, p in enumerate(case["params"]):
                if p["kind"] == "arr":
                    items = ",".join(str(x) for x in values[p["name"]])
                    setup.append(f"{CTYPE[p['e']]} arr{position}_{vector_index}[{p['n']}] = {{{items}}};")
                    call_arguments.append(f"arr{position}_{vector_index}")
                elif p["kind"] == "bool":
                    call_arguments.append("true" if values[p["name"]] else "false")
                elif p["w"] == 128:
                    value = values[p["name"]]
                    call_arguments.append(
                        f"((((unsigned __int128){value >> 64}ULL) << 64) | "
                        f"(unsigned __int128){value & ((1 << 64) - 1)}ULL)")
                else:
                    call_arguments.append(f"(({CTYPE[p['w']]}){values[p['name']]}ULL)")
            body.append("  {")
            for line in setup:
                body.append("    " + line)
            body.append(f"    printf(\"{case['id']} {vector_index}\\n\"); fflush(stdout);")
            body.append(f"    {result_type} r = {name}({', '.join(call_arguments)});")
            body.append(f"    printf(\"{case['id']} {vector_index} \"); {print_value(case['wout'])}")
            if case.get("zero_check"):
                position = [i for i, p in enumerate(case["params"])
                            if p["name"] == case["zero_check"]][0]
                size = case["params"][position]["n"]
                body.append(f"    {{ unsigned long long zs = 0; "
                            f"for (int k = 0; k < {size}; ++k) zs += arr{position}_{vector_index}[k]; "
                            f"printf(\"{case['id']} {vector_index}Z %llu\\n\", zs); }}")
            body.append("  }")
    lines.append("int main(void){")
    lines.extend(body)
    lines.append("  return 0;\n}")
    return "\n".join(lines) + "\n"


def parse_output(text):
    """Split the driver output into results and markers.

    A result line is "id index value". A marker line is "id index" and is
    printed before the call, so it is also the last line before a crash.
    """
    results, markers = {}, set()
    for line in text.splitlines():
        parts = line.split(" ", 2)
        if len(parts) == 3:
            results[(parts[0], parts[1])] = parts[2].strip()
        elif len(parts) == 2:
            markers.add((parts[0], parts[1]))
    return results, markers


def case_items(case, vectors):
    """The input vectors of a case, as (index, values) pairs."""
    if case.get("exhaustive"):
        return [(a * 256 + b, {"p0": a, "p1": b}) for a in range(256) for b in range(256)]
    return vectors


def crashing_vector(case, vectors, markers, results):
    """The vector whose call started but never gave a result."""
    for index, values in case_items(case, vectors):
        key = (case["id"], str(index))
        if key in markers and key not in results:
            return index, values
    return None, None


def compare_case(case, vectors, outputs, left_out=0):
    """Check one program against the reference model."""
    bad = []
    checked = 0
    items = case_items(case, vectors)
    for index, values in items:
        expected = expected_value(case, values)
        if expected is None:
            continue
        checked += 1
        for level in ("O0", "O2"):
            observed = outputs[level].get((case["id"], str(index)))
            if observed != expected:
                bad.append({"level": level, "index": index, "inputs": values, "kind": "value",
                            "expected": expected, "observed": observed})
                break
            if case.get("zero_check"):
                scrub = outputs[level].get((case["id"], f"{index}Z"))
                if scrub != "0":
                    bad.append({"level": level, "index": index, "inputs": values, "kind": "scrub",
                                "expected": "0 (scrubbed buffer)", "observed": scrub})
                    break
        if len(bad) >= 3:
            break

    if checked == 0:
        result = make_result(case, SKIPPED, "no input vector could be checked",
                             f"all {left_out} vectors were left out", stage=STAGE_VALUE,
                             case=case_snapshot(case))
        result["vectors"] = 0
        result["skipped"] = left_out
        return result

    skipped = left_out + (len(items) - checked)
    if bad:
        summary = "; ".join(
            f"{item['level']} vector {item['index']} got {item['observed']}, expected {item['expected']}"
            for item in bad)
        result = make_result(case, BUG, "compiled value differs from reference",
                             f"{summary} | {checked} vectors checked at O0 and O2",
                             stage=STAGE_VALUE, case=case_snapshot(case),
                             inputs=bad[0]["inputs"], expected=bad[0]["expected"],
                             observed=bad[0]["observed"], kind=bad[0]["kind"])
    else:
        result = make_result(case, PASS, "matches reference at O0 and O2",
                             f"{checked} vectors checked at O0 and O2", stage=STAGE_VALUE)
    result["vectors"] = checked
    result["skipped"] = skipped
    return result


def isolate(batch, vectors, workdir, tag, left_out_counts=None):
    """Run every program of a failed group on its own, to find the guilty one."""
    results = []
    for case in batch:
        results.extend(check_batch([case], vectors, workdir,
                                   f"{tag}_{safe_name(case['fname'])}", left_out_counts))
    return results


def check_batch(batch, vectors, workdir, tag, left_out_counts=None):
    """Compile, verify, run and compare a group of programs."""
    results = []
    source_path = os.path.join(workdir, f"{safe_name(tag)}.aegis")
    llvm_path = os.path.join(workdir, f"{safe_name(tag)}.ll")
    with open(source_path, "w", encoding="utf-8") as f:
        f.write("\n".join(c["source"] for c in batch))

    code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
    if code != 0:
        if code == TIMEOUT:
            return [make_result(batch[0], HARNESS, "the compiler timed out",
                                "the compiler did not finish this program", stage=STAGE_COMPILE,
                                case=case_snapshot(batch[0]))]
        if len(batch) == 1:
            return [make_result(batch[0], BUG, "compiler rejected a well-typed program",
                                error.strip().splitlines()[0][:200] if error.strip() else "",
                                stage=STAGE_COMPILE, case=case_snapshot(batch[0]))]
        return isolate(batch, vectors, workdir, tag, left_out_counts)

    code, _, error = run([OPT, "-passes=verify", "-disable-output", llvm_path], workdir)
    if code != 0:
        if code == TIMEOUT:
            return [make_result(case, HARNESS, "the LLVM verifier timed out", "timeout",
                                stage=STAGE_VERIFY, case=case_snapshot(case)) for case in batch]
        if len(batch) == 1:
            return [make_result(batch[0], BUG, "LLVM verifier rejected the emitted IR",
                                error.strip()[:200], stage=STAGE_VERIFY,
                                case=case_snapshot(batch[0]))]
        return isolate(batch, vectors, workdir, tag, left_out_counts)

    driver_path = os.path.join(workdir, f"{safe_name(tag)}_drv.c")
    with open(driver_path, "w", encoding="utf-8") as f:
        f.write(driver_for(batch, vectors))

    optimised_path = os.path.join(workdir, f"{safe_name(tag)}.O2.ll")
    code, _, error = run([OPT, "-passes=default<O2>", "-S", llvm_path, "-o", optimised_path], workdir)
    if code != 0:
        if code == TIMEOUT:
            return [make_result(case, HARNESS, "opt -O2 timed out", "timeout",
                                stage=STAGE_OPT, case=case_snapshot(case)) for case in batch]
        if len(batch) == 1:
            return [make_result(batch[0], BUG, "opt -O2 could not handle the emitted IR",
                                error.strip()[:200], stage=STAGE_OPT, case=case_snapshot(batch[0]))]
        return isolate(batch, vectors, workdir, tag, left_out_counts)

    outputs = {}
    for level, module in (("O0", llvm_path), ("O2", optimised_path)):
        executable = os.path.join(workdir, f"{safe_name(tag)}_{level}")
        code, _, error = run([CLANG, "-O0", "-w", "-Wno-override-module", module, driver_path,
                              "-o", executable], workdir)
        if code != 0:
            if len(batch) == 1:
                return [make_result(batch[0], HARNESS, f"clang failed at {level}",
                                    error.strip()[:200], stage=STAGE_VALUE,
                                    case=case_snapshot(batch[0]))]
            return isolate(batch, vectors, workdir, tag, left_out_counts)
        code, out, error = run([executable], workdir)
        if code != 0:
            if len(batch) > 1:
                return isolate(batch, vectors, workdir, tag, left_out_counts)
            case = batch[0]
            results_out, markers = parse_output(out)
            _, values = crashing_vector(case, vectors.get(case["id"], []), markers, results_out)
            shown = ", ".join(f"{name}={value}" for name, value in (values or {}).items())
            return [make_result(case, BUG,
                                f"generated program crashed at {level}: {describe_signal(code)}",
                                f"inputs: {shown}" if shown else error.strip()[:200],
                                stage=STAGE_VALUE, case=case_snapshot(case), inputs=values,
                                expected=expected_value(case, values) if values is not None else None)]
        outputs[level], _ = parse_output(out)

    for case in batch:
        left_out = 0
        if left_out_counts is not None:
            left_out = left_out_counts.get(case["id"], 0)
        results.append(compare_case(case, vectors[case["id"]], outputs, left_out))
    return results


def scrub_bytes(text):
    """How many bytes are zeroed by volatile stores and volatile memsets."""
    total = sum(int(width) // 8 for width in VOLATILE_STORE.findall(text))
    total += sum(int(size) for size in VOLATILE_MEMSET.findall(text))
    return total


def local_zeroize_o2(workdir):
    """A local array that is zeroized must still be zeroed after -O2."""
    results = []
    for size in ARRAY_SIZES:
        items = ", ".join(str(i % 256) for i in range(size))
        source = f"fn f() -> pub u8 {{\n    let sec u8[{size}] b = [{items}];\n    zeroize(b);\n    return 0;\n}}\n"
        source_path = os.path.join(workdir, f"local_zero_{size}.aegis")
        llvm_path = os.path.join(workdir, f"local_zero_{size}.ll")
        optimised_path = os.path.join(workdir, f"local_zero_{size}.O2.ll")
        with open(source_path, "w", encoding="utf-8") as f:
            f.write(source)
        case = {"id": f"LZERO-n{size}", "category": "zeroize_local_o2", "source": source}
        code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
        if code != 0:
            results.append(make_result(case, BUG, "compiler rejected a valid zeroize program",
                                       error.strip()[:200], stage=STAGE_COMPILE))
            continue
        with open(llvm_path, encoding="utf-8") as f:
            before = scrub_bytes(f.read())
        code, _, error = run([OPT, "-passes=default<O2>", "-S", llvm_path, "-o", optimised_path], workdir)
        if code != 0:
            results.append(make_result(case, BUG, "opt -O2 could not handle the emitted IR",
                                       error.strip()[:200], stage=STAGE_OPT))
            continue
        with open(optimised_path, encoding="utf-8") as f:
            after = scrub_bytes(f.read())
        survived = after >= size and after == before
        results.append(make_result(case, PASS if survived else BUG,
                                   "scrub survives -O2" if survived else "scrub removed by -O2",
                                   f"{after} volatile zeroed bytes after -O2, {before} before -O2, "
                                   f"{size} bytes zeroized", stage=STAGE_SCRUB, scrub_bytes=size))
    return results


def table_scan_loops(text):
    """How many separate loops walk the table.

    Each loop that reaches the table pointer is one sweep. The whitepaper
    wants one shared sweep for all the lookups.
    """
    blocks = []
    for line in text.splitlines():
        if line.endswith(":") and not line.startswith(";"):
            blocks.append((line[:-1].strip(), []))
        elif blocks:
            blocks[-1][1].append(line)
    position = {label: number for number, (label, _) in enumerate(blocks)}
    loops = 0
    for number, (_, lines) in enumerate(blocks):
        for line in lines:
            if "br " not in line:
                continue
            for target in re.findall(r"label %(\w+)", line):
                if target not in position or position[target] > number:
                    continue
                body = blocks[position[target]:number + 1]
                if any("%p.t" in inner and "getelementptr" in inner
                       for _, body_lines in body for inner in body_lines):
                    loops += 1
                    break
    return loops


def loop_interchange_check(workdir):
    """Sixteen secret table reads should share one sweep of the table."""
    source = ["fn f(sec u8[256] t"]
    for i in range(16):
        source.append(f", sec u8 i{i}")
    source.append(") -> pub u8 {\n    let sec u8 a = ")
    source.append(" ^ ".join(f"t[i{i}]" for i in range(16)))
    source.append(";\n    return declassify(a);\n}\n")
    program = "".join(source)
    source_path = os.path.join(workdir, "interchange.aegis")
    llvm_path = os.path.join(workdir, "interchange.ll")
    with open(source_path, "w", encoding="utf-8") as f:
        f.write(program)
    code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
    if code != 0:
        return make_result({"id": "MISS-loop_interchange", "category": "missing_feature",
                            "source": program}, BUG,
                           "compiler rejected the 16 lookup program",
                           error.strip()[:200], stage=STAGE_COMPILE)
    with open(llvm_path, encoding="utf-8") as f:
        text = f.read()
    sites = len(re.findall(r"getelementptr [^\n]*%p\.t[^\n]*", text))
    loops = table_scan_loops(text)
    if sites == 0:
        return make_result({"id": "MISS-loop_interchange", "category": "missing_feature",
                            "source": program}, HARNESS,
                           "no table access found in the IR, the check needs updating",
                           "the IR no longer uses a getelementptr on the table pointer",
                           stage=STAGE_IR_SHAPE)
    if loops == 1:
        return make_result({"id": "MISS-loop_interchange", "category": "missing_feature",
                            "source": program}, PASS,
                           "one shared sweep of the table (whitepaper 10.1)",
                           f"table access sites in IR: {sites}, table sweeps: {loops}",
                           stage=STAGE_IR_SHAPE)
    return make_result({"id": "MISS-loop_interchange", "category": "missing_feature",
                        "source": program}, MISSING,
                       "each table read gets its own sweep (whitepaper 10.1 wants one shared sweep)",
                       f"table access sites in IR: {sites}, table sweeps: {loops}",
                       stage=STAGE_IR_SHAPE)


def run_policy(workdir):
    """Record what the compiler does in cases the language has not decided yet."""
    results = []
    for case_id, source, arguments in POLICY_CASES:
        source_path = os.path.join(workdir, safe_name(case_id) + ".aegis")
        llvm_path = os.path.join(workdir, safe_name(case_id) + ".ll")
        with open(source_path, "w", encoding="utf-8") as f:
            f.write(source)
        code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
        if code != 0:
            results.append(make_result({"id": case_id, "category": "policy", "source": source},
                                       BUG, "compiler rejected a valid policy program",
                                       error.strip()[:200], stage=STAGE_COMPILE))
            continue
        driver_path = os.path.join(workdir, safe_name(case_id) + "_drv.c")
        result_type = "bool" if "-> pub bool" in source else "uint8_t"
        signature = ["bool", "uint32_t"] if "bool" in source.split("\n")[0] else ["uint32_t"]
        call = ", ".join(f"({t})({v})" for t, v in zip(signature, arguments))
        with open(driver_path, "w", encoding="utf-8") as f:
            f.write(f"#include <stdint.h>\n#include <stdio.h>\n#include <stdbool.h>\n"
                    f"{result_type} f({', '.join(signature)});\n"
                    f"int main(void){{ printf(\"%u\\n\", (unsigned)f({call})); return 0; }}\n")
        executable = os.path.join(workdir, safe_name(case_id) + ".exe")
        code, _, error = run([CLANG, "-O0", "-w", "-Wno-override-module", llvm_path, driver_path,
                              "-o", executable], workdir)
        if code != 0:
            results.append(make_result({"id": case_id, "category": "policy", "source": source},
                                       HARNESS, "clang failed", error.strip()[:160]))
            continue
        code, out, _ = run([executable], workdir)
        observed = out.strip() if code == 0 else describe_signal(code)
        results.append(make_result({"id": case_id, "category": "policy", "source": source},
                                   POLICY, "observed behaviour, not asserted",
                                   f"observed: {observed}"))
    return results


def undecided_check(case, workdir):
    """Record what the compiler does in a case the specification does not cover."""
    source_path = os.path.join(workdir, safe_name(case["id"]) + ".aegis")
    llvm_path = os.path.join(workdir, safe_name(case["id"]) + ".ll")
    with open(source_path, "w", encoding="utf-8") as f:
        f.write(case["source"])
    code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
    if code == 0:
        detail = "accepted"
    else:
        detail = (error.strip().splitlines() or ["refused"])[0][:160]
    return make_result(case, POLICY, "observed behaviour, not asserted", detail)


def rule_check(case, workdir):
    """Compile one small program and check that it was accepted or refused as expected."""
    source_path = os.path.join(workdir, safe_name(case["id"]) + ".aegis")
    llvm_path = os.path.join(workdir, safe_name(case["id"]) + ".ll")
    with open(source_path, "w", encoding="utf-8") as f:
        f.write(case["source"])
    code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
    accepted = code == 0
    if case["category"] == "missing_feature":
        if accepted:
            return make_result(case, PASS, "implemented", case["note"], stage=STAGE_MISSING)
        return make_result(case, MISSING, "not implemented",
                           (error.strip().splitlines() or [""])[0][:160] + " | " + case["note"],
                           stage=STAGE_MISSING)
    if accepted == (case["expect"] == "accept"):
        return make_result(case, PASS, "verdict matches the rule",
                           "accepted" if accepted else "rejected", stage=STAGE_RULE,
                           expect=case["expect"])
    return make_result(case, BUG,
                       "accepted an invalid program" if accepted else "rejected a valid program",
                       (error.strip().splitlines() or ["accepted"])[0][:200],
                       stage=STAGE_RULE, expect=case["expect"])


def build_random(rng, count):
    """Random programs. Returns fewer than asked for if the generator runs dry."""
    cases = []
    tries = 0
    while len(cases) < count and tries < count * 20:
        tries += 1
        case = make_case(rng, len(cases) + 1)
        if case is not None:
            cases.append(case)
    return cases


def find_record(report_root, case_id):
    """Find the report line for one case id."""
    root = os.path.abspath(report_root)
    if os.path.isfile(root):
        files = [root]
    else:
        files = []
        for dirpath, _, names in os.walk(root):
            if "results.jsonl" in names:
                files.append(os.path.join(dirpath, "results.jsonl"))
    files.sort(key=os.path.getmtime, reverse=True)
    for path in files:
        with open(path, encoding="utf-8") as f:
            for line in f:
                line = line.strip()
                if not line:
                    continue
                record = json.loads(line)
                if record.get("id") == case_id:
                    return path, record
    return None, None


def reproduce_case(case_id, report_root, workdir):
    """Run one recorded failure again and say whether it still happens."""
    path, record = find_record(report_root, case_id)
    if record is None:
        print(f"no report found for {case_id} under {report_root}", file=sys.stderr)
        return 2
    stage = record.get("stage", STAGE_VALUE)
    print(f"report : {path}")
    print(f"status : {record['status']}  ({record['reason']})")
    print(f"stage  : {stage}")
    print(f"detail : {record['detail']}")
    print("\n--- program ---")
    print(record.get("source", ""))

    name = safe_name(case_id)
    source_path = os.path.join(workdir, name + ".aegis")
    llvm_path = os.path.join(workdir, name + ".ll")
    optimised_path = os.path.join(workdir, name + ".O2.ll")
    with open(source_path, "w", encoding="utf-8") as f:
        f.write(record.get("source", ""))

    code, _, error = run([COMPILER, source_path, "--emit-llvm", "-o", llvm_path], workdir)
    print(f"\ncompile exit code: {code}")
    if error.strip():
        print(error.strip())

    if stage in (STAGE_COMPILE, STAGE_MISSING, STAGE_RULE):
        expected_accept = record.get("expect", "accept")
        if stage == STAGE_MISSING:
            still_fails = code != 0
            print("the compiler still refuses this program" if still_fails
                  else "the compiler accepts this program now")
        else:
            accepted = code == 0
            still_fails = accepted != (expected_accept == "accept")
            print(f"the compiler {'accepts' if accepted else 'refuses'} this program, "
                  f"the rule says it should be {'accepted' if expected_accept == 'accept' else 'refused'}")
        return 1 if still_fails else 0

    if code != 0:
        print("\nthe compiler still refuses this program")
        return 1

    code, _, error = run([OPT, "-passes=verify", "-disable-output", llvm_path], workdir)
    print(f"llvm verify exit code: {code}")
    if error.strip():
        print(error.strip())
    if stage == STAGE_VERIFY:
        still_fails = code != 0
        print("\nthe IR is still rejected by the verifier" if still_fails
              else "\nthe IR is accepted by the verifier now")
        return 1 if still_fails else 0
    if code != 0:
        return 1

    code, _, error = run([OPT, "-passes=default<O2>", "-S", llvm_path, "-o", optimised_path], workdir)
    print(f"opt -O2 exit code: {code}")
    if error.strip():
        print(error.strip())
    if stage == STAGE_OPT:
        still_fails = code != 0
        print("\nopt -O2 still fails on this IR" if still_fails
              else "\nopt -O2 handles this IR now")
        return 1 if still_fails else 0
    if code != 0:
        return 1

    if stage == STAGE_SCRUB:
        with open(llvm_path, encoding="utf-8") as f:
            before = scrub_bytes(f.read())
        with open(optimised_path, encoding="utf-8") as f:
            after = scrub_bytes(f.read())
        size = record.get("scrub_bytes", 0)
        still_fails = not (after >= size and after == before)
        print(f"volatile zeroed bytes: {before} before -O2, {after} after -O2, "
              f"{size} bytes zeroized")
        print("\nthe scrub is still removed by -O2" if still_fails
              else "\nthe scrub survives -O2 now")
        return 1 if still_fails else 0

    if stage == STAGE_IR_SHAPE:
        with open(llvm_path, encoding="utf-8") as f:
            text = f.read()
        sites = len(re.findall(r"getelementptr [^\n]*%p\.t[^\n]*", text))
        loops = table_scan_loops(text)
        still_fails = loops != 1
        print(f"table access sites in IR: {sites}, table sweeps: {loops}")
        print("\nthe table is still swept once per read" if still_fails
              else "\nthe table is swept once now")
        return 1 if still_fails else 0

    case = record.get("case")
    values = record.get("inputs")
    if not case or values is None:
        print("\nthis failure has no recorded input vector, so only the compile step is shown")
        return 1

    case = dict(case)
    case.update({"id": record["id"], "category": record["category"],
                 "source": record.get("source", ""), "exhaustive": False})
    driver_path = os.path.join(workdir, name + "_drv.c")
    with open(driver_path, "w", encoding="utf-8") as f:
        f.write(driver_for([case], {record["id"]: [(0, values)]}))

    still_fails = False
    for level, module in (("O0", llvm_path), ("O2", optimised_path)):
        executable = os.path.join(workdir, f"{name}_{level}")
        code, _, error = run([CLANG, "-O0", "-w", "-Wno-override-module", module, driver_path,
                              "-o", executable], workdir)
        if code != 0:
            print(f"clang failed at {level}: {error.strip()[:200]}")
            return 1
        code, out, _ = run([executable], workdir)
        if code != 0:
            still_fails = True
            print(f"{level}: the program stopped with {describe_signal(code)}")
            continue
        results, _ = parse_output(out)
        observed = results.get((record["id"], "0"), "(no output)")
        expected = record.get("expected")
        if record.get("kind") == "scrub":
            observed = results.get((record["id"], "0Z"), "(no output)")
            expected = "0"
        if expected is not None and observed != expected:
            still_fails = True
        print(f"{level}: got {observed}, expected {expected if expected is not None else '(not known)'}")
    print("\nthe failure still happens" if still_fails else "\nthe failure no longer happens")
    return 1 if still_fails else 0


def main():
    parser = argparse.ArgumentParser(description="Combinatorial tester for the AEGIS compiler")
    parser.add_argument("--seed", type=int, default=20261121,
                        help="seed for the random programs (default 20261121)")
    parser.add_argument("--scale", type=float, default=1.0,
                        help="how many random programs to generate (default 1.0, so 1200)")
    parser.add_argument("--report", default=os.path.join(HERE, "reports"),
                        help="folder where the report is written")
    parser.add_argument("--reproduce", metavar="CASE_ID",
                        help="run one recorded failure again and stop")
    args = parser.parse_args()

    global COMPILER, OPT, CLANG
    try:
        load_tools()
    except SetupError as problem:
        print(f"setup problem: {problem}", file=sys.stderr)
        return 2

    workdir = tempfile.mkdtemp(prefix="aegis_pnc_")
    # A killed run must still remove its temporary folder.
    signal.signal(signal.SIGTERM, lambda number, frame: sys.exit(128 + number))
    try:
        if args.reproduce:
            return reproduce_case(args.reproduce, args.report, workdir)

        rng = random.Random(args.seed)
        run_id = datetime.datetime.now().strftime("pnc_%Y%m%d_%H%M%S_%f")
        out_dir = os.path.join(args.report, run_id + f"_seed{args.seed}")
        os.makedirs(out_dir, exist_ok=True)
        report_path = os.path.join(out_dir, "results.jsonl")
        open(report_path, "w", encoding="utf-8").close()
        started = time.time()
        results = []

        def emit(record):
            """Keep a result in memory and write it out at once."""
            results.append(record)
            with open(report_path, "a", encoding="utf-8") as f:
                f.write(json.dumps(record, ensure_ascii=False) + "\n")

        random_programs = build_random(rng, int(1200 * args.scale))
        sweeps = sweep_cases(3000)
        zeroize_parameters = zeroize_cases(3500)
        random_cases = random_programs + sweeps + zeroize_parameters
        exhaustive = []
        for op in ["+", "-", "*", "&", "|", "^", "==", "<", "/", "%", "ct_mul", "ct_div", "ct_rem"]:
            for pattern in [("pub", "pub"), ("sec", "sec")]:
                case = exhaustive_case(len(exhaustive) + 1, op, pattern)
                if case is not None:
                    exhaustive.append(case)
        exhaustive.extend(exhaustive_shift_cases(1000))
        rules = rule_cases(5000)

        print(f"generated: {len(random_programs)} random, {len(sweeps)} secret index sweep, "
              f"{len(zeroize_parameters)} zeroize parameter, {len(exhaustive)} exhaustive u8, "
              f"{len(rules)} rule programs, {len(MISSING_CASES)} missing feature programs, "
              f"{len(POLICY_CASES) + len(UNDECIDED_CASES)} policy probes", flush=True)

        vectors = {}
        left_out_counts = {}
        policy_excluded = 0
        undefined_excluded = 0
        for case in random_cases:
            kept = []
            if case["category"] in ("secret_index_sweep", "zeroize_param"):
                source = indexed_vectors(rng, case)
            else:
                source = list(enumerate(sample_inputs(rng, case["params"], VECTORS)))
            for index, values in source:
                environment = {p["name"]: values[p["name"]] for p in case["params"]}
                if expected_value(case, values) is not None:
                    kept.append((index, values))
                elif touches_oob(case["expr"], environment):
                    policy_excluded += 1
                else:
                    undefined_excluded += 1
            vectors[case["id"]] = kept
            left_out_counts[case["id"]] = len(source) - len(kept)

        for start in range(0, len(random_cases), BATCH):
            batch = random_cases[start:start + BATCH]
            for record in check_batch(batch, vectors, workdir, f"rnd{start}", left_out_counts):
                emit(record)
            print(f"  random batch {start // BATCH + 1}/"
                  f"{(len(random_cases) + BATCH - 1) // BATCH}", flush=True)

        for case in exhaustive:
            if case.get("exhaustive"):
                case_vectors = []
                if case.get("op") in ("/", "%"):
                    undefined_excluded += 256
            else:
                case_vectors = [(i, v) for i, v in enumerate(sample_inputs(rng, case["params"], VECTORS))
                                if expected_value(case, v) is not None]
            for record in check_batch([case], {case["id"]: case_vectors}, workdir,
                                     f"exh_{case['fname']}"):
                emit(record)
            print(f"  exhaustive {case['id']} done", flush=True)

        for record in local_zeroize_o2(workdir):
            emit(record)
        for case in rules:
            emit(rule_check(case, workdir))
        for case in MISSING_CASES:
            emit(rule_check(case, workdir))
        emit(loop_interchange_check(workdir))
        for record in run_policy(workdir):
            emit(record)
        for case in UNDECIDED_CASES:
            emit(undecided_check(case, workdir))

        total_vectors = sum(r.get("vectors", 0) for r in results)
        print(f"excluded by policy (public index out of range in an arm): {policy_excluded} vectors")
        print(f"excluded as undefined (ordinary division by zero): {undefined_excluded} vectors")
        counts = Counter((r["category"], r["status"]) for r in results)
        totals = Counter(r["status"] for r in results)
        elapsed = time.time() - started
        print(f"\n== {run_id}  ({len(results)} programs, {total_vectors} input vectors, {elapsed:.0f}s) ==")
        for status in (PASS, BUG, MISSING, POLICY, HARNESS, SKIPPED):
            print(f"{status:<8} {totals.get(status, 0)}")
        print("\nby category:")
        for (category, status), number in sorted(counts.items()):
            print(f"  {category:<22} {status:<8} {number}")
        shown = Counter()
        print("\nfirst findings:")
        for result in results:
            if result["status"] in (BUG, MISSING, HARNESS, SKIPPED) and shown[result["category"]] < 3:
                shown[result["category"]] += 1
                print(f"  [{result['status']}] {result['id']}: {result['reason']} :: "
                      f"{result['detail'][:220]}")
        print(f"\nreport: {report_path}")
        return 1 if totals.get(BUG, 0) or totals.get(HARNESS, 0) else 0
    finally:
        shutil.rmtree(workdir, ignore_errors=True)


COMPILER = ""
OPT = ""
CLANG = ""

try:
    load_tools()
except SetupError:
    # main() reports the problem and stops with exit code 2.
    pass

if __name__ == "__main__":
    sys.exit(main())
