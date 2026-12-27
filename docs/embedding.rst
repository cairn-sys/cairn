Writing a server
================

Cairn has no thread, no socket, no file and no clock. Your program, the *host*, has them. It tells
Cairn what happened, and Cairn calls back to say what to do.

.. code-block:: text

   your program                            Cairn
   ------------                            -----
   time passed             cairn_tick      ->
   a message came          cairn_receive   ->
   a sync is over          cairn_synced    ->
   a client asks           cairn_append    ->
                                           <-  send, write, sync, read
                                           <-  apply, save, load, answer

This has a reason: the same calls in the same order always give the same result. So a whole cluster
can run in one test, and every failure can be repeated.

The code on this page is from ``examples/counter.c``.

Rules for all calls
-------------------

- Call the functions of one replica from one thread at a time.
- A callback must not call Cairn. Put the work in a queue and do it after the call returns.
- The bytes that a callback gets are only valid until it returns.
- Cairn never waits. No call blocks, unless your callbacks do.

Opening a server
----------------

.. literalinclude:: ../examples/counter.c
   :start-after: /* [open] */
   :end-before: /* [end] */

Members are numbered from 0 to 31, and :c:member:`cairn_config.members` has one bit for each. All
servers start with the same set.

The three limits, ``command_max``, ``state_max`` and ``clients``, must be the same on every server.
:c:macro:`CAIRN_STORAGE_MIN` gives the least storage for them. More storage makes snapshots rarer.
Cairn takes all its memory in :c:func:`cairn_open`, about as much as the storage is large, and none
later.

.. important::

   ``is_new`` decides between a server that never ran and one that **lost its disk**. Set it only when
   an operator starts a server for the first time, until the first sync has succeeded. If the file is
   missing and nobody said that the server is new, leave it at zero. Then the others replace it
   safely. A server that wrongly says that it is new may help to undo what was confirmed.

Storage
-------

.. literalinclude:: ../examples/counter.c
   :start-after: /* [io] */
   :end-before: /* [end] */

Storage is one range of bytes of a fixed size: a file or a raw device.

- A write counts only once a later sync has succeeded. Until then a power cut may lose any part of it.
- Answer each sync with :c:func:`cairn_synced`, in the order of the calls. Report a failed one as
  failed. Never repeat ``fsync`` until it succeeds: after a failure the system may have dropped the
  data, and the next call would succeed without writing it.
- After a failed sync Cairn calls ``stop``. Close the replica and open it again, or replace the disk.
- Create the file at its full size, and sync its directory, before the first start. Otherwise a power
  cut can make the file disappear.
- On macOS ``fsync`` does not empty the cache of the drive. Use ``fcntl(fd, F_FULLFSYNC)`` there.

The sync may run in another thread. Cairn keeps working meanwhile, and asks for the next sync only
when the last one was answered.

Network
-------

The network may lose, delay, repeat and reorder messages, and even damage them. So UDP would do,
except that a message can be as large as :c:macro:`CAIRN_MESSAGE_MAX`. TCP is the simplest choice: one
connection for each pair of servers, and a length before each message. When a connection breaks, drop
what is waiting and connect again. Cairn sends again what is needed.

Pass the number of the sender to :c:func:`cairn_receive`. It must be the real one: messages are checked
for damage, not for forgery. Encrypt and authenticate the connections, for example with TLS.

The state
---------

.. literalinclude:: ../examples/counter.c
   :start-after: /* [state] */
   :end-before: /* [end] */

``apply`` gets each confirmed command once, in order. It must do the same on every server. So it must
not look at the clock, at random numbers, at memory addresses, or at the order of a hash table. If a
command needs the time, let the client put it in.

``save`` writes the whole state as bytes, and ``load`` replaces it. Servers that applied the same
commands must save **the same bytes**, because Cairn compares them. Clear padding, and write maps in a
sorted order.

Random numbers
--------------

.. literalinclude:: ../examples/counter.c
   :start-after: /* [random] */
   :end-before: /* [end] */

They must differ between servers and between starts, so take them from the system. They spread out
elections, and tell a replaced disk from the old one.

The loop
--------

.. literalinclude:: ../examples/counter.c
   :start-after: /* [loop] */
   :end-before: /* [end] */

Call :c:func:`cairn_tick` every few milliseconds, with a clock that never goes back, such as
``CLOCK_MONOTONIC``. ``election_timeout`` and ``heartbeat_interval`` are in the unit of that clock.

A good start for servers in one building is a heartbeat every 50 ms and an election timeout of 300 ms.
The timeout has to be several times as long as a message and a sync take together. If it is too short,
servers replace a leader that is only slow.
