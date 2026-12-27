# layers

One character's pose, put together from layers: the shape of the body, the turn over in the plane of play, the
turn about her own axis, the bat and the contacts each have a driver of their own and are combined for every
moment drawn. It reads the controller (`platformer`) and the generators (`animator`) and writes to neither, so
how she moves and strikes cannot depend on it.

| Header | Gives you |
| --- | --- |
| `prkos/motion/layers/neutralPose.hpp` | `NeutralPose`: a pose without place, facing and spin; `neutralOf` takes a solved pose apart, `placed` puts one where it belongs |
| `prkos/motion/layers/state.hpp` | `State`: what she is doing, as the layers tell it apart; in the air by the vertical speed as a share of the jump's |
| `prkos/motion/layers/shape.hpp` | `Shape`: a pose off her feet as directions of the parts in the plane of play; `Shapes`: the built-in ones; `posed` lays the bones along one |
| `prkos/motion/layers/alive.hpp` | `Alive`: no part of her is ever still: a sway on her feet, balance in the air, steadying herself down a wall |
| `prkos/motion/layers/balance.hpp` | `Balance`: in a jump the arms go up, round and out for her balance, the legs tread, the trunk leans against them |
| `prkos/motion/layers/transition.hpp` | `Transition`: what a new pose differs from the last picture by, faded away; one mechanism for every change |
| `prkos/motion/layers/inertia.hpp` | `Inertia`: no joint and not her body starts, stops or turns back from one step to the next |
| `prkos/motion/layers/flight.hpp` | `Flight`: how long until she touches something and where she meets a wall, by the engine's own movement on a copy of the body |
| `prkos/motion/layers/leap.hpp` | `Leap`: the last moments before a wall she will hold on to, by how near it is; `leapShape`: her body in them |
| `prkos/motion/layers/spin.hpp` | `Spin`: the one angle of cartwheel, salto and roll, only ever added to |
| `prkos/motion/layers/facing.hpp` | `Facing`: the turn about her own up axis; how far each state turns her toward the viewer |
| `prkos/motion/layers/batArc.hpp` | `BatArc`: where the arm and the bat point before and after a contact, in the world, one for each `Aim` |
| `prkos/motion/layers/reach.hpp` | `Reach`: the bat arm along given ways; at a contact from a fixed place against the box, the torso leaning to it as it was planned from the press on |
| `prkos/motion/layers/batLayer.hpp` | `BatLayer`: a `Strike` laid over any pose, into its arc and out of it |
| `prkos/motion/layers/swingBody.hpp` | `SwingBody`: wind-up, contact and follow-through of the rest of the body, for each `Aim`; `SwingShapes`: the built-in ones |
| `prkos/motion/layers/contacts.hpp` | `Contacts`: feet on the ground, feet and the free hand on a wall, both hands on steep ground, at the places the generators have them, and still there |
| `prkos/motion/layers/hair.hpp` | `Hair`: how far the hair is bent, from the way the head was drawn to go |
| `prkos/motion/layers/limits.hpp` | `limitLimbs`, `limitTrunk`: joints within their ranges, last of all; `holdBack`: head and limbs no faster than a limb goes |
| `prkos/motion/layers/drivers.hpp` | `Drivers`: all of these, stepped with the body; `at` gives the composer its moment |
| `prkos/motion/layers/layerList.hpp` | `Layer`: the layers in their order; `LayerSettings`: mute, solo and weight of each |
| `prkos/motion/layers/layerCosts.hpp` | `LayerCosts`: what each layer takes of a pose, for a tool that shows it |
| `prkos/motion/layers/animation.hpp` | `Animation`: all a designer sets, with its versioned file; `numbersOf` lists every number once for files and sliders |
| `prkos/motion/layers/composer.hpp` | `Composer`: one character's layers, `compose(Moment)` every drawn frame |

Depends on: `prkos::math`, `prkos::rig`, `prkos::biped`, `prkos::platformer`, `prkos::animator`.
Target: `prkos::layers`. Units: game units (4 cm), y down, in the world; centimetres, x forward, y up, z to her
right, in the neutral frame.

```cpp
layers::Animation animation;                          // borrowed: a tool edits it live
layers::Drivers drivers;
layers::Composer composer(body, animation);
// after every fixed step of the body:
drivers.step(animation, {.before = before, .body = her, .intent = asked, .level = level, .model = model,
                         .walkCycle = walkCycle, .frame = generatorsLastFrame});
// every drawn frame:
const biped::Solved& drawn = composer.compose(drivers.at(animation, drawnMoment));
```

## How a pose comes about

1. **Base.** On the ground, on a slope and on a wall the generators' pose without a swing
   (`animator::Overlay::drawn`, `supportWanted`), taken apart into the neutral frame. In the air, landing and rolling one of
   the shapes, her centre of mass where it is when she stands. Going up, at the top and coming down the shape goes a
   little toward the next one as the vertical speed changes; while enough of a turn is left the open or the tucked
   shape takes their place.
2. **Swing body.** In a strike the body bends away from the contact until 30 ms before it, then toward it, and from
   40 ms after it stays thrown forward until the strike is over. In the air these are shapes of the whole body, on her
   feet of the torso and the free arm; on a wall the torso goes 60 % of the way. A cartwheel keeps its open legs, and a
   salto with its back to the contact opens; in a leap onto a wall the legs go on with the leap. Turned over she bends toward where the contact will be from her, backward
   if it has to be. On top of that the trunk twists (`TwistRules`): the hips go round first, then the chest, then the
   bat's shoulder. Where her feet stand the hips sink a little into the strike.
   A strike that begins more than 70 ms before its contact begins with getting ready: she takes the wind-up's shape at
   once, and until she strikes it grows, the bat goes farther back and on her feet the hips go over the rear foot, so
   that she waits without standing still. Having got ready the body goes round 15 ms sooner, ahead of the bat.
3. **Always moving.** Every joint goes slowly round a small way of its own (`AliveRules`): a sway and a breath on her
   feet, arms and legs for balance in the air, and down a wall the trunk rocks, the arms work against it, and feet and
   hand slip up to 12 cm and take hold again further down. What stands on the ground does not slide, only a heel lifts
   a little. The clocks run all the time, so the same moment gives the same pose. In a jump `Balance` moves the shape
   itself, before it is posed: the arms are thrown up with the take-off, go round with one up while the other is down,
   and open as she falls; a change of her way in the air or the end of a turn throws them further. While she turns over
   or strikes little of it is left.
4. **Transition.** When the state or the shape of a strike changes, or a generator goes over to another pose by
   itself, the turn of each joint from the new pose to the last one drawn is taken once and fades: the short way, or, when both are nearly as
   long, the one the joint can go. How
   long that takes is in `TransitionTimes`; a long way takes longer, and back on the ground the arms sink more slowly
   than the legs take their places. After it comes the inertia: when the speed of a
   joint changes by more than a body can do (`InertiaRules`), the pose is left for as long as what is too much needs
   to die away, about a tenth of a second. A change of shape so goes on from the speed she had. A motion that runs
   steadily is not altered, a strike's wind-up hardly, and the bat and the feet that stand come after it.
5. **Facing.** The turn about her own axis, by way of the viewer's side, and how far she is turned toward the viewer
   while she faces one way (`FacingRules`): a little on her feet, in the air and on a wall, so that no limb hides
   another, and all the way in a cartwheel. The limbs of a shape stay in the plane of play all the same, only the trunk
   turns (`Turn`); a generator's pose turns as a whole.
   Before any wall she is going to hold on to the facing follows the leap onto it (`LeapRules`): for the last .16 s,
   however she got into the air, she goes half round about her own up axis, her knees come up and her feet and the arm
   that is on the wall later reach for it, so that nothing is left to turn there. How near the wall is is foreseen
   anew after every step; with no wall ahead she flies as after any jump. Off another wall the first third of the way
   is never touched, there her legs are stretched to the wall she left; between the two she fights for her balance
   (`BalanceRules`): more of it, quicker, and with the legs as well, and from wall to wall the other arm and leg go
   first. In a strike she does not turn, and her feet reach for the wall before her.
6. **Spin.** The turn over about her centre of mass. The angle is the world's, clockwise as it is seen: a jump
   off the ground or a wall does not turn her, one in the air adds one turn the way she travels, and nothing ever sets
   it back. What is left of a turn when she jumps off the ground or a wall is over within .1 s, the shorter way round. A
   turn is short (`SpinRules`): a salto takes .37 s from the press, her aerial .43 s, and the rest of the flight she is
   upright. A flight that is shorter than that makes it faster, and without more than .35 s until something touches her,
   be it only a wall beside her, there is none: she tucks and opens. Before a wall she will hold on to a turn is over
   when the leap onto it begins, so there she needs .51 s. Steered the other way, or
   landing, she goes on to the next upright or back to the last one, whichever is nearer to being done; a landing with
   much left is rolled out, which the controller knows nothing of. The controller's own roll is one turn, begun in the
   air or on the ground, and down a slope one goes over into the next. A roll out of a fall on level ground is quick:
   `SpinRules::rollSeconds`, .28 s, and she is up again .4 s after the landing.
7. **Placement.** The pose is put over the box. Rolling and landing her lowest point rests on the ground; near the
   ground and between two poses she is only kept out of it. In a roll out of a fall her arms bend over the ground they
   would go into, and the bat turns aside.
8. **Bat and arm.** While she strikes the upper arm, the forearm and the bat point where the arc says, in the world:
   the turn over has no part in it. The arc is turned out of the plane of play about the contact's own direction: the
   bat comes from her side and goes round her, and at the contact it lies exactly in the plane. Around the contact the
   arm no longer starts at her shoulder but at a point fixed against the box; the torso bends and turns, the body moves
   a little and the arm's joints give, so that the bat is at the same place at every contact, whatever she is doing.
   How the body will have to lean at the contact is worked out at every moment before it and taken on over the last
   45 ms, and given back over 140 ms: it is never caught by surprise, not even on her head. A change before a contact
   is over by the contact; after it the arm takes the time it needs. A bat that would go into the ground turns aside
   instead.
   After the contact the bat carries her arm on, and the arc is no longer the world's: within 120 ms it is turned with
   her body, as far as her shoulder needs to be within its reach, on the side on which the arm passes in front of her.
   Upright that changes nothing but the end of a strike upwards. The further the arm is from where the arc was drawn to
   have it, the straighter it stays: folded, it would end up in her face.
9. **Joint limits.** A joint that a layer took more than 30 degrees past the end of its range is brought back to there:
   the shapes ask for a little more than a skeleton can, and what is seen is a shape. The spine's joints share what
   is too much for one of them. The bat, the feet and the hand keep their places.
10. **Contacts.** Standing, running, on a slope and on a wall her feet are where the generators have them, however the
   body was turned and bent since, and so are the free hand planted on a wall and both hands on steep ground (the
   bat's hand on the knob, and not in a strike). To a wall a limb goes joint by joint, within .2 s: caught out of a
   turn it may have to come round from anywhere, and its knee never turns over. What stands does not slide: a foot stays where it came down until its
   next step, even a little beside the generators' place, and lies along the ground; one that is far from its place
   steps there. The knees go with the feet, over a tenth of a second; hips that would be too high for both legs come
   down, and a shoulder goes after a hand that holds farther away than the arm is long. On a wall the bat's hand holds
   nothing: where the generators have it there, the body makes room for it instead.
11. **Hair.** It trails the head as the head was drawn to go. (The clothes are part of the skin and follow nothing.)

But for 50 ms before and after a contact no joint is ever drawn faster than 21.5 m/s against her centre: what the turn
over leaves of that is shared by the pose and the facing, and head and limbs come after a trunk that goes that fast.
In the air a limb that came behind catches up more and more slowly: it does not arrive at full speed.

`Composer::measure` tells what each layer takes; the whole pose is some 15 to 30 microseconds, 50 in a strike and
80 in one at a run.

Whoever draws both ways (the game's `BatterTuning::layered`) keeps the generators running either way: they tell
the body about climbs. What the layers start from is a second run of them (the game's `BasePose`), which knows how
she is drawn, lands on those feet and tells the body nothing.

Tests: `engine.layers.*` (each part by itself) and `game.layered.*` (in play).
