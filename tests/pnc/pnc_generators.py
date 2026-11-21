"""Program generators for the PnC tester.

Every generator here returns a "case": a dict with the AEGIS source code, the
expression tree behind it, the parameters, and the return width. The runner
compiles the source and compares the result with the reference model.
"""

from __future__ import annotations

import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from pnc_reference import (WIDTHS, Skip, edges, has_var, join, mask, rand_val, render, type_name)

ARRAY_SIZES = [1, 2, 3, 5, 16, 255, 256]
ARRAY_ELEMS = [8, 16, 32, 64]


class Generator:
    """Builds expression trees that are well typed and follow the secrecy rules.

    `need_pub` asks for a public expression. `must_var` asks for an expression
    that reads a parameter, so the printed literal always gets the type of a
    real operand.
    """

    def __init__(self, rng, params, arrays):
        self.rng = rng
        self.params = params
        self.arrays = arrays

    def ints(self, width, need_pub=False):
        return [p for p in self.params
                if p["kind"] == "int" and p["w"] == width and (not need_pub or p["s"] == "pub")]

    def any_ints(self, need_pub=False):
        return [p for p in self.params
                if p["kind"] == "int" and (not need_pub or p["s"] == "pub")]

    def bools(self, need_pub=False):
        return [p for p in self.params
                if p["kind"] == "bool" and (not need_pub or p["s"] == "pub")]

    def leaf(self, width, need_pub, must_var):
        same_width = self.ints(width, need_pub)
        if same_width and (must_var or self.rng.random() < 0.6):
            p = self.rng.choice(same_width)
            return {"k": "var", "name": p["name"], "w": width, "s": p["s"]}
        other_width = [p for p in self.any_ints(need_pub) if p["w"] != width]
        if other_width and (must_var or self.rng.random() < 0.4):
            p = self.rng.choice(other_width)
            return {"k": "cast", "e": {"k": "var", "name": p["name"], "w": p["w"], "s": p["s"]},
                    "w": width, "s": p["s"]}
        if must_var:
            raise Skip("no variable available")
        value = self.rng.choice(edges(width) + [rand_val(self.rng, width)])
        return {"k": "lit", "v": value, "w": width, "s": "pub"}

    def int_expr(self, width, need_pub=False, depth=3, must_var=False):
        rng = self.rng
        if depth <= 0 or rng.random() < 0.2:
            return self.leaf(width, need_pub, must_var)
        choice = rng.choice(["bin", "bin", "shift", "ct", "rot", "not", "tern",
                             "cast", "div", "decl", "aidx"])
        try:
            if choice == "bin":
                op = rng.choice(["+", "-", "*", "&", "|", "^"])
                left = self.int_expr(width, need_pub, depth - 1, True)
                right = self.int_expr(width, need_pub, depth - 1, False)
                return {"k": "bin", "op": op, "l": left, "r": right, "w": width,
                        "s": join(left["s"], right["s"])}
            if choice == "shift":
                op = rng.choice(["<<", ">>"])
                left = self.int_expr(width, need_pub, depth - 1, True)
                if self.ints(width, True) and rng.random() < 0.4:
                    amount = {"k": "var", "name": rng.choice(self.ints(width, True))["name"],
                              "w": width, "s": "pub"}
                else:
                    amount = {"k": "lit", "v": rng.randint(0, 2 * width - 1), "w": width, "s": "pub"}
                return {"k": "shift", "op": op, "l": left, "r": amount, "w": width, "s": left["s"]}
            if choice == "div" and not need_pub:
                choice = "ct"
            if choice == "ct" and need_pub:
                choice = "bin"
            if choice == "div":
                op = rng.choice(["/", "%"])
                left = self.int_expr(width, True, depth - 1, True)
                right = self.int_expr(width, True, depth - 1, False)
                return {"k": "div", "op": op, "l": left, "r": right, "w": width, "s": "pub"}
            if choice == "ct":
                op = rng.choice(["ct_mul", "ct_div", "ct_rem"])
                left = self.int_expr(width, False, depth - 1, True)
                right = self.int_expr(width, False, depth - 1, False)
                return {"k": "ct", "op": op, "l": left, "r": right, "w": width, "s": "sec"}
            if choice == "rot":
                op = rng.choice(["rotl", "rotr"])
                value = self.int_expr(width, need_pub, depth - 1, True)
                return {"k": "rot", "op": op, "e": value, "n": rng.randint(0, 2 * width - 1),
                        "w": width, "s": value["s"]}
            if choice == "not":
                value = self.int_expr(width, need_pub, depth - 1, True)
                return {"k": "not", "e": value, "w": width, "s": value["s"]}
            if choice == "tern":
                cond = self.bool_expr(need_pub, depth - 1, True)
                left = self.int_expr(width, need_pub, depth - 1, True)
                right = self.int_expr(width, need_pub, depth - 1, False)
                return {"k": "tern", "c": cond, "a": left, "b": right, "w": width,
                        "s": join(cond["s"], left["s"], right["s"])}
            if choice == "cast":
                other = rng.choice([w for w in WIDTHS if w != width])
                value = self.int_expr(other, need_pub, depth - 1, True)
                return {"k": "cast", "e": value, "w": width, "s": value["s"]}
            if choice == "decl":
                value = self.int_expr(width, False, depth - 1, True)
                if value["s"] != "sec":
                    return value
                return {"k": "decl", "e": value, "w": width, "s": "pub"}
            if choice == "aidx":
                usable = [a for a in self.arrays
                          if a["e"] == width and (not need_pub or a["s"] == "pub")]
                if not usable:
                    return self.leaf(width, need_pub, must_var)
                array = rng.choice(usable)
                index_params = self.any_ints(need_pub)
                if not index_params:
                    return self.leaf(width, need_pub, must_var)
                index_param = rng.choice(index_params)
                index = {"k": "var", "name": index_param["name"], "w": index_param["w"],
                         "s": index_param["s"]}
                return {"k": "aidx", "arr": array, "idx": index, "w": width,
                        "s": join(array["s"], index_param["s"])}
        except Skip:
            pass
        return self.leaf(width, need_pub, must_var)

    def bool_expr(self, need_pub=False, depth=2, must_var=False):
        rng = self.rng
        if depth <= 0 or rng.random() < 0.3:
            bools = self.bools(need_pub)
            if bools and (must_var or rng.random() < 0.5):
                p = rng.choice(bools)
                return {"k": "var", "name": p["name"], "w": 1, "s": p["s"]}
            return {"k": "lit", "v": rng.randint(0, 1), "w": 1, "s": "pub"}
        choice = rng.choice(["cmp", "cmp", "land", "lor", "lnot", "tern"])
        if choice == "cmp":
            op = rng.choice(["==", "!=", "<", "<=", ">", ">="])
            width = rng.choice(WIDTHS)
            left = self.int_expr(width, need_pub, 1, True)
            right = self.int_expr(width, need_pub, 1, False)
            return {"k": "cmp", "op": op, "l": left, "r": right, "w": 1,
                    "s": join(left["s"], right["s"])}
        if choice in ("land", "lor"):
            left = self.bool_expr(True, depth - 1, True)
            right = self.bool_expr(True, depth - 1, False)
            return {"k": choice, "l": left, "r": right, "w": 1, "s": "pub"}
        if choice == "lnot":
            value = self.bool_expr(need_pub, depth - 1, True)
            return {"k": "lnot", "e": value, "w": 1, "s": value["s"]}
        cond = self.bool_expr(need_pub, depth - 1, True)
        left = self.bool_expr(need_pub, depth - 1, True)
        right = self.bool_expr(need_pub, depth - 1, False)
        return {"k": "tern", "c": cond, "a": left, "b": right, "w": 1,
                "s": join(cond["s"], left["s"], right["s"])}


def make_case(rng, cid):
    """One random program."""
    params = []
    for i in range(rng.randint(2, 3)):
        params.append({"kind": "int", "name": f"p{i}", "w": rng.choice(WIDTHS),
                       "s": rng.choice(["pub", "sec"])})
    if rng.random() < 0.3:
        params.append({"kind": "bool", "name": "pb", "w": 1, "s": rng.choice(["pub", "sec"])})
    arrays = []
    if rng.random() < 0.35:
        array = {"kind": "arr", "name": "t", "n": rng.choice(ARRAY_SIZES),
                 "e": rng.choice(ARRAY_ELEMS), "s": rng.choice(["pub", "sec"])}
        params.append(array)
        arrays.append(array)
        params.append({"kind": "int", "name": "ix", "w": rng.choice([8, 16, 32, 64]),
                       "s": rng.choice(["pub", "sec"])})

    generator = Generator(rng, params, arrays)
    width_out = rng.choice(WIDTHS + [1, 1])
    depth = rng.choice([3, 4])
    try:
        if width_out == 1:
            expr = generator.bool_expr(False, depth, True)
        else:
            expr = generator.int_expr(width_out, False, depth, True)
    except Skip:
        return None
    if not has_var(expr):
        return None

    if expr["s"] == "sec":
        body = f"    let sec {type_name(width_out)} r = {render(expr)};\n    return declassify(r);\n"
    else:
        body = f"    let pub {type_name(width_out)} r = {render(expr)};\n    return r;\n"

    signature = []
    for p in params:
        if p["kind"] == "int":
            signature.append(f"{p['s']} {type_name(p['w'])} {p['name']}")
        elif p["kind"] == "bool":
            signature.append(f"{p['s']} bool {p['name']}")
        else:
            signature.append(f"{p['s']} u{p['e']}[{p['n']}] {p['name']}")
    source = f"fn f{cid}({', '.join(signature)}) -> pub {type_name(width_out)} {{\n{body}}}\n"
    return {"id": f"RAND-{cid}", "category": "random", "params": params, "wout": width_out,
            "expr": expr, "source": source, "fname": f"f{cid}"}


def sample_inputs(rng, params, count):
    """Input vectors for a case: edge values first, then random values."""
    vectors = []
    for i in range(count):
        values = {}
        for p in params:
            if p["kind"] == "arr":
                fill = [0, mask(p["e"])]
                if i < 2:
                    values[p["name"]] = [fill[i]] * p["n"]
                else:
                    values[p["name"]] = [rng.getrandbits(p["e"]) for _ in range(p["n"])]
            elif p["kind"] == "bool":
                values[p["name"]] = rng.randint(0, 1)
            else:
                if i < len(edges(p["w"])):
                    values[p["name"]] = edges(p["w"])[i]
                else:
                    values[p["name"]] = rng.getrandbits(p["w"])
        vectors.append(values)
    return vectors


def indexed_vectors(rng, case):
    """Every 8 bit index value for a secret indexed array read."""
    out = []
    for index in range(256):
        array = [rng.getrandbits(case["params"][0]["e"]) for _ in range(case["params"][0]["n"])]
        out.append((index, {"t": array, "x": index, "i": index}))
    return out


def exhaustive_case(cid, op, secret_pattern):
    """One operator, checked over every pair of u8 inputs."""
    s0, s1 = secret_pattern
    expression = {
        "+": "(p0 + p1)", "-": "(p0 - p1)", "*": "(p0 * p1)", "&": "(p0 & p1)",
        "|": "(p0 | p1)", "^": "(p0 ^ p1)", "==": "(p0 == p1)", "<": "(p0 < p1)",
        "/": "(p0 / p1)", "%": "(p0 % p1)",
        "ct_mul": "ct_mul(p0, p1)", "ct_div": "ct_div(p0, p1)", "ct_rem": "ct_rem(p0, p1)",
    }[op]
    if op in ("/", "%") and (s0 == "sec" or s1 == "sec"):
        return None
    if op in ("ct_mul", "ct_div", "ct_rem"):
        secrecy, width_out = "sec", 8
    elif op in ("==", "<"):
        secrecy, width_out = ("sec" if "sec" in (s0, s1) else "pub"), 1
    else:
        secrecy, width_out = ("sec" if "sec" in (s0, s1) else "pub"), 8

    if width_out == 1:
        body = f"    let {secrecy} bool r = {expression};\n"
    else:
        body = f"    let {secrecy} u8 r = {expression};\n"
    body += "    return declassify(r);\n" if secrecy == "sec" else "    return r;\n"
    source = f"fn f{cid}({s0} u8 p0, {s1} u8 p1) -> pub {type_name(width_out)} {{\n{body}}}\n"

    params = [{"kind": "int", "name": "p0", "w": 8, "s": s0},
              {"kind": "int", "name": "p1", "w": 8, "s": s1}]
    left = {"k": "var", "name": "p0", "w": 8, "s": s0}
    right = {"k": "var", "name": "p1", "w": 8, "s": s1}
    if op in ("==", "<"):
        expr = {"k": "cmp", "op": op, "l": left, "r": right, "w": 1, "s": join(s0, s1)}
    elif op in ("/", "%"):
        expr = {"k": "div", "op": op, "l": left, "r": right, "w": 8, "s": "pub"}
    elif op in ("ct_mul", "ct_div", "ct_rem"):
        expr = {"k": "ct", "op": op, "l": left, "r": right, "w": 8, "s": "sec"}
    else:
        expr = {"k": "bin", "op": op, "l": left, "r": right, "w": 8, "s": join(s0, s1)}
    return {"id": f"EXH-{cid}", "category": "exhaustive_u8", "params": params, "wout": width_out,
            "expr": expr, "source": source, "fname": f"f{cid}", "exhaustive": True, "op": op}


def exhaustive_shift_cases(start):
    """Every shift amount from 0 to 15 on a u8 value."""
    out = []
    for op in ("<<", ">>"):
        for amount in range(0, 16):
            cid = start + len(out)
            source = (f"fn f{cid}(sec u8 p0) -> pub u8 {{\n    let sec u8 r = (p0 {op} {amount});\n"
                      f"    return declassify(r);\n}}\n")
            expr = {"k": "shift", "op": op, "l": {"k": "var", "name": "p0", "w": 8, "s": "sec"},
                    "r": {"k": "lit", "v": amount, "w": 8, "s": "pub"}, "w": 8, "s": "sec"}
            out.append({"id": f"SHIFT8-{cid}", "category": "shift_exhaustive", "wout": 8,
                        "params": [{"kind": "int", "name": "p0", "w": 8, "s": "sec"}], "expr": expr,
                        "source": source, "fname": f"f{cid}", "exhaustive": False})
    return out


RULE_TEMPLATES = [
    ("accept", "sec_assign_from_pub", "fn f(pub u{w} p) -> pub u{w} {{ let sec u{w} s = p; return declassify(s); }}"),
    ("accept", "declassify_compare", "fn f(sec u{w} a, sec u{w} b) -> pub bool {{ return declassify(a == b); }}"),
    ("accept", "sec_ternary_condition", "fn f(sec bool c, sec u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(c ? a : b); }}"),
    ("accept", "ct_mul_secret", "fn f(sec u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(ct_mul(a, b)); }}"),
    ("accept", "pub_shift_literal", "fn f(pub u{w} a) -> pub u{w} {{ return a << 1; }}"),
    ("accept", "literal_max", "fn f() -> pub u{w} {{ let pub u{w} r = {maxv}; return r; }}"),
    ("accept", "pub_logical_and", "fn f(pub bool a, pub bool b) -> pub bool {{ return a && b; }}"),
    ("accept", "secret_bitnot", "fn f(sec u{w} a) -> pub u{w} {{ return declassify(~a); }}"),
    ("accept", "secret_cast_keeps_secrecy", "fn f(sec u8 a) -> pub u{w} {{ let sec u{w} x = (a as u{w}); return declassify(x); }}"),
    ("accept", "secret_array_read", "fn f(sec u{w}[4] t, sec u8 i) -> pub u{w} {{ return declassify(t[i]); }}"),
    ("accept", "zeroize_secret_array", "fn f() -> pub u8 {{ let sec u8[4] b = [1, 2, 3, 4]; zeroize(b); return 0; }}"),
    ("accept", "const_global", "const pub u{w} K = 7;\nfn f() -> pub u{w} {{ return K; }}"),
    ("accept", "forward_call", "fn g(pub u{w} x) -> pub u{w} {{ return x; }}\nfn f() -> pub u{w} {{ return g(3); }}"),
    ("reject", "secret_if", "fn f(sec bool c) -> pub u8 {{ if (c) {{ return 1; }} return 0; }}"),
    ("reject", "secret_while", "fn f(sec bool c) -> pub u8 {{ while (c) {{ return 1; }} return 0; }}"),
    ("reject", "secret_into_public", "fn f(sec u{w} a) -> pub u{w} {{ let pub u{w} r = a; return r; }}"),
    ("reject", "secret_array_write_index", "fn f(sec u8 i) -> pub u8 {{ let pub u8[4] t = [1, 2, 3, 4]; t[i] = 9; return 0; }}"),
    ("reject", "secret_divisor", "fn f(pub u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(a / b); }}"),
    ("reject", "secret_modulo", "fn f(pub u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(a % b); }}"),
    ("reject", "secret_shift_amount", "fn f(pub u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(a << b); }}"),
    ("reject", "secret_rotation_amount", "fn f(pub u{w} a, sec u{w} b) -> pub u{w} {{ return declassify(rotl(a, b)); }}"),
    ("reject", "secret_logical_and", "fn f(sec bool a, pub bool b) -> pub bool {{ return a && b; }}"),
    ("reject", "literal_too_large", "fn f() -> pub u8 {{ let pub u8 r = {over}; return r; }}"),
    ("reject", "width_mismatch", "fn f(pub u8 a, pub u16 b) -> pub u16 {{ return a + b; }}"),
    ("reject", "const_reassign", "const pub u{w} K = 1;\nfn f() -> pub u{w} {{ K = 2; return K; }}"),
    ("reject", "shadowing", "fn f(pub u{w} a) -> pub u{w} {{ let pub u{w} a = 1; return a; }}"),
    ("reject", "compound_assignment", "fn f(pub u{w} a) -> pub u{w} {{ a += 1; return a; }}"),
    ("reject", "undefined_identifier", "fn f() -> pub u{w} {{ return zzz; }}"),
    ("reject", "return_wrong_width", "fn f(pub u8 a) -> pub u16 {{ return a; }}"),
    ("reject", "cast_cannot_declassify", "fn f(sec u8 a) -> pub u8 {{ return (a as pub u8); }}"),
    ("reject", "table_over_256_secret_index", "fn f(sec u8[257] t, sec u8 i) -> pub u8 {{ return declassify(t[i]); }}"),
]


def rule_cases(start):
    """Small programs that the language rules say must work or must fail."""
    cases = []
    for verdict, name, template in RULE_TEMPLATES:
        widths = [8, 16, 32, 64, 128] if "{w}" in template else [8]
        for width in widths:
            largest = (1 << width) - 1
            too_large = (1 << width) if width < 128 else None
            if too_large is None and "{over}" in template:
                continue
            source = template.format(w=width, maxv=largest, over=too_large or 0)
            cid = start + len(cases)
            cases.append({"id": f"RULE-{name}-u{width}", "category": f"rule_{verdict}",
                          "expect": verdict, "source": source.replace("f(", f"f{cid}(", 1),
                          "fname": f"f{cid}"})
    return cases


def sweep_cases(start):
    """Secret indexed reads for every array size and element width."""
    cases = []
    for size in ARRAY_SIZES:
        for element in ARRAY_ELEMS:
            cid = start + len(cases)
            source = (f"fn f{cid}(sec u{element}[{size}] t, sec u8 i) -> pub u{element} {{\n"
                      f"    return declassify(t[i]);\n}}\n")
            params = [{"kind": "arr", "name": "t", "n": size, "e": element, "s": "sec"},
                      {"kind": "int", "name": "i", "w": 8, "s": "sec"}]
            expr = {"k": "aidx", "arr": params[0], "idx": {"k": "var", "name": "i", "w": 8, "s": "sec"},
                    "w": element, "s": "sec"}
            cases.append({"id": f"SIDX-n{size}-u{element}", "category": "secret_index_sweep",
                          "params": params, "wout": element, "expr": expr, "source": source,
                          "fname": f"f{cid}"})
    return cases


def zeroize_cases(start):
    """Zeroize on an array that the caller can look at afterwards."""
    cases = []
    for size in ARRAY_SIZES:
        cid = start + len(cases)
        source = (f"fn f{cid}(sec u8[{size}] t, sec u8 x) -> pub u8 {{\n    let sec u8 r = t[x];\n"
                  f"    zeroize(t);\n    return declassify(r);\n}}\n")
        params = [{"kind": "arr", "name": "t", "n": size, "e": 8, "s": "sec"},
                  {"kind": "int", "name": "x", "w": 8, "s": "sec"}]
        expr = {"k": "aidx", "arr": params[0], "idx": {"k": "var", "name": "x", "w": 8, "s": "sec"},
                "w": 8, "s": "sec"}
        cases.append({"id": f"ZERO-n{size}", "category": "zeroize_param", "params": params,
                      "wout": 8, "expr": expr, "source": source, "fname": f"f{cid}",
                      "zero_check": "t"})
    return cases


MISSING_CASES = [
    {"id": "MISS-ct_select", "category": "missing_feature", "expect": "accept",
     "note": "whitepaper 10.1 uses ct_select(match, 0xFF, 0x00)",
     "source": "fn f(sec bool m) -> pub u8 {\n    return declassify(ct_select(m, 255, 0));\n}\n"},
]


#the tester does not check for Returning an array


POLICY_CASES = [
    ("POL-ternary_unselected_oob_true",
     "fn f(pub bool c, pub u32 i) -> pub u8 {\n    let pub u8[4] t = [1, 2, 3, 4];\n    return c ? t[0] : t[i];\n}\n",
     [1, 10]),
    ("POL-ternary_selected_oob_false",
     "fn f(pub bool c, pub u32 i) -> pub u8 {\n    let pub u8[4] t = [1, 2, 3, 4];\n    return c ? t[i] : t[0];\n}\n",
     [0, 10]),
    ("POL-ternary_secret_cond_oob",
     "fn f(sec bool c, pub u32 i) -> pub u8 {\n    let pub u8[4] t = [1, 2, 3, 4];\n    return declassify(c ? t[i] : t[0]);\n}\n",
     [1, 10]),
    ("POL-logical_and_rhs_oob",
     "fn f(pub bool a, pub u32 i) -> pub bool {\n    let pub u8[4] t = [1, 2, 3, 4];\n    return a && (t[i] == 3);\n}\n",
     [0, 10]),
    ("POL-public_read_oob",
     "fn f(pub u32 i) -> pub u8 {\n    let pub u8[4] t = [1, 2, 3, 4];\n    return t[i];\n}\n",
     [10]),
    ("POL-public_write_oob",
     "fn f(pub u32 i) -> pub u8 {\n    let pub u8[4] t = [1, 2, 3, 4];\n    t[i] = 9;\n    return t[0];\n}\n",
     [10]),
]

# The language spec does not say whether an array may have size 0. The compiler
# refuses it for now, but that is not a rule the tester may assert, so the case
# is only recorded.
UNDECIDED_CASES = [
    {"id": "POL-zero_size_array", "category": "policy",
     "source": "fn f(pub u8[0] t) -> pub u8 {\n    return 0;\n}\n"},
]
