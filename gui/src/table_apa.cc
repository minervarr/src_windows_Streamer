#include "table_apa.hh"

#include <algorithm>

#include "text_compat.hh"
#include "text_util.hh"
#include "theme.hh"

namespace gui {

bool apaIsNumeric(const std::string& label) { return label == "Year" || label == "Time" || label == "Size" || label == "Tracks"; }

namespace {
Color alpha(Color c, float a) { return {c.r, c.g, c.b, a}; }
}

std::vector<widgets::TableRow> drawApaTable(Canvas& c, const Rect& area, const std::vector<widgets::TableColumn>& cols,
                                            const widgets::TableCellFn& cell, int rowCount, int sortColumn,
                                            bool sortAscending, float scrollPx, float rowH, int hoverRow,
                                            int hoverHeaderCol, const std::vector<float>* widthsPx,
                                            const ApaRows& rows) {
    std::vector<widgets::TableRow> visible;
    const float rule = std::max(1.0f, rowH * 0.035f);
    const float pad = theme::pad(rowH) * 0.6f;
    const float size = theme::textBody(rowH);
    const float side = rowH * 0.42f;

    const Rect header = widgets::tableHeaderRow(area, rowH);
    const auto colRects = widgets::tableHeaderColumnRects(header, cols, widthsPx);

    // Rule above the header, header, rule under the header.
    c.rect(area.x, area.y, area.w, rule * 1.5f, theme::kText);
    for (size_t i = 0; i < cols.size() && i < colRects.size(); ++i) {
        const Rect& r = colRects[i];
        if (i == 0) {
            const bool all = rows.selectableCount > 0 && rows.selectedCount >= rows.selectableCount;
            const bool some = rows.selectedCount > 0 && !all;
            theme::checkbox(c, r.x + r.w * 0.5f, r.y + r.h * 0.5f, side, all, hoverHeaderCol == 0, false, some);
            continue;
        }
        const std::string& label = cols[i].label;
        const float lw = textOf(c).textWidthStyled(label, size, FontStyle::Bold);
        const bool numeric = apaIsNumeric(label);
        const bool sorted = static_cast<int>(i) == sortColumn;
        const float glyph = sorted ? theme::gap(rowH) : 0.0f;
        float tx = numeric ? r.x + r.w - pad - lw - glyph : r.x + pad;
        textOf(c).textStyled(truncateToWidth(c, label, r.w - pad * 2 - glyph, size, FontStyle::Bold), tx,
                             r.y + (r.h - size) * 0.5f, size, hoverHeaderCol == static_cast<int>(i) ? theme::kAccent : theme::kText,
                             FontStyle::Bold);
        if (sorted) {
            const float gx = tx + std::min(lw, r.w - pad * 2 - glyph) + rowH * 0.15f, gy = r.y + r.h * 0.5f;
            const float aw = rowH * 0.09f, ah = rowH * 0.11f;
            if (sortAscending) c.triangle(gx - aw, gy + ah * 0.5f, gx + aw, gy + ah * 0.5f, gx, gy - ah * 0.5f, theme::kAccent);
            else c.triangle(gx - aw, gy - ah * 0.5f, gx + aw, gy - ah * 0.5f, gx, gy + ah * 0.5f, theme::kAccent);
        }
    }
    c.rect(area.x, header.y + header.h - rule, area.w, rule, theme::kText);

    // Body.
    const Rect body = {area.x, area.y + rowH, area.w, area.h - rowH};
    float lastBottom = body.y;
    for (int row = 0; row < rowCount; ++row) {
        const float ry = body.y + row * rowH - scrollPx;
        if (ry < body.y - 0.5f || ry + rowH > body.y + body.h + 0.5f) continue;   // only whole rows: text does not clip
        const Rect rr = {body.x, ry, body.w, rowH};
        const bool sel = rows.selected && rows.selected(row);
        const bool owned = rows.owned && rows.owned(row);
        if (sel) c.rect(rr.x, rr.y, rr.w, rr.h, alpha(theme::kAccent, 0.12f), rowH * 0.12f);
        else if (row == hoverRow) c.rect(rr.x, rr.y, rr.w, rr.h, alpha(theme::kText, 0.05f), rowH * 0.12f);
        for (size_t i = 0; i < cols.size() && i < colRects.size(); ++i) {
            const Rect& r = colRects[i];
            if (i == 0) {
                const float cx = r.x + r.w * 0.5f, cy = ry + theme::pad(rowH);
                if (owned) theme::ownedIcon(c, cx, cy, side);
                else theme::checkbox(c, cx, cy, side, sel, row == hoverRow);
                continue;
            }
            const std::string text = cell(row, static_cast<int>(i));
            if (text.empty()) continue;
            const bool numeric = apaIsNumeric(cols[i].label);
            const std::string shown = truncateToWidth(c, text, r.w - pad * 2, size, FontStyle::Roman);
            const float tw = textOf(c).textWidth(shown, size);
            const float tx = numeric ? r.x + r.w - pad - tw : r.x + pad;
            textOf(c).text(shown, tx, ry + (rowH - size) * 0.5f, size, owned ? theme::kDim : theme::kText);
        }
        visible.push_back({rr, row});
        lastBottom = ry + rowH;
    }
    // Rule under the last row (or at the bottom of the viewport when the list continues).
    const bool more = (rowCount * rowH - scrollPx) > body.h + 0.5f;
    const float endY = more ? body.y + body.h : std::max(lastBottom, body.y + theme::gap(rowH));
    c.rect(area.x, endY - rule * 0.5f, area.w, rule * 1.5f, theme::kText);
    return visible;
}

} // namespace gui
