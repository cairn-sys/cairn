namespace CairnProblem.Clock

/-!
# Clock

`leader.c` `cairn_append`, lines 416–422, stores the command bytes in the
name. `now` is not one of those fields. The command at a position is the
log entry, and the log entry does not read the clock.
-/

/-- The command at `position` in `log`. `time` is not read. -/
def commandAt (time : Nat) (log : Nat → Nat) (position : Nat) : Nat :=
  let _ := time
  log position

end CairnProblem.Clock
