#pragma once
// Table in the style of an APA table: no vertical lines, no cell backgrounds, three horizontal rules (above the header,
// under the header, under the last row), bold header, text left-aligned and numbers right-aligned. Rows are separated
// by space only; a selected row gets a faint tint, a hovered row a fainter one. The first column is a checkbox.
#include <functional>
#include <vector>

#include "canvas.hh"
#include "widgets.hh"

namespace gui {

struct ApaRows {
    std::function<bool(int row)> selected;   // checked
    std::function<bool(int row)> owned;      // already on disk: dimmed, cannot be checked
    int selectedCount = 0;                   // for the header's select-all box (0 none, rowCount all, else mixed)
    int selectableCount = 0;
};

// Draws header + visible rows inside `area`; returns the rows fully drawn (rect + index) for hit-testing.
// `sortColumn`/`sortAscending` mark the header (-1 = none). Column 0 is the checkbox column (header: select all).
std::vector<widgets::TableRow> drawApaTable(Canvas& c, const Rect& area, const std::vector<widgets::TableColumn>& cols,
                                            const widgets::TableCellFn& cell, int rowCount, int sortColumn,
                                            bool sortAscending, float scrollPx, float rowH, int hoverRow,
                                            int hoverHeaderCol, const std::vector<float>* columnWidthsPx,
                                            const ApaRows& rows);

// True for columns that hold numbers (right-aligned): Year, Time, Size.
bool apaIsNumeric(const std::string& label);

} // namespace gui
