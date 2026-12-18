# Tests

- A test that polls on one connection (a probe, a ping loop) stays at or under 8 messages a second, because the server gives each connection 10 a second with a
  burst of 20 (`remote/protocol/README.md` 7.2); or it lifts the limits in its options and says so next to the loop. A poller counts an answer only when it is
  the reply to its own id (ruling 477): after the bucket is spent the server refuses without a `re`, and a probe that counts those measures nothing.
