# Enemies


## Enemy sync, first stage

- Setup (2026-12-02): Linux (Fedora 45), BOTW 1.9.0, RTX 4050 Laptop, gamelib `a1809497cc783673`
  (no site change), 30 FPS cap, two local peers at 50% render scale, `save_full`, `GOD=1` (god mode
  in the peers' ini). Runs `build/m28-bombs/en1`…`en12`. Research runs `enemy1`…`enemy10` (one peer).
- Checked:
  - Host hits (`en1`, `en12`): both peers spawned a Blue Bokoblin at the same spot. The client
    matched it (0.0 m apart), played `SmallDamage` and `BlownOff` with each of the host's hits, and its
    health followed the host's (72, 67, 62).
  - Client hits (`en2`…`en4`): the host took each of the client's hits (13, 8, 3, 0), and the host's
    copy died from the client's last one. The host shared its horn and fang; the client deleted its own
    horn and showed the host's.
  - A real camp (`en5`…`en9`, four Red Bokoblins at about (-1436, 194, 1600)): the client matched all
    four. The host killed them with `fx ekill`. The host shared two Traveler's Swords, a Traveler's
    Shield, two Traveler's Bows, horns and a fang, and the client replaced each of its own with the
    host's.
  - Shared pickups (`en9`): the client took the host's horn and Traveler's Sword (the native first-discovery
    event played). The host logged `peer 1 took local item` and deleted its copies.
  - Health offset across families (`en10`): see the implementation notes.
  - Option (`en11`): with `multiplayer_sync_enemies = 0` on the host, the host tracked nothing and the
    client's copy stayed unmatched.
  - `test-multiplayer` (enemy table and hit codecs, a host and two clients routing the table and the
    hits, a forged attacker rejected), `-animations`, `-direct`, `-webrtc`, `test_game_sites.py`,
    `test_layout.py`, `i18n_check.py`, `git diff --check`. No crash or fatal line in any run.
- Found and fixed during the checks: the weapon rule removed the client's own equipped sword, bow and
  shield (`en3`). Link's equipment and the actor in his hands are now excluded. Drops are found by the
  items that were near the body at the death, not by allocation IDs (the client's horn was missed).
- Not checked: Windows, three or more peers, 60 FPS, a client far from the host, night enemies
  (Stalkoblins), elemental damage over time, enemies dropping weapons when stunned, packet loss.
