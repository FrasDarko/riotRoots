# RIOT ROOTS · nativni projekt

`foundry` je ulaz u level editor, a `riot-roots` ulaz u igru. U fazi N0 oba su minimalni konzolni programi koji ispisuju naziv, verziju i fazu iz zajedničke biblioteke `riot_core`. Nativni build samostalan je i radi bez mreže kad su razvojni alati dostupni. Susjedni repozitorij Kovnica potreban je samo za usporedbu s prototipom.

## Izgradnja na Linuxu

Iz ovog direktorija pokrenuti sljedeće naredbe s CMakeom i CTestom 3.22 ili novijim, Ninjom i C++20 prevoditeljem na PATH-u. Na ovom računalu Ninja i MinGW pribavljeni su u privremenom direktoriju. Put i postupak za ponavljanje navedeni su u [zapisniku provjere](docs/PROVJERA-N0.md).

```sh
cmake --preset linux
cmake --build --preset linux
ctest --preset linux
./build/linux/foundry
./build/linux/riot-roots
```

## Windows x64 iz Linuxa

Predložak traži `x86_64-w64-mingw32-g++` ili `x86_64-w64-mingw32-g++-posix` na PATH-u. Odvojeni build direktorij zadržava vlastiti prevoditelj i ciljne biblioteke.

```sh
cmake --preset windows-x64
cmake --build --preset windows-x64
file build/windows-x64/{foundry,riot-roots}.exe
objdump -p build/windows-x64/foundry.exe
```

Za CTest s dostupnim Wineom zadati njegov izvršni program pri konfiguraciji. Na distribucijama koje nude samo ime `wine` upotrijebiti taj naziv ili apsolutnu putanju do Wine64. Bez emulatora cross-build i provjera PE zaglavlja rade samostalno.

```sh
cmake --preset windows-x64 -DCMAKE_CROSSCOMPILING_EMULATOR=wine64
cmake --build --preset windows-x64
ctest --preset windows-x64
```

## Razvoj

- [Trajna pravila](AGENTS.md) obvezuju oba programa.
- [Arhitektonska odluka](docs/ARHITEKTURA.md) određuje zajedničke sustave, odgovornosti mehanizama i fizike te pokuse za SDL3, SDL3 GPU, Dear ImGui i Box2D 3.x.
- [Analiza i redoslijed prijenosa](docs/PRIJENOS.md) povezuju konkretne JS izvore, formate, materijale, korisničke postupke, rizike i kriterije usporedbe.
- [Zapisnik N0](docs/PROVJERA-N0.md) navodi alate, stvarne rezultate i granice provjere.
