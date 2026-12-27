#include "signin_view.hh"

#include "text_compat.hh"
#include "theme.hh"
#include "ui_text.hh"

namespace gui {

namespace {
widgets::TextFieldState maskedCopy(const widgets::TextFieldState& f) {
    widgets::TextFieldState m = f;
    size_t n = 0;
    for (size_t i = 0; i < f.text.size(); ++i) if ((static_cast<unsigned char>(f.text[i]) & 0xC0) != 0x80) ++n;
    m.text.assign(n, '*');
    m.cursorByte = n;
    m.selectionAnchor = n;
    return m;
}
} // namespace

void draw_signin(Canvas& c, const Rect& area, const widgets::TextFieldState fields[FieldCount], int focusedField,
                 const std::string& error, int hoveredAction, bool pointerDown, float rowH, std::vector<Hit>& hits) {
    const float w = std::min(area.w, rowH * 14.0f);
    const float x = area.x + (area.w - w) * 0.5f;
    float y = area.y + area.h * 0.18f;
    textOf(c).textCentered("Streamer", x + w * 0.5f, y, rowH * 1.1f, theme::kAccent);
    y += rowH * 1.9f;
    textOf(c).textCentered(ui::text(ui::Text::SignInTitle), x + w * 0.5f, y, rowH * 0.42f, theme::kText);
    y += rowH * 1.0f;
    const float fh = rowH * 1.25f;
    Rect er = {x, y, w, fh};
    widgets::drawTextField(c, er, fields[FieldEmail], focusedField == FieldEmail, ui::text(ui::Text::Email), theme::kTextField);
    hits.push_back({er, ActFieldFocusBase + FieldEmail});
    y += fh + theme::gap(rowH);
    Rect pr = {x, y, w, fh};
    widgets::drawTextField(c, pr, maskedCopy(fields[FieldPassword]), focusedField == FieldPassword,
                           ui::text(ui::Text::Password), theme::kTextField);
    hits.push_back({pr, ActFieldFocusBase + FieldPassword});
    y += fh + theme::pad(rowH);
    Rect br = {x, y, w, fh * 1.1f};
    const bool hov = hoveredAction == ActLoginWithPassword;
    theme::button(c, br.x, br.y, br.w, br.h, ui::text(ui::Text::SignIn), theme::ButtonKind::Primary,
                  {hov, hov && pointerDown, false}, br.h * 0.2f);
    hits.push_back({br, ActLoginWithPassword});
    y += br.h + theme::pad(rowH);
    if (!error.empty()) {
        textOf(c).textCentered(error, x + w * 0.5f, y, theme::textSmall(rowH), theme::kDanger);
        y += rowH * 0.7f;
    }
    Rect ar = {x, y, w, rowH * 0.9f};
    textOf(c).textCentered(ui::text(ui::Text::AdvancedAppId), ar.x + ar.w * 0.5f, ar.y + rowH * 0.2f, theme::textSmall(rowH),
                           hoveredAction == ActSignInAdvanced ? theme::kText : theme::kDim);
    hits.push_back({ar, ActSignInAdvanced});
    textOf(c).textCentered(ui::text(ui::Text::SignInOnce), x + w * 0.5f, area.y + area.h - rowH * 1.2f, theme::textSmall(rowH),
                           theme::kDim);
}

} // namespace gui
