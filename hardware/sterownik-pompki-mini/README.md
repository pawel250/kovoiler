# Sterownik pompki olejarki, wersja mini (rev 2)

Płytka 12,5 × 21 mm, jedna warstwa miedzi (spód). Z tranzystorem Q1, który wystaje poza krawędź, całość ma ok. 12,5 × 28,5 mm. Układ jest ten sam co w rev 1: 5 V włącza pompkę 12 V / 2,3 A, a 0 V lub brak sygnału ją wyłącza.

**Projekt sprawdzony tylko w programie (ERC, DRC, zgodność ze schematem). Płytka nie była jeszcze wykonana ani uruchomiona.**

## Pola na przewody

| Pole | Podłączenie | Przewód |
|---|---|---|
| BAT+ | plus akumulatora przez bezpiecznik 5 A | 0,75 mm² |
| P+ | plus pompki | 0,75 mm² |
| P- | minus pompki | 0,75 mm² |
| GND | minus akumulatora i masa sterownika | 0,75 mm² |
| STER | sygnał 0/5 V | cienki, np. 0,25 mm² |

P- i GND są na płytce połączone ze sobą.

## Części

| Ozn. | Wartość | Uwagi |
|---|---|---|
| Q1 | BDW94C, TO-220 | leży na górze płytki; 1=B, 2=C, 3=E |
| Q2 | BC548 (lepiej BC547 lub BC546), TO-92 | płaska strona do krawędzi płytki; 1=C, 2=B, 3=E |
| R1 | 10 kΩ, SMD 1206 | musi być 1206, bo pod nim biegnie ścieżka |
| R2 | 1 kΩ, SMD 1206, 0,25 W | |
| R3 | 4,7 kΩ, SMD 0805 | |
| R4 | 10 kΩ, SMD 0805 | |
| D1 | SMBJ16A, SMB | katoda (pasek) w stronę R1 |
| D2 | SS34, SMA lub SMB | katoda (pasek) w stronę R1; wersja SMC się nie zmieści |
| F1 | bezpiecznik 5 A w oprawce na przewód | poza płytką, tuż przy akumulatorze |

## Montaż

1. Najpierw elementy SMD od spodu, potem Q2, przewody, a na końcu Q1.
2. Nóżki Q1 zagnij ok. 4 mm od obudowy, żeby tranzystor leżał płasko na płytce.
3. Przewody włóż od góry i przylutuj od strony miedzi.
4. Po uruchomieniu przyklej przewody i Q1, a całość zamknij w rurce termokurczliwej z klejem. Płytka nie ma otworów montażowych.

Rozmieszczenie jest na `montaz.png`.

## Trawienie w domu

1. Wydrukuj `trawienie-1do1.pdf` w skali 100%, bez odbicia lustrzanego. Zmierz odcinek 50 mm.
2. Przyłóż tonerem do miedzi. Po wytrawieniu miedź ma wyglądać jak widok spodu na `montaz.png`.
3. Najwęższa ścieżka ma 0,8 mm, a najmniejszy odstęp 0,5 mm.
4. Wiertła: 0,8 mm Q2, 0,9 mm STER, 1,1 mm Q1, 1,5 mm pozostałe przewody.

Do zamówienia w fabryce wyślij `gerber.zip` (2 warstwy, 1,6 mm, 35 µm).

## Uwagi

- Wkładka Q1 ma potencjał plusa pompki. Nie może dotykać ramy ani metalowej obudowy.
- Przy impulsach do 3 s raz na kilometr radiator nie jest potrzebny. Odpowietrzaj krótkimi seriami, np. 10 s pracy i minuta przerwy.

## Pierwsze uruchomienie

1. Zasilacz 12 V z ograniczeniem 0,2 A, bez pompki. Przy STER = 0 V i przy odłączonym STER na P+ ma być ok. 0 V.
2. Podaj 5 V na STER. Na P+ ma się pojawić ok. 11 V.
3. Podłącz pompkę, ustaw ograniczenie 3 A i włącz na 1-2 s. Zmierz napięcie na pompce i sprawdź, czy Q1 nie jest gorący.
