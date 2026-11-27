# Zapisnik provjere N0 · 27. studenoga 2026.

| Provjera | Opaženi rezultat |
|---|---|
| Domaćin | Ubuntu 22.04.2 LTS, Linux x86_64. CMake i CTest 3.22.1, GCC/G++ 11.4.0, Git 2.34.1. |
| Dostupnost prije N0 | Na PATH-u bili su CMake, G++, GNU Make, Git, GNU objdump i file. Ninja, x64 MinGW-w64 C++ i Wine nisu bili instalirani. Standardni sistemski include direktoriji i popis instaliranih paketa nisu sadržavali razvojne pakete za SDL3, Dear ImGui i Box2D 3.x. |
| Privremeni alati | S Ubuntu Jammy repozitorija preuzeti su Ninja 1.10.1, x86_64 MinGW-w64 GCC 10-posix (20220113), ciljna zaglavlja i binutils. Wine64 6.0.3 raspakiran je zasebno. Sve je pod `/tmp/riot-n0-tools-Ir9hWZM7`; sistemski paketi nisu mijenjani. |
| Linux Debug | Ninja je preveo i povezao `libriot_core.a`, `foundry` i `riot-roots`. Oba programa su ELF 64-bit x86-64. CTest **2/2 PASS**. Izravan poziv ispisao je `foundry 0.1.0 (N0)` odnosno `riot-roots 0.1.0 (N0)`. |
| Cross-build Debug | Isti CMake projekt s ciljem `x86_64-w64-mingw32` povezao je oba programa. `file` za oba navodi PE32+ console x86-64. `objdump -p` za oba navodi `pei-x86-64`, Windows CUI, `KERNEL32.dll` i `msvcrt.dll`. |
| Izvršenje Windows binarnih datoteka | Oba EXE-a pod Wine64 ispisala su očekivani naziv i verziju. CTest s `CMAKE_CROSSCOMPILING_EMULATOR` pokrenuo je **2/2 PASS**. Izvršenje na stvarnom Windows računalu i s njegovim upravljačkim programima još treba provjeriti. |
| Granica N0 | Testovi provjeravaju konfiguraciju, linkanje zajedničke biblioteke i pokretanje obaju ulaza. Nativnu vizualnu paritetnost, GUI, fiziku i gameplay treba ocijeniti kada budu postojali odgovarajući moduli. |

## Ponavljanje s alatima iz ove sesije

Privremeni direktorij služi samo ovom računalu do čišćenja /tmp. Iz direktorija Native mogu se pokrenuti naredbe iz README-a nakon sljedećih postavki. Wine za izvršenje treba pristup lokalnoj utičnici. U ovoj sesiji taj je korak izveden s odobrenjem izvan sandboxa.

```sh
n0_tools=/tmp/riot-n0-tools-Ir9hWZM7
export PATH="$n0_tools/sysroot/usr/bin:$PATH"
export WINEPREFIX="$n0_tools/prefix"
export WINEDLLPATH="$n0_tools/wine-root/usr/lib/x86_64-linux-gnu/wine"
export XDG_RUNTIME_DIR="$n0_tools" WINEDEBUG=-all
cmake --preset windows-x64 -DCMAKE_CROSSCOMPILING_EMULATOR="$n0_tools/wine-root/usr/lib/wine/wine64"
cmake --build --preset windows-x64
ctest --preset windows-x64
```

Za ponovnu pripremu build alata bez sistemske instalacije na Ubuntu 22.04 x64, u ljusci pokrenutoj iz Native:

```sh
n0_tools=$(mktemp -d)
(
  cd "$n0_tools" || exit 1
  apt-get download ninja-build binutils-mingw-w64-x86-64 mingw-w64-common \
    mingw-w64-x86-64-dev gcc-mingw-w64-base gcc-mingw-w64-x86-64-posix-runtime \
    gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix &&
  for package in ./*.deb; do dpkg-deb -x "$package" sysroot || exit 1; done
)
export PATH="$n0_tools/sysroot/usr/bin:$PATH"
```

Pri preseljenju ili zamjeni privremenih alata koristiti novi build direktorij (`cmake --preset windows-x64 -B build/windows-novi`, zatim `cmake --build build/windows-novi`). CMake pamti apsolutne putanje prevoditelja i Ninje. Trajno instalirani paketi `ninja-build` i `g++-mingw-w64-x86-64-posix` omogućuju uporabu istih predložaka na čistom checkoutu.

## Provjere izvorne Kovnice

Sistemski `node` je 12.22.9. Za referentne testove korišten je Node 24.22.1 iz lokalnog VS Codea u načinu `ELECTRON_RUN_AS_NODE=1`. Pokrenute su sljedeće četiri skripte iz Kovnice na Git reviziji `11a1acf`. Sve su završile kodom 0.

| Skripta | Provjereno u N0 |
|---|---|
| `izvor/check.cjs` | Isporučeni editor i čisti moduli. Metrički uvoz, neutralne kolizije, promjena kamere i gustoće teksture, playtest, prostorna analiza, povijesna arhitektura, devet građevinskih primjera i rekonstrukcija. |
| `provjere/organika-4-2.cjs` | 91 konfiguracija sa skaliranjem/sjemenima i dodatni rubni slučajevi. Svih 27 odobrenih otisaka, usidrenost, rezerve, pozitivni spojevi, prstenovi, determinističko ponavljanje i udaljeni sklop. |
| `provjere/integracija-4-6.cjs` | Obje dubine, lokalna korekcija i izolirana regeneracija, dosjedi vanjskog modula, rezervacije i očuvanje starih zaključavanja. |
| `provjere/organizacija-4-6-1.cjs` | Deset prostornih konfiguracija × tri sjemena, dodatne varijacije, JSON rekonstrukcija, dosjedi, prolaznost i jednaki fizički podaci prema industriji 1.2. |

Zasebno je provjeren novi izvozni alat na svih 27 kombinacija A–I i sjemena 7, 37 i 144. Svaki izvoz pročitao je zaključane Git objekte i proizveo očekivani SHA-256. Nevaljan primjer Z odbijen je izlaznim kodom 2.

```sh
# Iz Native, bez ponovnog sastavljanja izvornog HTML-a
(
  cd ../Kovnica || exit 1
  export ELECTRON_RUN_AS_NODE=1
  for skripta in izvor/check.cjs provjere/organika-4-2.cjs \
      provjere/integracija-4-6.cjs provjere/organizacija-4-6-1.cjs; do
    /snap/code/current/usr/share/code/code "$skripta" || exit 1
  done
)
ELECTRON_RUN_AS_NODE=1 /snap/code/current/usr/share/code/code \
  tools/organic-reference.mjs A 37 > /tmp/riot-A37.json
```

Kod standardnog Nodea 24 izvršni program iz primjera može se zamijeniti naredbom `node`. Povijesni Chrome testovi, slike i mjerenja navedeni u planu ostaju dokumentirani usporedni materijal. N0 je ponovio gore navedene provjere bez GUI-ja. Izvorna grana `main` imala je 27 revizija te postojeće nepraćene arhive i radne prikaze. Nativni Git nalazi se u zasebnom direktoriju Native.
