import CairnProblem.Basic

namespace CairnProblem.Membership

/-!
# Membership

`leader.c` `cairn_change` (436–454), `change_members` (221–236),
`cairn_lead_on` (368–369), `cairn_append` (409), and `cairn_transfer` (457–463).

A change of one server may be held. It is written only once `commit = last`.
A timeout clears a change that has not been written. It does not remove a
change that has been written. Two majorities of sets that differ by one
server meet. This is that guard and that counting fact. It is not a proof
about every execution, and it does not use joint consensus or a lease.
-/

/-- What `cairn_change` reads before it stores `changes_to`. -/
structure ChangeRequest where
  stopped : Bool
  isLeader : Bool
  handing : Bool
  changing : Bool
  members : Nat
  proposed : Nat
  versionAboveOne : Bool
  addedKnowsVersion : Bool

/-- `members == 0` or `popcount(members ^ current) != 1` refuses.
So does a hand-off or a change already held. Lines 442–444. -/
def acceptsShape (r : ChangeRequest) : Bool :=
  !r.stopped && r.isLeader && !r.handing && !r.changing &&
    decide (r.proposed ≠ 0 ∧ popcount (r.proposed ^^^ r.members) = 1)

/-- An added server on a version above 1 must already know that version.
Lines 446–449. That return does not store the change. -/
def waitsForVersion (r : ChangeRequest) : Bool :=
  decide ((r.proposed &&& (r.proposed ^^^ r.members)) ≠ 0) &&
    r.versionAboveOne && !r.addedKnowsVersion

/-- The request is stored in `changes_to`. -/
def storesChange (r : ChangeRequest) : Bool :=
  acceptsShape r && !waitsForVersion r

/-- `change_members` writes only when the whole log is committed and there is room.
Lines 227–234. -/
def logsMembership (changesTo commit last : Nat) (hasRoom : Bool) : Bool :=
  decide (changesTo ≠ 0) && decide (commit = last) && hasRoom

/-- After a successful write, `changes_to` is cleared. Line 235. -/
def changesAfterLog (changesTo commit last : Nat) (hasRoom : Bool) : Nat :=
  if logsMembership changesTo commit last hasRoom then 0 else changesTo

/-- `now >= changes_until` clears a change that is still only pending. Lines 368–369. -/
def changesAfterTick (now deadline changesTo : Nat) : Nat :=
  if deadline ≤ now then 0 else changesTo

/-- A pending value, then either the timeout or the commit check. -/
inductive MemberSlot
  | idle
  | held (proposed : Nat)
  | logged (proposed : Nat)
  deriving DecidableEq

/-- The two updates that move a pending change. Timeout does not touch `logged`. -/
inductive MemberEvent
  | tick (now deadline : Nat)
  | commitCheck (commit last : Nat) (hasRoom : Bool)

/-- One update of the pending slot. -/
def step (slot : MemberSlot) : MemberEvent → MemberSlot
  | .tick now deadline =>
    match slot with
    | .held _ => if deadline ≤ now then .idle else slot
    | other => other
  | .commitCheck commit last room =>
    match slot with
    | .held proposed =>
      if logsMembership proposed commit last room then .logged proposed else slot
    | other => other

/-- Line 409. A hand-off or a pending change answers `CAIRN_TRY_OTHER`. -/
def declinesAppend (possible leader handing : Bool) (changesTo : Nat) : Bool :=
  !possible || !leader || handing || decide (changesTo ≠ 0)

/-- Lines 459–460. A transfer starts only when no change is pending. -/
def acceptsTransfer (stopped leader handing isPeer : Bool)
    (changesTo server servers : Nat) : Bool :=
  !stopped && leader && !handing && decide (server < servers) && isPeer &&
    decide (changesTo = 0)

/-- `advance`, lines 249–253. An index is committed only in the current term,
and only once the latest membership entry is durable. -/
def commitsIndex (index commit termAtIndex term durable membersIndex : Nat) : Bool :=
  decide (commit < index) && decide (termAtIndex = term) &&
    decide (membersIndex ≤ durable)

/-- `cairn_read`, lines 167–171. A read waits for an entry of this term. -/
def servesRead (isLeader : Bool) (client commitTerm term : Nat) (hasRoom : Bool) : Bool :=
  isLeader && decide (client ≠ 0) && decide (commitTerm = term) && hasRoom

/-- The servers counted for this configuration. `election.c` lines 4–6. -/
def votesIn (votes config : Nat) : Nat :=
  votes &&& config

/-- The two counted sets share a server. -/
def setsMeet (a b : Nat) : Prop :=
  a &&& b ≠ 0

end CairnProblem.Membership
