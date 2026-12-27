#include "library_view.hh"
#include "table_apa.hh"
#include "ui_text.hh"
#include "theme.hh"

#include "art_texture.hh"
#include "asset_reader.hh"
#include "os/file_byte_reader.hh"
#include "text_compat.hh"  // textOf(canvas): text left Canvas (text_font.hh has FontStyle)
#include "text_util.hh"  // truncateToWidth
#include "widgets.hh"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <thread>

namespace gui {

namespace {
bool gListMode = false;

// Grid geometry, derived in one place so draw_library and
// libraryContentHeight can never disagree about how tall the content is.
struct Grid {
    int   columns = 1;
    float tileW = 0.0f;     // cover square edge
    float tileH = 0.0f;     // cover + caption block
    float gap = 0.0f;
    float captionH = 0.0f;
    int   rows = 0;
    float contentH = 0.0f;
};

Grid gridFor(const Rect& gridArea, int albumCount, float rowH) {
    Grid g;
    g.gap = theme::gap(rowH);
    // Tiles want to be big enough for the art to be worth showing, but a wide
    // window should get more of them rather than enormous ones.
    const float wantW = std::max(rowH * 3.6f, 160.0f);
    g.columns = std::clamp(static_cast<int>((gridArea.w + g.gap) / (wantW + g.gap)), 1, 10);
    g.tileW = (gridArea.w - g.gap * (g.columns - 1)) / g.columns;
    g.captionH = rowH * 2.4f;   // title + artist + tracks/size
    g.tileH = g.tileW + g.captionH;
    g.rows = albumCount > 0 ? (albumCount + g.columns - 1) / g.columns : 0;
    g.contentH = g.rows > 0 ? g.rows * g.tileH + (g.rows - 1) * g.gap : 0.0f;
    return g;
}

// The grid occupies everything below the header block; both draw_library and
// libraryContentHeight need the same split.
// On a narrow screen the filter field, the three sort buttons and "Actions" do not fit in one row: the filter keeps
// the first row and the buttons wrap to a second one.
bool wrapFilterRow(float areaW, float rowH) {
    const float ffW = std::min(areaW * 0.28f, rowH * 9.0f);
    return ffW + theme::pad(rowH) + 3 * (rowH * 2.5f) + theme::pad(rowH) + rowH * 3.4f + rowH * 2.7f > areaW;
}

Rect gridAreaFor(const Rect& area, float rowH) {
    const float headerH = rowH * (4.2f + (wrapFilterRow(area.w, rowH) ? 1.3f : 0.0f));
    return {area.x, area.y + headerH, area.w, std::max(0.0f, area.h - headerH - rowH * 1.4f)};
}

theme::ButtonState btnState(int hoveredAction, bool pointerDown, int action, bool disabled = false) {
    bool hov = !disabled && hoveredAction == action;
    return {hov, hov && pointerDown, disabled};
}

void drawTruncated(Canvas& c, const std::string& s, float x, float y, float maxW,
                   float size, Color color) {
    if (s.empty()) return;
    textOf(c).text(truncateToWidth(c, s, maxW, size, FontStyle::Roman), x, y, size, color);
}

// The no-artwork tile: a solid #000000 square carrying a message, so a
// missing cover reads as a deliberate state rather than a hole in the render.
// The app background is already black, so without the outline the tile's
// bounds would be invisible and the caption below it would look unattached.
void drawNoArtwork(Canvas& c, float x, float y, float side, float rowH) {
    constexpr Color kNoArt = {0.0f, 0.0f, 0.0f, 1.0f};   // #000000, as specified
    c.rect(x, y, side, side, kNoArt);

    const float t = std::max(1.0f, side * 0.006f);
    c.rect(x, y, side, t, theme::kTrack);
    c.rect(x, y + side - t, side, t, theme::kTrack);
    c.rect(x, y, t, side, theme::kTrack);
    c.rect(x + side - t, y, t, side, theme::kTrack);

    const float size = std::min(rowH * 0.42f, side * 0.11f);
    textOf(c).textCentered("No artwork", x + side * 0.5f, y + side * 0.5f - size * 0.5f, size,
                   theme::kDim);
}

} // namespace

bool libraryListMode() { return gListMode; }
void toggleLibraryListMode() { gListMode = !gListMode; }

// ── CoverCache ──────────────────────────────────────────────────────────────

CoverCache::CoverCache(Renderer* renderer) : renderer_(renderer) {
    // One decode is a JPEG plus a resample, on the frame thread. Two of those
    // stay inside a frame on a slow core; more cores finish each one faster,
    // so they can start more without the scroll hitching.
    unsigned hw = std::thread::hardware_concurrency();
    if (hw >= 8) loadsPerFrame = 4;
    else if (hw >= 4) loadsPerFrame = 3;
    else loadsPerFrame = 2;
}

void CoverCache::beginFrame() { loadsLeft_ = loadsPerFrame; }

std::optional<TextureHandle> CoverCache::peek(const std::string& albumId) {
    auto it = items_.find(albumId);
    if (it == items_.end()) return std::nullopt;
    it->second.lastUsed = ++clock_;
    return it->second.tex;
}

void CoverCache::clear() {
    if (renderer_) {
        for (auto& [id, item] : items_)
            if (item.tex != kInvalidTexture) renderer_->destroy_texture(item.tex);
    }
    items_.clear();
}

void CoverCache::rebind(Renderer* renderer) {
    items_.clear();   // drop, do not destroy — see the header
    renderer_ = renderer;
    loadsLeft_ = 0;
}

void CoverCache::evictIfOverBudget() {
    if (items_.size() <= budget) return;
    // Least-recently-drawn first. Linear scans over a map capped at `budget`
    // entries, a few times per frame at worst — not worth an LRU list.
    while (items_.size() > budget) {
        auto oldest = items_.end();
        for (auto it = items_.begin(); it != items_.end(); ++it)
            if (oldest == items_.end() || it->second.lastUsed < oldest->second.lastUsed)
                oldest = it;
        if (oldest == items_.end()) break;
        if (oldest->second.tex != kInvalidTexture && renderer_)
            renderer_->destroy_texture(oldest->second.tex);
        items_.erase(oldest);
    }
}

TextureHandle CoverCache::get(const std::string& albumId, const std::string& path, int targetPx) {
    if (albumId.empty()) return kInvalidTexture;

    auto it = items_.find(albumId);
    if (it != items_.end()) {
        it->second.lastUsed = ++clock_;
        return it->second.tex;   // kInvalidTexture when the load already failed
    }
    if (path.empty()) {
        items_.emplace(albumId, Item{kInvalidTexture, ++clock_, true});
        return kInvalidTexture;
    }
    // Out of decode budget: leave it unrecorded so a later frame retries.
    // The tile draws its no-artwork state for now, which is also what the
    // user sees while scrolling fast — no stall, art fills in behind them.
    if (loadsLeft_ <= 0 || !renderer_) return kInvalidTexture;
    --loadsLeft_;

    // Not the host's AssetReader: that one resolves paths relative to the
    // exe's assets/ directory, and cover art lives at an absolute path
    // somewhere in the user's library.
    FileByteReader reader;
    Item item;
    item.lastUsed = ++clock_;
    item.tex = createTextureFromImageFile(*renderer_, reader, path.c_str(), targetPx, targetPx,
                                          nullptr, nullptr, /*mips=*/false);
    item.failed = item.tex == kInvalidTexture;
    items_.emplace(albumId, item);
    evictIfOverBudget();
    return item.tex;
}

// ── Drawing ─────────────────────────────────────────────────────────────────

int librarySingleSelection(const libmgr::LibraryController& ctl) {
    if (ctl.selection_count() != 1) return -1;
    for (size_t i = 0; i < ctl.albums().size(); ++i)
        if (ctl.is_selected(static_cast<int>(i))) return static_cast<int>(i);
    return -1;
}

float libraryContentHeight(const Rect& area, int albumCount, float rowH) {
    if (gListMode) return (albumCount + 1) * rowH;
    return gridFor(gridAreaFor(area, rowH), albumCount, rowH).contentH;
}

void draw_library(Canvas& c, const Rect& area, const libmgr::LibraryController& ctl,
                  CoverCache& covers, float scrollPx, float rowH,
                  int hoveredAction, bool pointerDown,
                  const widgets::TextFieldState& filterField,
                  std::vector<Hit>& hits) {
    const auto& albums = ctl.albums();
    const std::vector<int> vis = ctl.visible();
    const size_t selected = ctl.selection_count();
    const bool modal = ctl.delete_pending();

    // ── Header ──────────────────────────────────────────────────────────────
    const float titleSize = rowH * 0.7f;
    textOf(c).text("Library", area.x, area.y, titleSize, theme::kText);

    int64_t totalBytes = 0;
    for (const auto& a : albums) totalBytes += a.bytes_on_disk;
    char summary[192];
    if (selected > 0)
        std::snprintf(summary, sizeof(summary), "%zu album%s · %s · %zu selected (%s)",
                      albums.size(), albums.size() == 1 ? "" : "s",
                      libmgr::format_bytes(totalBytes).c_str(), selected,
                      libmgr::format_bytes(ctl.selection_bytes()).c_str());
    else
        std::snprintf(summary, sizeof(summary), "%zu album%s · %s", albums.size(),
                      albums.size() == 1 ? "" : "s", libmgr::format_bytes(totalBytes).c_str());
    textOf(c).text(summary, area.x, area.y + titleSize * 1.35f, theme::textBody(rowH), theme::kDim);

    // Buttons, right-aligned: Refresh / Select all / Clear / Delete.
    const float btnH = rowH * 1.1f;
    const float btnW = std::min(area.w * 0.15f, rowH * 4.2f);
    const float btnGap = theme::gap(rowH);
    const float btnY = area.y;
    const float radius = btnH * 0.2f;
    struct HeaderBtn { const char* label; int action; theme::ButtonKind kind; bool disabled; };
    const HeaderBtn headerBtns[] = {
        {"Refresh",    ActLibRefresh,        theme::ButtonKind::Secondary, false},
        {"Select all", ActLibSelectAll,      theme::ButtonKind::Secondary, albums.empty()},
        {"Clear",      ActLibClearSelection, theme::ButtonKind::Secondary, selected == 0},
        {"Delete",     ActLibDeleteSelected, theme::ButtonKind::Danger,    selected == 0},
    };
    constexpr int kHeaderBtnCount = 4;
    float bx = area.x + area.w - (btnW * kHeaderBtnCount + btnGap * (kHeaderBtnCount - 1));
    for (const auto& b : headerBtns) {
        theme::button(c, bx, btnY, btnW, btnH, b.label, b.kind,
                      btnState(hoveredAction, pointerDown, b.action, b.disabled), radius);
        if (!b.disabled) hits.push_back({{bx, btnY, btnW, btnH}, b.action});
        bx += btnW + btnGap;
    }

    Rect menuAnchor = {0, 0, 0, 0};
    // ── Second row: filter, sort, and what to do with the one selected album ─────
    {
        const float ry = area.y + rowH * 2.5f, rh = rowH * 1.0f;
        const bool wrap = wrapFilterRow(area.w, rowH);
        Rect ff = {area.x, ry, wrap ? area.w : std::min(area.w * 0.28f, rowH * 9.0f), rh};
        widgets::drawTextField(c, ff, filterField, true, ui::text(ui::Text::FilterLibrary), theme::kTextField);
        hits.push_back({ff, ActLibFilterClick});
        const float sw = rowH * (wrap ? 1.9f : 2.3f), g2 = theme::gap(rowH);
        float x = wrap ? area.x : ff.x + ff.w + theme::pad(rowH);
        const float by = wrap ? ry + rh + theme::gap(rowH) : ry;
        auto b = [&](const char* label, int action, bool active, bool disabled) {
            theme::button(c, x, by, sw, rh, label, active ? theme::ButtonKind::Primary : theme::ButtonKind::Secondary,
                          btnState(hoveredAction, pointerDown, action, disabled), rh * 0.2f);
            if (!disabled) hits.push_back({{x, by, sw, rh}, action});
            x += sw + g2;
        };
        b(ui::text(ui::Text::ColTitle), ActLibSortTitle, ctl.sort_column() == libmgr::LibraryController::SortBy::Title, false);
        b(ui::text(ui::Text::ColArtist), ActLibSortArtist, ctl.sort_column() == libmgr::LibraryController::SortBy::Artist, false);
        b(ui::text(ui::Text::ColSize), ActLibSortSize, ctl.sort_column() == libmgr::LibraryController::SortBy::Size, false);
        x += wrap ? 0.0f : theme::pad(rowH);
        const bool one = librarySingleSelection(ctl) >= 0;
        const float aw = rowH * (wrap ? 2.8f : 3.4f);
        theme::button(c, x, by, aw, rh, std::string(ui::text(ui::Text::Actions)) + " ...",
                      ctl.menu_open() ? theme::ButtonKind::Primary : theme::ButtonKind::Secondary,
                      btnState(hoveredAction, pointerDown, ActLibMenuToggle, !one), rh * 0.2f);
        if (one) hits.push_back({{x, by, aw, rh}, ActLibMenuToggle});
        {
            const float vw = rowH * (wrap ? 2.0f : 2.5f), vx = x + aw + g2;
            theme::button(c, vx, by, vw, rh, gListMode ? "Grid" : "List", theme::ButtonKind::Secondary,
                          btnState(hoveredAction, pointerDown, ActLibViewToggle), rh * 0.2f);
            hits.push_back({{vx, by, vw, rh}, ActLibViewToggle});
        }
        menuAnchor = {x, by + rh + rowH * 0.1f, rowH * 6.5f, 0.0f};
    }

    // ── Grid ────────────────────────────────────────────────────────────────
    const Rect grid = gridAreaFor(area, rowH);
    const Grid g = gridFor(grid, static_cast<int>(vis.size()), rowH);

    if (vis.empty() && !albums.empty()) {
        textOf(c).textCentered("\xE2\x80\x94", grid.x + grid.w * 0.5f, grid.y + grid.h * 0.35f, rowH * 0.45f, theme::kDim);
    } else if (albums.empty()) {
        const char* msg = ctl.catalog_lost()
            ? "The catalog is missing but albums are on disk — run `streamer library scan`"
            : "Nothing downloaded yet";
        textOf(c).textCentered(msg, grid.x + grid.w * 0.5f, grid.y + grid.h * 0.35f, rowH * 0.45f,
                       theme::kDim);
    } else {
        c.setClip(grid.x, grid.y, grid.w, grid.h);
        if (gListMode) {
            static const std::vector<widgets::TableColumn> cols = {{"Sel", 0.5f}, {"Title", 2.4f}, {"Artist", 2.0f}, {"Tracks", 1.35f}, {"Size", 1.6f}};
            auto cell = [&](int row, int col) -> std::string {
                const auto& a = albums[(size_t)vis[(size_t)row]];
                switch (col) {
                    case 1: return a.title;
                    case 2: return a.artist_name;
                    case 3: return std::to_string(a.files_on_disk) + "/" + std::to_string(a.tracks_count.value_or(a.files_on_disk));
                    case 4: return libmgr::format_bytes(a.bytes_on_disk);
                }
                return std::string();
            };
            ApaRows apa;
            apa.selected = [&](int row) { return ctl.is_selected(vis[(size_t)row]); };
            apa.selectableCount = (int)vis.size();
            for (int v : vis) if (ctl.is_selected(v)) ++apa.selectedCount;
            const int hov = hoveredAction >= ActLibTileBase ? hoveredAction - ActLibTileBase : -1;
            int hoverRow = -1;
            for (size_t k = 0; k < vis.size(); ++k) if (vis[k] == hov) hoverRow = (int)k;
            auto rowsDrawn = drawApaTable(c, {grid.x, grid.y, grid.w, grid.h}, cols, cell, (int)vis.size(), -1, true,
                                          scrollPx, rowH, hoverRow, -1, nullptr, apa);
            for (auto& vr : rowsDrawn) hits.push_back({vr.rect, ActLibTileBase + vis[(size_t)vr.index]});
            c.clearClip();
        } else {
        const int coverPx = std::max(64, static_cast<int>(g.tileW));

        for (size_t k = 0; k < vis.size(); k++) {
            const size_t i = static_cast<size_t>(vis[k]);
            const int row = static_cast<int>(k) / g.columns;
            const int col = static_cast<int>(k) % g.columns;
            const float tx = grid.x + col * (g.tileW + g.gap);
            const float ty = grid.y + row * (g.tileH + g.gap) - scrollPx;

            // Cull off-screen rows: the whole point of the decode budget is
            // that covers only load for tiles someone can actually see.
            if (ty + g.tileH < grid.y || ty > grid.y + grid.h) continue;

            const auto& album = albums[i];
            const bool isSelected = ctl.is_selected(static_cast<int>(i));
            const bool isHovered = hoveredAction == ActLibTileBase + static_cast<int>(i);

            // Cover art goes in the FOREGROUND image layer. Background images
            // composite before the vector overlay, and every screen starts
            // with a full-window clear() — art in the background layer is
            // painted over by that clear and never appears.
            //
            // The same ordering is why the modal suppresses art entirely: a
            // foreground image would otherwise draw on top of the dialog.
            // Under the scrim these placeholders are barely distinguishable
            // from the dimmed covers they stand in for.
            TextureHandle tex = kInvalidTexture;
            if (!modal) {
                if (auto have = covers.peek(album.id)) tex = *have;
                else tex = covers.get(album.id, ctl.cover_path(album), coverPx);
            }
            if (modal)
                c.rect(tx, ty, g.tileW, g.tileW, theme::kPanel);
            else if (tex != kInvalidTexture)
                c.imageFg(tex, tx, ty, g.tileW, g.tileW);
            else
                drawNoArtwork(c, tx, ty, g.tileW, rowH);

            // Selection/hover marking goes around the art, never over it —
            // a translucent wash on top of a cover just makes the art muddy.
            if (isSelected || isHovered) {
                const Color edge = isSelected ? theme::kAccent : theme::kDim;
                const float t = std::max(2.0f, g.tileW * 0.012f);
                c.rect(tx - t, ty - t, g.tileW + t * 2.0f, t, edge);
                c.rect(tx - t, ty + g.tileW, g.tileW + t * 2.0f, t, edge);
                c.rect(tx - t, ty - t, t, g.tileW + t * 2.0f, edge);
                c.rect(tx + g.tileW, ty - t, t, g.tileW + t * 2.0f, edge);
            }
            // Caption.
            const float titleS = std::min(rowH * 0.42f, g.tileW * 0.11f);
            const float metaS = titleS * 0.82f;
            float cy = ty + g.tileW + titleS * 0.5f;

            // The selection tick lives on the title line, not over the art:
            // art is a foreground image, so anything drawn on the cover rect
            // ends up underneath it.
            float titleW = g.tileW;
            if (isSelected) {
                const float badge = titleS * 1.15f;
                const float bx = tx + g.tileW - badge, by = cy - badge * 0.12f;
                theme::checkbox(c, bx + badge * 0.5f, by + badge * 0.5f, badge, true);
                titleW -= badge + titleS * 0.25f;
            }
            drawTruncated(c, album.title, tx, cy, titleW, titleS, theme::kText);
            cy += titleS * 1.35f;
            drawTruncated(c, album.artist_name, tx, cy, g.tileW, metaS, theme::kDim);
            cy += metaS * 1.35f;

            char meta[128];
            std::snprintf(meta, sizeof(meta), "%d/%d · %s", album.files_on_disk,
                          album.tracks_count.value_or(album.files_on_disk),
                          libmgr::format_bytes(album.bytes_on_disk).c_str());
            // An album missing files is worth flagging: it is the state a
            // resumed or interrupted download leaves behind.
            const bool incomplete = album.tracks_count.has_value() &&
                                    album.files_on_disk < *album.tracks_count;
            drawTruncated(c, meta, tx, cy, g.tileW, metaS,
                          incomplete ? theme::kDanger : theme::kDim);

            hits.push_back({{tx, ty, g.tileW, g.tileH}, ActLibTileBase + static_cast<int>(i)});
        }
        }
        c.clearClip();
    }

    // ── Actions menu (a popup anchored under its button; a click outside closes it) ───────────────────────────────
    if (ctl.menu_open() && librarySingleSelection(ctl) >= 0 && !modal) {
        struct Item { ui::Text label; int action; bool danger; };
        const Item items[] = {{ui::Text::OpenFolder, ActLibOpenFolder, false}, {ui::Text::PlayInDefaultApp, ActLibPlay, false},
                              {ui::Text::CopyPath, ActLibCopyPath, false}, {ui::Text::ReDownload, ActLibRedownload, false},
                              {ui::Text::RemoveFromLibrary, ActLibDeleteSelected, true}};
        const float ih = rowH * 1.0f;
        Rect menu = {menuAnchor.x, menuAnchor.y, menuAnchor.w, ih * 5 + theme::gap(rowH)};
        hits.insert(hits.begin(), {{area.x, area.y, area.w, area.h}, ActLibMenuToggle});   // behind everything: outside click closes
        textOf(c).occlude(menu.x, menu.y, menu.w, menu.h);
        c.rect(menu.x, menu.y, menu.w, menu.h, theme::kPanel, theme::radius(rowH));
        float my = menu.y + rowH * 0.15f;
        for (const Item& it : items) {
            Rect ir = {menu.x, my, menu.w, ih};
            if (hoveredAction == it.action) c.rect(ir.x + rowH * 0.1f, ir.y, ir.w - theme::gap(rowH), ir.h, theme::kTrack, rowH * 0.12f);
            textOf(c).text(ui::text(it.label), ir.x + theme::textBody(rowH), ir.y + ih * 0.28f, rowH * 0.38f,
                           it.danger ? theme::kDanger : theme::kText);
            hits.push_back({ir, it.action});
            my += ih;
        }
    }

    // ── Status line from the last delete ────────────────────────────────────
    if (!ctl.status().empty()) {
        const float statusY = area.y + area.h - rowH * 1.0f;
        const float statusS = rowH * 0.42f;
        drawTruncated(c, ctl.status(), area.x, statusY, area.w * 0.8f, statusS,
                      ctl.status_is_error() ? theme::kDanger : theme::kAccent);
        const float dismissW = rowH * 2.2f, dismissH = rowH * 0.9f;
        const float dismissX = area.x + area.w - dismissW;
        theme::button(c, dismissX, statusY - dismissH * 0.2f, dismissW, dismissH, "Dismiss",
                      theme::ButtonKind::Secondary,
                      btnState(hoveredAction, pointerDown, ActLibDismissStatus), radius);
        hits.push_back({{dismissX, statusY - dismissH * 0.2f, dismissW, dismissH},
                        ActLibDismissStatus});
    }

    // ── Confirm modal ───────────────────────────────────────────────────────
    if (!ctl.delete_pending()) return;

    // A modal is modal: everything behind it, nav bar included, stops being
    // clickable. See this function's doc comment.
    hits.clear();

    const float panelW = std::min(area.w * 0.6f, rowH * 16.0f);
    const float lineH = rowH * 0.62f;
    std::vector<std::string> names;
    for (const auto& a : albums) {
        if (!ctl.selected().count(a.id)) continue;
        if (names.size() >= 8) break;
        // "·", not an em dash: the latter is not in the font atlas and
        // silently renders as a gap (the tile captions already use "·").
        names.push_back(a.artist_name.empty() ? a.title
                                              : a.artist_name + " \xC2\xB7 " + a.title);
    }
    const size_t hidden = ctl.selection_count() - names.size();
    const float listLines = static_cast<float>(names.size() + (hidden > 0 ? 1 : 0));
    const float panelH = rowH * 2.2f + listLines * lineH + rowH * 3.2f;
    const float px = area.x + (area.w - panelW) * 0.5f;
    const float py = area.y + (area.h - panelH) * 0.5f;

    // Dim the screen, then occlude: text already emitted composites in a
    // later pass than this panel, so without occlude() the grid's captions
    // would show straight through it.
    // The whole window, not just `area`: the nav bar the caller drew above
    // us is inert now (hits are cleared), and must look it.
    c.rect(c.left(), c.top(), c.w(), c.h(), {0.0f, 0.0f, 0.0f, 0.72f});
    textOf(c).occlude(c.left(), c.top(), c.w(), c.h());
    c.rect(px, py, panelW, panelH, theme::kPanel, theme::radius(rowH));

    const float padX = rowH * 0.7f;
    float ty = py + theme::pad(rowH);
    char headline[160];
    std::snprintf(headline, sizeof(headline), "Delete %zu album%s?", ctl.selection_count(),
                  ctl.selection_count() == 1 ? "" : "s");
    textOf(c).text(headline, px + padX, ty, rowH * 0.6f, theme::kText);
    ty += rowH * 1.0f;

    char detail[160];
    std::snprintf(detail, sizeof(detail), "%s will be removed from disk. This cannot be undone.",
                  libmgr::format_bytes(ctl.selection_bytes()).c_str());
    textOf(c).text(detail, px + padX, ty, theme::textBody(rowH), theme::kDim);
    ty += rowH * 0.9f;

    for (const auto& n : names) {
        drawTruncated(c, n, px + padX, ty, panelW - padX * 2.0f, rowH * 0.42f, theme::kText);
        ty += lineH;
    }
    if (hidden > 0) {
        char more[64];
        std::snprintf(more, sizeof(more), "and %zu more", hidden);
        textOf(c).text(more, px + padX, ty, rowH * 0.42f, theme::kDim);
        ty += lineH;
    }

    const float mBtnW = (panelW - padX * 2.0f - rowH * 0.4f) * 0.5f;
    const float mBtnH = rowH * 1.2f;
    const float mBtnY = py + panelH - mBtnH - theme::pad(rowH);
    theme::button(c, px + padX, mBtnY, mBtnW, mBtnH, "Cancel", theme::ButtonKind::Secondary,
                  btnState(hoveredAction, pointerDown, ActLibCancelDelete), radius);
    hits.push_back({{px + padX, mBtnY, mBtnW, mBtnH}, ActLibCancelDelete});

    const float delX = px + padX + mBtnW + rowH * 0.4f;
    theme::button(c, delX, mBtnY, mBtnW, mBtnH, "Delete", theme::ButtonKind::Danger,
                  btnState(hoveredAction, pointerDown, ActLibConfirmDelete), radius);
    hits.push_back({{delX, mBtnY, mBtnW, mBtnH}, ActLibConfirmDelete});
}

} // namespace gui
