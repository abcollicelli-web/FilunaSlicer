#!/usr/bin/env python3
"""Strict A/B parity gate for the Snapmaker U1 native proof."""

def evaluate_parity_gate(vs_oem_a, vs_oem_b, exclude_object_define_match,
                         differences_exhaustively_classified,
                         differences_authorized):
    """Pass only when both OEM variants, object definitions, and review gates pass."""
    variant_a_identical = bool(vs_oem_a.get("identical", False))
    variant_b_identical = bool(vs_oem_b.get("identical", False))
    passed = (
        variant_a_identical
        and variant_b_identical
        and bool(exclude_object_define_match)
        and bool(differences_exhaustively_classified)
        and bool(differences_authorized)
    )
    return {
        "variant_A_identical": variant_a_identical,
        "variant_B_identical": variant_b_identical,
        "exclude_object_define_match": bool(exclude_object_define_match),
        "differences_exhaustively_classified": bool(differences_exhaustively_classified),
        "differences_authorized": bool(differences_authorized),
        "passed": passed,
    }
