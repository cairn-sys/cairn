namespace CairnProblem.SoleMember

/-!
# Sole member

`repair.c` line 31, and `storage.c` lines 245–249. The only member drops
when `missing > proved`. `proved` is the index noted by the second sync.
-/

/-- Line 31. -/
def soleMayDrop (missing proved : Nat) : Bool :=
  decide (proved < missing)

end CairnProblem.SoleMember
