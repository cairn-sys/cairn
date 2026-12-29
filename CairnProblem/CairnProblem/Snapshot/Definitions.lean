import CairnProblem.Basic

namespace CairnProblem.Snapshot

/-!
# Snapshot

`snapshot.c` `cairn_compare_snapshots`, lines 72–80.
The log is replaced only when the agreed index is the taken index,
the digests match, and the storage can switch. A different digest stops.
-/

/-- What the compare does with one taken snapshot. -/
inductive Decision
  | keep
  | stop
  | replace
  deriving DecidableEq

/-- Lines 72–80. -/
def decide (hasTaken : Bool) (agreed taken agreedDigest takenDigest : Nat)
    (canSwitch : Bool) : Decision :=
  if !hasTaken || agreed != taken then
    .keep
  else if agreedDigest != takenDigest then
    .stop
  else if canSwitch then
    .replace
  else
    .keep

end CairnProblem.Snapshot
