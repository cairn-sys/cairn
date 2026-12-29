import CairnProblem.Order.Definitions

namespace CairnProblem.Order

/-!
# Order

A log built by the position counter is exactly those positions.
-/

theorem positions_length (n : Nat) : (positions n).length = n := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp [positions, ih]

theorem positions_eq_range (n : Nat) :
    positions n = (List.range n).map (· + 1) := by
  induction n with
  | zero => rfl
  | succ n ih =>
    simp [positions, List.range_succ, ih]

/-- The committed positions are 1, 2, 3, … with no gap and no repeat. -/
theorem committed_commands_are_applied_once_in_order (n : Nat) :
    exactlyOnce (positions n) := by
  simp [exactlyOnce, positions_length]

end CairnProblem.Order
