import CairnProblem.Basic

namespace CairnProblem.Version

/-!
# Version

`leader.c` `use_newer_version`, lines 340–351. The version written is the
minimum of `config.version` and every peer's `knows`. It is written only
when that minimum is above the log, `may_change` holds, and there is room.
-/

/-- The least version among the configuration and the peers. -/
def minKnown (config : Nat) (peers : List Nat) : Nat :=
  peers.foldl min config

/-- The version entry this leader would add, or nothing. -/
def proposeVersion (config log : Nat) (peers : List Nat) (changeOk room : Bool) :
    Option Nat :=
  let version := minKnown config peers
  if log < version && changeOk && room then some version else none

end CairnProblem.Version
