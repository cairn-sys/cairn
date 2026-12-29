namespace CairnProblem.Storage

/-!
# Storage

`storage.c` `cairn_storage_room`, lines 181–186, the check before a switch.
`cairn_append`, lines 424–427, declines when that room is missing or the
live half is already over half full.
-/

/-- The first check in `cairn_storage_room`. -/
def fits (namesEnd names bytesEnd half namesAdd bytesAdd : Nat) : Bool :=
  decide (namesEnd + namesAdd ≤ names ∧ bytesEnd + bytesAdd ≤ half)

/-- Line 198. -/
def halfFull (liveNames names live bytes commandsMax : Nat) : Bool :=
  decide (2 * (liveNames + 1) > names ∨ 2 * (live + bytes) > commandsMax)

end CairnProblem.Storage
