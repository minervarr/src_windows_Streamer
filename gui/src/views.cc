#include "views.hh"
#include "table_apa.hh"
#include <functional>
#include "ui_text.hh"
#include "selection_summary.hh"
#include "theme.hh"

#include "animated_float.hh"
#include "text_compat.hh"  // textOf(canvas): text left Canvas (text_font.hh has FontStyle)
#include "text_util.hh"  // truncateToWidth
#include "ui_orientation.hh"  // app_shell: the ONE portrait/landscape rule

#include <query_dsl.hh>  // Describe: the "understood as" line
#include <search.hh>  // search::fmt_duration

#include <algorithm>
#include <cmath>

namespace gui {

// Below this a column shows an ellipsis and nothing else. Used both by the
// drag-to-resize clamp further down and by searchTableColumnsFor(), which is
// the point: "too narrow to read" is one number, not two opinions.
constexpr float kMinColumnPx = 48.0f;

const std::vector<widgets::TableColumn>& searchTableColumns() {
    // Ordered by how much a reader needs them, most first. That order is also
    // the order they are DROPPED in when the window is too narrow to pay for
    // them — see searchTableColumnsFor() — so it is load-bearing, not cosmetic.
    static const std::vector<widgets::TableColumn> cols = {
        {"Sel", 0.5f}, {"Title", 2.2f}, {"Artist", 1.6f}, {"Album", 1.6f}, {"Year", 1.0f},
        {"Time", 1.05f}, {"Quality", 1.15f}, {"Label", 1.2f}, {"Genre", 1.0f}, {"Explicit", 0.8f},
        {"Type", 0.8f}, {"Country", 0.8f}, {"Date", 0.8f},
    };
    return cols;
}

std::vector<widgets::TableColumn> searchTableColumnsFor(float widthPx) {
    // As many columns as the width can show LEGIBLY, never all eleven squeezed.
    //
    // Eleven columns across a 720 px phone gives the first one 32 px, and the
    // measured result is a header row of seven ellipses: every cell truncated
    // to nothing, so the table shows less information than three columns would
    // have. Dropping is strictly better than squeezing — a column you cannot
    // read is not a column.
    //
    // Driven by the WIDTH and nothing else, which is what makes it the same
    // rule everywhere: a narrow desktop window shows exactly what the phone
    // shows, and a tablet in landscape shows exactly what the desktop shows.
    // No platform is asked, so no platform can disagree.
    std::vector<widgets::TableColumn> cols = searchTableColumns();

    // Sel, Title and Artist stay whatever happens. Selection is the only way
    // to act on a row, and a result you cannot identify is not a result — at
    // that point the screen has failed regardless of how it is laid out.
    constexpr size_t kAlwaysShown = 3;

    while (cols.size() > kAlwaysShown) {
        float sum = 0.0f, smallest = cols.front().weight;
        for (const auto& c : cols) {
            sum += c.weight;
            smallest = std::min(smallest, c.weight);
        }
        // The narrowest column is the one that fails first, so it decides.
        if (sum <= 0.0f || widthPx * (smallest / sum) >= kMinColumnPx) break;
        cols.pop_back();
    }
    return cols;
}

namespace {

const ui::Text kExamples[] = {ui::Text::ExampleThreeMin, ui::Text::ExampleMoreThanFive, ui::Text::ExampleSince2010,
                              ui::Text::ExampleHires, ui::Text::ExampleNoExplicit, ui::Text::ExampleBetween};
constexpr int kExampleCount = 6;

// The table draws cells with no shrink (nominal size) and real ellipsis —
// "cut until the column width" rather than shrinking text down, matching
// widgets.cc's own cell metrics (s = rowH*0.36f, pad = rowH*0.25f) so the
// hover-reveal check below tests exactly what got truncated on screen.
constexpr widgets::TextFit kCellFit{/*shrink=*/false, /*minScale=*/1.0f, /*ellipsis=*/true};
constexpr float kCellTextScale = 0.36f;
constexpr float kCellPadScale  = 0.25f;
constexpr float kResizeStripPx = 6.0f;

std::string cellForResult(const search::SearchController& ctl, int row, int col) {
    const auto& r = ctl.results()[(size_t)row];
    switch (col) {
        case 0:  return std::string();   // drawn as a checkbox by drawApaTable
        case 1:  return r.title;
        case 2:  return r.artist;
        case 3:  return r.album;
        case 4:  return r.year > 0 ? std::to_string(r.year) : std::string();
        case 5:  return search::fmt_duration(r.duration);
        case 6:  return r.hires ? "Hi-Res" : "";
        case 7:  return r.label;
        case 8:  return r.genre;
        case 9:  return r.explicit_ ? "yes" : "no";
        case 10: return r.type;
        case 11: return r.country;
        case 12: return r.date;
        default: return "";
    }
}

// widgets::SortColumn ordering must track search::SortColumn (see the table
// header -> ActTableHeaderBase + col dispatch in gui_main.cc); this maps a
// clicked column index back to what SearchController::sort() expects.
search::SortColumn sortColumnForIndex(int col) {
    using SC = search::SortColumn;
    switch (col) {
        case 1: return SC::Title;
        case 2: return SC::Artist;
        case 3: return SC::Album;
        case 4: return SC::Year;
        case 5: return SC::Duration;
        case 6: return SC::HiRes;
        case 7: return SC::Label;
        case 8: return SC::Genre;
        case 9: return SC::Explicit;
        case 10: return SC::Type;
        case 11: return SC::Country;
        case 12: return SC::Date;
        default: return SC::None;
    }
}

int indexForSortColumn(search::SortColumn sc) {
    using SC = search::SortColumn;
    switch (sc) {
        case SC::Title: return 1; case SC::Artist: return 2; case SC::Album: return 3;
        case SC::Year: return 4; case SC::Duration: return 5; case SC::HiRes: return 6;
        case SC::Label: return 7; case SC::Genre: return 8; case SC::Explicit: return 9;
        case SC::Type: return 10; case SC::Country: return 11; case SC::Date: return 12; default: return -1;
    }
}

// Hover/press feedback for one button: `action` is the Hit action id this
// button pushes into `hits` (see gui.hh's Action/SettingsAction enums).
theme::ButtonState btnState(int hoveredAction, bool pointerDown, int action, bool disabled = false) {
    bool hov = !disabled && hoveredAction == action;
    return {hov, hov && pointerDown, disabled};
}

// Whether `raw` would be truncated by kCellFit inside a cell `cellW` wide —
// mirrors widgets.cc's drawSortableTable cell metrics exactly so this tests
// what actually got drawn, not an approximation of it.
bool cellIsTruncated(Canvas& c, const std::string& raw, float cellW, float rowH) {
    float size = rowH * kCellTextScale;
    float maxW = cellW - rowH * kCellPadScale * 2.0f;
    return truncateToWidth(c, raw, maxW, size, FontStyle::Roman) != raw;
}

} // namespace

// Exposed so gui_main.cc's click dispatch can map a header hit back to the
// SearchController::SortColumn without duplicating the table's column layout.
search::SortColumn sortColumnForTableIndex(int col) { return sortColumnForIndex(col); }

void draw_search(Canvas& c, const Rect& fullArea, const search::SearchController& ctl,
                 const widgets::TextFieldState& queryField, bool queryFocused,
                 int typePickerIndex, float tableScrollPx, float rowH,
                 int hoverRow, int hoverHeaderCol, int hoveredAction,
                 const PointerState& pointer, float dtSeconds,
                 TableInteraction& table,
                 const std::vector<std::string_view>& countryOptions,
                 int countryPickerIndex, const std::string& quality,
                 std::vector<Hit>& hits) {
    // Wide windows keep the selection in a panel on the right (what is picked, how long, how big, and the Download
    // button); narrow ones keep the bottom bar. The same rule on every platform: it asks the window, not the OS.
    const bool wide = fullArea.w >= rowH * 22.0f;
    const float panelW = wide ? std::clamp(fullArea.w * 0.27f, rowH * 7.0f, rowH * 9.5f) : 0.0f;
    const float panelGap = wide ? rowH * 0.4f : 0.0f;
    const Rect area = {fullArea.x, fullArea.y, fullArea.w - panelW - panelGap, fullArea.h};
    float pad = area.h * 0.015f;
    float y = area.y;

    // ── Search box + cheatsheet toggle + submit ─────────────────────────────
    float fieldH = rowH * 1.2f;
    float cheatBtnW = 0.0f, submitBtnW = area.w * 0.12f, filtersBtnW = area.w * 0.18f;
    Rect fieldRect = {area.x, y, area.w - cheatBtnW - submitBtnW - filtersBtnW - pad * 3.0f, fieldH};
    Rect filtersRect = {fieldRect.x + fieldRect.w + pad, y, filtersBtnW, fieldH};
    Rect cheatRect = {filtersRect.x + filtersRect.w + pad, y, cheatBtnW, fieldH};
    Rect submitRect = {cheatRect.x + cheatRect.w + pad, y, submitBtnW, fieldH};

    widgets::drawTextField(c, fieldRect, queryField, queryFocused,
                           ui::text(ui::Text::SearchHint),
                           theme::kTextField);
    hits.push_back({fieldRect, ActQueryFieldClick});
    {
        const int active = ctl.active_filter_count();
        const std::string label = active ? "Filters (" + std::to_string(active) + ")" : std::string("Filters");
        theme::button(c, filtersRect.x, filtersRect.y, filtersRect.w, filtersRect.h, label,
                      (ctl.filters_open() || active) ? theme::ButtonKind::Primary : theme::ButtonKind::Secondary,
                      btnState(hoveredAction, pointer.down, ActToggleFilters), fieldH * 0.2f);
        hits.push_back({filtersRect, ActToggleFilters});
    }
    theme::button(c, submitRect.x, submitRect.y, submitRect.w, submitRect.h, "Search",
                 theme::ButtonKind::Primary, btnState(hoveredAction, pointer.down, ActSubmitSearch),
                 fieldH * 0.2f);
    hits.push_back({submitRect, ActSubmitSearch});
    y += fieldH + pad;

    // ── Type picker ──────────────────────────────────────────────────────────
    Rect typeRow = {area.x, y, area.w, rowH * 0.9f};
    widgets::drawSegmented(c, typeRow, kTypePickerOptions, kTypePickerCount, typePickerIndex,
                           theme::kSegmented);
    auto typeRects = widgets::segmentRects(typeRow, kTypePickerCount);
    for (int i = 0; i < kTypePickerCount; i++) hits.push_back({typeRects[(size_t)i], ActTypePickerBase + i});
    y += typeRow.h + pad;

    // ── Country picker ───────────────────────────────────────────────────────
    // Availability is regional, so which account answers decides what the
    // catalog even contains. Hidden below two options because a single-account
    // setup has no region choice worth making.
    if (countryOptions.size() > 1) {
        Rect countryRow = {area.x, y, area.w, rowH * 0.9f};
        widgets::drawSegmented(c, countryRow, countryOptions, countryPickerIndex,
                               theme::kSegmented);
        auto countryRects = widgets::segmentRects(countryRow, (int)countryOptions.size());
        for (size_t i = 0; i < countryOptions.size(); i++)
            hits.push_back({countryRects[i], ActCountryPickerBase + (int)i});
        y += countryRow.h + pad;
    }

    // ── Active filters as chips (x removes one), plus the result count ───────────
    if (ctl.active_filter_count() > 0 || !ctl.results().empty()) {
        using SC = search::SearchController;
        float cx = area.x;
        const float ch = rowH * 0.7f;
        for (int g = 0; g < SC::FilterGroupCount; ++g) {
            if (ctl.filter(g) == 0) continue;
            const std::string label = std::string(SC::filter_label(g, ctl.filter(g))) + "  x";
            const float lw = textOf(c).textWidth(label, theme::textSmall(rowH)) + rowH * 0.6f;
            Rect chip = {cx, y, lw, ch};
            c.rect(chip.x, chip.y, chip.w, chip.h, hoveredAction == ActFilterBase + g * 100 ? theme::kTrack : theme::kPanel, ch * 0.25f);
            textOf(c).textCentered(label, chip.x + chip.w * 0.5f, chip.y + ch * 0.2f, theme::textSmall(rowH), theme::kAccent);
            hits.push_back({chip, ActFilterBase + g * 100});   // option 0 = Any = removes this filter
            cx += lw + theme::gap(rowH);
        }
        if (ctl.active_filter_count() > 0) {
            textOf(c).text(ui::text(ui::Text::Clear), cx + rowH * 0.1f, y + ch * 0.2f, theme::textSmall(rowH), theme::kDim);
            hits.push_back({{cx, y, rowH * 1.6f, ch}, ActClearFilters});
        }
        const std::string n = ui::fmt(ui::Text::ResultsN, (int)ctl.results().size());
        textOf(c).text(n, area.x + area.w - textOf(c).textWidth(n, theme::textSmall(rowH)), y + ch * 0.2f, theme::textSmall(rowH), theme::kDim);
        y += ch + pad;
    }

    // ── Button filters: choose instead of typing ─────────────────────────────
    // A wide window shows them as a floating window under the Filters button (drawn after the table, over it);
    // a narrow desktop window keeps them in the flow. The phone uses a bottom sheet (see the narrow bar below).
    std::function<void()> filterWindow;
    if (ctl.filters_open() && wide) {
        using SC = search::SearchController;
        filterWindow = [&c, &ctl, &hits, hoveredAction, pointer, rowH, filtersRect, area]() {
            const float labelW = rowH * 2.6f, optH = rowH * 0.85f, gap = theme::gap(rowH);
            const float ww = std::min(area.w, rowH * 24.0f);
            const float wh = rowH * 1.4f + (optH + gap) * SC::FilterGroupCount + rowH * 1.6f;
            Rect win = {std::max(area.x, filtersRect.x + filtersRect.w - ww), filtersRect.y + filtersRect.h + theme::gap(rowH), ww, wh};
            hits.erase(std::remove_if(hits.begin(), hits.end(), [&](const Hit& h2) {
                return h2.action >= ActTableHeaderBase && h2.action < ActFilterBase && h2.rect.x < win.x + win.w &&
                       h2.rect.x + h2.rect.w > win.x && h2.rect.y < win.y + win.h && h2.rect.y + h2.rect.h > win.y;
            }), hits.end());
            textOf(c).occlude(win.x, win.y, win.w, win.h);
            c.rect(win.x, win.y, win.w, win.h, theme::kPanel, theme::gap(rowH));
            float fy = win.y + theme::pad(rowH);
            for (int g = 0; g < SC::FilterGroupCount; ++g) {
                textOf(c).text(SC::filter_group_title(g), win.x + theme::pad(rowH), fy + optH * 0.2f, theme::textSmall(rowH), theme::kDim);
                Rect row = {win.x + theme::pad(rowH) + labelW, fy, win.w - labelW - rowH, optH};
                std::vector<std::string_view> opts;
                for (int o = 0; o < SC::filter_option_count(g); ++o) opts.push_back(SC::filter_label(g, o));
                widgets::drawSegmented(c, row, opts, ctl.filter(g), theme::kSegmented);
                auto rects = widgets::segmentRects(row, (int)opts.size());
                for (size_t o = 0; o < rects.size(); ++o) hits.push_back({rects[o], ActFilterBase + g * 100 + (int)o});
                fy += optH + gap;
            }
            const float bh = rowH * 0.9f, bw = rowH * 5.0f;
            Rect clr = {win.x + theme::pad(rowH), win.y + win.h - bh - rowH * 0.4f, bw, bh};
            Rect done = {win.x + win.w - bw - theme::pad(rowH), clr.y, bw, bh};
            theme::button(c, clr.x, clr.y, clr.w, clr.h, ui::text(ui::Text::ClearAll), theme::ButtonKind::Secondary,
                          btnState(hoveredAction, pointer.down, ActClearFilters), bh * 0.2f);
            theme::button(c, done.x, done.y, done.w, done.h, ui::text(ui::Text::Done), theme::ButtonKind::Primary,
                          btnState(hoveredAction, pointer.down, ActToggleFilters), bh * 0.2f);
            hits.push_back({clr, ActClearFilters});
            hits.push_back({done, ActToggleFilters});
        };
    } else if (ctl.filters_open() && true) {
        using SC = search::SearchController;
        const float groupRowH = rowH * 0.9f, labelW = area.w * 0.12f;
        for (int g = 0; g < SC::FilterGroupCount; ++g) {
            textOf(c).text(SC::filter_group_title(g), area.x, y + groupRowH * 0.2f, rowH * 0.36f, theme::kText);
            Rect row = {area.x + labelW, y, area.w - labelW, groupRowH};
            std::vector<std::string_view> opts;
            for (int o = 0; o < SC::filter_option_count(g); ++o) opts.push_back(SC::filter_label(g, o));
            widgets::drawSegmented(c, row, opts, ctl.filter(g), theme::kSegmented);
            auto rects = widgets::segmentRects(row, (int)opts.size());
            for (size_t o = 0; o < rects.size(); ++o)
                hits.push_back({rects[o], ActFilterBase + g * 100 + (int)o});
            y += groupRowH + pad;
        }
        if (ctl.active_filter_count()) {
            Rect clr = {area.x, y, area.w * 0.18f, rowH * 0.8f};
            theme::button(c, clr.x, clr.y, clr.w, clr.h, "Clear filters", theme::ButtonKind::Secondary,
                          btnState(hoveredAction, pointer.down, ActClearFilters), theme::gap(rowH));
            hits.push_back({clr, ActClearFilters});
            y += clr.h + pad;
        }
    }

    // ── How the query was understood ─────────────────────────────────────────
    // Shown only when it says more than the plain words, so a wrong reading ("3 min" taken as a duration) is
    // visible before the search is sent.
    {
        const std::string understood = query_dsl::Describe(query_dsl::Parse(ctl.effective_query(queryField.text)));
        const bool plain = understood.find(" \xC2\xB7 ") == std::string::npos && understood.rfind("\"", 0) == 0;
        if (!understood.empty() && !plain) {
            textOf(c).text("Understood as: " + understood, area.x, y, theme::textSmall(rowH), theme::kDim);
            y += theme::pad(rowH);
        }
    }

    // ── Cheatsheet panel (expandable, per the "?" toggle) ───────────────────
    if (ctl.cheatsheet_open()) {
        float panelH = rowH * 5.2f;
        Rect panel = {area.x, y, area.w, panelH};
        c.rect(panel.x, panel.y, panel.w, panel.h, theme::kPanel, area.h * 0.01f);
        float ls = rowH * 0.34f, lx = panel.x + area.w * 0.015f, ly = panel.y + rowH * 0.15f;
        const char* lines[] = {
            "Just type: names, accents and punctuation are fine, no quotes needed:  miles davis   luisa sonza   Jay-Z   AC/DC",
            "Duration:  3 min  (about)   more than 3 minutes   less than 90 seconds   between 3 and 5 min   1h30m   3:30   (m\xC3\xA1s de / menos de / entre)",
            "Year:  since 2010   until 2015   before 2000   after 1990   between 2019 and 2021   (desde / hasta / antes de / despu\xC3\xA9s de)",
            "Buttons:  the Filters button sets length, years, quality and content with one click, no typing.   -word or not word excludes",
            "Exact fields:  artist:Miles Davis   album:Kind of Blue   year:2000-2010   type:album   country:NZ   artist:=Miles Davis (exact)",
            "Quote a phrase to take it literally:  \"kind of blue\"",
        };
        for (const char* line : lines) {
            textOf(c).text(line, lx, ly, ls, theme::kText);
            ly += ls * 1.6f;
        }
        y += panelH + pad;
    }

    // ── Error from the last search, if any ──────────────────────────────────
    if (!ctl.last_error().empty()) {
        textOf(c).text(ctl.last_error(), area.x, y, theme::textSmall(rowH), theme::kDanger);
        y += rowH * 0.7f;
    }

    // ── Results table ────────────────────────────────────────────────────────
    float bottomBarH = rowH * 1.2f;
    // The table gets whatever is left after the controls above it and the
    // download bar below — which can be nothing at all, and used to go
    // NEGATIVE: landscape on a phone with the keyboard open leaves ~250px of
    // content area, and a negative height put the bottom bar *above* where it
    // started, drawn straight over the region picker. Zero rows is a cramped
    // screen; a bar stacked backwards through the controls is a broken one.
    float tableH = (area.y + area.h) - y - bottomBarH - pad;
    if (tableH < 0.0f) tableH = 0.0f;
    Rect tableArea = {area.x, y, area.w, tableH};
    auto cols = searchTableColumnsFor(tableArea.w);
    widgets::TableStyle tstyle;
    tstyle.headerBg = theme::kPanel; tstyle.headerText = theme::kText;
    tstyle.headerHover = theme::kTrack; tstyle.sortGlyph = theme::kAccent;
    tstyle.rowBg = theme::kPanel; tstyle.rowText = theme::kText;
    tstyle.hoverBg = theme::kTrack; tstyle.gridLine = theme::kDim;
    tstyle.radius = 0.0f;    // sharp corners — a real table, not a rounded card
    tstyle.fullGrid = true;  // column separators + row lines through the body

    Rect header = widgets::tableHeaderRow(tableArea, rowH);

    // ── Column widths: lazy-seed from weights, rescale on area resize ───────
    if (table.columnWidthsPx.size() != cols.size()) {
        table.columnWidthsPx.clear();
        for (auto& r : widgets::tableHeaderColumnRects(header, cols))
            table.columnWidthsPx.push_back(r.w);
        table.resizeBoundary = -1;
    } else {
        float sum = 0.0f;
        for (float wpx : table.columnWidthsPx) sum += wpx;
        if (sum > 0.0f && std::abs(sum - tableArea.w) > 0.5f) {
            float k = tableArea.w / sum;
            for (float& wpx : table.columnWidthsPx) wpx *= k;
        }
    }

    // ── Column-border drag-to-resize (lives here: only this function knows
    // the header's live geometry each frame) ───────────────────────────────
    {
        auto liveCols = widgets::tableHeaderColumnRects(header, cols, &table.columnWidthsPx);
        if (table.resizeBoundary >= 0) {
            if (!pointer.down) {
                table.resizeBoundary = -1;
            } else {
                size_t b = (size_t)table.resizeBoundary;
                float delta = pointer.x - table.resizeStartX;
                float leftW  = table.resizeStartWidths[b] + delta;
                float rightW = table.resizeStartWidths[b + 1] - delta;
                if (leftW < kMinColumnPx)  { rightW -= (kMinColumnPx - leftW); leftW = kMinColumnPx; }
                if (rightW < kMinColumnPx) { leftW -= (kMinColumnPx - rightW); rightW = kMinColumnPx; }
                if (leftW >= kMinColumnPx && rightW >= kMinColumnPx) {
                    table.columnWidthsPx[b] = leftW;
                    table.columnWidthsPx[b + 1] = rightW;
                }
            }
        } else if (pointer.wentDown && pointer.y >= header.y && pointer.y <= header.y + header.h) {
            for (size_t b = 1; b < liveCols.size(); b++) {
                if (std::abs(pointer.x - liveCols[b].x) <= kResizeStripPx * 0.5f) {
                    table.resizeBoundary = (int)b - 1;
                    table.resizeStartX = pointer.x;
                    table.resizeStartWidths = table.columnWidthsPx;
                    break;
                }
            }
        }
    }

    int rowCount = (int)ctl.results().size();
    auto cellFn = [&ctl](int row, int col) { return cellForResult(ctl, row, col); };

    // The widget only knows how to draw a glyph for one column — pass it
    // the primary (highest-priority) sort key, same as the single-column
    // behavior this replaces. Secondary keys get their own rank badge below,
    // drawn directly by this file against the widget's header rects.
    int primaryIdx = -1;
    bool primaryAsc = true;
    if (!ctl.sort_keys().empty()) {
        primaryIdx = indexForSortColumn(ctl.sort_keys()[0].col);
        primaryAsc = ctl.sort_keys()[0].asc;
    }
    gui::ApaRows apa;
    apa.selected = [&ctl](int row) { return ctl.is_selected(row); };
    apa.owned = [&ctl](int row) { return ctl.is_downloaded(row); };
    apa.selectedCount = (int)ctl.selected().size();
    for (int i = 0; i < rowCount; ++i) if (!ctl.is_downloaded(i)) ++apa.selectableCount;
    auto visibleRows = gui::drawApaTable(c, tableArea, cols, cellFn, rowCount, primaryIdx, primaryAsc,
                                         tableScrollPx, rowH, hoverRow, hoverHeaderCol, &table.columnWidthsPx, apa);

    // Resize-boundary indicator: a thin accent line spanning header+body,
    // shown while hovering a boundary or actively dragging it.
    {
        auto liveCols = widgets::tableHeaderColumnRects(header, cols, &table.columnWidthsPx);
        for (size_t b = 1; b < liveCols.size(); b++) {
            bool nearBoundary = pointer.y >= header.y && pointer.y <= tableArea.y + tableArea.h &&
                       std::abs(pointer.x - liveCols[b].x) <= kResizeStripPx * 0.5f;
            if (nearBoundary || table.resizeBoundary == (int)b - 1)
                c.rect(liveCols[b].x - 1.0f, header.y, 2.0f, tableArea.h, theme::kAccent);
        }

        // Header hit-rects for sort clicks: inset by half the resize strip
        // on boundary-adjacent edges so a drag-to-resize click never also
        // toggles a sort (gui_main.cc dispatches those on pointerWentDown
        // against these exact rects, one frame after they're pushed here).
        for (size_t i = 0; i < liveCols.size(); i++) {
            Rect hit = liveCols[i];
            if (i > 0) { hit.x += kResizeStripPx * 0.5f; hit.w -= kResizeStripPx * 0.5f; }
            if (i + 1 < liveCols.size()) hit.w -= kResizeStripPx * 0.5f;
            hits.push_back({hit, ActTableHeaderBase + (int)i});
        }

        // Rank badges for secondary sort keys: the widget drew a glyph only
        // for the primary key above, so any additional active columns get a
        // small "2"/"3".../direction-triangle drawn directly here, against
        // the same header rects — no changes to the vendored widget.
        if (ctl.sort_keys().size() > 1) {
            float badgeSize = rowH * 0.28f;
            for (size_t rank = 1; rank < ctl.sort_keys().size(); rank++) {
                const auto& key = ctl.sort_keys()[rank];
                int idx = indexForSortColumn(key.col);
                if (idx < 0 || (size_t)idx >= liveCols.size()) continue;
                const Rect& hc = liveCols[(size_t)idx];

                float bx = hc.x + hc.w - rowH * 0.75f;
                float by = hc.y + (hc.h - badgeSize) * 0.5f;
                textOf(c).text(std::to_string(rank + 1), bx, by, badgeSize, theme::kAccent);

                float cx = hc.x + hc.w - rowH * 0.18f;
                float cy = hc.y + hc.h * 0.5f;
                float aw = rowH * 0.09f, ah = rowH * 0.11f;
                if (key.asc)
                    c.triangle(cx - aw, cy + ah * 0.5f, cx + aw, cy + ah * 0.5f, cx, cy - ah * 0.5f, theme::kAccent);
                else
                    c.triangle(cx - aw, cy - ah * 0.5f, cx + aw, cy - ah * 0.5f, cx, cy + ah * 0.5f, theme::kAccent);
            }
        }
    }
    // ── Nothing searched yet: recent searches and things you can just say ────
    if (ctl.results().empty() && ctl.last_error().empty()) {
        // Cover a little beyond the table: its rules and rows are antialiased and leave faint marks on the exact edge.
        const float cv = rowH * 0.15f;
        textOf(c).occlude(tableArea.x - cv, tableArea.y - cv, tableArea.w + 2 * cv, tableArea.h + 2 * cv);
        c.rect(tableArea.x - cv, tableArea.y - cv, tableArea.w + 2 * cv, tableArea.h + 2 * cv, theme::kBackground);
        float ey = tableArea.y + theme::gap(rowH);
        const auto recent = ctl.recent().list();
        if (!recent.empty()) {
            textOf(c).text(ui::text(ui::Text::Recent), tableArea.x, ey, rowH * 0.42f, theme::kDim);
            const char* clr = ui::text(ui::Text::Clear);
            const float cw = textOf(c).textWidth(clr, theme::textSmall(rowH));
            Rect cr = {tableArea.x + tableArea.w - cw - rowH * 0.4f, ey - rowH * 0.1f, cw + rowH * 0.4f, rowH * 0.6f};
            textOf(c).text(clr, cr.x + rowH * 0.2f, ey, theme::textSmall(rowH),
                           hoveredAction == ActRecentClear ? theme::kText : theme::kAccent);
            hits.push_back({cr, ActRecentClear});
            ey += rowH * 0.8f;
            const int shown = std::min<int>(8, (int)recent.size());
            for (int i = 0; i < shown; ++i) {
                Rect row = {tableArea.x, ey, tableArea.w, rowH * 0.8f};
                const bool hov = hoveredAction == ActRecentPickBase + i;
                if (hov) c.rect(row.x, row.y, row.w, row.h, theme::kTrack, rowH * 0.1f);
                textOf(c).text(truncateToWidth(c, recent[(size_t)i], row.w - rowH * 1.4f, theme::textBody(rowH), FontStyle::Roman),
                               row.x + theme::gap(rowH), row.y + theme::gap(rowH), theme::pad(rowH), theme::kText);
                Rect xr = {row.x + row.w - rowH * 0.9f, row.y, rowH * 0.9f, row.h};
                textOf(c).textCentered("x", xr.x + xr.w * 0.5f, row.y + rowH * 0.2f, theme::textBody(rowH),
                                       hoveredAction == ActRecentRemoveBase + i ? theme::kDanger : theme::kDim);
                hits.push_back({xr, ActRecentRemoveBase + i});     // pushed first: wins over the row under it
                hits.push_back({row, ActRecentPickBase + i});
                ey += rowH * 0.85f;
            }
            ey += theme::pad(rowH);
        }
        textOf(c).text(ui::text(ui::Text::YouCanJustSayIt), tableArea.x, ey, rowH * 0.42f, theme::kDim);
        ey += rowH * 0.7f;
        textOf(c).text(truncateToWidth(c, ui::text(ui::Text::NamesJustWork) + std::string("  miles davis  \xC2\xB7  AC/DC  \xC2\xB7  Jay-Z  \xC2\xB7  beyonce"),
                                       tableArea.w - theme::pad(rowH), rowH * 0.32f, FontStyle::Roman),
                       tableArea.x, ey, rowH * 0.32f, theme::kDim);
        ey += rowH * 0.7f;
        float cx = tableArea.x;
        for (int i = 0; i < kExampleCount; ++i) {
            const char* label = ui::text(kExamples[i]);
            const float lw = textOf(c).textWidth(label, rowH * 0.36f) + rowH * 0.7f;
            if (cx + lw > tableArea.x + tableArea.w) { cx = tableArea.x; ey += rowH * 0.8f; }
            Rect chip = {cx, ey, lw, rowH * 0.7f};
            c.rect(chip.x, chip.y, chip.w, chip.h, hoveredAction == ActExampleBase + i ? theme::kTrack : theme::kPanel, chip.h * 0.25f);
            textOf(c).textCentered(label, chip.x + chip.w * 0.5f, chip.y + rowH * 0.17f, rowH * 0.36f, theme::kText);
            hits.push_back({chip, ActExampleBase + i});
            cx += lw + theme::gap(rowH);
        }
    }
    // Rows already on disk (see SearchController::refresh_downloaded) get a
    // dim overlay, same tone as disabled buttons (theme.hh), and are left out
    // of `hits` so a click can't select them — this is the primary guard;
    // toggle_selected() also refuses them as defense in depth.
    for (auto& vr : visibleRows) {
        if (!ctl.is_downloaded(vr.index)) hits.push_back({vr.rect, ActTableRowBase + vr.index});
    }

    // ── Hover-reveal ("ghost") popup for a truncated cell ───────────────────
    {
        int newRow = -1, newCol = -1;
        if (hoverRow >= 0) {
            for (auto& vr : visibleRows) {
                if (vr.index != hoverRow) continue;
                auto cellRects = widgets::tableHeaderColumnRects(vr.rect, cols, &table.columnWidthsPx);
                for (size_t ci = 0; ci < cellRects.size(); ci++) {
                    if (cellRects[ci].contains(pointer.x, pointer.y)) { newRow = hoverRow; newCol = (int)ci; break; }
                }
                break;
            }
        }
        if (newRow != table.hoverCellRow || newCol != table.hoverCellCol) {
            table.hoverCellRow = newRow; table.hoverCellCol = newCol;
            table.hoverAccum = 0.0f;
            table.poppedIn = false;
            table.popupT.set(0.0f, 0.08f, easeInOutCubic);
        } else if (newRow >= 0) {
            table.hoverAccum += dtSeconds;
        }
        if (table.hoverAccum > 0.15f && !table.poppedIn) {
            table.poppedIn = true;
            table.popupT.set(1.0f, 0.12f, easeInOutCubic);
        }
        table.popupT.update(dtSeconds);

        if (table.hoverCellRow >= 0 && table.popupT.value() > 0.001f) {
            for (auto& vr : visibleRows) {
                if (vr.index != table.hoverCellRow) continue;
                auto cellRects = widgets::tableHeaderColumnRects(vr.rect, cols, &table.columnWidthsPx);
                if ((size_t)table.hoverCellCol >= cellRects.size()) break;
                const Rect& cell = cellRects[(size_t)table.hoverCellCol];
                std::string raw = cellFn(table.hoverCellRow, table.hoverCellCol);
                if (!cellIsTruncated(c, raw, cell.w, rowH)) break;

                float t = table.popupT.value();
                float popupSize = theme::pad(rowH);
                float popupPad = theme::gap(rowH);
                float popupW = textOf(c).textWidth(raw, popupSize) + popupPad * 2.0f;
                float popupH = rowH * 1.1f;
                float px = std::clamp(cell.x, tableArea.x, tableArea.x + tableArea.w - popupW);
                float riseOffset = (1.0f - t) * theme::gap(rowH);
                // Prefer floating above the cell; flip below when the row is
                // too close to the table's top edge for that to fit.
                bool above = (cell.y - popupH - rowH * 0.15f) >= tableArea.y;
                float py = above ? (cell.y - popupH - rowH * 0.15f + riseOffset)
                                 : (cell.y + rowH + rowH * 0.15f - riseOffset);

                float scale = 0.85f + 0.15f * t;
                float sw = popupW * scale, sh = popupH * scale;
                float sx = px + (popupW - sw) * 0.5f, sy = py + (popupH - sh) * 0.5f;

                textOf(c).occlude(sx, sy, sw, sh);
                Color panelC = {theme::kPanel.r, theme::kPanel.g, theme::kPanel.b, 0.94f * t};
                c.rect(sx, sy, sw, sh, panelC, rowH * 0.15f);
                Color barC = {theme::kAccent.r, theme::kAccent.g, theme::kAccent.b, t};
                c.rect(sx, sy + sh - rowH * 0.05f, sw, rowH * 0.05f, barC);
                Color textC = {theme::kText.r, theme::kText.g, theme::kText.b, t};
                float drawSize = popupSize * scale;
                textOf(c).textCentered(raw, sx + sw * 0.5f, sy + (sh - drawSize) * 0.5f, drawSize, textC);
                break;
            }
        }
    }

    if (filterWindow) filterWindow();

    if (!wide) {
        // ── Bottom bar: selection count + download button ──────────────────
        // Anchored to the bottom of the area, not to wherever the table happened to end: when the table has no room
        // (landscape on a phone with the keyboard up) following it put this button on top of the column headers.
        Rect dlRect = {area.x, area.y + area.h - bottomBarH, area.w * 0.2f, bottomBarH};
        bool dlDisabled = ctl.selected().empty();
        theme::button(c, dlRect.x, dlRect.y, dlRect.w, dlRect.h,
                     "Download (" + std::to_string(ctl.selected().size()) + ")",
                     theme::ButtonKind::Primary,
                     btnState(hoveredAction, pointer.down, ActDownloadSelected, dlDisabled),
                     bottomBarH * 0.2f);
        hits.push_back({dlRect, ActDownloadSelected});
        return;
    }

    // ── Selection panel (right) ─────────────────────────────────────────────
    const Rect panel = {fullArea.x + fullArea.w - panelW, fullArea.y, panelW, fullArea.h};
    c.rect(panel.x, panel.y, panel.w, panel.h, theme::kPanel, theme::radius(rowH));
    const float ix = panel.x + rowH * 0.4f, iw = panel.w - rowH * 0.8f;
    float py = panel.y + theme::pad(rowH);
    const auto sum = ctl.selection_summary(quality);
    textOf(c).text(ui::text(ui::Text::YourSelection), ix, py, theme::textHeading(rowH), theme::kText);
    {
        const char* label = ui::text(ui::Text::SelectAll);
        const float lw = textOf(c).textWidth(label, theme::textSmall(rowH));
        Rect sr = {ix + iw - lw - theme::gap(rowH), py - rowH * 0.05f, lw + rowH * 0.4f, rowH * 0.6f};
        textOf(c).text(label, sr.x + rowH * 0.2f, py + rowH * 0.1f, theme::textSmall(rowH),
                       hoveredAction == ActSelectAll ? theme::kText : theme::kAccent);
        hits.push_back({sr, ActSelectAll});
    }
    py += rowH * 0.8f;
    if (sum.items == 0) {
        textOf(c).text(ui::text(ui::Text::SpaceToSelect), ix, py, theme::textSmall(rowH), theme::kDim);
    } else {
        textOf(c).text(ui::fmt(ui::Text::SelectedN, sum.items), ix, py, theme::textBody(rowH), theme::kAccent);
        py += theme::pad(rowH);
        std::string kinds;
        auto add = [&](const char* type, int n) {
            if (!n) return;
            if (!kinds.empty()) kinds += " \xC2\xB7 ";
            kinds += ui::count_kind(type, n);
        };
        add("album", sum.albums); add("track", sum.tracks); add("artist", sum.artists); add("playlist", sum.playlists);
        textOf(c).text(kinds, ix, py, theme::textSmall(rowH), theme::kDim);
        py += rowH * 0.55f;
        const std::string total = std::string(ui::text(ui::Text::Total)) + "  " + presenter::format_total_time(sum.total_seconds) +
                                  "  \xC2\xB7  " + (sum.partial ? "\xE2\x89\x88 " : "") + presenter::format_bytes(sum.est_bytes);
        textOf(c).text(total, ix, py, theme::textSmall(rowH), theme::kText);
        py += rowH * 0.7f;
        // One line per item; a click removes it. Only as many as fit above the controls.
        const float controlsH = rowH * 4.0f;
        const float lineH = rowH * 0.62f;
        const int fit = std::max(0, (int)((panel.y + panel.h - controlsH - py) / lineH));
        for (int i = 0; i < (int)sum.lines.size() && i < fit; ++i) {
            const auto& ln = sum.lines[(size_t)i];
            Rect lr = {ix, py, iw, lineH};
            const bool hov = hoveredAction == ActRemoveSelectedBase + i;
            if (hov) c.rect(lr.x, lr.y, lr.w, lr.h, theme::kTrack, rowH * 0.1f);
            std::string t = ln.item.title;
            if (!ln.item.artist.empty()) t += " \xE2\x80\x94 " + ln.item.artist;
            textOf(c).text(truncateToWidth(c, t, iw - rowH * 1.6f, theme::textSmall(rowH), FontStyle::Roman),
                           lr.x + rowH * 0.1f, lr.y + lineH * 0.2f, theme::gap(rowH), theme::kText);
            if (ln.est_bytes)
                textOf(c).text(presenter::format_bytes(ln.est_bytes), lr.x + lr.w - rowH * 1.4f, lr.y + lineH * 0.22f,
                               rowH * 0.28f, theme::kDim);
            hits.push_back({lr, ActRemoveSelectedBase + i});
            py += lineH;
        }
        if ((int)sum.lines.size() > fit)
            textOf(c).text("+" + std::to_string((int)sum.lines.size() - fit), ix, py, theme::textSmall(rowH), theme::kDim);
    }
    // Controls pinned to the bottom of the panel.
    {
        static const char* const kNames[] = {"MP3", "FLAC", "HI", "ULTRA"};
        static const char* const kVals[] = {"mp3", "flac", "flac-hi", "flac-ultra"};
        const float qy = panel.y + panel.h - rowH * 3.5f, qh = rowH * 0.8f, gap = rowH * 0.12f;
        const float qw = (iw - gap * 3.0f) / 4.0f;
        for (int i = 0; i < 4; ++i) {
            Rect qr = {ix + i * (qw + gap), qy, qw, qh};
            const bool on = quality == kVals[i];
            theme::button(c, qr.x, qr.y, qr.w, qr.h, kNames[i], on ? theme::ButtonKind::Primary : theme::ButtonKind::Secondary,
                          btnState(hoveredAction, pointer.down, ActQualityPanelBase + i), qh * 0.2f);
            hits.push_back({qr, ActQualityPanelBase + i});
        }
    }
    Rect dlRect = {ix, panel.y + panel.h - rowH * 2.3f, iw, rowH * 1.4f};
    const bool dlDisabled = sum.items == 0;
    theme::button(c, dlRect.x, dlRect.y, dlRect.w, dlRect.h,
                  sum.items ? ui::fmt(ui::Text::DownloadN, sum.items) : std::string(ui::text(ui::Text::DownloadBtn)),
                  theme::ButtonKind::Primary, btnState(hoveredAction, pointer.down, ActDownloadSelected, dlDisabled),
                  theme::gap(rowH));
    hits.push_back({dlRect, ActDownloadSelected});
    Rect clr = {ix, panel.y + panel.h - rowH * 0.8f, iw, rowH * 0.6f};
    if (sum.items) {
        textOf(c).textCentered(ui::text(ui::Text::Clear), clr.x + clr.w * 0.5f, clr.y + clr.h * 0.15f, theme::textSmall(rowH),
                               hoveredAction == ActClearSelection ? theme::kText : theme::kDim);
        hits.push_back({clr, ActClearSelection});
    }
}

namespace {

// Label + text field sharing one row, same proportions as
// widgets::drawDropdownField's label/value split.
// One '*' per code point, with the cursor and selection moved to the matching place. Drawing only: the real
// state, which input edits, keeps the true text.
widgets::TextFieldState masked(const widgets::TextFieldState& f) {
    auto points = [&](size_t byte) {
        size_t n = 0;
        for (size_t i = 0; i < byte && i < f.text.size(); ++i)
            if ((static_cast<unsigned char>(f.text[i]) & 0xC0) != 0x80) ++n;
        return n;
    };
    widgets::TextFieldState m = f;
    m.text.assign(points(f.text.size()), '*');
    m.cursorByte = points(f.cursorByte);
    m.selectionAnchor = points(f.selectionAnchor);
    return m;
}

void labeledField(Canvas& c, const Rect& row, std::string_view label,
                  const widgets::TextFieldState& field, bool focused,
                  std::vector<Hit>& hits, int action, bool secret = false) {
    float fieldW = row.w * 0.68f;
    Rect labelZone = {row.x, row.y, row.w - fieldW - row.h * 0.3f, row.h};
    Rect fieldRect = {row.x + row.w - fieldW, row.y, fieldW, row.h};
    textOf(c).text(label, labelZone.x, labelZone.y + row.h * 0.3f, row.h * 0.4f, theme::kDim);
    widgets::drawTextField(c, fieldRect, secret ? masked(field) : field, focused, "", theme::kTextField);
    hits.push_back({fieldRect, action});
}

std::string accountLabel(const config::Account& a, int idx) {
    if (!a.email.empty()) return a.email;
    if (!a.country.empty()) return "Account (" + a.country + ")";
    return "Account " + std::to_string(idx + 1);
}

} // namespace

float draw_settings(Canvas& c, const Rect& area, const settings::SettingsController& ctl,
                    const widgets::TextFieldState fields[FieldCount], int focusedField,
                    int accountListHover, int hoveredAction, bool pointerDown, float rowH,
                    float scrollPx, std::vector<Hit>& hits) {
    float pad = theme::gap(rowH);
    c.setClip(area.x, area.y, area.w, area.h);
    float y = area.y - scrollPx;
    // Two columns side by side need width for two columns. Upright on a
    // phone there is barely enough for one — the halves collided, and text
    // fields ended up narrower than the labels sitting next to them — so the
    // second column goes underneath instead. Same content, same order, and
    // on any landscape window nothing changes at all.
    //
    // autoOrientationFor() rather than a local `w < h`, because this comparison
    // was written out in three places and three places is where a rule starts
    // disagreeing with itself. It also decides the question from the WINDOW and
    // never from the platform, which is what makes a narrow desktop window look
    // like the phone and a landscape tablet look like the desktop.
    bool narrow = autoOrientationFor((int)area.w, (int)area.h) == UiOrientation::Vertical;
    float colW = narrow ? area.w : area.w * 0.48f;
    Rect leftCol = {area.x, y, colW, area.h};
    float ly = leftCol.y;

    // ── Left column: accounts ────────────────────────────────────────────────
    {
        widgets::drawGroupHeader(c, {leftCol.x, ly, leftCol.w, rowH}, "Accounts", theme::kText);
        ly += rowH * 1.1f;

        std::vector<std::string> labels;
        const auto& accts = ctl.accounts();
        for (size_t i = 0; i < accts.size(); i++) labels.push_back(accountLabel(accts[i], (int)i));
        Rect listArea = {leftCol.x, ly, leftCol.w, rowH * 3.2f};
        // The widget's own backing box uses a large corner; draw ours with the shared radius and let the list be transparent.
        c.rect(listArea.x, listArea.y, listArea.w, listArea.h, theme::kPanel, theme::radius(rowH));
        widgets::ScrollListStyle listStyle = theme::kScrollList;
        listStyle.background = {0, 0, 0, 0};
        listStyle.radius = theme::radius(rowH);
        Rect listInner = {listArea.x + rowH * 0.1f, listArea.y + rowH * 0.1f, listArea.w - theme::gap(rowH), listArea.h - theme::gap(rowH)};
        auto rows = widgets::drawScrollList(c, listInner, labels, ctl.current_account_index(),
                                            0.0f, rowH, accountListHover, widgets::kTextFree, listStyle);
        for (auto& lr : rows) hits.push_back({lr.rect, ActAccountListBase + lr.index});
        ly += listArea.h + pad;

        Rect addRect = {leftCol.x, ly, leftCol.w * 0.48f, rowH};
        Rect delRect = {leftCol.x + leftCol.w * 0.52f, ly, leftCol.w * 0.48f, rowH};
        theme::button(c, addRect.x, addRect.y, addRect.w, addRect.h, "Add Account",
                     theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, ActAddAccount),
                     theme::gap(rowH));
        theme::button(c, delRect.x, delRect.y, delRect.w, delRect.h, "Remove",
                     theme::ButtonKind::Danger, btnState(hoveredAction, pointerDown, ActRemoveAccount),
                     theme::gap(rowH));
        hits.push_back({addRect, ActAddAccount});
        hits.push_back({delRect, ActRemoveAccount});
        ly += rowH + pad * 1.5f;

        widgets::drawGroupHeader(c, {leftCol.x, ly, leftCol.w, rowH}, "Account details", theme::kText);
        ly += rowH * 1.1f;

        Rect row = {leftCol.x, ly, leftCol.w, rowH};
        labeledField(c, row, "Country", fields[FieldCountry], focusedField == FieldCountry, hits, ActFieldFocusBase + FieldCountry);
        row.y += rowH * 1.15f;
        labeledField(c, row, "Email", fields[FieldEmail], focusedField == FieldEmail, hits, ActFieldFocusBase + FieldEmail);
        row.y += rowH * 1.15f;
        labeledField(c, row, "App ID", fields[FieldAppId], focusedField == FieldAppId, hits, ActFieldFocusBase + FieldAppId);
        row.y += rowH * 1.15f;
        labeledField(c, row, "App Secret", fields[FieldAppSecret], focusedField == FieldAppSecret, hits, ActFieldFocusBase + FieldAppSecret);
        row.y += rowH * 1.15f;
        labeledField(c, row, "User ID", fields[FieldUserId], focusedField == FieldUserId, hits, ActFieldFocusBase + FieldUserId);
        row.y += rowH * 1.15f;
        labeledField(c, row, "Auth Token", fields[FieldAuthToken], focusedField == FieldAuthToken, hits, ActFieldFocusBase + FieldAuthToken);
        row.y += rowH * 1.3f;

        labeledField(c, row, "Password", fields[FieldPassword], focusedField == FieldPassword, hits,
                     ActFieldFocusBase + FieldPassword, /*secret=*/true);
        row.y += rowH * 1.3f;

        Rect pwRect = {row.x, row.y, leftCol.w * 0.48f, rowH};
        Rect loginRect = {row.x + leftCol.w * 0.52f, row.y, leftCol.w * 0.48f, rowH};
        theme::button(c, pwRect.x, pwRect.y, pwRect.w, pwRect.h, "Login with e-mail",
                     theme::ButtonKind::Primary, btnState(hoveredAction, pointerDown, ActLoginWithPassword),
                     theme::gap(rowH));
        theme::button(c, loginRect.x, loginRect.y, loginRect.w, loginRect.h, "Login with Token",
                     theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, ActLoginWithToken),
                     theme::gap(rowH));
        hits.push_back({pwRect, ActLoginWithPassword});
        hits.push_back({loginRect, ActLoginWithToken});
        row.y += rowH * 1.3f;

        Rect expRect = {row.x, row.y, leftCol.w * 0.48f, rowH};
        Rect impRect = {row.x + leftCol.w * 0.52f, row.y, leftCol.w * 0.48f, rowH};
        theme::button(c, expRect.x, expRect.y, expRect.w, expRect.h, "Export Accounts",
                     theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, ActExportAccounts),
                     theme::gap(rowH));
        theme::button(c, impRect.x, impRect.y, impRect.w, impRect.h, "Import Accounts",
                     theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, ActImportAccounts),
                     theme::gap(rowH));
        hits.push_back({expRect, ActExportAccounts});
        hits.push_back({impRect, ActImportAccounts});
        // The form rows advance a local `row`, not `ly`; hand the real bottom
        // of this column back, or the stacked layout below starts on top of
        // it.
        ly = row.y + rowH;
    }

    // Stacked, this starts where the accounts column actually ended — which
    // is only known now, after drawing it.
    Rect rightCol = narrow ? Rect{area.x, ly + pad * 2.0f, colW, area.h}
                           : Rect{area.x + area.w - colW, y, colW, area.h};

    // ── Right column: global settings ───────────────────────────────────────
    float ry = rightCol.y;
    {
        widgets::drawGroupHeader(c, {rightCol.x, ry, rightCol.w, rowH}, "Global Settings", theme::kText);
        ry += rowH * 1.1f;

        Rect qualityRow = {rightCol.x, ry, rightCol.w, rowH};
        int qIdx = 1; // flac default
        for (int i = 0; i < kQualityCount; i++) if (ctl.config().settings.quality == kQualityValues[i]) qIdx = i;
        widgets::drawSegmented(c, qualityRow, kQualityOptions, kQualityCount, qIdx, theme::kSegmented);
        auto qRects = widgets::segmentRects(qualityRow, kQualityCount);
        for (int i = 0; i < kQualityCount; i++) hits.push_back({qRects[(size_t)i], ActQualityBase + i});
        ry += rowH * 1.3f;

        widgets::drawStepper(c, {rightCol.x, ry, rightCol.w, rowH}, "Concurrency",
                             std::to_string(ctl.config().settings.concurrency), theme::kStepper);
        auto cg = widgets::stepperGeom({rightCol.x, ry, rightCol.w, rowH});
        hits.push_back({cg.minus, ActConcurrencyMinus});
        hits.push_back({cg.plus, ActConcurrencyPlus});
        ry += rowH * 1.15f;

        widgets::drawStepper(c, {rightCol.x, ry, rightCol.w, rowH}, "Requests/min (0=unlimited)",
                             std::to_string(ctl.config().settings.requests_per_minute), theme::kStepper);
        auto rg = widgets::stepperGeom({rightCol.x, ry, rightCol.w, rowH});
        hits.push_back({rg.minus, ActRpmMinus});
        hits.push_back({rg.plus, ActRpmPlus});
        ry += rowH * 1.3f;

        Rect dirRow = {rightCol.x, ry, rightCol.w, rowH};
        labeledField(c, dirRow, "Download Dir", fields[FieldDownloadDir],
                    focusedField == FieldDownloadDir, hits, ActFieldFocusBase + FieldDownloadDir);
        Rect browseRect = {dirRow.x, dirRow.y + rowH * 1.15f, rightCol.w * 0.3f, rowH};
        theme::button(c, browseRect.x, browseRect.y, browseRect.w, browseRect.h, "Browse...",
                     theme::ButtonKind::Secondary, btnState(hoveredAction, pointerDown, ActBrowseDownloadDir),
                     theme::gap(rowH));
        hits.push_back({browseRect, ActBrowseDownloadDir});
        ry += rowH * 2.45f;

        Rect langRow = {rightCol.x, ry, rightCol.w * 0.5f, rowH};
        int lIdx = ctl.config().settings.language == "es" ? 1 : 0;
        widgets::drawSegmented(c, langRow, kLanguageOptions, kLanguageCount, lIdx, theme::kSegmented);
        auto lRects = widgets::segmentRects(langRow, kLanguageCount);
        for (int i = 0; i < kLanguageCount; i++) hits.push_back({lRects[(size_t)i], ActLanguageBase + i});
        ry += rowH * 1.3f;

        Rect saveRect = {rightCol.x, ry, rightCol.w * 0.3f, rowH * 1.2f};
        theme::button(c, saveRect.x, saveRect.y, saveRect.w, saveRect.h,
                     ctl.dirty() ? "Save*" : "Save", theme::ButtonKind::Primary,
                     btnState(hoveredAction, pointerDown, ActSettingsSave, !ctl.dirty()),
                     theme::gap(rowH));
        hits.push_back({saveRect, ActSettingsSave});
        ry += rowH * 1.6f;

        if (!ctl.last_error().empty()) {
            textOf(c).text(ctl.last_error(), rightCol.x, ry, theme::textSmall(rowH), theme::kDanger);
            ry += rowH * 0.9f;
        }

        // ── Library backup ──────────────────────────────────────────────────
        // Three buttons over one status line. Every one of them works on a
        // folder the user picks, holding a file named by the controller — the
        // hosts have a directory picker but no file picker.
        widgets::drawGroupHeader(c, {rightCol.x, ry, rightCol.w, rowH},
                                 "Library Backup", theme::kText);
        ry += rowH * 1.1f;

        bool busy = ctl.backup_busy();
        float bw = rightCol.w * 0.315f;
        Rect bkRect  = {rightCol.x, ry, bw, rowH};
        Rect rsRect  = {rightCol.x + rightCol.w * 0.3425f, ry, bw, rowH};
        Rect rdRect  = {rightCol.x + rightCol.w * 0.685f, ry, bw, rowH};
        theme::button(c, bkRect.x, bkRect.y, bkRect.w, bkRect.h, "Back Up",
                     theme::ButtonKind::Primary,
                     btnState(hoveredAction, pointerDown, ActBackupLibrary, busy),
                     theme::gap(rowH));
        theme::button(c, rsRect.x, rsRect.y, rsRect.w, rsRect.h, "Restore",
                     theme::ButtonKind::Secondary,
                     btnState(hoveredAction, pointerDown, ActRestoreBackup, busy),
                     theme::gap(rowH));
        theme::button(c, rdRect.x, rdRect.y, rdRect.w, rdRect.h, "Name List",
                     theme::ButtonKind::Secondary,
                     btnState(hoveredAction, pointerDown, ActReadableList, busy),
                     theme::gap(rowH));
        // A job in flight owns the whole section: no hits, so a second click
        // cannot start a competing backup.
        if (!busy) {
            hits.push_back({bkRect, ActBackupLibrary});
            hits.push_back({rsRect, ActRestoreBackup});
            hits.push_back({rdRect, ActReadableList});
        }
        ry += rowH * 1.25f;

        std::string status = ctl.backup_status();
        if (!status.empty())
            textOf(c).text(status, rightCol.x, ry, theme::textSmall(rowH), theme::kDim);
        ry += rowH;
    }

    c.clearClip();
    // Measured from the unscrolled top, so the answer does not depend on
    // where the caller happens to have scrolled to.
    return std::max(ly, ry) - (area.y - scrollPx);
}

} // namespace gui
