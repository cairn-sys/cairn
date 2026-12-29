import CairnProblem.Damage.Definitions

namespace CairnProblem.Silence

/-!
# Silence

`repair.c` `answer`, lines 99–103, gives an image only when the server is
not lost and the index is inside the image. Every copy bad means no server
can give it. `may_drop` also refuses a committed index.
-/

/-- No server can give the record. -/
def noCopyToGive (bad total : Nat) : Prop :=
  bad = total ∧ 0 < total

end CairnProblem.Silence
