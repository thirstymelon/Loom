#!/usr/bin/env python3
"""Aggressive end-to-end verification suite for Loom 2.0.0."""

from pathlib import Path
import subprocess
import tempfile
import sys

LOOMC = Path("/Users/lokesh/Loomverse/Loom/build/loomc")
CC = "clang"
RT_LIB = Path("/Users/lokesh/Loomverse/Loom/build/libloom_rt.a")


def compile_and_run(td: Path, files: dict[str, str], entry: str) -> subprocess.CompletedProcess:
    for name, content in files.items():
        (td / name).write_text(content)
    ir = td / "out.ll"
    exe = td / "out_exe"
    r = subprocess.run([str(LOOMC), str(td / entry), str(ir), "-I", str(td)], capture_output=True, text=True)
    assert r.returncode == 0, f"loomc failed:\n{r.stderr}"
    cmd = [CC, str(ir), "-o", str(exe), "-Wno-override-module", "-e", "_Main"]
    # Provide a tiny C shim calling Main() so exit status == Main() return value
    shim = td / "shim.c"
    shim.write_text("extern int Main(void);\nint main(void) { return Main(); }\n")
    cmd = [CC, str(ir), str(shim), "-o", str(exe), "-Wno-override-module"]
    if RT_LIB.exists():
        cmd.append(str(RT_LIB))
    c = subprocess.run(cmd, capture_output=True, text=True)
    assert c.returncode == 0, f"clang failed:\n{c.stderr}"
    return subprocess.run([str(exe)], capture_output=True, text=True, timeout=10)


def check_reject(td: Path, name: str, src: str, expected_substr: str = "") -> None:
    p = td / f"{name}.loom"
    p.write_text(src)
    r = subprocess.run([str(LOOMC), "--check", str(p), "-I", str(td)], capture_output=True, text=True)
    assert r.returncode != 0, f"expected rejection for {name}, but it passed"
    if expected_substr:
        assert expected_substr in r.stderr, f"{name}: expected {expected_substr!r} in:\n{r.stderr}"


def main() -> None:
    passed = 0
    with tempfile.TemporaryDirectory() as raw:
        td = Path(raw)

        # 1. Deep nested Block calls (10 levels) + runtime execution
        res = compile_and_run(td, {
            "deep.loom": """Module Deep
Block F10 Takes X : Signed_32 Produces Signed_32 Implements Give X + 1 End F10
Block F9 Takes X : Signed_32 Produces Signed_32 Implements Give X + 2 End F9
Block F8 Takes X : Signed_32 Produces Signed_32 Implements Give X + 3 End F8
Block F7 Takes X : Signed_32 Produces Signed_32 Implements Give X + 4 End F7
Block F6 Takes X : Signed_32 Produces Signed_32 Implements Give X + 5 End F6
Block F5 Takes X : Signed_32 Produces Signed_32 Implements Give X + 6 End F5
Block F4 Takes X : Signed_32 Produces Signed_32 Implements Give X + 7 End F4
Block F3 Takes X : Signed_32 Produces Signed_32 Implements Give X + 8 End F3
Block F2 Takes X : Signed_32 Produces Signed_32 Implements Give X + 9 End F2
Block F1 Takes X : Signed_32 Produces Signed_32 Implements Give X + 10 End F1
Block Main Produces Signed_32
Declares
    V : Signed_32 = 0
Implements
    V = F1(F2(F3(F4(F5(F6(F7(F8(F9(F10(0))))))))))
    Give V
End Main
""".replace(" Implements Give ", "\nImplements\n    Give ").replace(" End ", "\nEnd ")
        }, "deep.loom")
        assert res.returncode == 55, f"deep nested call expected 55, got {res.returncode}"
        print("[PASS] 1. Deep nested Block calls (10 levels) -> 55")
        passed += 1

        # 2. Chained dot-notation UFCS receiver calls + execution
        res = compile_and_run(td, {
            "chain.loom": """Module Chain
Tagged Record Acc
    Val : Signed_32
End Acc

Block Make_Acc Takes
    Init_V : Signed_32
Produces Acc
Declares
    A : Acc
Implements
    A.Val = Init_V
    Give A
End Make_Acc

Block Add Takes
    This : Acc
    D : Signed_32
Produces Acc
Declares
    Out : Acc
Implements
    Out.Val = This.Val + D
    Give Out
End Add

Block Mul Takes
    This : Acc
    D : Signed_32
Produces Acc
Declares
    Out : Acc
Implements
    Out.Val = This.Val * D
    Give Out
End Mul

Block Sub Takes
    This : Acc
    D : Signed_32
Produces Acc
Declares
    Out : Acc
Implements
    Out.Val = This.Val - D
    Give Out
End Sub

Block Main Produces Signed_32
Declares
    R : Acc
Implements
    R = Make_Acc(2).Add(3).Mul(4).Sub(1).Add(5)
    Give R.Val
End Main
"""
        }, "chain.loom")
        assert res.returncode == 24, f"chained dot-notation expected 24, got {res.returncode}"
        print("[PASS] 2. Chained dot-notation UFCS calls -> 24")
        passed += 1

        # 3. Bitwise AND/OR/XOR/NOT + LSL/LSR + Logical and/or/not runtime test
        res = compile_and_run(td, {
            "ops.loom": """Module Ops
Block Main Produces Signed_32
Declares
    A : Unsigned_32 = 0xAA
    B : Unsigned_32 = 0x55
    R : Unsigned_32 = 0
    Flag : Boolean = True
Implements
    If (Flag and not False) or (A == B)
        R = ((A OR B) AND (A XOR B)) AND 0xFF
        R = (R + (NOT 0xFFFFFF00)) AND 0xFF
    End If
    # (0xFF AND 0xFF) = 255; (255 + 255) AND 0xFF = 254 -> Wait: 510 & 0xFF = 254
    Give R as Signed_32
End Main
"""
        }, "ops.loom")
        assert res.returncode == 254, f"bitwise/logical ops expected 254, got {res.returncode}"
        print("[PASS] 3. Bitwise (AND/OR/XOR/NOT) + Logical (and/or/not) -> 254")
        passed += 1

        # 4. Import (qualified) + Use Import (unqualified) + Alias
        res = compile_and_run(td, {
            "Alpha.loom": """Module Alpha
Block Val_A Produces Signed_32
Implements
    Give 11
End Val_A
""",
            "Beta.loom": """Module Beta
Block Val_B Produces Signed_32
Implements
    Give 31
End Val_B
""",
            "Gamma.loom": """Module Gamma
Block Val_G Produces Signed_32
Implements
    Give 2
End Val_G
""",
            "imp_main.loom": """Module Imp_Main
Import Alpha
Import Beta as B
Import Gamma as G
Block Main Produces Signed_32
Implements
    Give Alpha.Val_A() + B.Val_B() + G.Val_G()
End Main
"""
        }, "imp_main.loom")
        assert res.returncode == 44, f"Import/Alias expected 44, got {res.returncode}"
        print("[PASS] 4. Import + Import as Alias -> 44")
        passed += 1

        # 5. Formal Verification: valid proof + Z3 counterexample rejection
        good_fv = td / "good_fv.loom"
        good_fv.write_text("""Module Good_FV with Formal_Verification
Block Safe_Mask_Clamp
Takes
    X : Unsigned_32
Produces Unsigned_32
Declares
    Out : Unsigned_32 = 0
Proves
    Guarantees: Out <= 255
Implements
    Out = X AND 255
    Give Out
End Safe_Mask_Clamp
""")
        r = subprocess.run([str(LOOMC), "--check", str(good_fv)], capture_output=True, text=True)
        assert r.returncode == 0, f"good_fv failed:\n{r.stderr}"
        print("[PASS] 5a. Formal Verification valid proof accepted")
        passed += 1

        check_reject(td, "bad_fv", """Module Bad_FV with Formal_Verification
Block Broken_Clamp
Takes
    X : Unsigned_32
Produces Unsigned_32
Declares
    Out : Unsigned_32 = 0
Proves
    Guarantees: Out <= 100
Implements
    Out = X
    Give Out
End Broken_Clamp
""")
        print("[PASS] 5b. Formal Verification broken postcondition rejected by Z3")
        passed += 1

        # 6. Aggressive negative syntax rejections
        neg_cases = [
            ("rej_amp", "Module M\nBlock Main Produces Signed_32\nImplements\n    Give 1 & 2\nEnd Main\n", "AND"),
            ("rej_pipe", "Module M\nBlock Main Produces Signed_32\nImplements\n    Give 1 | 2\nEnd Main\n", "OR"),
            ("rej_caret", "Module M\nBlock Main Produces Signed_32\nImplements\n    Give 1 ^ 2\nEnd Main\n", "XOR"),
            ("rej_tilde", "Module M\nBlock Main Produces Signed_32\nImplements\n    Give ~1\nEnd Main\n", "NOT"),
            ("rej_And", "Module M\nBlock Main Produces Boolean\nImplements\n    Give True And False\nEnd Main\n", "and"),
            ("rej_Or", "Module M\nBlock Main Produces Boolean\nImplements\n    Give True Or False\nEnd Main\n", "or"),
            ("rej_Not", "Module M\nBlock Main Produces Boolean\nImplements\n    Give Not False\nEnd Main\n", "not"),
            ("rej_old_use", "Module M\nUse Alpha\nBlock Main\nImplements\nEnd Main\n", "removed"),
            ("rej_use_imp", "Module M\nUse Import Alpha\nBlock Main\nImplements\nEnd Main\n", "removed"),
            ("rej_cap_As", "Module M\nImport Alpha As A\nBlock Main\nImplements\nEnd Main\n", "as"),
            ("rej_semi", "Module M\nBlock Main\nDeclares\n    X : Signed_32 = 0\nImplements\n    X = 1; X = 2\nEnd Main\n", "Semicolon"),
        ]
        for name, src, hint in neg_cases:
            check_reject(td, name, src, hint)
        print(f"[PASS] 6. All {len(neg_cases)} negative syntax rejections verified")
        passed += 1

    print(f"\nALL {passed} AGGRESSIVE LOOM 2.0.0 TEST GROUPS PASSED!")


if __name__ == "__main__":
    main()
