# Horses

Code: the "Horses" section of `runtime/multiplayer_presence.c`, `SwmpHorseTable` in `mods/multiplayer/protocol.h`.

## Native facts (1.9.0)

- A horse takes `HorseManeName`, `HorseSaddleName` and `HorseReinsName` as instance parameters. The body and its colors come from
  the actor name (`GameRomHorse01` to `23`, `00L`, `00S`, `Epona`, `Zelda`, `Nushi`, `Bone`). Part names are SafeStrings at `+0x910`
  (mane), `+0x9c0` (reins) and `+0xa18` (saddle).
- `mp_presence_create` adds its own parameters and would overflow the 0xc4-byte list, so `request_horse` uses `actor_create`.
- The root AI update is `0x70010c8814` (`mp_actor_ai`, actor at AI `+8`). A horse whose AI is held still offers "Mount", and Link can
  start getting on.
- Link's `+0x80` is the horse from the moment he starts to get on. Life is at horse `+0xb80`.
- The riding unit is at horse `+0xb10`. `+0x18c` = 1 and bit 10 of `+0x188` clear is tame (native `0x70011b8210`). Bit 10 makes it buck.
  Bit 0 of `+0x190` throws the rider off.
- Attention clients (prompts): list at actor `+0x5d8`, count `+0x10`, array `+0x18`, stride 0x68, switch `+0x60`.
- Horse manager (`mp_horse_manager`): links to Link's own horse `+0x20`, the last ridden `+0x30` (what the stable registers), the
  Giant Horse `+0x40` and the royal white horse `+0x50`. Making a second royal horse deletes the linked one, so both links are released.
  Links are released with `actor_index_release`; `actor_link_release` is for another type and crashes.
- The whistle (`0x70011c13d8`) only calls the horse at `+0x20`.
- The ancient saddle's warp moves the same actor, with a dissolve at `+0x4f4` and `DLC_Horse_WarpDisappear` / `DLC_Horse_WarpAppear`.
- `WildHorseCreateTag*` make random herds without a placement ID. The game stops horses from about 35 m.

## Design

- A horse is named by (origin, id). A registered one is (its player, `0x8000`). `claim` goes up each time another game takes it, and
  the newest claim runs it. A game takes a horse when its Link gets on, when its Link whistles for his own, when its Link is within
  25 m and the runner's is over 35 m away, or when nobody sends it for 1.5 s (plus 0.7 s per peer number).
- Bones go as packed world rotations (4 bytes) and two root offsets. The receiver's own skeleton gives the bone lengths. Link's face
  and fingers aren't sent.
- A horse is played at the moment its runner's remote Link is shown at, so rider and horse stay together.

## Gear on the pose

- Manes (`Horse_Link_Mane`, `_01` to `_09`, `_00L`, and `_Reduction` versions) are separate actors. Their skeletons (33 to
  75 bones) start with the horse's `Root`, `Skl_Root`, `Spine_1/2`, `Neck_1..3` and `Head` (12 shared names), plus the
  hair bones. The horse body has 47 bones, including `Saddle_Root`.
- Posed bodies (`PosedBody`, `posed_bodies[HELD_ACTORS]`: horses, then enemy shadows) keep the pose sent and the pose the
  game made (`native`, copied in the hook before writing). Parts (`PosedPart`, 48) hang on a body. A part with three or
  more of its bone names takes those bones, and its other bones keep their offset from the nearest matched ancestor
  (`move_ragdoll_child`). Any other part moves with the body bone nearest its root, by sent × inverse(native).
- `scan_horse` collects `Horse_Link_Mane*`, `GameRomHorseSaddle*` and `GameRomHorseReins*` within the scan radius.
  `pose_horse_gear` gives a held horse the gear within 3 m that no other horse is nearer to.
