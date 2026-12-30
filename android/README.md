# RgbClock-app voor Android

Bedient de RgbClock over wifi: alarmen, radio, lamp, snooze en uit. Het protocol staat in [REMOTE_PROTOCOL.md](../rgbclock/REMOTE_PROTOCOL.md).

## Bouwen en op de telefoon zetten

```powershell
.\publish.cmd
```

Toont een venster met het IP-adres en de poort van de telefoon, en bouwt, installeert en start daarna de app. Zet eerst op de telefoon *Ontwikkelaarsopties > Draadloze foutopsporing* aan. Het adres staat bovenaan dat scherm; de poort verandert telkens als je dat aanzet. `publish.cmd` dubbelklikken werkt ook.

| Opdracht | Wanneer |
|---|---|
| `.\publish.cmd -Pair <ip:poort> -Code <code>` | Eerste keer op een nieuwe pc of telefoon, met *Apparaat koppelen met koppelingscode* |
| `.\publish.cmd -Phone <ip:poort>` | Zonder venster, met dit adres |
| `.\publish.cmd -NoUi` | Zonder venster, de telefoon wordt zelf gezocht |
| `.\publish.cmd -BuildOnly` | Alleen de apk maken |
| `.\publish.cmd -SkipBuild` | Het venster, met *Eerst opnieuw bouwen* uitgevinkt |

Nodig: Android SDK met platform 35, en JDK 17 tot 22 (die van Android Studio volstaat). Het script zoekt ze zelf. De apk is ondertekend met de debug-sleutel van deze pc: installeren vanaf een andere pc lukt pas nadat de app verwijderd is.

## Testen

```powershell
.\gradlew.bat :app:testDebugUnitTest
```

Hiervoor moet `JAVA_HOME` naar JDK 17 tot 22 wijzen.

Zonder klok: `py tools\fake_clock.py` doet alsof het een klok is. Bovenaan dat bestand staat hoe je een alarm laat afgaan of de wifi laat wegvallen. Met `adb reverse tcp:5577 tcp:5577` bereikt de telefoon hem op `127.0.0.1`.

## Opbouw

- `net/Wire.kt`: aanmelden en ondertekende regels
- `net/ClockClient.kt`: verbinding, opnieuw verbinden, opdrachten herhalen
- `MainViewModel.kt`: wat de gebruiker vroeg, tot de klok het gedaan heeft
- `ui/`: de schermen
