/* SPDX-License-Identifier: MPL-2.0 */
/* AmperBeats: die Fassung beim Bauen. Oeffentlich: englische Anzeige, ohne Regler-Ansicht.
 * Eine eigene Fassung setzt hier AB_DE 1 (deutsche Anzeige) und AB_CTRL_VIEW 1 (HOME: zweite Seite mit den
 * 8 Werten eines eigenen Controllers). Jede Fassung enthaelt nur ihre Sprache: TXT waehlt beim Uebersetzen. */
#pragma once
#ifndef AB_DE
#define AB_DE 0
#endif
#ifndef AB_CTRL_VIEW
#define AB_CTRL_VIEW 0
#endif
#if AB_DE
#define TXT(de, en) de
#else
#define TXT(de, en) en
#endif
