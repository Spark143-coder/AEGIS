"""Reference model for AEGIS values.

The tester builds a small expression tree, prints it as AEGIS source code, and
also computes here what that tree is supposed to be worth. The compiled program
and this model are then compared. This module is the oracle: it has no
dependency on the compiler and no knowledge of LLVM.
"""

from __future__ import annotations

WIDTHS = [8, 16, 32, 64, 128]


class Skip(Exception):
    """The value cannot be computed (undefined behaviour or an undecided case)."""


def mask(width):
    """Lowest `width` bits set, e.g. mask(8) == 255."""
    return (1 << width) - 1


def edges(width):
    """Interesting values for a width: zero, one, maximum, and a few near it."""
    m = mask(width)
    base = {0, 1, 2, 3, m >> 1, (m >> 1) + 1, m, m - 1, 0x55 & m, 0xAA & m}
    return sorted(v & m for v in base)


def rand_val(rng, width):
    return rng.getrandbits(width) if width > 1 else rng.randint(0, 1)


def join(*secrecies):
    """Combine secrecy labels. Any secret operand makes the result secret."""
    return "sec" if "sec" in secrecies else "pub"


def type_name(width):
    return "bool" if width == 1 else f"u{width}"


def render(node):
    """Turn an expression tree into AEGIS source code.

    Every operation is wrapped in brackets so the printed program always means
    the same thing as the tree.
    """
    kind = node["k"]
    if kind == "var":
        return node["name"]
    if kind == "lit":
        if node["w"] == 1:
            return "true" if node["v"] else "false"
        return str(node["v"])
    if kind in ("bin", "cmp", "shift", "div", "land", "lor"):
        op = {"land": "&&", "lor": "||"}.get(kind) or node["op"]
        return f"({render(node['l'])} {op} {render(node['r'])})"
    if kind == "ct":
        return f"{node['op']}({render(node['l'])}, {render(node['r'])})"
    if kind == "rot":
        return f"{node['op']}({render(node['e'])}, {node['n']})"
    if kind == "not":
        return f"(~{render(node['e'])})"
    if kind == "lnot":
        return f"(!{render(node['e'])})"
    if kind == "tern":
        return f"({render(node['c'])} ? {render(node['a'])} : {render(node['b'])})"
    if kind == "cast":
        return f"(({render(node['e'])}) as u{node['w']})"
    if kind == "decl":
        return f"declassify({render(node['e'])})"
    if kind == "aidx":
        return f"{node['arr']['name']}[{render(node['idx'])}]"
    raise ValueError(f"unknown node kind: {kind}")


def has_var(node):
    """True when the tree reads at least one parameter."""
    if node["k"] in ("var", "aidx"):
        return True
    for key in ("l", "r", "e", "c", "a", "b", "idx"):
        child = node.get(key)
        if isinstance(child, dict) and has_var(child):
            return True
    return False


def evaluate(node, env):
    """Compute the value of one tree node.

    `env` maps parameter names to their values. Integer results are reduced to
    the width of the expression, so overflow wraps around.
    """
    kind = node["k"]
    if kind == "var":
        return env[node["name"]]
    if kind == "lit":
        return node["v"]

    if kind in ("bin", "cmp", "shift", "div", "land", "lor", "ct"):
        left = evaluate(node["l"], env)
        right = evaluate(node["r"], env)

    if kind == "bin":
        width = node["w"]
        op = node["op"]
        value = {"+": left + right, "-": left - right, "*": left * right,
                 "&": left & right, "|": left | right, "^": left ^ right}[op]
        return value & mask(width)
    if kind == "cmp":
        op = node["op"]
        return int({"==": left == right, "!=": left != right, "<": left < right,
                    "<=": left <= right, ">": left > right, ">=": left >= right}[op])
    if kind == "shift":
        width = node["l"]["w"]
        amount = right & (width - 1)
        if node["op"] == "<<":
            return (left << amount) & mask(width)
        return left >> amount
    if kind == "div":
        if right == 0:
            raise Skip("division by zero")
        return left // right if node["op"] == "/" else left % right
    if kind == "ct":
        width = node["w"]
        if node["op"] == "ct_mul":
            return (left * right) & mask(width)
        if right == 0:
            return 0
        return left // right if node["op"] == "ct_div" else left % right
    if kind == "land":
        return left & right
    if kind == "lor":
        return left | right

    if kind == "rot":
        width = node["w"]
        amount = node["n"] % width
        value = evaluate(node["e"], env)
        if amount == 0:
            return value
        if node["op"] == "rotr":
            amount = (width - amount) % width
        return ((value << amount) | (value >> (width - amount))) & mask(width)
    if kind == "not":
        return (~evaluate(node["e"], env)) & mask(node["w"])
    if kind == "lnot":
        return 1 - evaluate(node["e"], env)
    if kind == "tern":
        return evaluate(node["a"], env) if evaluate(node["c"], env) else evaluate(node["b"], env)
    if kind == "cast":
        return evaluate(node["e"], env) & mask(node["w"])
    if kind == "decl":
        return evaluate(node["e"], env)
    if kind == "aidx":
        index = evaluate(node["idx"], env)
        array = env[node["arr"]["name"]]
        if index < len(array):
            return array[index]
        if node["idx"]["s"] == "sec":
            return 0
        raise Skip("public index out of range (policy)")
    raise ValueError(f"unknown node kind: {kind}")


def touches_oob(node, env):
    """True when the tree reads an array with a public index that is out of range.

    The language has no decided answer for this yet, so such vectors are left
    out of the comparison instead of being called wrong.
    """
    if node["k"] == "aidx":
        array = env[node["arr"]["name"]]
        if node["idx"]["s"] == "pub" and evaluate(node["idx"], env) >= len(array):
            return True
        return False
    for key in ("l", "r", "e", "c", "a", "b"):
        child = node.get(key)
        if isinstance(child, dict) and touches_oob(child, env):
            return True
    return False


def touches_undefined(node, env):
    """True when the tree can divide by zero, in any branch.

    A ternary evaluates both arms in the compiled program, so a division by
    zero in the arm that is not picked is still undefined behaviour. Such a
    vector is left out of the comparison.
    """
    kind = node["k"]
    if kind == "div":
        try:
            return evaluate(node["r"], env) == 0
        except Skip:
            return True
    if kind == "tern":
        return any(touches_undefined(node[key], env) for key in ("c", "a", "b"))
    for key in ("l", "r", "e", "c", "a", "b"):
        child = node.get(key)
        if isinstance(child, dict) and touches_undefined(child, env):
            return True
    return False


def expected_value(case, values):
    """The value the compiled program must return, as a string.

    Returns None when the vector cannot be checked (undefined behaviour, or an
    undecided public out-of-range index).
    """
    env = {p["name"]: values[p["name"]] for p in case["params"]}
    if touches_oob(case["expr"], env):
        return None
    if touches_undefined(case["expr"], env):
        return None
    try:
        value = evaluate(case["expr"], env)
    except Skip:
        return None
    if case["wout"] == 1:
        return str(int(value))
    return str(value & mask(case["wout"]))
