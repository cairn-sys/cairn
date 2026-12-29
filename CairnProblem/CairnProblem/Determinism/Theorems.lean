import CairnProblem.Determinism.Definitions

namespace CairnProblem.Determinism

/-!
# Determinism

Equal event lists give equal answers, because both sides are the same fold.
-/

theorem replica_matches_the_spec (events : List Event) :
    implementation events = spec events := by
  rfl

end CairnProblem.Determinism
