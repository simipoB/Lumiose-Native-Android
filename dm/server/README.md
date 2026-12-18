# Room servers: local play over the internet

Pokémon Legends: Z-A's local play (link trades and battles) normally needs consoles in range. On Wi-Fi, phones in the app find each other on their own. Friends on a free VPN such as Tailscale need no server at all: each enters the other's VPN address in ☰ → Online (see Local play in the README). Otherwise, for players in different places, a **room server** gives everyone who enters the same room code a shared virtual local network, and the game plays as if they were in range.

## Online play (☰ → Online → Online play)

Use this one. It has a list of open rooms, room names and passwords, and it's free to host:

- **On Cloudflare, free:** see [cloudflare/README.md](cloudflare/README.md). It takes about 5 minutes and needs no credit card.
- **On any PC:** run `python3 ws_room_server.py` (standard Python 3, no packages; port 8787, or `PORT=12345 python3 ws_room_server.py`). Players enter `http://<that PC's address>:8787`. Over the internet, forward that TCP port on the router.

Both speak the same protocol, written out at the top of `cloudflare/worker.js`. `test_ws_room_server.py` checks a server against it. They only pass the game's local-play packets between the players in a room: no accounts, saves or game files, and no connection to Nintendo.

## The older Online room

App versions before 12-17 had an Online room with only a server address and a room code. Newer versions show it only to leave one that is still set. Its server is `room_server.py`: standard Python 3, no packages. It only relays the game's local-play packets between the members of a room. It holds no accounts, saves or game files, and it never connects to Nintendo.

### Host it on Railway

1. Make a Railway project from this folder (`dm/server`). `railway.json` makes Railway start it with `python3 room_server.py`.
2. In the service's **Settings → Networking**, add a **TCP Proxy** for port **11450**. Railway shows an address like `something.proxy.rlwy.net:12345`.
3. In the game, open **☰ → Online → Online room**, enter that address and a room code, and share both with your friends. Everyone restarts the game, then uses the game's own local link options.

Railway charges by usage, and a room server needs very little. You can stop the service whenever you're not playing.

### Or on any PC

```
python3 room_server.py          # port 11450, or: PORT=12345 python3 room_server.py
```

Players then enter `<that PC's address>:11450`. Over the internet, forward that TCP port on the router.

## Notes

- A room holds up to 8 players.
- Mods and cheats stay on in local play if you have them on: it's up to you. Play with the same mods as the others (or none): different game data can desync or crash a link battle, trade or raid.
