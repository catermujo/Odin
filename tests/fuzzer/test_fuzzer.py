from __future__ import annotations

import tempfile
import unittest
from pathlib import Path

from tests.fuzzer.features import generate_program
from tests.fuzzer.model import Expected, Feature, Scope
from tests.fuzzer.mutate import collect_corpus, generate_mutated_program
from tests.fuzzer.runner import Outcome, evaluate_program, shrink_source

ODIN_ROOT = Path(__file__).resolve().parents[2]
COMPILER = ODIN_ROOT / "odin"


class FuzzerEndToEndTest(unittest.TestCase):
    def _eval(
        self,
        prog,
        *,
        backend: str = "llvm",
        diff_backend: bool = False,
        diff_opt: bool = True,
        diff_cache: bool = False,
        diff_matrix: bool = False,
        diff_cache_inval: bool = False,
    ):
        with tempfile.TemporaryDirectory(prefix="odin-fuzz-test-") as tmp:
            return evaluate_program(
                COMPILER,
                prog,
                Path(tmp),
                timeout=20.0,
                backend=backend,
                diff_backend=diff_backend,
                diff_opt=diff_opt,
                diff_cache=diff_cache,
                diff_matrix=diff_matrix,
                diff_cache_inval=diff_cache_inval,
            )

    def test_individual_features_valid(self) -> None:
        cases = (
            Feature.CORE,
            Feature.CORE | Feature.LAMBDA,
            Feature.CORE | Feature.WITH,
            Feature.CORE | Feature.NO_COPY,
            Feature.CORE | Feature.ESCAPE,
            Feature.CORE | Feature.GUARDED_BY,
            Feature.CORE | Feature.DOWNCAST,
            Feature.CORE | Feature.OPTIONAL_OK,
            Feature.CORE | Feature.SOA,
            Feature.CORE | Feature.PARAPOLY,
            Feature.CORE | Feature.WHEN_TAGS,
            Feature.CORE | Feature.BIT_FIELD,
            Feature.CORE | Feature.OR_RETURN,
            Feature.CORE | Feature.UNION_SWITCH,
            Feature.CORE | Feature.USING_DISTINCT,
            Feature.CORE | Feature.PROC_GROUP,
            Feature.CORE | Feature.DEFER_CF,
            Feature.CORE | Feature.WHERE_SIMD,
            Feature.CORE | Feature.ARRAY_PROG,
            Feature.CORE | Feature.MATRIX_OPS,
            Feature.CORE | Feature.OPT_BCE_SIMD,
            Feature.CORE | Feature.EXOTIC_ABI,
            Feature.CORE | Feature.ITER_ALLOCA,
        )
        for feat in cases:
            for seed in (1, 2, 3):
                with self.subTest(features=feat, seed=seed):
                    prog = generate_program(seed=seed, features=feat, sabotage=False)
                    res = self._eval(prog, diff_opt=True)
                    self.assertEqual(
                        res.outcome,
                        Outcome.PASS,
                        msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                    )

    def test_combined_all_features_valid(self) -> None:
        for seed in range(1, 11):
            with self.subTest(seed=seed):
                prog = generate_program(seed=seed, features=Feature.ALL, sabotage=False)
                res = self._eval(prog, diff_opt=True)
                self.assertEqual(
                    res.outcome,
                    Outcome.PASS,
                    msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                )

    def test_soa_with_parapoly_or_return_combo(self) -> None:
        feats = (
            Feature.CORE
            | Feature.SOA
            | Feature.WITH
            | Feature.PARAPOLY
            | Feature.OR_RETURN
        )
        for seed in range(1, 6):
            with self.subTest(seed=seed):
                prog = generate_program(seed=seed, features=feats, sabotage=False)
                res = self._eval(prog, diff_opt=True)
                self.assertEqual(
                    res.outcome,
                    Outcome.PASS,
                    msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                )

    def test_sabotage_diagnostics(self) -> None:
        for feat in (
            Feature.WITH,
            Feature.NO_COPY,
            Feature.ESCAPE,
            Feature.GUARDED_BY,
            Feature.DOWNCAST,
            Feature.OPTIONAL_OK,
            Feature.SOA,
            Feature.PARAPOLY,
            Feature.WHEN_TAGS,
            Feature.BIT_FIELD,
            Feature.OR_RETURN,
            Feature.UNION_SWITCH,
            Feature.USING_DISTINCT,
            Feature.PROC_GROUP,
            Feature.DEFER_CF,
            Feature.WHERE_SIMD,
            Feature.ARRAY_PROG,
            Feature.MATRIX_OPS,
            Feature.OPT_BCE_SIMD,
            Feature.EXOTIC_ABI,
            Feature.ITER_ALLOCA,
        ):
            for seed in range(1, 5):
                with self.subTest(feature=feat, seed=seed):
                    prog = generate_program(seed=seed, features=Feature.CORE | feat, sabotage=True)
                    self.assertIn(
                        prog.expected,
                        (Expected.ERROR, Expected.WARNING, Expected.RUNTIME_TRAP),
                    )
                    res = self._eval(prog, diff_opt=False)
                    self.assertEqual(
                        res.outcome,
                        Outcome.PASS,
                        msg=f"sabotage={prog.sabotage_kind} {res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                    )

    def test_lambda_preserves_active_locks_no_deadlock(self) -> None:
        outer = Scope().child(in_locked_region=True, add_lock=("_rw.mu", "exclusive"))
        inner = outer.child(in_lambda=True)
        self.assertIsNone(inner.is_lock_held("_rw.mu"))
        self.assertEqual(inner.is_lock_active("_rw.mu"), "exclusive")

        prog = generate_program(
            seed=123,
            features=(
                Feature.CORE
                | Feature.LAMBDA
                | Feature.WITH
                | Feature.GUARDED_BY
                | Feature.WHEN_TAGS
            ),
            sabotage=False,
        )
        res = self._eval(prog, diff_opt=True)
        self.assertEqual(
            res.outcome,
            Outcome.PASS,
            msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
        )

    def test_no_copy_lambda_capture_sabotage(self) -> None:
        saw_lambda_by_val = False
        for seed in range(1, 40):
            prog = generate_program(
                seed=seed,
                features=Feature.CORE | Feature.LAMBDA | Feature.NO_COPY,
                sabotage=True,
            )
            if prog.sabotage_kind == "no_copy:lambda_by_val":
                saw_lambda_by_val = True
                res = self._eval(prog, diff_opt=False)
                self.assertEqual(
                    res.outcome,
                    Outcome.PASS,
                    msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                )
                break
        self.assertTrue(saw_lambda_by_val)

    def test_diff_matrix_all_features(self) -> None:
        prog = generate_program(seed=7, features=Feature.ALL, sabotage=False)
        res = self._eval(prog, diff_opt=True, diff_matrix=True)
        self.assertEqual(
            res.outcome,
            Outcome.PASS,
            msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
        )

    def test_diff_cache_invalidation(self) -> None:
        single = generate_program(seed=3, features=Feature.CORE | Feature.LAMBDA, sabotage=False)
        res_single = self._eval(single, diff_opt=False, diff_cache=True, diff_cache_inval=True)
        self.assertEqual(
            res_single.outcome,
            Outcome.PASS,
            msg=f"{res_single.detail}\n---stderr---\n{res_single.stderr}",
        )
        multi = generate_program(seed=4, features=Feature.CORE | Feature.WHEN_TAGS, sabotage=False)
        res_multi = self._eval(multi, diff_opt=False, diff_cache=True, diff_cache_inval=True)
        self.assertEqual(
            res_multi.outcome,
            Outcome.PASS,
            msg=f"{res_multi.detail}\n---stderr---\n{res_multi.stderr}",
        )

    def test_corpus_mutator_smoke(self) -> None:
        corpus = collect_corpus(ODIN_ROOT)
        self.assertGreater(len(corpus), 200)
        for seed in range(100, 105):
            with self.subTest(seed=seed):
                prog = generate_mutated_program(seed, corpus)
                res = self._eval(prog, diff_opt=False)
                self.assertIn(
                    res.outcome,
                    (Outcome.PASS, Outcome.COMPILER_CRASH, Outcome.COMPILER_TIMEOUT),
                )

    def test_cranelift_smoke_diff_backend(self) -> None:
        prog = generate_program(seed=1, features=Feature.CORE, sabotage=False)
        res = self._eval(prog, backend="cranelift", diff_backend=True, diff_opt=True)
        self.assertEqual(
            res.outcome,
            Outcome.PASS,
            msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
        )

    def test_new_mixins_valid_and_sabotage(self) -> None:
        for feat in (Feature.OPT_BCE_SIMD, Feature.EXOTIC_ABI, Feature.ITER_ALLOCA):
            for seed in range(1, 9):
                with self.subTest(feature=feat, seed=seed, sabotage=False):
                    prog = generate_program(seed=seed, features=Feature.CORE | feat, sabotage=False)
                    res = self._eval(prog, diff_opt=True)
                    self.assertEqual(
                        res.outcome,
                        Outcome.PASS,
                        msg=f"{res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                    )
            for seed in range(1, 9):
                with self.subTest(feature=feat, seed=seed, sabotage=True):
                    prog = generate_program(seed=seed, features=Feature.CORE | feat, sabotage=True)
                    self.assertEqual(prog.expected, Expected.ERROR)
                    res = self._eval(prog, diff_opt=False)
                    self.assertEqual(
                        res.outcome,
                        Outcome.PASS,
                        msg=f"sabotage={prog.sabotage_kind} {res.detail}\n---stderr---\n{res.stderr}\n---src---\n{prog.render()}",
                    )

    def test_shrink_source_reduces_synthetic_failure(self) -> None:
        lines = ["package main", ""]
        for i in range(36):
            lines.append(f"dummy_{i} :: proc() {{ _ = {i} }}")
        lines.append("BOOM_MARKER :: true")
        lines.append("main :: proc() {}")
        src = "\n".join(lines) + "\n"
        shrunk = shrink_source(src, lambda s: "BOOM_MARKER" in s)
        self.assertIn("BOOM_MARKER", shrunk)
        self.assertLessEqual(len(shrunk.splitlines()), 6)


if __name__ == "__main__":
    unittest.main()
