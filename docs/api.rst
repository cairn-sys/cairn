Interface
=========

Everything is in ``cairn/replica.h``, which also works in C++.

Limits
------

.. c:macro:: CAIRN_DAMAGE

   The longest stretch of damage that a server survives, in bytes: 16384.

.. c:macro:: CAIRN_VERSION

   The newest version of messages and storage that this library knows.

.. c:macro:: CAIRN_OPEN_REQUESTS

   How many requests one client may have open at a time: 16.

.. c:macro:: CAIRN_CLIENT_SIZE

   What a server remembers of each client, in bytes. It is part of every snapshot.

.. c:macro:: CAIRN_STORAGE_MIN(command_max, state_max, clients)

   The least storage for these limits, in bytes.

.. c:macro:: CAIRN_MESSAGE_MAX(command_max, state_max, clients)

   No message is larger than this.

Opening and closing
-------------------

.. c:function:: struct cairn_replica *cairn_open(const struct cairn_config *config, const struct cairn_host *host)

   Opens a server on what its storage holds. It copies both arguments, and loads the state before it
   returns.

   Returns ``NULL`` if there is not enough memory, if the settings cannot work, or if the storage was
   written in a newer version. Settings that cannot work are a server above 31, no members, no clients, a
   heartbeat interval of zero or not below the election timeout, and too little storage.

.. c:function:: void cairn_close(struct cairn_replica *replica)

   Frees the memory. It writes nothing: what is not synced yet was never confirmed.

.. c:struct:: cairn_replica

   One server. Its content is private.

.. c:struct:: cairn_config

   .. c:member:: uint32_t server

      The number of this server, 0 to 31.

   .. c:member:: uint32_t members

      The first member set, one bit for each server. It counts only until the first change.

   .. c:member:: uint32_t version

      The newest version to use, from 1 to :c:macro:`CAIRN_VERSION`.

   .. c:member:: uint64_t election_timeout

      How long a server waits for its leader, in the unit of :c:func:`cairn_tick`.

   .. c:member:: uint64_t heartbeat_interval

      How often a leader shows that it is there.

   .. c:member:: uint64_t command_max

      The largest command, in bytes. The same on every server, like the next two. To raise one, restart
      all servers before it is needed.

   .. c:member:: uint64_t state_max

      The largest state that ``save`` returns, in bytes.

   .. c:member:: uint32_t clients

      Clients have the numbers 1 to ``clients``.

   .. c:member:: uint64_t storage

      The size of the storage in bytes, at least :c:macro:`CAIRN_STORAGE_MIN`. As much memory is used. It
      cannot be changed later.

   .. c:member:: int is_new

      Nonzero until the first sync of a new server has succeeded. See :doc:`embedding`.

What the host provides
----------------------

.. c:struct:: cairn_host

   .. c:member:: void *context

      Passed to every function below.

   .. c:member:: void (*send)(void *context, uint32_t server, const void *message, size_t size)

      Sends a message to a server. It may get lost.

   .. c:member:: void (*write)(void *context, uint64_t offset, const void *data, size_t size)

      Writes to storage. It counts only after a sync.

   .. c:member:: void (*sync)(void *context, uint64_t ticket)

      Makes all writes so far durable. Answer with :c:func:`cairn_synced`.

   .. c:member:: void (*read)(void *context, uint64_t offset, void *data, size_t size)

      Reads from storage. What was never written reads as zero. Only called from :c:func:`cairn_open`.

   .. c:member:: void (*stop)(void *context)

      The replica cannot go on safely. Close it once the call has returned.

   .. c:member:: void (*apply)(void *context, uint64_t position, uint64_t client, uint64_t request, const void *command, size_t size)

      A confirmed command, at position 1, 2, 3 and so on.

   .. c:member:: size_t (*save)(void *context, void *state, size_t capacity)

      Writes the state, and returns its size.

   .. c:member:: void (*load)(void *context, uint64_t position, const void *state, size_t size)

      Replaces the state. At position 0 it is the empty one, of size 0.

   .. c:member:: void (*answer)(void *context, uint64_t client, uint64_t request, enum cairn_status status, uint64_t position)

      Answers a request. For a command, ``position`` is its place. For a read, it is the length of the log.

   .. c:member:: uint64_t (*random)(void *context)

      A random number that differs between servers and between starts.

.. c:enum:: cairn_status

   .. c:enumerator:: CAIRN_DONE

      The request is done, and stays done.

   .. c:enumerator:: CAIRN_TRY_OTHER

      This server cannot serve the request now. Send it to another one.

What happened
-------------

.. c:function:: void cairn_tick(struct cairn_replica *replica, uint64_t now)

   The time is ``now``, in any unit, as long as it is the one of the configuration.

.. c:function:: void cairn_receive(struct cairn_replica *replica, uint32_t server, const void *message, size_t size)

   A message came from this server.

.. c:function:: void cairn_synced(struct cairn_replica *replica, uint64_t ticket, int succeeded)

   A sync is over. Call it for each one, in order.

Requests
--------

.. c:function:: void cairn_append(struct cairn_replica *replica, uint64_t client, uint64_t request, uint64_t first_open, const void *command, size_t size)

   A client wants to add a command. See :doc:`clients`.

.. c:function:: void cairn_read(struct cairn_replica *replica, uint64_t client, uint64_t request)

   A client wants to read.

Operation
---------

.. c:function:: struct cairn_view cairn_look(const struct cairn_replica *replica)

   What the server knows now. It is cheap and changes nothing.

.. c:struct:: cairn_view

   .. c:member:: uint64_t term

      Grows with every election, and never falls while the replica is open.

   .. c:member:: int leads

      Whether this server takes commands.

   .. c:member:: uint64_t damaged

      Records whose repair is not on disk yet. A lost disk counts as one, and so does the time until the
      first sync.

   .. c:member:: uint32_t members

      The last member set that is known to be confirmed.

   .. c:member:: uint32_t version

      The version in use.

   .. c:member:: uint64_t agreed

      A majority had the same state as this server at this position.

.. c:function:: void cairn_compact(struct cairn_replica *replica)

   Asks a leader for a snapshot. Others ignore it.

.. c:function:: void cairn_change(struct cairn_replica *replica, uint32_t members)

   Asks a leader for another member set. It may differ from the present one by one server.

.. c:function:: void cairn_transfer(struct cairn_replica *replica, uint32_t server)

   Asks a leader to let this member lead.
