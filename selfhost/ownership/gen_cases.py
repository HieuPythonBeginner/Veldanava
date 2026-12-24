"""Sinh các ca đối chiếu selfhost/ownership/cases/ (chạy lại nếu sửa bộ ca)."""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
HDR = """#Pre_Descent Primordial_Regalia
#Beginning_Eden
Sanction:
    revelation();
    unification;
    amplification;
    separation;
    bare_genesis();
    primordial_release();
    Sanc_invoke mk_ptr();
    Sanc_invoke pass_through();
    Sanc_invoke pick();
    Sanc_invoke consume();
    Sanc_invoke make();
    Sanc_invoke find();
    Sanc_invoke helper();
;
Genesis:
    establish;
    verdict;
    endure;
    deliverance;
    invoke;
    fate;
    fatebound;
    baseline;
    nextlaw;
    traverse;
;
invoke mk_ptr(n: origin_integer32) -> spatial_link_core_to origin_integer32:
    establish spatial_link_core_to origin_integer32 p = bare_genesis(n);
    deliverance p;
;
invoke pass_through(q: spatial_link_core_to origin_integer32) -> spatial_link_core_to origin_integer32:
    deliverance q;
;
invoke pick(c: origin_integer32, q: spatial_link_core_to origin_integer32) -> spatial_link_core_to origin_integer32:
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    verdict c == 1:
        primordial_release(p);
        deliverance q;
    ;
    primordial_release(p);
    deliverance q;
;
invoke consume(q: spatial_link_core_to origin_integer32):
    revelation(0);
;
"""
cases = {
"c01_break_leak": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    endure k < 3:
        establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
        verdict k == 1:
            absolute_severance;
        ;
        primordial_release(p);
        k = k + 1;
    ;
    deliverance 0;
;
""",
"c02_continue_leak": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    endure k < 3:
        k = k + 1;
        establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
        verdict k == 2:
            cycle_shift;
        ;
        primordial_release(p);
    ;
    deliverance 0;
;
""",
"c03_break_ok": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    endure k < 3:
        establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
        verdict k == 1:
            primordial_release(p);
            absolute_severance;
        ;
        primordial_release(p);
        k = k + 1;
    ;
    deliverance 0;
;
""",
"c04_traverse_ok": """
invoke main() -> origin_integer32:
    traverse i belong domain_span(3):
        establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
        primordial_release(p);
    ;
    deliverance 0;
;
""",
"c05_switch_default_ok": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 2;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    fate k:
        fatebound 1:
            primordial_release(p);
        ;
        baseline:
            primordial_release(p);
        ;
    ;
    deliverance 0;
;
""",
"c06_switch_missing_free": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 2;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    fate k:
        fatebound 1:
            primordial_release(p);
        ;
        baseline:
            revelation(3);
        ;
    ;
    deliverance 0;
;
""",
"c07_and_side_effect": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    establish origin_integer32 r = 0;
    verdict r == 1 conjunction primordial_release(p) == 0:
        revelation(1);
    ;
    primordial_release(p);
    deliverance 0;
;
""",
"c08_if_chain_free": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 3;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    verdict k == 1:
        primordial_release(p);
    ;
    nextlaw k == 2:
        primordial_release(p);
    ;
    otherwise:
        primordial_release(p);
    ;
    deliverance 0;
;
""",
"c09_if_chain_mismatch": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 3;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    verdict k == 1:
        primordial_release(p);
    ;
    nextlaw k == 2:
        revelation(2);
    ;
    otherwise:
        primordial_release(p);
    ;
    deliverance 0;
;
""",
"c10_discard_call": """
invoke main() -> origin_integer32:
    consume(mk_ptr(8));
    deliverance 0;
;
""",
"c11_return_owned_nested": """
invoke make(c: origin_integer32) -> spatial_link_core_to origin_integer32:
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    verdict c == 1:
        deliverance p;
    ;
    deliverance p;
;
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 q = make(1);
    primordial_release(q);
    deliverance 0;
;
""",
"c12_move_chain": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 a = mk_ptr(8);
    establish spatial_link_core_to origin_integer32 b = pass_through(a);
    primordial_release(b);
    deliverance 0;
;
""",
"c13_move_then_free_old": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 a = mk_ptr(8);
    establish spatial_link_core_to origin_integer32 b = mk_ptr(8);
    b = a;
    primordial_release(b);
    primordial_release(a);
    deliverance 0;
;
""",
"c14_reassign_after_free_ok": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 a = mk_ptr(8);
    primordial_release(a);
    a = mk_ptr(16);
    primordial_release(a);
    deliverance 0;
;
""",
"c15_while_realloc_ok": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    establish spatial_link_core_to origin_integer32 p = mk_ptr(8);
    endure k < 4:
        primordial_release(p);
        p = mk_ptr(8);
        k = k + 1;
    ;
    primordial_release(p);
    deliverance 0;
;
""",
"c16_nested_scope_leak": """
invoke main() -> origin_integer32:
    verdict 1 == 1:
        establish spatial_link_core_to origin_integer32 p = mk_ptr(8);
        revelation(p == 0);
    ;
    deliverance 0;
;
""",
"c17_param_borrow_ok": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 a = mk_ptr(8);
    establish spatial_link_core_to origin_integer32 b = pick(0, a);
    primordial_release(a);
    deliverance 0;
;
""",
"c18_return_in_loop_leak": """
invoke find(n: origin_integer32) -> origin_integer32:
    establish spatial_link_core_to origin_integer32 p = mk_ptr(8);
    endure n > 0:
        verdict n == 2:
            deliverance 7;
        ;
        n = n - 1;
    ;
    primordial_release(p);
    deliverance 0;
;
invoke main() -> origin_integer32:
    deliverance find(3);
;
""",
"c19_top_level_leak": """
establish origin_integer32 gk = 1;
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 p = mk_ptr(8);
    deliverance 0;
;
""",
"c20_helper_ok": """
invoke helper() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    primordial_release(p);
    deliverance 0;
;
invoke main() -> origin_integer32:
    deliverance helper();
;
""",
"c21_free_zero_ok": """
invoke main() -> origin_integer32:
    primordial_release(0);
    deliverance 0;
;
""",
"c22_raw_free_expr": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 p = mk_ptr(8);
    primordial_release(p + 1);
    deliverance 0;
;
""",
"c23_break_in_switch_in_loop_leak": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    endure k < 2:
        establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
        fate k:
            fatebound 0:
                absolute_severance;
            ;
            baseline:
                primordial_release(p);
            ;
        ;
        primordial_release(p);
        k = k + 1;
    ;
    deliverance 0;
;
""",
"c24_switch_break_ok": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 0;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    fate k:
        fatebound 0:
            primordial_release(p);
            absolute_severance;
        ;
        baseline:
            primordial_release(p);
        ;
    ;
    deliverance 0;
;
""",
"c25_double_free_branch": """
invoke main() -> origin_integer32:
    establish origin_integer32 k = 1;
    establish spatial_link_core_to origin_integer32 p = bare_genesis(8);
    verdict k == 1:
        primordial_release(p);
    ;
    primordial_release(p);
    deliverance 0;
;
""",
"c26_pass_owned_to_user_fn_borrow": """
invoke main() -> origin_integer32:
    establish spatial_link_core_to origin_integer32 a = mk_ptr(8);
    consume(a);
    primordial_release(a);
    deliverance 0;
;
""",
}
for name, body in cases.items():
    open(os.path.join(HERE, "cases", f"{name}.veldanava"), "w", encoding="utf-8").write(HDR + body)
print(len(cases), "cases")
