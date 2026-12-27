Running a cluster
=================

How many servers
----------------

.. list-table::
   :header-rows: 1

   * - Members
     - Needed to go on
     - May fail
   * - 3
     - 2
     - 1
   * - 5
     - 3
     - 2
   * - 7
     - 4
     - 3

An even number adds a server to pay for, but no failure that it survives. One server alone works, and
has nobody to repair it.

What to watch
-------------

:c:func:`cairn_look` returns a :c:struct:`cairn_view`:

- ``damaged`` above zero for long means that a server cannot be repaired. The others are down, or their
  copies are bad too.
- ``term`` that keeps growing means that servers keep losing their leader. The network is too slow for
  the election timeout.
- ``agreed`` that stands still means that no snapshot is agreed on. Then the storage fills up, and in
  the end commands are declined.

A damaged disk
--------------

Nothing to do. Cairn finds unreadable records when a server starts, and gets them from the others.
Until then the server does not lead. If one disk does this often, replace it.

If **every** copy of a confirmed record is bad, the servers wait and answer nothing, because going on
would hide the loss. Bring back a server or a disk that still has it.

A lost disk
-----------

Start the server with empty storage and ``is_new`` at zero. It takes no part until the others have
recorded that it is a new one. That happens by itself, and needs a majority of the other members.

Changing the members
--------------------

:c:func:`cairn_change` asks the leader for a new set, which may differ by one server. Ask again until
:c:func:`cairn_look` shows it.

.. code-block:: c

   /* Servers 0, 1 and 2 run. Server 3 is started, with the same first members and is_new set. */
   while (cairn_look(leader).members != 0xf) {
       cairn_change(leader, 0xf);
       /* go on with the main loop for a while */
   }

To replace a server for good, add the new one first and remove the old one after that. While a change
waits, the leader declines new commands. That takes about as long as confirming what it has.

Before you stop a leader for maintenance, let another server lead with :c:func:`cairn_transfer`. This
avoids the pause of an election.

Snapshots
---------

The log would grow for ever, so Cairn replaces its old part by a snapshot of the state. The leader does
this by itself before the storage gets full. A snapshot is used only once a majority of the members has
made the same one.

This also finds servers whose state went wrong, through a flipped bit in memory or a command that does
not do the same everywhere. Such a server calls ``stop``. When you open it again, it starts from the last
snapshot that was agreed on. Call :c:func:`cairn_compact` from time to time, for example once an hour, so
that this check also happens when little is written.

Upgrading
---------

Replace the program on one server at a time. The cluster keeps using the old version of messages and
storage until every member knows the new one. Then it changes by itself. After that no server can go back
to the old program: :c:func:`cairn_open` refuses storage that it does not know.

To decide on the moment yourself, keep ``version`` at the old number until all servers run the new
program, and raise it then.
