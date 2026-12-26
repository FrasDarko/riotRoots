#include "prkos/motion/layers/animation.hpp"

namespace prkos::layers {
std::string_view sectionLabel(std::string_view section) {
    return section == "shapes"      ? "Shapes off her feet"
           : section == "air"       ? "In the air"
           : section == "spin"      ? "Turning over"
           : section == "leap"      ? "Onto a wall"
           : section == "facing"    ? "Facing"
           : section == "arcs"      ? "The bat's arcs"
           : section == "strike"    ? "The strike's reach"
           : section == "swings"    ? "Shapes of a strike"
           : section == "swingBody" ? "The body in a strike"
           : section == "contacts"  ? "Feet and hands that hold"
           : section == "hair"      ? "Hair"
           : section == "limits"    ? "Joint limits"
           : section == "alive"     ? "Always moving"
           : section == "balance"   ? "Balance in a jump"
           : section == "inertia"   ? "Inertia"
                                    : "Changes of shape";
}

std::vector<Number> numbersOf(Animation& a) {
    std::vector<Number> out;
    for (std::size_t i = 0; i < shapeCount; ++i) {
        const ShapeName name = static_cast<ShapeName>(i);
        for (const ShapePart& part : shapeParts()) {
            out.push_back({&(a.shapes[name].*part.member), "shapes", nameOf(name), labelOf(name), part.key,
                           part.label, "\u00b0", -360, 360, 1});
        }
    }
    const auto share = [&](std::string_view section, double& value, std::string_view key,
                           std::string_view label, double least, double most) {
        out.push_back({&value, section, {}, {}, key, label, "", least, most, .01});
    };
    share("air", a.air.riseAbove, "riseAbove", "Goes up above", 0, 1);
    share("air", a.air.reachBelow, "reachBelow", "Comes down below", -1, 0);
    share("air", a.air.drift, "drift", "Drifts to the next shape", 0, 1);
    const auto time = [&](std::string_view section, double& value, std::string_view key,
                          std::string_view label) {
        out.push_back({&value, section, {}, {}, key, label, "ms", 0, 400, 5, 1000});
    };
    time("air", a.air.pushOffSeconds, "pushOffSeconds", "Pushing off a wall lasts");
    const auto angle = [&](std::string_view section, double& value, std::string_view key,
                           std::string_view label, std::string_view unit, double most, double step) {
        out.push_back({&value, section, {}, {}, key, label, unit, 0, most, step});
    };
    out.push_back(
        {&a.spin.openSeconds, "spin", {}, {}, "open", "A cartwheel takes", "ms", 200, 1200, 10, 1000});
    out.push_back(
        {&a.spin.tuckedSeconds, "spin", {}, {}, "tucked", "A salto takes", "ms", 200, 1200, 10, 1000});
    share("spin", a.spin.inFlight, "inFlight", "But no more of the flight than", .3, 1);
    angle("spin", a.spin.fastestOpen, "fastest", "A cartwheel's fastest", "\u00b0/s", 1600, 10);
    angle("spin", a.spin.fastestTucked, "fastestTucked", "A salto's fastest", "\u00b0/s", 1600, 10);
    out.push_back({&a.spin.changePerSecond,
                   "spin",
                   {},
                   {},
                   "change",
                   "Speeds up and slows down by",
                   "\u00b0/s\u00b2",
                   2000,
                   30000,
                   500});
    out.push_back(
        {&a.spin.followPerSecond, "spin", {}, {}, "follow", "On the ground it follows", "/s", 1, 60, 1});
    time("spin", a.spin.tucksBelowSeconds, "tucksBelowSeconds",
         "A cartwheel is a salto with less flight than");
    time("spin", a.spin.tuckBelowSeconds, "tuckBelowSeconds", "And no turn at all without more than");
    time("spin", a.spin.leftSeconds, "left", "A jump off ground or wall ends one in");
    angle("spin", a.spin.shapeUntilDeg, "shapeUntil", "Holds its shape until", "\u00b0 left", 180, 1);
    angle("spin", a.spin.rollAboveDeg, "rollAbove", "Rolls out a landing with over", "\u00b0 left", 180, 1);
    time("spin", a.spin.rollSeconds, "roll", "A roll out of a fall takes");
    time("leap", a.leap.seconds, "seconds", "Turns and reaches for it within the last");
    time("leap", a.leap.doneBefore, "doneBefore", "And has turned before it by");
    time("leap", a.leap.keepsSeconds, "keeps", "Keeps her back to it when there within");
    out.push_back({&a.leap.fastestPerSecond,
                   "leap",
                   {},
                   {},
                   "fastest",
                   "Catches up with another wall by",
                   "ways/s",
                   2,
                   60,
                   1});
    angle("facing", a.facing.fastestDegPerSecond, "fastest", "Fastest", "\u00b0/s", 2400, 50);
    angle("facing", a.facing.asideDegPerSecond, "asideFastest", "To the viewer, fastest", "\u00b0/s", 2400,
          50);
    const auto aside = [&](double& value, std::string_view key, std::string_view label) {
        angle("facing", value, key, label, "\u00b0", 90, 1);
    };
    aside(a.facing.ground, "ground", "To the viewer on her feet");
    aside(a.facing.air, "air", "in the air");
    aside(a.facing.cartwheel, "cartwheel", "in a cartwheel");
    aside(a.facing.tuck, "tuck", "in a salto and a roll");
    aside(a.facing.wall, "wall", "on a wall");
    aside(a.facing.head, "head", "The head no further than");
    struct Column {
        double ArcAngles::* angle;
        std::array<std::string_view, 5> keys, labels;
    };
    static constexpr std::array<Column, 3> columns{
        {{&ArcAngles::upperArm,
          {"startUpperArm", "windUpUpperArm", "contactUpperArm", "pastUpperArm", "endUpperArm"},
          {"Start, upper arm", "Wind-up, upper arm", "Contact, upper arm", "Past, upper arm",
           "End, upper arm"}},
         {&ArcAngles::forearm,
          {"startForearm", "windUpForearm", "contactForearm", "pastForearm", "endForearm"},
          {"Start, forearm", "Wind-up, forearm", "Contact, forearm", "Past, forearm", "End, forearm"}},
         {&ArcAngles::bat,
          {"startBat", "windUpBat", "contactBat", "pastBat", "endBat"},
          {"Start, bat", "Wind-up, bat", "Contact, bat", "Past, bat", "End, bat"}}}};
    for (std::size_t i = 0; i < aimCount; ++i) {
        const Aim aim = static_cast<Aim>(i);
        out.push_back({&a.arcs.depthDeg(aim), "arcs", nameOf(aim), labelOf(aim), "depth",
                       "Turned out of the plane", "\u00b0", 0, 90, 1});
        for (std::size_t k = 0; k < a.arcs[aim].size(); ++k) {
            for (const Column& column : columns) {
                out.push_back({&(a.arcs[aim][k].angles.*column.angle), "arcs", nameOf(aim), labelOf(aim),
                               column.keys[k], column.labels[k], "\u00b0", -360, 360, 1});
            }
        }
    }
    const auto length = [&](double& value, std::string_view key, std::string_view label, double most) {
        out.push_back({&value, "strike", {}, {}, key, label, "cm", 0, most, 1});
    };
    ReachRules& reach = a.strike.reach;
    length(reach.hubUpCm, "hubUp", "The contact is measured from this high", 176);
    length(reach.hubSideCm, "hubSide", "and this far to the bat's side", 40);
    length(reach.shiftCm, "shift", "The body moves toward the bat up to", 60);
    angle("strike", reach.bendForwardDeg, "bendForward", "The torso bends forward up to", "\u00b0", 120, 1);
    angle("strike", reach.bendBackDeg, "bendBack", "and back up to", "\u00b0", 90, 1);
    angle("strike", reach.twistDeg, "twist", "The torso turns up to", "\u00b0", 90, 1);
    share("strike", reach.stretch, "stretch", "The arm grows to", 1, 1.5);
    time("strike", a.strike.enter, "enter", "Into the arc");
    time("strike", a.strike.leave, "leave", "Out of it");
    time("strike", a.strike.firmBefore, "firmBefore", "Bound to the box before the contact");
    time("strike", a.strike.firmAfter, "firmAfter", "and after it");
    time("strike", a.strike.bodyInto, "bodyInto", "The body bends for the contact");
    time("strike", a.strike.bodyBack, "bodyBack", "and back from it");
    time("strike", a.strike.carry, "carry", "After the contact the arc turns with her within");
    for (std::size_t i = 0; i < aimCount * swingPhaseCount; ++i) {
        const Aim aim = static_cast<Aim>(i / swingPhaseCount);
        const SwingPhase phase = static_cast<SwingPhase>(i % swingPhaseCount);
        for (const ShapePart& part : shapeParts()) {
            out.push_back({&(a.swings.at(aim, phase).*part.member), "swings", nameOf(aim, phase),
                           labelOf(aim, phase), part.key, part.label, "\u00b0", -360, 360, 1});
        }
    }
    const auto moment = [&](double& value, std::string_view key, std::string_view label) {
        out.push_back({&value, "swingBody", {}, {}, key, label, "ms", -100, 200, 5, 1000});
    };
    moment(a.swingBody.contactFrom, "contactFrom", "The contact's shape from");
    moment(a.swingBody.followFrom, "followFrom", "The follow-through from");
    share("swingBody", a.swingBody.wall, "wall", "On a wall the torso goes", 0, 1);
    share("swingBody", a.swingBody.back, "back", "Bends backward, against forward", 0, 1);
    share("swingBody", a.swingBody.sideways, "sideways", "Bends sideways, against forward", 0, 1);
    out.push_back(
        {&a.swingBody.sinkCm, "swingBody", {}, {}, "sink", "The knees give at the contact", "cm", 0, 30, 1});
    moment(a.swingBody.strikesFrom, "strikesFrom", "Gets ready until");
    share("swingBody", a.swingBody.readyFrom, "readyFrom", "The wind-up grows from", 0, 1.5);
    share("swingBody", a.swingBody.readyTo, "readyTo", "to", 0, 1.5);
    moment(a.swingBody.readySooner, "readySooner", "Ready, she goes round sooner by");
    out.push_back(
        {&a.swingBody.weightBackCm, "swingBody", {}, {}, "weightBack", "Leans back on", "cm", 0, 30, 1});
    const auto twist = [&](double& value, std::string_view key, std::string_view label) {
        out.push_back({&value, "swingBody", {}, {}, key, label, "\u00b0", -90, 90, 1});
    };
    TwistRules& turn = a.swingBody.twist;
    twist(turn.hipsBack, "hipsBack", "Hips, wind-up");
    twist(turn.hipsThrough, "hipsThrough", "Hips, contact");
    twist(turn.chestBack, "chestBack", "Chest, wind-up");
    twist(turn.chestThrough, "chestThrough", "Chest, contact");
    twist(turn.shoulderBack, "shoulderBack", "Shoulder, wind-up");
    twist(turn.shoulderThrough, "shoulderThrough", "Shoulder, contact");
    moment(turn.from, "twistFrom", "The hips turn from");
    moment(turn.takes, "twistTakes", "It takes them");
    moment(turn.later, "twistLater", "The chest and the shoulder later by");
    time("contacts", a.contacts.takesSeconds, "takes", "A foot to its place");
    time("contacts", a.contacts.wallSeconds, "wall", "A foot or a hand to a wall");
    angle("contacts", a.contacts.heelUpDeg, "heelUp", "The heel rises up to", "\u00b0", 90, 1);
    time("hair", a.hair.lagSeconds, "lag", "Behind the head by");
    angle("hair", a.hair.degPerSpeed, "bend", "Bends for each m/s", "\u00b0", 20, .5);
    angle("hair", a.hair.mostDeg, "most", "Bends up to", "\u00b0", 60, 1);
    out.push_back({&a.hair.hertz, "hair", {}, {}, "hertz", "Swings", "/s", .5, 10, .5});
    share("hair", a.hair.damping, "damping", "Damped", .05, 1);
    angle("limits", a.limits.beyondDeg, "beyond", "A joint goes beyond its range by", "\u00b0", 90, 1);
    AliveRules& l = a.alive;
    out.push_back({&l.ground, "alive", {}, {}, "ground", "On her feet", "%", 0, 300, 5, 100});
    out.push_back({&l.air, "alive", {}, {}, "air", "In the air", "%", 0, 300, 5, 100});
    out.push_back({&l.wall, "alive", {}, {}, "wall", "Down a wall", "%", 0, 300, 5, 100});
    out.push_back(
        {&l.groundSeconds, "alive", {}, {}, "groundSeconds", "There and back on her feet", "s", .5, 10, .1});
    out.push_back(
        {&l.airSeconds, "alive", {}, {}, "airSeconds", "There and back in the air", "s", .2, 4, .05});
    out.push_back(
        {&l.wallSeconds, "alive", {}, {}, "wallSeconds", "There and back down a wall", "s", .2, 4, .05});
    share("alive", l.running, "running", "Left while she runs", 0, 1);
    share("alive", l.turning, "turning", "Left while she turns over", 0, 1);
    share("alive", l.striking, "striking", "Left in a strike", 0, 1);
    angle("alive", l.heelDeg, "heel", "A heel lifts by", "\u00b0", 15, .5);
    out.push_back({&l.slipCm, "alive", {}, {}, "slip", "Feet and hand slip on a wall by", "cm", 0, 15, .5});
    BalanceRules& b = a.balance;
    const auto much = [&](double& value, std::string_view key, std::string_view label) {
        out.push_back({&value, "balance", {}, {}, key, label, "%", 0, 200, 5, 100});
    };
    much(b.arms, "arms", "The arms go round");
    much(b.legs, "legs", "The legs tread");
    much(b.trunk, "trunk", "The trunk leans against them");
    out.push_back({&b.roundSeconds, "balance", {}, {}, "round", "Once round with the arms", "s", .2, 2, .02});
    much(b.throws, "throws", "The arms are thrown up at the take-off");
    much(b.opens, "opens", "and open coming down");
    much(b.upsets, "upsets", "A change of way throws them");
    much(b.falling, "falling", "More of it coming down, by");
    share("balance", b.turning, "turning", "Left while she turns over", 0, 1);
    share("balance", b.leaping, "leaping", "Left just before a wall", 0, 1);
    share("balance", b.striking, "striking", "Left in a strike", 0, 1);
    much(b.betweenWalls, "betweenWalls", "From wall to wall there is of it all");
    much(b.treadsMore, "treadsMore", "And the legs tread");
    much(b.roundsQuicker, "roundsQuicker", "And as fast");
    out.push_back({&a.inertia.mostChange,
                   "inertia",
                   {},
                   {},
                   "mostChange",
                   "A jolt is more than",
                   "m/s\u00b2",
                   50,
                   2000,
                   10});
    time("inertia", a.inertia.settleSeconds, "settle", "What goes on moving dies away in");
    TransitionTimes& t = a.transitions;
    time("transitions", t.landing, "landing", "Landing");
    time("transitions", t.roll, "roll", "Roll");
    time("transitions", t.pushOff, "pushOff", "Off a wall");
    time("transitions", t.leap, "leap", "Onto a wall");
    time("transitions", t.tuck, "tuck", "Salto");
    time("transitions", t.rise, "rise", "Going up");
    time("transitions", t.run, "run", "Run");
    time("transitions", t.cartwheel, "cartwheel", "Cartwheel");
    time("transitions", t.wall, "wall", "Wall");
    time("transitions", t.idle, "idle", "Standing");
    time("transitions", t.fall, "fall", "Top and way down");
    time("transitions", t.windUp, "windUp", "Strike, wind-up");
    time("transitions", t.contact, "contact", "Strike, contact");
    time("transitions", t.followThrough, "followThrough", "Strike, follow-through");
    time("transitions", t.afterSwing, "afterSwing", "After a strike");
    return out;
}
} // namespace prkos::layers
