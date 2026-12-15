/** Match a wrapping flex row, reserving room for a static overflow indicator. */
export function getVisibleLegendCount(widths: readonly number[], availableWidth: number, gap: number, indicatorWidth: number, maxRows = 3) {
    if (!Number.isFinite(availableWidth) || availableWidth <= 0 || maxRows < 1) return widths.length;
    const itemWidths = widths.map((width) => Math.min(availableWidth, Math.max(0, width)));
    const columnGap = Math.max(0, gap);
    function append(row: number, used: number, width: number) {
        const next = used + (used > 0 ? columnGap : 0) + width;
        return next > availableWidth + 0.01 ? { row: row + 1, used: width } : { row, used: next };
    }
    let row = 1, used = 0;
    for (const width of itemWidths) ({ row, used } = append(row, used, width));
    if (row <= maxRows) return widths.length;

    const overflowWidth = Math.min(availableWidth, Math.max(0, indicatorWidth));
    row = 1; used = 0;
    let visible = 0;
    for (const width of itemWidths) {
        ({ row, used } = append(row, used, width));
        if (append(row, used, overflowWidth).row > maxRows) break;
        visible++;
    }
    return visible;
}
