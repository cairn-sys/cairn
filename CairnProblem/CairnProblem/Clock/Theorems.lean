import CairnProblem.Clock.Definitions

namespace CairnProblem.Clock

/-!
# Clock

Two readings of the clock name the same command at the same position.
-/

theorem a_wrong_clock_does_not_change_a_committed_command
    (time₁ time₂ position : Nat) (log : Nat → Nat) :
    commandAt time₁ log position = commandAt time₂ log position := by
  rfl

end CairnProblem.Clock
