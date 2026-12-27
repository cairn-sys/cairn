Guarantees and limits
=====================

What you can rely on
--------------------

- **Order.** All servers apply the same commands in the same order.
- **Once.** A command is applied at most once, however often the client repeats it.
- **Kept.** A confirmed command is on the disks of a majority, and stays part of the log.
- **Reads.** A read that Cairn allows sees every command that was confirmed before it began.
- **One leader.** A term has at most one leader.

This holds with crashes, power cuts, lost, late and repeated messages, wrong clocks and failed syncs, in
any number. Too many of them make the cluster wait, not answer wrongly.

Damaged disks
-------------

After a restart, one stretch of up to :c:macro:`CAIRN_DAMAGE` bytes may read back changed, zeroed, or as
it was earlier. For each record, fewer than half of the disks may go bad this way or be lost, counted
over its whole life in the log. In a cluster of two, one may.

.. note::

   For about one heartbeat after the last write there is a gap. If more disks than that go bad in this
   time, nobody can tell the lost record from a write that a power cut interrupted, and it is dropped.
   After that a note on disk protects it.

A server without others syncs twice before it confirms a command. So it is slower than you may expect,
and waits if its only copy goes bad.

What Cairn does not do
----------------------

- It does not protect against servers that lie on purpose, or against forged messages.
- It does not find a wrong state at once, but at the next snapshot. Until then a wrong leader can give
  wrong answers. A program that must never do so can keep a sum of its answers in the state, and hold each
  answer back until :c:member:`cairn_view.agreed` has reached its position.
- It does not go on without a majority. If most members lost their disks, it stands still.
- A snapshot is one message. A state of many megabytes holds up what comes after it.
- It is not a database, a message broker or a file system.
