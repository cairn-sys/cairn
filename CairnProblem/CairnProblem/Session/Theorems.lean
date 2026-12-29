import CairnProblem.Session.Definitions

namespace CairnProblem.Session

/-!
# Session

A repeat names the stored position. A command over the limit is not possible.
A request below `firstOpen` is outside the window. Inside one window each slot
is used once. One window later the slot is reused, the new request is outside
the stored key, and the leader proceeds. A present bit for that new request
repeats the old position. The space lower bounds are not proved here.
-/

theorem a_repeat_names_the_same_position
    (storedRequest storedPosition : Nat) :
    repeatPosition storedRequest storedRequest storedPosition = some storedPosition := by
  simp [repeatPosition]

theorem a_command_over_the_limit_is_declined
    (client clients firstOpen request size commandMax : Nat)
    (h : commandMax < size) :
    isPossible client clients firstOpen request size commandMax = false := by
  simp [isPossible, h, Nat.not_le_of_gt]

theorem below_first_open_is_outside_the_window
    (firstOpen request : Nat) (h : request < firstOpen) :
    ¬ (firstOpen ≤ request ∧ request - firstOpen < openRequests) := by
  omega

/-- `0 < openRequests`, so `request` and `request + openRequests` differ. -/
theorem open_window_is_positive : 0 < openRequests := by
  decide

/-- The next window reuses the slot and is a different request. -/
theorem the_next_window_reuses_the_slot (request : Nat) :
    slot request = slot (request + openRequests) ∧ request ≠ request + openRequests := by
  constructor
  · simp [slot, Nat.add_mod_right]
  · exact Nat.ne_of_lt (Nat.lt_add_of_pos_right open_window_is_positive)

theorem a_shared_slot_does_not_answer_done (request position : Nat) :
    repeatPosition request (request + openRequests) position = none := by
  have hne := (the_next_window_reuses_the_slot request).2
  simp only [repeatPosition]
  rw [ite_eq_right hne]

theorem a_shared_slot_still_advances (knownOpen request position : Nat)
    (h : knownOpen ≤ request + openRequests) :
    nextPosition knownOpen request (request + openRequests) position = position + 1 := by
  have hne := (the_next_window_reuses_the_slot request).2
  simp only [nextPosition]
  rw [ite_eq_left ⟨h, hne⟩]

theorem a_repeat_does_not_advance (knownOpen request position : Nat) :
    nextPosition knownOpen request request position = position := by
  simp [nextPosition]

/-- Equality in the caller's window answers with the stored position. -/
theorem an_equal_request_repeats (callerOpen request size commandMax position : Nat)
    (h : isPossible 1 1 callerOpen request size commandMax = true) :
    appendStep 1 1 callerOpen callerOpen request size commandMax request position =
      .repeat position := by
  simp [appendStep, h]

/-- A request one window later shares the slot and is still appended. -/
theorem a_later_request_in_the_same_slot_proceeds
    (request commandMax position : Nat) (hSize : 1 ≤ commandMax) :
    appendStep 1 1 (request + 1) (request + 1) (request + openRequests) 1 commandMax
        request position =
      .proceed := by
  have hne := (the_next_window_reuses_the_slot request).2
  have hPossible :
      isPossible 1 1 (request + 1) (request + openRequests) 1 commandMax = true := by
    simp [isPossible, openRequests, hSize]
  have hNotLate : ¬ (request + openRequests < request + 1) := by
    omega
  simp only [appendStep, hPossible, Bool.not_true]
  rw [ite_eq_right (by decide : ¬ (false = true))]
  rw [ite_eq_right hne, ite_eq_right hNotLate]

/-- Sixteen consecutive request ids use sixteen different slots. -/
theorem one_window_uses_each_slot_once
    (firstOpen request1 request2 : Nat)
    (h1 : firstOpen ≤ request1 ∧ request1 - firstOpen < openRequests)
    (h2 : firstOpen ≤ request2 ∧ request2 - firstOpen < openRequests)
    (hSlot : slot request1 = slot request2) :
    request1 = request2 := by
  have hmod : request1 % openRequests = request2 % openRequests := by
    simpa [slot] using hSlot
  have hspan1 : request1 < firstOpen + openRequests := by omega
  have hspan2 : request2 < firstOpen + openRequests := by omega
  rcases Nat.le_total request1 request2 with hle | hle
  · have hdiff : request2 - request1 < openRequests := by omega
    have hz : (request2 - request1) % openRequests = request2 - request1 :=
      Nat.mod_eq_of_lt hdiff
    have hzero : (request2 - request1) % openRequests = 0 :=
      Nat.sub_mod_eq_zero_of_mod_eq hmod.symm
    have : request2 - request1 = 0 := by rw [← hz, hzero]
    omega
  · have hdiff : request1 - request2 < openRequests := by omega
    have hz : (request1 - request2) % openRequests = request1 - request2 :=
      Nat.mod_eq_of_lt hdiff
    have hzero : (request1 - request2) % openRequests = 0 :=
      Nat.sub_mod_eq_zero_of_mod_eq hmod
    have : request1 - request2 = 0 := by rw [← hz, hzero]
    omega

/-- The request one window later is not the stored key, and the leader proceeds. -/
theorem a_later_request_is_outside_the_stored_key
    (request commandMax position : Nat) (hSize : 1 ≤ commandMax) :
    ¬ specifiesValue request (request + openRequests) ∧
      appendStep 1 1 (request + 1) (request + 1) (request + openRequests) 1 commandMax
        request position =
        .proceed := by
  exact ⟨(the_next_window_reuses_the_slot request).2,
    a_later_request_in_the_same_slot_proceeds request commandMax position hSize⟩

/-- A present bit for a different request answers with the stored position. -/
theorem a_false_positive_names_the_stored_position
    (stored query position : Nat) (h : falsePositive stored query true) :
    stored ≠ query ∧ appendTrusting true false true position = .repeat position := by
  exact ⟨h.1, by simp [appendTrusting]⟩

end CairnProblem.Session
