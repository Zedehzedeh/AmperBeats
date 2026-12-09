# AmperBeats

**Eine 8-Spur-Sample-Groovebox für den M-VAVE FM-1, inspiriert vom Elektron Digitakt.**
Von Ambrosius Amper · MPL-2.0 · [English](README.md)

![AmperBeats auf dem FM-1: Sequencer, Filter, LFO und Kompressor](app/docs/img/card.png)

## Was es kann

- **8 Sample-Spuren**, jede mit Filter (7 Typen) und eigener Hüllkurve, Lautstärke-Hüllkurve, Übersteuerung,
  Bit-Reduktion, Rückwärts- und Loop-Wiedergabe, Start / Länge / Loop-Punkt und einem tempo-synchronen LFO
  (9 Ziele).
- **Effekte:** Delay (Notenwerte, Ping-Pong) und Hall als Sends, dazu ein Master-Kompressor mit Sidechain.
- **16-Schritt-Sequencer** mit Live-Aufnahme, Parameter-Locks (40 pro Muster), Bedingungen (Wahrscheinlichkeit,
  A:B, 1ST, PRE), Retrig mit Lautstärkeverlauf, Swing und eigener Länge pro Spur (Polyrhythmen).
- **16 Muster**, Mutes pro Muster gespeichert, Spuren kopieren und einfügen, auch zwischen Mustern.
- **Eigene Samples:** bis zu 127, in 16 oder 4 Bit, mit der Seite Sample-Werkstatt in Google Chrome. Single Cycles werden
  erkannt, geloopt und gestimmt.
- **MIDI:** Spur 1–8 auf Kanal 1–8 mit den CC-Nummern des Digitakt, Effekte auf Kanal 9, Auto-Kanal 10.
  Der FM-1 ist Taktgeber: Er sendet MIDI-Clock, Start und Stop über USB (einzeln abschaltbar).

Die Anzeige am Gerät ist englisch.

## Installieren

> **Nur mit Google Chrome.** Installation und Sample-Werkstatt funktionieren nur in Google Chrome am Computer.
> Firefox und Safari funktionieren nicht.

Über **[The Firmware Hub](https://thefirmwarehub.com/)** in Google Chrome, der FM-1 per USB angeschlossen. Der
Installer des Hubs kann auch die Original-Firmware von M-VAVE zurückspielen. Die Installation geschieht auf eigene
Gefahr.

## Anleitungen und Werkzeuge

Auf der Projektseite **[zedehzedeh.github.io/AmperBeats](https://zedehzedeh.github.io/AmperBeats/)**:

- Bedienungsanleitung (Deutsch, Englisch) und MIDI-Implementationstabelle (Deutsch, Englisch) als A4-PDF
- Die **Sample-Werkstatt**: eigene Samples auf den FM-1 bringen (nur Google Chrome)

## Aus dem Quelltext bauen

Siehe [README.md](README.md#build-from-source). Kurz: `git clone --recursive`, dann `./build.sh`; dazu braucht es die
JieLi-Toolchain und drei Dateien des AC79-SDK, die nicht in diesem Repository liegen.

## Danksagung und Lizenz

AmperBeats steht unter MPL-2.0 (`LICENSE`). Es baut auf fm1-base von Charles Vestal und seinen Mitwirkenden auf und
auf felucca-bsp, aus Felucca von Leo Kuroshita (Hügelton Instruments); siehe `CREDITS.md`. Die 8 eingebauten
Testklänge wurden für AmperBeats synthetisch erzeugt (`tools/gen_samples.py`).

M-VAVE und FM-1 sind Marken ihrer Inhaber; Elektron und Digitakt sind Marken von Elektron Music Machines.
AmperBeats steht in keiner Verbindung zu M-VAVE oder Elektron.
