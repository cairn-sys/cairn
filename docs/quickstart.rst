Quickstart
==========

You need GNU Make, a C11 compiler such as GCC or Clang, and a little-endian machine. Every x86-64 and
most ARM machines are. There are no other dependencies.

Build and test
--------------

.. code-block:: sh

   git clone https://github.com/cairn-sys/cairn.git
   cd cairn
   make
   make check

``make`` builds two libraries: ``build/libcairn.a``, which your program needs, and
``build/libcairnsim.a``, a simulator for :doc:`tests <testing>`.

Run three servers
-----------------

``examples/counter.c`` runs three servers in one process. Together they keep one number, and each
command adds to it. Every server has a real file as its storage.

.. code-block:: sh

   make examples
   build/examples/counter build

It prints:

.. literalinclude:: counter.txt
   :language: text

This is what happens:

1. A client adds the numbers from 1 to 100. Each is confirmed once two of the three servers have it on
   disk.
2. Server 2 goes down, and 16 KiB of its file are overwritten.
3. The other two go on without it.
4. Server 2 comes back. It notices which records it cannot read, gets them from the others, and also
   what it missed. No person has to do anything.

:doc:`embedding` goes through the same program piece by piece.

Use it in your program
----------------------

.. code-block:: sh

   make install PREFIX=$HOME/.local
   cc my_program.c -I$HOME/.local/include -L$HOME/.local/lib -lcairn -o my_program

With ``pkg-config``, after setting ``PKG_CONFIG_PATH`` to ``$HOME/.local/lib/pkgconfig``:

.. code-block:: sh

   cc my_program.c $(pkg-config --cflags --libs cairn) -o my_program
