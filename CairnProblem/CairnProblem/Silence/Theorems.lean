import CairnProblem.Silence.Definitions

namespace CairnProblem.Silence

/-!
# Silence

Every copy bad, and the index already committed: nothing is dropped,
and nothing can be given.
-/

theorem every_bad_copy_of_a_committed_index_is_not_dropped
    (a : Damage.DropAsk) (h : a.missing ≤ a.commit) :
    Damage.mayDrop a = false := by
  simp [Damage.mayDrop, h]

theorem every_bad_copy_cannot_be_given
    (bad total : Nat) (h : noCopyToGive bad total) :
    ¬ Damage.hasGoodCopy bad total := by
  unfold noCopyToGive Damage.hasGoodCopy at *
  omega

end CairnProblem.Silence
