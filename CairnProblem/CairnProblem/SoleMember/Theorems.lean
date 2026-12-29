import CairnProblem.SoleMember.Definitions

namespace CairnProblem.SoleMember

/-!
# Sole member

A drop happens only when the proved index is still behind the missing one.
That is the absent second note.
-/

theorem drops_only_without_the_note
    (missing proved : Nat) (h : soleMayDrop missing proved = true) :
    proved < missing := by
  simpa [soleMayDrop] using h

end CairnProblem.SoleMember
