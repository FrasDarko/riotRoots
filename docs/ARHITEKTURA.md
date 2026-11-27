# Arhitektonska odluka N0 · 27. studenoga 2026.

Cijeli RIOT ROOTS razvija se kao nativni C++ projekt. C++20 je provjerena osnova na oba prevoditelja. Jedan CMake gradi zajedničku statičku biblioteku `riot_core` te `foundry` i `riot-roots`. U N0 biblioteka isporučuje samo identitet builda. Oba ulaza pozivaju upravo taj kod. Sljedeće odgovornosti određuju gdje će biti implementirane stvarne funkcije.

| Vlasnik | Podaci i odgovornost |
|---|---|
| Zajednički kod | Učitavanje i validacija verzioniranog JSON-a, metrički svijet, sjemena i identiteti, organska geometrija, arhitektura, prirodni teren, vegetacija, fizika, skeleton, animacija i mehanizmi. Ista implementacija materijala, svjetla i 2D prikaza za oba programa. Čisti generator može se testirati bez prozora ili GPU-a. |
| Foundry | Autorski dokument, komande i Undo/Redo, alati za rutu, prostor i odabir, inspektor, lokalne korekcije, dijagnostički slojevi, tooltipovi i Zašto?. Prikaz odluke referencira ID stvarnog elementa. Playtest pokreće izoliranu instancu zajedničkog svijeta iz trenutačnog dokumenta. |
| Igra | Ulaz protagonistice, pravila interakcije, napredovanje, AI i sezona. Zajedničkom sustavu vegetacije i prikazu predaje sezonsko stanje. Pregled sezone u editoru čita parametar playtest sesije. |

Autorska namjera i verzije generatora daju izvedenu geometriju, dokaze oslanjanja, kolizijske opise i prikazne podatke. Renderer dodaje osvjetljenje i kameru. Promjena kamere treba dati nula novih izračuna geometrije. Rezervacija prolaza, zaklon od kiše, zaklanjanje pogleda i fizički kontakt imaju različite posljedice. To mora ostati vidljivo u modelu i u objašnjenjima. Gradilište, dosjed, gazište i iznimka za aktivno lebdenje nose dokaz svojeg podrijetla.

## Granica između animacije i fizike

| Primjer | Tko određuje gibanje | Što prelazi granicu |
|---|---|---|
| Klipni motor, radilica i klipnjača | Animacija iz faze vrtnje i dimenzija članova računa položaj zglobova. Skeleton deformira nacrtane dijelove. | Faza i brzina zajednički su svim vidljivim članovima. |
| Zupčanici, lančanici i prijenosi | Omjeri zubaca, smjer i sinkronizirane faze određuju kutove i pomak lanca. | Mehanizam može očitati stvarno opterećenje i prilagoditi rad motora. Svaki zub, karika ili zupčanik zasebno bi povećao broj tijela bez doprinosa toj interakciji. |
| Viseća platforma i dva elastična užeta | Fizički sustav integrira dinamičko tijelo s masom i inercijom pod gravitacijom. Svako uže ima svoj dosjed, pokretno sidrište, duljinu mirovanja, rastezanje, vlačnu silu i prigušenje. Olabavljeno uže prestaje vući. Kontakti s protagonisticom prenose težinu i impuls na platformu. | Animacija užeta čita položaje krajeva i napetost. Vizualni motor prima izmjereno opterećenje. Ako gameplay pogon pomiče sidrište, njegovo zadano gibanje ulazi u sljedeći fizički korak. |

Fizika i kontroler napreduju fiksnim vremenskim korakom, slika uzorkuje njihovo stanje. Za ove odgovornosti dovoljne su pojedinačne funkcije mehanizama i zajednički fizički backend. Univerzalni mehanički solver je izvan projekta.

## Pokusi koji prethode izboru biblioteka

Odluka o svakoj biblioteci traži zabilježenu verziju, reproducibilan primjer, rezultate na ciljnom hardveru i poznata ograničenja. U N0 provjeren je alatni lanac. Sljedeći pokusi pripadaju budućim fazama.

| Kandidat i uloga | Praktični pokus i dokaz prihvaćanja |
|---|---|
| SDL3, vodeći platformski sloj | Na Linuxu i fizičkom Windows x64 računalu otvoriti prozor, promijeniti veličinu i DPI, provjeriti miš, tipkovnicu, fokus i uredno zatvaranje. U metričkoj sceni isti klik nakon pretvorbe odabire isti element. |
| SDL3 GPU, zajednički 2D renderer | Isti resursi, kamera i svjetlo u oba programa. Na stvarnim uređajima testirati kreiranje GPU uređaja, podržane formate shadera, alfu rupa, normalu, metričku dubinu, mjed, staklo i prednji plan. Usporediti izlaz s referentnim kadrom i odvojeno izmjeriti prijenos tekstura, trajanje kadra i p95 nakon lokalne izmjene. Zabilježiti driver i backend. [SDL GPU](https://wiki.libsdl.org/SDL3/CategoryGPU) |
| Dear ImGui, samo sučelje Foundryja | S odabranim SDL platformskim i prikaznim backendom autor crta platformu i sobu, bira polje, čita Zašto?, poništava te sprema i otvara projekt. Provjeriti čitljivost na različitim DPI-jima, tooltip svake opcije i nedostupne radnje, pomoć na fokus te otvorenost platna za geste. Zabilježiti poteškoće autora. [Dear ImGui backends](https://github.com/ocornut/imgui/blob/master/docs/BACKENDS.md) |
| Box2D 3.x, gameplay fizika | Na istom SI ulazu u playtestu i igri snimiti položaj i kut platforme, duljine i napetosti za mirovanje, asimetričan teret, skok, pomak jednog sidra i labavo uže. Tražiti opadanje oscilacija, izostanak potiska užeta i isti slijed kontakata pri različitim brzinama prikaza. Provjeriti svojstva konkretne verzije spoja za model užeta. [Box2D distance joint](https://box2d.org/documentation/group__distance__joint.html) |
