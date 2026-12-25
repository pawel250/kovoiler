# Kove 800X – mapa ramek CAN (gniazdo diagnostyczne, 500 kbit/s, ID 11-bit)

Zebrane monitorem `can watch` 2026-12-20, zapłon ON, silnik wyłączony.
Bajty numerowane od 0, bit 0 = najmłodszy. „?” = przypuszczenie, do potwierdzenia.

## Przyciski i przełączniki

| Sygnał | ID | Bajt | Maska | Stan aktywny | Uwagi |
|---|---|---|---|---|---|
| Kierunkowskaz lewy (przełącznik) | 0x301 | 2 | 0x08 | 0 (7E→76) | |
| Kierunkowskaz prawy (przełącznik) | 0x301 | 2 | 0x04 | 0 (7E→7A) | |
| Światła awaryjne | 0x301 | 2 | 0x02 | 0 (7E→7C) | |
| Klakson | 0x301 | 3 | 0x10 | 0 (D0→C0) | spadek napięcia widoczny w 0x103 b0 |
| Hamulec przedni | 0x301 | 3 | 0x04 | 1 (D0→D4) | + 0x302 b0 02→01 |
| Hamulec tylny | 0x301 | 3 | 0x08 | 1 (D0→D8) | + 0x302 b0 02→01 |
| Wyłącznik awaryjny zapłonu | 0x102 | 4 | 0x01 | 00 = „on”, 01 = „off” (wg opisu) | |
| Tempomat włączony | 0x104 | 2 | 0x80 | 1 | |

## Kontrolki (zegary)

| Sygnał | ID | Bajt | Maska | Uwagi |
|---|---|---|---|---|
| Kontrolka kierunkowskazu prawego | 0x352 | 1 | 0x20 | miga, ramka co 1 s |
| Kontrolka kierunkowskazu lewego | 0x352 | 1 | 0x10 | miga, ramka co 1 s |
| Hamulec (światło stop) | 0x302 | 0 | 0x01/0x02 | 01 = hamuje, 02 = puszczony |

## Bieg

| Sygnał | ID | Bajt | Uwagi |
|---|---|---|---|
| Luz | 0x102 | 2 | 0x0A = luz, 0x02 = bieg (bit 0x08) |
| Czujnik biegu (analogowy?) | 0x102 | 5 | 1: ~9C, N: ~8E, 2: ~80, 3: ~6E–65, 4: ~52–4A, 5: ~38–30, 6: ~20 |
| Luz / bieg | 0x101 | 3 | FE = luz, 81 = bieg |

## Prędkość

| Sygnał | ID | Bajt | Okres | Uwagi |
|---|---|---|---|---|
| Prędkość koła tylnego? | 0x202 | 3 i 5 | 10 ms | ~0xC4–0xD5 przy kręcącym się tylnym kole na podnośniku, OBD pokazywało wtedy 0 km/h |
| Prędkość na zegarach? | 0x351 | 3 i 5 | 100 ms | jednostka nieznana |

## Inne

| Sygnał | ID | Bajt | Uwagi |
|---|---|---|---|
| Napięcie akumulatora | 0x103 | 0 | 0,1 V (0x83 = 13,1 V przy 13,26 V z miernika; 0x8A = 13,8 V przy 13,82 V) – potwierdzone |
| Przebieg całkowity | 0x351 | 0–2 | 24 bity big endian / 64 = km (0x062340 → 6285 km, 0x062380 → 6286 km) – potwierdzone, krok 64 = 1 km, młodsze 6 bitów = 0 |
| Zegar: godzina | 0x351 | 6 | binarnie (0x0D = 13); zegar deski spieszy się o ~1 h 05 min |
| Zegar: minuta | 0x351 | 7 | binarnie |
| Silnik pracuje? | 0x102 | 2 | bit 0x40 = 1 po uruchomieniu |
| Obroty? | 0x101 | 0–1 | 0x060F…0x063B = 1551…1595 na biegu jałowym (prawie pewne) |
| Czas pracy silnika? | 0x352 | 4–6 | 0x0809F0 → 0x080A20 po krótkiej pracy silnika; może sekundy (≈146 h) |
| Licznik / suma kontrolna | większość ID | 6 / 7 | szum, maskowany przez `can learn` |

## Jeszcze nie sprawdzone

Światła drogowe / mijania, błysk (passing), przyciski menu/trybów zegarów, rozrusznik, sprzęgło, stopka.

## OBD-II (ECU 0x7E8, serwis 01) – obsługiwane PID-y

Odczytane `obd 0 / 20 / 40` 2026-12-20:
01 03 04 05 06 07 0B 0C 0D 0E 0F 11 12 13 14 15 1C 1F 20 21 2E 30 31 3C 3D 40 42 43 44 45 46 47 49 4A 4C

| PID | Znaczenie | Wynik testu |
|---|---|---|
| 05 | płyn chłodzący | 62 → 70 °C po rozgrzaniu |
| 0F | powietrze w dolocie | 32 → 34 °C |
| 46 | temperatura otoczenia | stale 12 °C przy 22 °C w garażu – to nie jest pomiar, nie nadaje się |
| 42 | napięcie modułu | 14,536 V przy 14,5 V z miernika – dokładne |
| 5C | olej | nieobsługiwany (brak odpowiedzi) |

Napięcie z ramki 0x103 b0 było w tym samym czasie 14,1 V (zaniżone o ~0,4 V); do dokładnego pomiaru lepszy PID 42.

Czas wtrysku: brak standardowego PID (0x5D to kąt wtrysku, nieobsługiwany); ewentualnie przez UDS 0x22 producenta.
