import CairnProblem.Version.Definitions

namespace CairnProblem.Version

/-!
# Version

A proposed version is at most every peer's `knows`, and it is above the log.
-/

theorem minKnown_le_config (config : Nat) (peers : List Nat) :
    minKnown config peers ≤ config := by
  induction peers generalizing config
  case nil => simp [minKnown]
  case cons p ps ih =>
    simp [minKnown, List.foldl]
    exact Nat.le_trans (ih (min config p)) (Nat.min_le_left _ _)

theorem minKnown_le_peer (config : Nat) (peers : List Nat) (known : Nat)
    (h : known ∈ peers) : minKnown config peers ≤ known := by
  induction peers generalizing config
  case nil =>
    cases h
  case cons p ps ih =>
    cases h with
    | head =>
      simp [minKnown, List.foldl]
      exact Nat.le_trans (minKnown_le_config (min config known) ps)
        (Nat.min_le_right _ _)
    | tail _ hTail =>
      simp [minKnown, List.foldl]
      exact ih (min config p) hTail

theorem raise_is_known_by_every_peer
    (config log version : Nat) (peers : List Nat) (changeOk room : Bool)
    (h : proposeVersion config log peers changeOk room = some version) :
    log < version ∧ (∀ known ∈ peers, version ≤ known) := by
  unfold proposeVersion at h
  by_cases hlt : log < minKnown config peers
  · simp [hlt] at h
    by_cases hOk : changeOk = true
    · simp [hOk] at h
      by_cases hRoom : room = true
      · simp [hRoom] at h
        subst h
        refine ⟨hlt, ?_⟩
        intro known hk
        exact minKnown_le_peer config peers known hk
      · simp [hRoom] at h
    · simp [hOk] at h
  · simp [hlt] at h

end CairnProblem.Version
