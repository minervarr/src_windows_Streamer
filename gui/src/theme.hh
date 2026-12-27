#pragma once
#include "text_compat.hh"   // textOf(canvas)
// Streamer's visual identity — single source of truth, shared by every
// screen. Black background, white text; every button shares one flat
// treatment (a `kPanel` fill plus a thin accent-colored bar) instead of a
// gradient fill — a large solid-bright button is the worst case for OLED
// panels (constant per-pixel current draw, plus burn-in risk on static
// chrome like buttons and headers), so fills stay dark and only a 2-4px bar
// carries color. `kAccent` marks primary/interactive actions; `kDanger` is
// reserved for destructive actions and error text only.

#include "canvas.hh"
#include "widgets.hh"

#include <algorithm>

namespace theme {

// ── Palette ──────────────────────────────────────────────────────────────────
inline constexpr Color kBackground = {0.0f, 0.0f, 0.0f, 1.0f};  // #000000
inline constexpr Color kText       = {1.0f, 1.0f, 1.0f, 1.0f};  // #ffffff
inline constexpr Color kAccent     = col::green;  // single primary-action accent
inline constexpr Color kDanger     = col::red;    // destructive actions / errors only

// Panels/tracks/dim text need to read against pure black without being
// invisible or clashing with the accent — desaturated grays, not part of
// the accent family.
inline constexpr Color kPanel = {0.12f, 0.12f, 0.12f, 1.0f};
inline constexpr Color kTrack = {0.22f, 0.22f, 0.22f, 1.0f};
inline constexpr Color kDim   = {0.55f, 0.55f, 0.55f, 1.0f};

// Widget style structs wired to the palette above, ready to pass to any
// widgets:: draw call in place of the k*Default ones.
inline constexpr widgets::ToggleStyle kToggle{kAccent, kTrack, kText};
inline constexpr widgets::StepperStyle kStepper{kPanel, kText, kTrack, kText};
inline constexpr widgets::SliderStyle kSlider{kTrack, kAccent, kText, kDim};
inline constexpr widgets::SegmentedStyle kSegmented{kAccent, kPanel, kBackground, kDim};
inline constexpr widgets::DropdownStyle kDropdown{kText, kTrack, kPanel, kText, kDim};
inline constexpr widgets::TextFieldStyle kTextField{kTrack, kText, kDim, kAccent};
inline constexpr widgets::ScrollListStyle kScrollList{
    /*background=*/kPanel, /*rowText=*/kText, /*hoverBg=*/kTrack, /*hoverText=*/kText,
    /*selection=*/widgets::ListSelectionStyle::Pill,
    /*pillColor=*/kAccent, /*pillText=*/kBackground,
    /*borderSelected=*/kAccent, /*borderUnselected=*/kDim,
    /*selectedBar=*/kAccent,
};

// ── Type scale ───────────────────────────────────────────────────────────────
// One scale computed from window height (fractions, not fixed pixels) so
// text stays proportionate across window sizes — same idea as scanersito's
// TypeScale.
struct TypeScale {
  float display, title, body, small, caption;

  static TypeScale fromHeight(float h) {
    return {h * 0.050f, h * 0.032f, h * 0.022f, h * 0.017f, h * 0.013f};
  }
};

// ── Spacing and text scale ───────────────────────────────────────────────────
// Everything is a multiple of `rowH` (the height of one control, itself derived from the window), so a drawing never
// invents its own margin. Use these instead of literals like rowH * 0.37f.
inline float gap(float rowH)    { return rowH * 0.25f; }   // between related controls
inline float pad(float rowH)    { return rowH * 0.5f; }    // inner margin of a control or panel
inline float section(float rowH){ return rowH * 0.9f; }    // between groups
inline float radius(float rowH) { return rowH * 0.25f; }   // every control and panel has the same corner
inline float textTitle(float rowH)   { return rowH * 0.7f; }
inline float textHeading(float rowH) { return rowH * 0.5f; }
inline float textBody(float rowH)    { return rowH * 0.4f; }
inline float textSmall(float rowH)   { return rowH * 0.32f; }

// ── Buttons ──────────────────────────────────────────────────────────────────
// ONE treatment for every button, chip, tab and sidebar entry: a rounded `kPanel` fill and the label. Primary (the one
// main action of a screen) is the accent fill with dark text, exactly like the active segment of a segmented control;
// Danger only colours the label. Hover and press step the fill (kPanel -> kTrack -> lighter); disabled dims the label.
enum class ButtonKind { Primary, Secondary, Danger };

struct ButtonState {
  bool hovered  = false;
  bool pressed  = false;
  bool disabled = false;
};

// Nudges a color toward white by `t` (0..1).
inline Color brighten(Color c, float t) {
  return {c.r + (1.0f - c.r) * t, c.g + (1.0f - c.g) * t,
          c.b + (1.0f - c.b) * t, c.a};
}

inline void button(Canvas& c, float x, float y, float w, float h,
                   std::string_view label, ButtonKind kind = ButtonKind::Secondary,
                   ButtonState state = {}, float /*radius: ignored, see theme::radius*/ = 0.0f) {
  Color bg = kind == ButtonKind::Primary ? kAccent : kPanel;
  Color labelColor = kind == ButtonKind::Primary ? kBackground : kind == ButtonKind::Danger ? kDanger : kText;
  if (state.disabled) {
    bg = kind == ButtonKind::Primary ? Color{0.2f, 0.35f, 0.25f, 1.0f} : kPanel;
    labelColor = kDim;
  } else if (state.pressed) {
    bg = kind == ButtonKind::Primary ? brighten(kAccent, 0.35f) : Color{0.32f, 0.32f, 0.32f, 1.0f};
  } else if (state.hovered) {
    bg = kind == ButtonKind::Primary ? brighten(kAccent, 0.15f) : kTrack;
  }
  c.rect(x, y, w, h, bg, h * 0.25f);
  float s = std::min(h * 0.38f, 40.0f);
  textOf(c).textCentered(label, x + w * 0.5f, y + (h - s) * 0.5f, s, labelColor);
}

// ── Checkbox ─────────────────────────────────────────────────────────────────
// A real box: outlined when empty, accent-filled with a tick when checked. `dim` is for a row that cannot be changed.
inline void checkbox(Canvas& c, float cx, float cy, float side, bool checked, bool hovered = false, bool dim = false,
                     bool mixed = false) {
  const float x = cx - side * 0.5f, y = cy - side * 0.5f, r = side * 0.2f, t = std::max(1.5f, side * 0.09f);
  const Color edge = dim ? kTrack : (checked || mixed ? kAccent : (hovered ? kText : kDim));
  if (checked || mixed) {
    c.rect(x, y, side, side, dim ? kTrack : kAccent, r);
  } else {
    c.rect(x, y, side, side, edge, r);
    c.rect(x + t, y + t, side - 2 * t, side - 2 * t, kBackground, std::max(0.0f, r - t));
  }
  if (checked) {
    c.segment(x + side * 0.24f, y + side * 0.52f, x + side * 0.43f, y + side * 0.72f, t * 1.2f, kBackground);
    c.segment(x + side * 0.43f, y + side * 0.72f, x + side * 0.77f, y + side * 0.28f, t * 1.2f, kBackground);
  } else if (mixed) {
    c.rect(x + side * 0.25f, cy - t * 0.6f, side * 0.5f, t * 1.2f, kBackground);
  }
}

// An item that is already on disk: a circle with a tick, in the dim colour (replaces the old "Tuyo" text).
inline void ownedIcon(Canvas& c, float cx, float cy, float side) {
  const float r = side * 0.5f, t = std::max(1.5f, side * 0.1f);
  c.rect(cx - r, cy - r, side, side, kTrack, r);
  c.segment(cx - r * 0.45f, cy + r * 0.02f, cx - r * 0.1f, cy + r * 0.38f, t, kDim);
  c.segment(cx - r * 0.1f, cy + r * 0.38f, cx + r * 0.5f, cy - r * 0.35f, t, kDim);
}

} // namespace theme
