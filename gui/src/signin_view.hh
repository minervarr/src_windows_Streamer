#pragma once
// First-run sign-in: shown instead of Search until an account has a session. Pure drawing; the fields are the
// Settings screen's (FieldEmail, FieldPassword), so the same typing and Sign-in action serve both.
#include <string>
#include <vector>

#include "canvas.hh"
#include "views.hh"   // Hit, SettingsField

namespace gui {

enum SignInAction : int { ActSignInAdvanced = 9100 };

void draw_signin(Canvas& c, const Rect& area, const widgets::TextFieldState fields[FieldCount], int focusedField,
                 const std::string& error, int hoveredAction, bool pointerDown, float rowH, std::vector<Hit>& hits);

} // namespace gui
