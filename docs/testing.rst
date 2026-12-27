Testing
=======

Cairn's own tests
-----------------

.. code-block:: sh

   make check SEEDS=5000 FIRST_SEED=1000
   make check SANITIZE=address,undefined
   make check SANITIZE=memory CC=clang     # Linux

A test runs a whole cluster on one thread, with a network and disks that fail on purpose. One number, the
seed, decides everything that is left to chance. A failure prints the command that repeats it:

.. code-block:: text

   not ok - read/read_sees_every_answered_append: a read returned the wrong length
     build/tests/run -v -n 1 -s 34 read/read_sees_every_answered_append

``-v`` prints every event of that run. ``build/tests/run -l`` lists the tests, and
``build/tests/run damage/`` runs one group.

Testing your program
--------------------

The simulator in ``libcairnsim.a`` checks the log, not your state. For your own code, use the same idea:
run several replicas in one process, as ``examples/counter.c`` does, and pass the messages through a queue.
Then let the test decide which to drop, delay or repeat, and when a server loses its power.

Three checks find most mistakes in a host:

1. After every step, two servers at the same position have the same state.
2. Close a server at any moment, open it again, and nothing that was confirmed is missing. To test
   power cuts, keep the writes since the last sync apart, and lose some of them.
3. ``save`` gives the same bytes on two servers that applied the same commands in different processes.

The simulator's interface is in ``cairn/sim.h``. It is meant for tests of replicated logs with this
interface, for example if you write a port in another language.
