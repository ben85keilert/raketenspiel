// Texte und Zahlen für den Kindermodus: Körper, Faktenkarten, Reisepass.
// Die Zahlen der Faktenkarten stammen aus den NASA Planetary Fact Sheets
// (https://nssdc.gsfc.nasa.gov/planetary/factsheet/, abgerufen am 23.12.2026);
// umgerechnet ist nur in Tage, Grad Celsius und Kilogramm auf der Waage.
'use strict';

// Index wie im Physikkern: 0 Merkur, 1 Venus, 2 Erde, 3 Mars, 4 Mond; -1 Sonne
const BODY_INFO = [
  { name: 'Merkur', nom: 'der Merkur', auf: 'auf dem Merkur', gen: 'des Merkurs', dat: 'dem Merkur', akk: 'den Merkur', color: '#a79c91', minPx: 2.5 },
  { name: 'Venus', nom: 'die Venus', auf: 'auf der Venus', gen: 'der Venus', dat: 'der Venus', akk: 'die Venus', color: '#e6c273', minPx: 3 },
  { name: 'Erde', nom: 'die Erde', auf: 'auf der Erde', gen: 'der Erde', dat: 'der Erde', akk: 'die Erde', color: '#3f7fd6', minPx: 3.5 },
  { name: 'Mars', nom: 'der Mars', auf: 'auf dem Mars', gen: 'des Mars', dat: 'dem Mars', akk: 'den Mars', color: '#d2603f', minPx: 3 },
  { name: 'Mond', nom: 'der Mond', auf: 'auf dem Mond', gen: 'des Mondes', dat: 'dem Mond', akk: 'den Mond', color: '#c9c9c4', minPx: 2 },
];
const bodyName = (i) => (i < 0 ? 'Sonne' : BODY_INFO[i].name);

// Was die Waage zeigt, wenn sie auf der Erde 40 kg anzeigt: 40 kg × Schwerkraft / 9,8 m/s²
const FACTS = {
  0: { // Merkur
    title: 'Merkur',
    lines: [
      'Ein Tag von Sonnenaufgang zu Sonnenaufgang dauert hier 176 Erdtage – doppelt so lang wie ein Merkurjahr (88 Tage).',
      'Merkur ist der schnellste Planet: 47,4 km/s. Darum war das Abbremsen so teuer.',
      'Eine Waage, die auf der Erde 40 kg anzeigt, zeigt hier 15 kg. Im Mittel ist es 167 °C heiß.',
    ],
  },
  1: { // Venus
    title: 'Venus',
    lines: [
      'Die Venus dreht sich rückwärts und sehr langsam: einmal in 243 Erdtagen. Die Sonne geht im Westen auf.',
      'Mit 464 °C ist sie heißer als der Merkur, obwohl der näher an der Sonne ist. Der Luftdruck ist 92-mal so hoch wie auf der Erde.',
      'Eine Waage, die auf der Erde 40 kg anzeigt, zeigt hier 36 kg.',
    ],
  },
  2: { // Erde
    title: 'Erde',
    lines: [
      'Willkommen zu Hause: 15 °C im Mittel, ein Tag hat 24 Stunden, ein Mond.',
      'Die Erde ist mit 29,8 km/s um die Sonne unterwegs. Das sind über 100 000 km/h, und du fliegst immer mit.',
    ],
  },
  3: { // Mars
    title: 'Mars',
    lines: [
      'Ein Marstag ist fast so lang wie ein Erdtag: 24,7 Stunden. Ein Marsjahr dauert 687 Erdtage.',
      'Eine Waage, die auf der Erde 40 kg anzeigt, zeigt hier 15 kg.',
      'Im Mittel ist es −65 °C kalt, und der Luftdruck ist hundertmal kleiner als auf der Erde. Der Mars hat zwei Monde.',
    ],
  },
  4: { // Mond
    title: 'Mond',
    lines: [
      'Ein Tag von Sonnenaufgang zu Sonnenaufgang dauert hier 29,5 Erdtage.',
      'Eine Waage, die auf der Erde 40 kg anzeigt, zeigt hier nur 6,5 kg.',
      'Am Äquator schwankt die Temperatur zwischen −178 °C und +117 °C. Der echte Mond ist 384 400 km von der Erde entfernt.',
    ],
  },
  '-1': { // Sonne
    title: 'Sonne',
    lines: [
      'Die Oberfläche ist rund 5500 °C heiß, das Innere 15,7 Millionen Grad.',
      'Die Schwerkraft an der Oberfläche ist 28-mal so stark wie auf der Erde. Um von dort wegzukommen, bräuchte man 617,6 km/s.',
    ],
  },
};

// Reisepass: Reihenfolge = vorgeschlagene Reihenfolge der Ziele; short steht unter dem Stempel
const MISSIONS = [
  { id: 'start', short: 'Abheben', icon: '🚀', title: 'Abheben', goal: 'Verlasse das Schwerefeld der Erde.' },
  { id: 'umlauf', short: 'Runde', icon: '🔄', title: 'Einmal rundherum', goal: 'Flieg eine volle Runde um die Erde oder einen anderen Körper, ohne aufzusetzen.' },
  { id: 'mond', short: 'Mond', icon: '🌙', title: 'Mondlandung', goal: 'Lande auf dem Mond.' },
  { id: 'mars', short: 'Mars', icon: '🔴', title: 'Marslandung', goal: 'Lande auf dem Mars.' },
  { id: 'heimkehr', short: 'Heimkehr', icon: '🏠', title: 'Heimkehr', goal: 'Lande wieder auf der Erde, nachdem du woanders gelandet bist.' },
  { id: 'venus', short: 'Venus', icon: '🟡', title: 'Venuslandung', goal: 'Lande auf der Venus.' },
  { id: 'schwung', short: 'Schwung', icon: '🪃', title: 'Schwung holen', goal: 'Flieg ohne Schub so an einem Planeten vorbei, dass du danach mindestens 1 km/s schneller um die Sonne bist.' },
  { id: 'merkur', short: 'Merkur', icon: '⚫', title: 'Merkurlandung', goal: 'Lande auf dem Merkur – dem am schwersten erreichbaren Planeten.' },
  { id: 'sonne', short: 'Sonne', icon: '☀️', title: 'Sonnentaucher', goal: 'Steuere die Rakete in die Sonne.' },
  { id: 'sterne', short: 'Sterne', icon: '✨', title: 'Zu den Sternen', goal: 'Verlasse das Sonnensystem mit mehr als Fluchtgeschwindigkeit.' },
];
const LANDING_MISSION = { 0: 'merkur', 1: 'venus', 3: 'mars', 4: 'mond' };
