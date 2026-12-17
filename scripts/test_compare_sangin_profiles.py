import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from compare_sangin_profiles import compare


class ComparisonTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)

    def trial(self, name, changes=None):
        folder = self.root / name
        folder.mkdir()
        binary = folder / "benchmark.snapshot"
        binary.write_text("same referee")
        games = []
        ids = {"rapfi": 4, "alpha": 5, "niren": 6}
        for opponent in ids:
            for case in range(0, 18, 2):
                winner = (changes or {}).get((opponent, case), 0)
                plies = 225 if winner == 0 else (21 if winner == 1 else 22)
                games.append({"opponent": opponent, "case": case, "player": 1,
                              "winner": winner, "plies": plies, "error": "none",
                              "on_time": True, "exit_code": int(winner == 2)})
                point = case // 2
                line = (f"star_case={case} opponent={ids[opponent]} "
                        f"start={3+4*(point//3)},{3+4*(point%3)} lumen=black winner={winner} plies={plies} "
                        "lumen_max_ms=6000 opponent_max_ms=6000 termination=normal error=none\n")
                (folder / f"{opponent}_{case:02d}.log").write_text(line)
        manifest = {"opponents": list(ids), "candidate_color": "black", "requested_threads": 4,
                    "nominal_ms": 7000, "rule": "15x15 Renju",
                    "sha256": {str(binary): hashlib.sha256(binary.read_bytes()).hexdigest()}}
        (folder / "manifest.json").write_text(json.dumps(manifest))
        (folder / "summary.json").write_text(json.dumps({"complete": True, "games": games}))
        return folder

    def test_positive_net_gain_can_admit_without_unbeaten_requirement(self):
        left = self.trial("left")
        right = self.trial("right", {("rapfi", 0): 1, ("rapfi", 2): 1, ("alpha", 0): 2})
        result = compare(left, right)
        self.assertEqual(result["net_points"], 0.5)
        self.assertEqual(result["candidate_losses"], 1)
        self.assertTrue(result["eligible_by_user_score_criterion"])

    def test_equal_gain_and_cost_is_not_an_improvement(self):
        result = compare(self.trial("left"), self.trial("right", {("rapfi", 0): 1, ("alpha", 0): 2}))
        self.assertEqual(result["net_points"], 0)
        self.assertFalse(result["eligible_by_user_score_criterion"])

    def test_missing_game_cannot_promote(self):
        left, right = self.trial("left"), self.trial("right")
        path = right / "summary.json"
        data = json.loads(path.read_text())
        data["games"].pop()
        path.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            compare(left, right)

    def test_raw_clock_overrun_cannot_promote(self):
        left, right = self.trial("left"), self.trial("right", {("rapfi", 0): 1})
        path = right / "rapfi_00.log"
        path.write_text(path.read_text().replace("lumen_max_ms=6000", "lumen_max_ms=7001"))
        with self.assertRaises(ValueError):
            compare(left, right)

    def test_changed_referee_cannot_promote(self):
        left, right = self.trial("left"), self.trial("right")
        (right / "benchmark.snapshot").write_text("changed referee")
        with self.assertRaises(ValueError):
            compare(left, right)

    def test_mismatched_clock_cannot_promote(self):
        left, right = self.trial("left"), self.trial("right")
        path = right / "manifest.json"
        data = json.loads(path.read_text())
        data["nominal_ms"] = 10000
        path.write_text(json.dumps(data))
        with self.assertRaises(ValueError):
            compare(left, right)


if __name__ == "__main__":
    unittest.main()
