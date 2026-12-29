import CairnProblem.Basic

namespace CairnProblem.Damage

/-!
# Damage

`repair.c` `may_drop`, lines 17–39. `memberCount` is `popcount(members)`.
A committed index (`missing ≤ commit`) returns false before any drop.
-/

/-- The numbers `may_drop` reads. -/
structure DropAsk where
  memberCount : Nat := 0
  bad : Nat := 0
  silent : Nat := 0
  lost : Nat := 0
  provedCount : Nat := 0
  decided : Bool := false
  missing : Nat := 0
  commit : Nat := 0
  membersIsSelf : Bool := false
  laterMemberChange : Bool := false
  provedIndex : Nat := 0

/-- A copy that is not bad. `repair.c` gives an entry only from one. -/
def hasGoodCopy (bad total : Nat) : Prop :=
  bad < total

/-- `repair.c` line 10. -/
def minority (memberCount : Nat) : Nat :=
  (memberCount - 1) / 2

/-- `repair.c` line 24. At most four members, one fault is allowed. -/
def faultsOf (memberCount : Nat) : Nat :=
  if memberCount > 4 then minority memberCount else 1

/-- `repair.c` lines 26–39, as a `Bool`. -/
def mayDrop (a : DropAsk) : Bool :=
  if a.decided || a.missing ≤ a.commit || a.laterMemberChange then
    false
  else if a.membersIsSelf then
    decide (a.provedIndex < a.missing)
  else if a.provedCount > 1 && a.provedCount > minority a.memberCount then
    false
  else
    let faults := faultsOf a.memberCount
    let faults := faults - (if a.lost < faults then a.lost else faults)
    let badPart := if a.bad < faults then a.bad else faults
    decide (2 * (a.silent + badPart) ≤ a.memberCount)

end CairnProblem.Damage
