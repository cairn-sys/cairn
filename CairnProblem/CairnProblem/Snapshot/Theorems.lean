import CairnProblem.Snapshot.Definitions

namespace CairnProblem.Snapshot

/-!
# Snapshot

`isMajority` is the strict-majority test. Three servers need two.
The compare replaces the log only when the digests are the agreed one.
-/

theorem isMajority_iff (servers members : Nat) :
    isMajority servers members = true ↔
      strictMajority (popcount (Nat.land servers members)) (popcount members) := by
  simp [isMajority, strictMajority]

/-- One server out of three (`members = 7`, `servers = 1`) is not a majority. -/
theorem one_of_three_is_not_a_majority : isMajority 1 7 = false := by
  native_decide

/-- Two servers out of three (`servers = 3`) are a majority. -/
theorem two_of_three_is_a_majority : isMajority 3 7 = true := by
  native_decide

theorem replaces_the_log_only_after_the_same_digest
    (agreed taken digest : Nat) (canSwitch : Bool)
    (h : decide true agreed taken digest digest canSwitch = .replace) :
    agreed = taken ∧ canSwitch = true := by
  unfold decide at h
  by_cases hEq : agreed = taken
  · subst hEq
    cases canSwitch with
    | false => simp at h
    | true => exact ⟨rfl, rfl⟩
  · simp [hEq] at h

theorem a_different_snapshot_stops_the_server
    (taken agreedDigest takenDigest : Nat)
    (h : agreedDigest ≠ takenDigest) :
    decide true taken taken agreedDigest takenDigest true = .stop := by
  simp [decide, h]

theorem a_stopped_server_does_not_replace
    (taken agreedDigest takenDigest : Nat)
    (h : agreedDigest ≠ takenDigest) :
    decide true taken taken agreedDigest takenDigest true ≠ .replace := by
  rw [a_different_snapshot_stops_the_server _ _ _ h]
  decide

end CairnProblem.Snapshot
