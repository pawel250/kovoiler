# Kovoiler – aplikacja Android

Interfejs do olejarki przez moduł Bluetooth BM77 (klasyczny SPP).

## Ekrany
- **Jazda** – kafelki: metry do następnej dawki, prędkość, akumulator, temperatura olejarki,
  zużyty olej, dawki, przebieg oraz wybrane PIDy OBD (odczyt cykliczny 0,5–5 s).
  Opcjonalny zapis przejazdu do CSV (`Android/data/pl.kovoiler.app/files/logs/`).
- **Konfiguracja** – parametry z `config.c` z zakresami, podsumowanie dawkowania (impuls co ile metrów),
  „Zapisz w olejarce” (flash) i „Domyślne”.
- **Serwis** – seria impulsów pompki (zalewanie przewodu, kalibracja), symulacja prędkości/temperatury,
  diagnostyka, pliki CSV, terminal protokołu.

## Instalacja
1. Sparuj moduł BM77 w ustawieniach Bluetooth telefonu.
2. Zainstaluj `kovoiler.apk` (zezwól na instalację z nieznanych źródeł).
3. W aplikacji: „Połącz” → wybierz moduł.

Połączenie jest utrzymywane w tle (powiadomienie „Kovoiler”) i odnawiane po zerwaniu.

## Protokół
Opis poleceń: `Core/Inc/app_link.h` w firmware. Tekstowe linie przez SPP, np.
`STATUS` → `STA spd=52 tmp=215 bat=138 ...`, `OBD 0C,05 1000` → `PID 0C 1A F8`.
Każdą komendę można wysłać ręcznie z terminala na ekranie Serwis lub z dowolnej
aplikacji „Serial Bluetooth Terminal”.

## Budowanie
Android Studio: otwórz katalog `android/`. Z linii poleceń: `./gradlew assembleRelease`
(potrzebny Android SDK, ścieżka w `local.properties`: `sdk.dir=...`).
Wersje: AGP 8.13, Kotlin 2.2, Jetpack Compose, minSdk 26 (Android 8), targetSdk 36.
