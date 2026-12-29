import CairnProblem.Storage.Definitions

namespace CairnProblem.Storage

/-!
# Storage

A write that `fits` stays inside both ends. Past the command area, the
half-full test is true, which is the decline in `cairn_append`.
-/

theorem a_fit_stays_inside
    (namesEnd names bytesEnd half namesAdd bytesAdd : Nat)
    (h : fits namesEnd names bytesEnd half namesAdd bytesAdd = true) :
    namesEnd + namesAdd ≤ names ∧ bytesEnd + bytesAdd ≤ half := by
  simpa [fits] using h

theorem past_the_command_area_is_half_full
    (liveNames names live bytes commandsMax : Nat)
    (h : commandsMax < live + bytes) :
    halfFull liveNames names live bytes commandsMax = true := by
  have h2 : commandsMax < 2 * (live + bytes) := by omega
  simp [halfFull, h2]

end CairnProblem.Storage
