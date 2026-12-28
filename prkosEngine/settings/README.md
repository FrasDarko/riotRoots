# settings

Files of numbers and switches that a designer sets: which names a file may hold, what may stand there, and what
is wrong with one. It depends on nothing; JSON stays inside.

A module that has such a file lists its `Field`s once, each a name and the value it stands for. Reading,
writing, the header and the errors are the same for all of them:

```cpp
std::vector<settings::Field> fieldsOf(Tuning& t) {
    return {{"jump.height", &t.jumpHeight, 0, 10}, {"jump.held", &t.held}};
}
Tuning tuning;
settings::read(fieldsOf(tuning), settings::readText(path), path.string(), {"my-game.tuning", 1});
settings::writeText(path, settings::write(fieldsOf(tuning), fieldsOf(plain), {"my-game.tuning", 1}));
```

- A file lists only what differs from the build's own values. What it does not list is left alone by `read`: start
  from fresh values, or put them back with `assign`.
- A name that is not known, a value of another kind or out of its range is an error that names the file and the
  place. `read` checks the whole file before it changes anything.
- `writeText` leaves the former file in place until the new one is whole. `writeBeside` is its first half, for
  several files that go together.
