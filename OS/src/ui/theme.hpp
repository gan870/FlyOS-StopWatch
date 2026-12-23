// theme.hpp - Google Material 3 Dark / Pixel Watch 3 design tokens
//
// Pure AMOLED #000000 base with soft tonal elevation cards (no harsh borders),
// Google Material You pastel accents with crisp dark on-accent ink.
#pragma once

#include "core/canvas.hpp"

namespace m5sw::ui::theme {

using render::Color;
using render::rgba;

// ---- Material 3 Dark AMOLED surface hierarchy ----
inline constexpr Color kBg = rgba(0, 0, 0);               // True black (AMOLED off)
inline constexpr Color kSurfaceLow = rgba(16, 18, 22);    // #101216
inline constexpr Color kCard = rgba(27, 29, 34);          // #1B1D22 surface-container
inline constexpr Color kCardHigh = rgba(38, 41, 48);      // #262930 surface-container-high
inline constexpr Color kCardHighest = rgba(52, 56, 65);   // #343841 surface-container-highest
inline constexpr Color kCardAlt = kCardHigh;

// ---- Google Material 3 Expressive Accents ----
inline constexpr Color kAccent = rgba(168, 199, 250);       // M3 Blue Primary #A8C7FA
inline constexpr Color kOnAccent = rgba(6, 46, 111);        // #062E6F
inline constexpr Color kAccentContainer = rgba(23, 55, 108);// #17376C
inline constexpr Color kAccentStrong = rgba(66, 133, 244);  // Google Blue #4285F4
inline constexpr Color kAccentSoft = rgba(168, 199, 250, 48);

inline constexpr Color kWarm = rgba(253, 214, 99);          // Google Yellow #FDD663
inline constexpr Color kOrange = rgba(255, 182, 132);       // M3 Coral/Amber #FFB684
inline constexpr Color kOrangeStrong = rgba(255, 128, 70);  // #FF8046
inline constexpr Color kGood = rgba(125, 219, 152);         // M3 Mint Green #7DDB98
inline constexpr Color kOnGood = rgba(6, 56, 26);           // #06381A
inline constexpr Color kGoodContainer = rgba(19, 64, 34);   // #134022
inline constexpr Color kDanger = rgba(242, 139, 130);       // M3 Red #F28B82
inline constexpr Color kDangerContainer = rgba(78, 28, 25); // #4E1C19
inline constexpr Color kSky = rgba(127, 207, 255);          // Weather Sky #7FCFFF
inline constexpr Color kOnSky = rgba(0, 50, 82);            // #003252
inline constexpr Color kSkyContainer = rgba(14, 54, 80);    // #0E3650
inline constexpr Color kTeal = rgba(124, 222, 219);         // BT Teal #7CDEDB
inline constexpr Color kPink = rgba(242, 184, 230);         // Music Lavender/Pink #F2B8E6
inline constexpr Color kOnPink = rgba(78, 25, 69);          // #4E1945
inline constexpr Color kCoral = rgba(255, 180, 171);        // Gallery Coral #FFB4AB
inline constexpr Color kAqua = rgba(123, 214, 238);         // Browser Aqua #7BD6EE

// ---- Text hierarchy (M3 Dark on-surface) ----
inline constexpr Color kTextPrimary = rgba(227, 229, 234);   // #E3E5EA
inline constexpr Color kTextSecondary = rgba(188, 194, 206); // #BCC2CE
inline constexpr Color kTextMuted = rgba(132, 139, 152);     // #848B98
inline constexpr Color kOutline = rgba(62, 67, 77);          // Subtle M3 outline-variant

// ---- Legacy aliases (keep compatibility) ----
inline constexpr Color kGlassTint = rgba(255, 255, 255, 0);
inline constexpr Color kGlassTintStrong = rgba(255, 255, 255, 16);
inline constexpr Color kGlassBorder = rgba(62, 67, 77, 0);   // No harsh borders by default!
inline constexpr Color kGlassBorderBright = rgba(255, 255, 255, 28);
inline constexpr Color kHighlightTop = rgba(255, 255, 255, 0);
inline constexpr Color kHighlightBottom = rgba(255, 255, 255, 0);
inline constexpr Color kShadow = rgba(0, 0, 0, 0);

// ---- Material 3 Wear OS shape & spacing ----
inline constexpr int kCardRadius = 26;
inline constexpr int kChipRadius = 22;
inline constexpr int kTileRadius = 28;
inline constexpr int kIconTile = 64;
inline constexpr int kBackdropBlur = 0;

inline constexpr int kPad = 18;
inline constexpr int kRowHeight = 58;
inline constexpr int kTopPillHeight = 32;

}  // namespace m5sw::ui::theme
