#pragma once
// Pixel art for the game, the screensaver and the Clawd alarm page (trip_pix.h format: '.' clear,
// '0'..'9' palette index). The Clawd body is the 15 x 13 creature from the
// splash's "idle breathe" animation (splash_animations.h, claudepix); the
// other poses are drawn from it. Everything else here is original.

#include "trip_pix.h"
#if TRIP_BUDDY

// Clawd palette: 1 body, 2 eyes. Index 0 unused.
static const uint16_t CLAWD_PAL[10]  = {0, 0xDBAA, 0x0861, 0, 0, 0, 0, 0, 0, 0};
static const uint16_t GOLDEN_PAL[10] = {0, 0xFEA0, 0x0861, 0, 0, 0, 0, 0, 0, 0};

// Standing, arms down (from the splash art).
static const PixArt CLAWD_A = {15, 13,
    "..11111111111.."
    "..11111111111.."
    "..11211111211.."
    "111121111121111"
    "111111111111111"
    "111111111111111"
    "1.11111111111.1"
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "..1..1...1..1.."
    "..1..1...1..1.."
    "..1..1...1..1.."};

// Arms up, legs apart: the other step of the march, and the wave.
static const PixArt CLAWD_B = {15, 13,
    "..11111111111.."
    "1.11111111111.1"
    "111121111121111"
    "..11211111211.."
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    ".1...1...1...1."
    ".1...1...1...1."
    ".1...1...1...1."};

// Eyes shut (a blink while peeking).
static const PixArt CLAWD_BLINK = {15, 13,
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "111121111121111"
    "111111111111111"
    "111111111111111"
    "1.11111111111.1"
    "..11111111111.."
    "..11111111111.."
    "..11111111111.."
    "..1..1...1..1.."
    "..1..1...1..1.."
    "..1..1...1..1.."};

// Curled up asleep: a loaf with closed eyes.
static const PixArt CLAWD_SLEEP = {15, 8,
    "...111111111..."
    ".1111111111111."
    "111111111111111"
    "112211111122111"
    "111111111111111"
    "111111111111111"
    ".1111111111111."
    "..1.1.....1.1.."};

// Fallen over on his back, legs in the air (the banana peel).
static const PixArt CLAWD_FLOP = {15, 8,
    "..1..1...1..1.."
    "..1..1...1..1.."
    "..11111111111.."
    "1.11111111111.1"
    "111111111111111"
    "111121111121111"
    "..11211111211.."
    "..11111111111.."};

// The loaf, eyes open / one row open (waking up on the alarm page).
static const PixArt CLAWD_LOAF_OPEN = {15, 8,
    "...111111111..."
    ".1111111111111."
    "111211111112111"
    "111211111112111"
    "111111111111111"
    "111111111111111"
    ".1111111111111."
    "..1.1.....1.1.."};
static const PixArt CLAWD_LOAF_PEEK = {15, 8,
    "...111111111..."
    ".1111111111111."
    "111111111111111"
    "111211111112111"
    "111111111111111"
    "111111111111111"
    ".1111111111111."
    "..1.1.....1.1.."};

// Props for the alarm page's mini Clawds (3 red, 4 blue, 5 yellow, 6 brown,
// 7 straw, 8 white, 9 water).
static const uint16_t PROP_PAL[10] = {0, 0, 0, 0xF8C3, 0x3A9F, 0xFEA0, 0x9A84, 0xE5CC, 0xFFFF, 0x2C9F};
static const PixArt BOOK = {9, 6,
    "........."
    "8888.8888"
    "445555544"
    "444444444"
    "444444444"
    "444444444"};
static const PixArt BOOK_FLIP = {9, 6,
    "....88..."
    "8888.8888"
    "445555544"
    "444444444"
    "444444444"
    "444444444"};
static const PixArt PEEL = {7, 4,
    "...6..."
    "..555.."
    ".55.55."
    "5.....5"};
static const PixArt FISH = {6, 4,
    "....3."
    "3.3333"
    "333383"
    "3.333."};
static const PixArt STAR = {5, 5,
    "..5.."
    ".555."
    "55555"
    ".555."
    "..5.."};

// Hats (sit on row 0 of a standing Clawd, centred).
static const uint16_t HAT_PAL[10] = {0, 0, 0, 0xF8B2, 0xFFE0, 0xFFFF, 0xC618, 0, 0, 0};
static const PixArt PARTY_HAT = {7, 6,
    "...3..."
    "..343.."
    "..434.."
    ".34343."
    ".43434."
    "3434343"};
static const PixArt CHEF_HAT = {9, 6,
    ".555.555."
    "555555555"
    "555555555"
    ".5555555."
    "..55555.."
    "..66666.."};

// "z" for the sleeper.
static const uint16_t ZZZ_PAL[10] = {0, 0, 0, 0, 0, 0, 0x9D7F, 0, 0, 0};
static const PixArt ZZZ = {4, 4,
    "6666"
    "..6."
    ".6.."
    "6666"};

// A tiny bullet train for the rare ride-along (3 white body, 4 blue stripe,
// 5 window, 6 grey skirt). Nose points right; flip for leftward.
static const uint16_t TRAIN_PAL[10] = {0, 0, 0, 0xF7BE, 0x22DB, 0x3A6B, 0x8C71, 0, 0, 0};
static const PixArt TRAIN = {28, 8,
    "..3333333333333333333......."
    ".333553355335533553333333..."
    "3333553355335533553333333333"
    "3333333333333333333333333333"
    "4444444444444444444444444444"
    "3333333333333333333333333333"
    ".66666666666666666666666666."
    "..6..6...........6..6......."};

// ---- Game ----
// The player's ship: a little paper-boat rocket (3 hull, 4 window, 5 flame).
static const uint16_t SHIP_PAL[10] = {0, 0, 0, 0xEF7D, 0x4E7F, 0xFC60, 0, 0, 0, 0};
static const PixArt SHIP = {15, 10,
    ".......3......."
    "......333......"
    "......343......"
    ".....33433....."
    ".....33333....."
    "....3333333...."
    "...333333333..."
    "..33333333333.."
    ".333..555..333."
    ".33...555...33."};

// Sushi bomb: salmon nigiri falling rice-first (6 salmon, 7 stripe, 8 rice).
static const uint16_t SUSHI_PAL[10] = {0, 0, 0, 0, 0, 0, 0, 0xFC0E, 0xFE59, 0xF79E};
static const PixArt SUSHI = {5, 6,
    ".777."
    "78787"
    "77777"
    "99999"
    "99999"
    ".999."};

// A pop when something is hit.
static const uint16_t BURST_PAL[10] = {0, 0, 0, 0xFFE0, 0xFC60, 0xFFFF, 0, 0, 0, 0};
static const PixArt BURST = {9, 7,
    "3...5...3"
    ".3..4..3."
    "..4.5.4.."
    "54.545.45"
    "..4.5.4.."
    ".3..4..3."
    "3...5...3"};
#endif
