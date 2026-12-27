Clients
=======

A client sends commands to a server, and the server passes them to :c:func:`cairn_append`. The answer
comes later, through the ``answer`` callback.

.. literalinclude:: ../examples/counter.c
   :start-after: /* [client] */
   :end-before: /* [end] */

Which server
------------

Only the leader takes commands. Every other server answers :c:enumerator:`CAIRN_TRY_OTHER` at once.
Then try the next one, and remember the one that worked.

:c:enumerator:`CAIRN_TRY_OTHER` does not say that the command failed. A leader may have passed it on
before it lost its place. So send the same request again, with the same number, until the answer is
:c:enumerator:`CAIRN_DONE`. Do the same when no answer comes.

Each request once
-----------------

Each client has a number from 1 to ``clients``, and numbers its requests 1, 2, 3 and so on. However
often it repeats a request, the command is applied once, and every answer names the same position.

A client may have up to :c:macro:`CAIRN_OPEN_REQUESTS` requests open at a time. ``first_open`` says which
is the oldest one that it still waits for:

.. code-block:: text

   answered: 1 2 3 5        open: 4 6 7        first_open: 4

Everything below ``first_open`` is forgotten, so never repeat a request from there. Requests that are
open together may take effect in any order. If the order matters, wait for each answer.

A client that restarts must not use old numbers again. Let it store the last one, or start from a
clock: the numbers only have to grow.

Reading
-------

:c:func:`cairn_read` asks when it is safe to read. When the answer is :c:enumerator:`CAIRN_DONE`, the state
of this server holds every command that was confirmed before the read began. Read your state right
there, inside the callback or before the next call to Cairn.

A read writes nothing to disk. It costs one round of messages, and many reads share one round.

The state of a server that is not the leader may be a little old. You may read it without asking
Cairn if that does not matter.
