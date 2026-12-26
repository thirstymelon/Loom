#!/usr/bin/env python3
import json
import os
import subprocess
import sys
import tempfile

LOOMC = sys.argv[1]

def run_loomc(src_code, extra_args=None):
    with tempfile.TemporaryDirectory() as td:
        p = os.path.join(td, "test.loom")
        with open(p, "w") as f:
            f.write(src_code)
        cmd = [LOOMC, p, "--check"] + (extra_args or [])
        return subprocess.run(cmd, cwd=td, capture_output=True, text=True)

def run_loomc_ir(src_code):
    with tempfile.TemporaryDirectory() as td:
        p = os.path.join(td, "test.loom")
        ir = os.path.join(td, "test.ll")
        cert_path = os.path.join(td, ".loom_cert.json")
        with open(p, "w") as f:
            f.write(src_code)
        res = subprocess.run([LOOMC, p, ir], cwd=td, capture_output=True, text=True)
        ir_text = open(ir).read() if os.path.exists(ir) else ""
        cert = json.load(open(cert_path)) if os.path.exists(cert_path) else None
        return res, ir_text, cert

# 1. Valid Loom Proof v2 program:
#    - Declares BEFORE Proves BEFORE Implements
#    - Explicit declared return variable (no magic Result)
#    - Lowercase logical 'and'/'or'/'not' + uppercase bitwise 'AND'/'OR'/'XOR'/'NOT'
#    - Simplified Loop Keep:/Step_Down: + auto-inferred ForIn range loop
#    - Ghost erasure + .loom_cert.json certificate
VALID_PROG = """Module RingBuffer with Formal_Verification

Ghost Block Helper_Ghost
Takes
    X : Signed_32
Produces Boolean
Implements
    Give X >= 0
End Helper_Ghost

Block Safe_Index
Takes
    Idx : Signed_32
    Cap : Signed_32
Produces Signed_32
Declares
    Out : Signed_32 = 0
Proves
    Given: Cap > 0
    Given: Idx >= 0
    Guarantees: Out >= 0 and Out < Cap
Implements
    Out = Idx % Cap
    Give Out
End Safe_Index

Block Mask_Low_Byte
Takes
    Val : Signed_32
Produces Signed_32
Declares
    Masked : Signed_32 = 0
Proves
    Guarantees: (Masked AND 255) >= 0
Implements
    Masked = Val AND 255
    Give Masked
End Mask_Low_Byte

Block Sum_Prefix
Takes
    Arr : Signed_32 Slice
    N   : Signed_32
Produces Signed_64
Declares
    Total : Signed_64 = 0
    I     : Signed_32 = 1
    Ghost Prev_Total : Signed_64 = 0
Proves
    Given: N >= 0 and N <= (Arr.Length as Signed_32)
    Given: Arr.Length <= 1000000
    Given: For_All(K In 1 .. N, Arr[K] >= 0 and Arr[K] <= 1000)
    Guarantees: Total >= 0
Implements
    Loop While I <= N
        Keep: I >= 1 and I <= N + 1 and Total >= 0 and Total <= ((I - 1) as Signed_64) * 1000
        Step_Down: (N + 1) - I
        Prev_Total = Total
        Total = Total + (Arr[I] as Signed_64)
        I = I + 1
    End Loop
    Prove(I == N + 1)
    Give Total
End Sum_Prefix

Block Auto_Loop_Sum
Takes
    N : Signed_32
Produces Signed_64
Declares
    Acc : Signed_64 = 0
    I   : Signed_32 = 0
Proves
    Given: N >= 0 and N <= 100
    Guarantees: Acc >= 0
Implements
    Loop While I < N
        Keep: Acc >= 0 and Acc <= (I as Signed_64) * 100
        Acc = Acc + (I as Signed_64)
        I = I + 1
    End Loop
    Give Acc
End Auto_Loop_Sum

Block Main
Implements
    Print("OK")
End Main
"""
res, ir_text, cert = run_loomc_ir(VALID_PROG)
assert res.returncode == 0, f"Expected valid Loom Proof v2 program to pass, got:\n{res.stderr}"
assert "Helper_Ghost" not in ir_text, "Ghost block should be erased from LLVM IR"
assert "Prev_Total" not in ir_text, "Ghost local should be erased from LLVM IR"
assert cert is not None and cert["summary"]["verified_blocks"] == 4, f"Expected .loom_cert.json with 4 verified blocks, got {cert}"
print("[PASS] 1. Valid Loom Proof v2 + Ghost erasure + .loom_cert.json")

# 2. Proves BEFORE Declares must be rejected
BAD_ORDER = """Module BadOrder with Formal_Verification

Block Foo
Takes
    X : Signed_32
Produces Signed_32
Proves
    Given: X > 0
Declares
    Out : Signed_32 = 0
Implements
    Out = X
    Give Out
End Foo
"""
r2 = run_loomc(BAD_ORDER)
assert r2.returncode != 0 and "after Declares" in r2.stderr, f"Expected Proves ordering error:\n{r2.stderr}"
print("[PASS] 2. Proves before Declares rejected")

# 3. Undeclared Result in Guarantees must be rejected
UNDECLARED_RESULT = """Module NoMagicResult with Formal_Verification

Block Foo
Takes
    X : Signed_32
Produces Signed_32
Proves
    Given: X > 0
    Guarantees: Result > 0
Implements
    Give X
End Foo
"""
r3 = run_loomc(UNDECLARED_RESULT)
assert r3.returncode != 0, "Expected undeclared Result in Guarantees to be rejected"
print("[PASS] 3. Undeclared Result rejected")

# 4. try ... fallback with non-integer error type (String)
TRY_FALLBACK = """Module TryFallbackMod with Formal_Verification

Block Might_Fail
Takes
    X : Signed_32
Produces Signed_32 or String
Declares
    Out : Signed_32 = 0
Proves
    Guarantees: Out >= 0
Implements
    If X < 0
        Give "negative"
    End If
    Out = X
    Give Out
End Might_Fail

Block Caller
Takes
    X : Signed_32
Produces Signed_32
Declares
    Res : Signed_32 = 0
Proves
    Guarantees: Res >= 0
Implements
    Res = Try Might_Fail(X) Fallback 0
    Trust(Res >= 0)
    Give Res
End Caller
"""
r4 = run_loomc(TRY_FALLBACK)
assert r4.returncode == 0, f"Expected try ... fallback with String error to pass, got:\n{r4.stderr}"
print("[PASS] 4. try ... fallback with String error accepted")

# 5. Overflow counterexample rejection
BAD_OVERFLOW = """Module BadOverflow with Formal_Verification

Block Add_Unchecked
Takes
    A : Signed_32
    B : Signed_32
Produces Signed_32
Declares
    Out : Signed_32 = 0
Proves
    Guarantees: Out == A + B
Implements
    Out = A + B
    Give Out
End Add_Unchecked
"""
r5 = run_loomc(BAD_OVERFLOW)
assert r5.returncode != 0 and "[Loom Proof]" in r5.stderr and "counterexample:" in r5.stderr, f"Unexpected stderr:\n{r5.stderr}"
print("[PASS] 5. Overflow rejected with concrete Z3 counterexample")

# 6. 1-based Loop Index in 0 .. Length rejected at compile time
BAD_LOOP_BOUNDS = """Module BadLoopBounds

Block Main
Declares
    Num_Array : Unsigned_8 Array[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10}
    Length    : Unsigned_8 = 10
Implements
    Loop Index In 0 .. Length
        Print(Num_Array[Index])
    End Loop
End Main
"""
r6 = run_loomc(BAD_LOOP_BOUNDS)
assert r6.returncode != 0 and "1-based array indexing" in r6.stderr, f"Expected 0..Length compile error:\n{r6.stderr}"
print("[PASS] 6. 0..Length out-of-bounds loop caught at compile time")

print("ALL LOOM PROOF V2 TESTS PASSED!")
