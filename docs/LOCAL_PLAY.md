# Local play: how it works

This page covers how local play works and how to test it. To set it up, see **Local play** in the README.

## Paths

| Path | When | Code |
| --- | --- | --- |
| Wi-Fi / VPN | Local play **On**, no older online room | `dm/host/hle_zald.c` |
| Online play | A room server is set (☰ → Online → Online play) | `hle_zald.c` + `OnlineBridge.java` + `dm/server/cloudflare/worker.js` or `dm/server/ws_room_server.py` |
| Older online room | `DM_RELAY_ROOM` still set (versions before 12-17) | `dm/host/hle_relay.c` + `dm/server/room_server.py` |
| Earlier protocol | `DM_LDN_PROTO=old` (env.txt), and Galar's Solo mode | `dm/host/hle_ldn.c` (PKLDN1) |

`hle_ldn.c` takes over the game's `nn::ldn` calls and passes them to one of these paths. Local play is off by default (`DM_LDN`). Mods and cheats may stay on (since 12-17): the player decides.

## The Wi-Fi / VPN protocol

From 12-17 on, the apps speak the local-wireless protocol of [ZA Recomp](https://github.com/Hexveil404/PokeZ-ARecomp) (MIT, `runtime/services/net.c`). `hle_zald.c` is its own implementation of that protocol, packet for packet, so Lumiose Native and ZA Recomp PCs running Z-A 2.0.2 play together. The other games use the same protocol among phones.

- **Transport:** one UDP socket per running game, on the first free port from 47810 to 47817. Two copies on one device each get their own port. Every packet starts with `magic "ZALD" u32, sender id u32, type u8, node u8, length u16`, little-endian.
- **Announcing:** a host sends its `NetworkInfo` (0x480 bytes, with the game's advertise data) every 200 ms to:
  - the other ports on the device,
  - the broadcast address of each Wi-Fi interface (`wlan*`, `swlan*`, `ap*`, `softap*`, `eth*`; never mobile data),
  - each address in `DM_LDN_PEERS` (the friend's address in the menu, as `ip[:port]`; a VPN carries no broadcasts),
  - its own members.
- **Scanning:** a scan sends `PROBE`, so every host answers at once. It returns the networks heard in the last 1.5 s that pass the game's scan filter.
- **Joining:** `CONNECT` carries the session id, the user name, the local communication version and, from our apps only, the game's passphrase. The host answers with `ACCEPT` (node id plus `NetworkInfo`) or `REFUSE`. After that, every change to the node list goes to all members as `NETINFO`. `LEAVE` means a station leaves; `CLOSE` means the host ends the network.
- **Signal lost:** a station that hears nothing from its host for 5 s reports the network as lost. The game's sockets on that network then fail with `ENETDOWN`, which is how the game learns the session is over.
- **Game data:** the game's own traffic (Pia) runs on a virtual network, `10.114.0.<node + 1>/24`:
  - Each datagram travels as `DATA` with `{src ip, src port, dst port, dst ip, payload}`.
  - A station sends everything to its host; the host delivers it or passes it on (a star, as on real local wireless).
  - Datagrams over 1100 bytes go as `FRAG` pieces, so a VPN's smaller MTU never needs IP fragments.
  - More than 4000 packets a second from outside are dropped.
- **The game's sockets** (`hle_net.c`): a UDP socket bound to a `10.114.0.x` address, or to any address while local play is up, becomes the phone's own socket on loopback.
  - Datagrams for it come from a small loopback sender standing for the remote member, so poll, blocking and timeouts behave as on any socket.
  - `recvfrom` and `getsockname` report the virtual addresses. Datagrams from any other sender are dropped.
- **EventFd:** Scarlet / Violet, Legends: Arceus and Z-A wake their socket poll with `nn::socket::EventFd`. That's the phone's own `eventfd`. Before 12-17 those calls failed.

Local play on Wi-Fi isn't signed or encrypted. A Switch's local wireless isn't either. Anyone on the same network or VPN can see a hosted room; the game's link code or passphrase decides who joins.

## Online play

Online play makes a room on a room server into one local network for `hle_zald.c`, which is unchanged. The app's `OnlineBridge.java` does it:

- **Before the engine starts,** it opens a "main" UDP socket on the phone's loopback and adds its address to `DM_LDN_PEERS`. Local play announces to it as to any friend's address. Whatever local play sends there (announcements, scans) goes to everyone in the room.
- **Each other player** gets their own loopback socket. Their packets reach local play from that socket, so each player has a distinct address, as `hle_zald.c` needs. What local play sends back to that socket goes to that player only.
- **The server** carries each packet as one binary WebSocket message, `u32 peer id` (big-endian) followed by the ZALD packet. Room events are JSON text: `hello`, `welcome` (with the member list), `join`, `leave`, `state` (away / back), `error`, `ping` / `pong`. The full protocol is at the top of `dm/server/cloudflare/worker.js`.
- **Two servers speak it:** a Cloudflare Worker with a Durable Object per room (free plan, WebSocket hibernation) and `ws_room_server.py` (standard library only) for a PC. Both have a lobby (`GET /rooms?game=<family>`), names, optional passwords, listed or code-only rooms, up to 8 players, and per-player rate limits. Only ZALD packets pass.
- **Game families:** rooms are listed by game: Sword and Shield together, Scarlet and Violet together; a Switch 2 Edition is the same title as its Switch 1 game.
- **Dropped connections:** the bridge reconnects with backoff and the same session id, and the server keeps the player's place for 30 s. Nobody's game notices a short drop, such as a switch from Wi-Fi to mobile data. A WebSocket keep-alive runs every 15 s; 45 s of silence counts as a lost connection.
- **Leaving:** when a player leaves for good, the bridge tells local play at once, as that player's game would have: `LEAVE` from a member, `CLOSE` from a host. The game ends the session cleanly instead of waiting for its timeout. Quit and Restart send `bye` first.
- **Traffic:** a host announces 5 times a second. The bridge passes on the same announcement at most once a second per destination (scans keep what they heard for 1.5 s), except when it answers a scan. That keeps the Worker on its free plan.
- **The project's server:** `nx-online.galar-native.workers.dev` (this folder's `dm/server/cloudflare`, deployed 12-17; its 31-check protocol test passed against it over TLS). The menu offers it in an empty server field; nothing connects until the player saves it. Anyone can run their own instead.
- **Settings:** `DM_ONLINE_SERVER`, `DM_ONLINE_NAME` and `DM_ONLINE_ROOM` in env.txt; the room password is kept out of env.txt (debug reports carry env.txt). Setting a server needs one restart; joining and leaving rooms works at once after that. Online play needs Local play **On**; saving a server turns it on.

Tested on a PC: `dm/server/test_ws_room_server.py` passes against both servers (the Worker under the `workerd` runtime). The real `OnlineBridge.java` on a desktop JVM, with `hle_zald.c` in a test driver, ran each "phone" in a network namespace of its own, so the phones could only reach each other through the server. Through both servers:

- a host and two players found each other, joined and exchanged game data, including a 1400-byte datagram in 2 pieces, in 5-10 ms;
- a cut connection came back with the same place in the room, and the game's session survived it;
- when the host's app quit, the player's game heard the host close the network at once;
- over TLS: SNI, certificate and host name checks (a certificate for another name is refused).

Not yet tested on phones, or on a deployed Worker.

## Testing with one phone

Two copies of the app (a second package, `PACKAGE=...` in the build) can run side by side in split screen and find each other over the phone's loopback. Set `DM_LDN_LOOPBACK=1` in env.txt to allow it without Wi-Fi. Whether the game keeps running while its window is not focused has not been checked yet.

On the PC, `hle_zald.c` was tested against ZA Recomp's unchanged `net.c`, driven through its own IPC handlers, in both directions:

- scan, including the advertise data and the host's name,
- join,
- game data both ways: 10 bytes, and 1400 bytes in 2 pieces,
- the host closing the network, after which the station's socket fails with `ENETDOWN`.

## Logs

Local play writes `[ldn]` lines:

- its port, the networks used and the number of announce targets,
- every state change,
- each network heard,
- joins and leaves,
- the game-data counters every 5 s,
- why a join was refused.

Look for these lines in a debug report.
