# Horse tests

Linux, RTX 3070 Ti, 30 FPS setting, god mode, fixture, Outskirt Stable unless noted. Both saves own the royal white horse with the
ancient saddle.

- **Call and warp** (`h3`): the client saw the warp in, the warp out and the arrival, with the right mane, saddle and reins.
- **Riding** (`h2`, `h8`): two-handed swings, bow aim, gallop and turns matched on the observer.
- **Handover** (`h3`): the host got off, the client rode the horse without bucking, the host called it back. After the host left the area
  the client's game ran it, and the host followed it on return.
- **A ridden horse** (`h2`): the client tried to get on eight times and never did.
- **Registration** (`h5`): the last ridden link was empty while the client rode the host's horse and afterwards.
- **Wild herd** (`h4`, (-790, 1199)): both peers had the same three horses. The client got on one, and the host saw it buck.
- **PvP** (`h5`, `h6`, `h8`): 38 life per hit on both games. At 0 it fell and stayed down on both, and a rider fell off. With PvP off
  (`h6n`) it kept all 220.
- **Three peers** (`h7`): two royal horses stayed, the third peer rode one, and it stayed for the others when that peer left.
- **Found and fixed:** a crash when the client first rode a friend's horse (wrong link release).
- `test-multiplayer` (rotations, rider pose, horse table, relay, hits), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`.
