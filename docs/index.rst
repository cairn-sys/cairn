Cairn
=====

Cairn is a replicated log, written in C. A few servers keep the same list of commands, in the same
order. They go on when some of them crash, lose messages, or read back a damaged disk.

You bring the state and the commands: accounts, orders, a configuration, a counter. Cairn makes
sure that every server applies the same commands in the same order, each one once.

.. warning::

   Version 0.1 is not for production. It has only run in its simulator and on single machines, and
   the interface may still change.

.. code-block:: sh

   make check        # runs the tests, needs only a C compiler
   make install

:doc:`quickstart` runs a first program in a few minutes. :doc:`embedding` explains how to build your
own. :doc:`guarantees` says what you can rely on, and what not.

.. toctree::
   :hidden:
   :caption: Use

   quickstart
   embedding
   clients
   operating

.. toctree::
   :hidden:
   :caption: Know

   guarantees
   testing
   api
