#!/usr/bin/env python3
"""Compare complete matched deployment trials; ordinary losses are valid results."""
import argparse
import hashlib
import json
from pathlib import Path
import re


def load_trial(folder):
    folder = Path(folder)
    manifest = json.loads((folder / "manifest.json").read_text())
    summary = json.loads((folder / "summary.json").read_text())
    opponents = manifest["opponents"]
    color = manifest.get("candidate_color", "both")
    cases = list(range(18)) if color == "both" else list(range(0 if color == "black" else 1, 18, 2))
    expected = {(name, case) for name in opponents for case in cases}
    games = summary["games"]
    keys = [(g["opponent"], g["case"]) for g in games]
    if not summary.get("complete") or len(keys) != len(set(keys)) or set(keys) != expected:
        raise ValueError("a full, unique matched trial is required")
    hashes = manifest["sha256"]
    snapshots = [(Path(p), h) for p, h in hashes.items() if Path(p).name == "benchmark.snapshot"]
    if len(snapshots) != 1:
        raise ValueError("missing frozen benchmark identity")
    for filename, checksum in hashes.items():
        path = Path(filename)
        if not path.is_file() or hashlib.sha256(path.read_bytes()).hexdigest() != checksum:
            raise ValueError(f"recorded input changed: {filename}")
    ids = {"rapfi": 4, "alpha": 5, "niren": 6}
    result = {}
    for game in games:
        name, case = game["opponent"], game["case"]
        player, winner = case % 2 + 1, game["winner"]
        if (game["player"] != player or winner not in (0, 1, 2)
                or game.get("error") != "none" or not game.get("on_time")
                or game["exit_code"] != (0 if winner in (0, player) else 1)
                or (winner == 0 and game["plies"] != 225)):
            raise ValueError("an invalid, unfinished or over-clock game cannot establish gain")
        log = (folder / f"{name}_{case:02d}.log").read_text()
        line = re.search(r"^star_case=.*$", log, re.MULTILINE)
        fields = dict(re.findall(r"(\w+)=([^ ]+)", line[0])) if line else {}
        point = case // 2
        required = {"star_case": str(case), "opponent": str(ids[name]),
                    "start": f"{3+4*(point//3)},{3+4*(point%3)}",
                    "lumen": "black" if player == 1 else "white", "winner": str(winner),
                    "plies": str(game["plies"]), "termination": "normal", "error": "none"}
        if any(fields.get(k) != v for k, v in required.items()):
            raise ValueError("raw log and saved result disagree")
        if max(int(fields.get(k, 10**9)) for k in ("lumen_max_ms", "opponent_max_ms")) > manifest["nominal_ms"]:
            raise ValueError("raw log exceeds the move clock")
        result[(name, case)] = 0.5 if winner == 0 else float(winner == player)
    return manifest, result, snapshots[0][1]


def compare(baseline, candidate):
    left, a, binary_a = load_trial(baseline)
    right, b, binary_b = load_trial(candidate)
    for key in ("opponents", "candidate_color", "requested_threads", "nominal_ms", "rule"):
        if left.get(key) != right.get(key):
            raise ValueError(f"unmatched trial setting: {key}")
    if a.keys() != b.keys() or binary_a != binary_b:
        raise ValueError("matching cases and the same referee build are required")
    changed = [{"opponent": k[0], "case": k[1], "baseline": a[k], "candidate": b[k],
                "delta": b[k] - a[k]} for k in sorted(a) if a[k] != b[k]]
    delta = sum(b.values()) - sum(a.values())
    return {"complete": True, "games_per_profile": len(a), "baseline_points": sum(a.values()),
            "candidate_points": sum(b.values()), "net_points": delta,
            "improved_starts": sum(b[k] > a[k] for k in a),
            "regressed_starts": sum(b[k] < a[k] for k in a),
            "baseline_losses": sum(v == 0 for v in a.values()),
            "candidate_losses": sum(v == 0 for v in b.values()),
            "eligible_by_user_score_criterion": delta > 0,
            "changed_starts": changed,
            "criterion": "win=1, draw=0.5; complete equal-clock matched trials; strictly positive net gain",
            "limitations": "One run per start, server timing only; no Elo or target-device guarantee."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--baseline", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    try:
        result = compare(args.baseline, args.candidate)
    except (ValueError, KeyError, OSError) as exc:
        parser.error(str(exc))
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + "\n")
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
