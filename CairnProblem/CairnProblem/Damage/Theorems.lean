import CairnProblem.Damage.Definitions

namespace CairnProblem.Damage

/-!
# Damage

Line 26 returns false when the missing index is already committed.
That is the drop side of "fewer than half may be bad": a committed
index is not dropped by this function.
-/

theorem not_dropped_while_the_index_is_committed
    (a : DropAsk) (h : a.missing ≤ a.commit) :
    mayDrop a = false := by
  simp [mayDrop, h]

theorem a_short_bad_count_has_a_good_copy
    (bad total : Nat) (h : fewerThanHalf bad total) :
    hasGoodCopy bad total := by
  unfold hasGoodCopy fewerThanHalf at *
  omega

end CairnProblem.Damage
