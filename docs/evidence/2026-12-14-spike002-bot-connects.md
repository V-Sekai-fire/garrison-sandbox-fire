# Spike 002 resolved by evidence: the bot connects its UDP socket (2026-12-14)

RFD66606-6010 spike 002 (High risk, unknown) asked: with every process able to
receive a player, can a process send ANOTHER process's player its frame and have
the client accept it? If yes, a territory process could simulate a player and
send it directly, wherever the player connected. The answer, read from the load
generator's own source, is **no**.

## The evidence

`crates/bot/src/shard.rs`, the UDP connect path:

```rust
let bind = if addr.is_ipv4() { "0.0.0.0:0" } else { "[::]:0" };
let sock = UdpSocket::bind(bind).and_then(|mut s| {
    s.connect(addr)?;            // <-- connected to ONE server address
    ...
});
```

`addr = self.cfg.addrs[rng.below(addrs.len())]` -- each bot connects its socket
to ONE randomly chosen server port. A **connected** UDP socket's kernel delivers
only datagrams whose source matches the connected peer; a reply from any other
server port is dropped before the bot ever sees it.

## What it rules out, and what it forces

- **Direct cross-process send is impossible.** A territory process cannot send a
  frame to a player that connected to a different process's port -- the client's
  kernel drops it. So the transport proxy / all-ports idea where any process
  answers any player is dead against this bot.
- **The connection owner must send.** Only the process whose port the bot
  connected to can deliver that player's frames.
- **Players are scattered by connection.** The bot picks a random port a
  connection, so a process's connected players are spread across the map -- it
  cannot serve them from one territory read.

So the two roles are fixed and distinct, and they must be bridged per player:

- **Connection owner** (fixed by the bot's chosen port): receives the player's
  input, and is the only one that can send it frames.
- **Territory owner** (fixed by the player's position): has the player's
  neighbourhood (its tile + halo, one coarse read) to build the view.

## The relay (mandatory, and how to keep it one range a process)

The bridge is a result relay through FDB (the ~2-3 ms colocated hop):

1. Connection owner writes the player's intent keyed by its TERRITORY, tagged
   with the connection owner's proc id (so the territory owner knows who sends).
2. Territory owner reads its tile's intents, simulates those players (state in
   the cell-keyed row space), builds each view from its tile + halo read, and
   writes the view bytes keyed by **(connection-owner proc, player id)**.
3. Connection owner reads its own `(proc, *)` contiguous range in ONE
   getRange -- all its players' view bytes together, despite the players being
   scattered in space -- and sends each to its client.

Keying the result by connection-owner is the trick that keeps the relay read one
range a process (O(its players) bytes, one round trip), not one read a scattered
player. The intent stream is already keyed by territory (#137); the result
stream is its mirror, keyed by connection owner.

## Status

This resolves the highest-risk unknown in the multi-process design, by evidence
rather than a ramp guess. It confirms the relay (not direct send) and fixes its
keying. The build is: intent stream (done, #137), territorial sim from the
intents, the territory+halo view read (the crow read, built), the
connection-owner-keyed result relay, and fixed-delay (no barrier).
Single-process is unchanged and remains the conformance baseline; all of this
is behind --territory-mp.
