import CairnProblem.Basic

namespace CairnProblem.Session

/-!
# Session

`leader.c` `cairn_append`, lines 389–407, and `log.c` `apply`, lines 171–184.
`OPEN` is `CAIRN_OPEN_REQUESTS`. The slot is only the address. The test that
answers "already done" is equality of the request id.
-/

/-- The request is inside the open window and not larger than the maximum. -/
def isPossible (client clients firstOpen request size commandMax : Nat) : Bool :=
  decide (0 < client ∧ client ≤ clients ∧ 0 < firstOpen ∧
    firstOpen ≤ request ∧ request - firstOpen < openRequests ∧
    size ≤ commandMax)

/-- Line 400. A stored request answers with its stored position. -/
def repeatPosition (storedRequest request storedPosition : Nat) : Option Nat :=
  if storedRequest = request then some storedPosition else none

/-- `leader.c` line 389 and `log.c` line 171. -/
def slot (request : Nat) : Nat :=
  request % openRequests

/-- What `cairn_append` does before the leader, room, and membership checks. -/
inductive AppendStep
  | repeat (position : Nat)
  | lateCopy
  | decline
  | proceed
  deriving DecidableEq

/-- Lines 390–407. `callerOpen` is the client's `first_open`. `knownOpen` is the server's. -/
def appendStep (client clients callerOpen knownOpen request size commandMax
    storedRequest storedPosition : Nat) : AppendStep :=
  if !isPossible client clients callerOpen request size commandMax then
    .decline
  else if storedRequest = request then
    .repeat storedPosition
  else if request < knownOpen then
    .lateCopy
  else
    .proceed

/-- `log.c` lines 180–182. The position advances only for a new request still open. -/
def nextPosition (knownOpen storedRequest request position : Nat) : Nat :=
  if knownOpen ≤ request ∧ storedRequest ≠ request then position + 1 else position

/-- A retrieval query is specified only on the stored key. Outside it, the
answer may be anything (Kuszmaul et al., arXiv:2410.10002, the query display). -/
def specifiesValue (storedKey queryKey : Nat) : Prop :=
  storedKey = queryKey

/-- A filter false positive: the key is not stored, and the answer says present.
Members themselves always answer present (Kuszmaul and Walzer, STOC 2024). -/
def falsePositive (storedKey queryKey : Nat) (saysPresent : Bool) : Prop :=
  storedKey ≠ queryKey ∧ saysPresent = true

/-- `appendStep` with request equality replaced by a present bit. -/
def appendTrusting (possible late saysPresent : Bool) (position : Nat) : AppendStep :=
  if !possible then
    .decline
  else if saysPresent then
    .repeat position
  else if late then
    .lateCopy
  else
    .proceed

end CairnProblem.Session
