import type { StatisticsTimeRange, StatisticsTimeTick } from './statisticsTimeAxis';

let context: CanvasRenderingContext2D | null | undefined;

export function measureStatisticsAxisLabel(label: string, fontSize: number, fontFamily: string) {
    if (context === undefined && typeof document !== 'undefined') context = document.createElement('canvas').getContext('2d');
    if (!context) return label.length * fontSize * 0.65;
    context.font = `${fontSize}px ${fontFamily}`;
    return context.measureText(label).width;
}

/** Reserve only the space needed by value labels, rather than a fixed percentage. */
export function getChartValueAxisInset(labels: string[], fontSize: number, fontFamily: string, gap = 4) {
    return Math.max(0, ...labels.map((label) => measureStatisticsAxisLabel(label, fontSize, fontFamily))) + gap + 2;
}

/** HA/ECharts hides a colliding boundary label before its adjacent regular tick. */
export function hideOverlappingYAxisBounds<T extends { y: number }>(labels: readonly T[], chartHeight: number, fontSize: number): T[] {
    if (labels.length < 2 || !Number.isFinite(chartHeight) || chartHeight <= 0 || !Number.isFinite(fontSize) || fontSize <= 0) return [...labels];
    // Check the minimum first, matching ECharts even when the input is reversed.
    const ordered = labels.map((label, index) => ({ label, index })).sort((a, b) => b.label.y - a.label.y);
    const hidden = new Set<number>();
    const overlaps = (a: typeof ordered[number], b: typeof ordered[number]) => Math.abs(a.label.y - b.label.y) / 100 * chartHeight < fontSize - 0.1;
    if (overlaps(ordered[0], ordered[1])) hidden.add(ordered[0].index);
    const last = ordered.length - 1;
    if (!hidden.has(ordered[last - 1].index) && overlaps(ordered[last], ordered[last - 1])) hidden.add(ordered[last].index);
    return labels.filter((_, index) => !hidden.has(index));
}

export function getStatisticsTimeTickBudget(plotWidth: number, fontSize: number) {
    return Math.max(2, Math.min(12, Math.floor(plotWidth / (fontSize * 5 + 12)) + 1));
}

/** Keep one label centered under every bar group; shrink only the X-axis font. */
export function fitStatisticsBarTimeLabels(
    ticks: (StatisticsTimeTick & { position: number })[],
    plotWidth: number,
    fontSize: number,
    measure: (label: string, size: number) => number,
    gap = 3,
) {
    if (!ticks.length || plotWidth <= 0) return { ticks: [], fontSize };
    let scale = 1;
    for (let index = 0; index < ticks.length; index++) {
        const tick = ticks[index];
        const left = index ? (ticks[index - 1].position + tick.position) / 2 : 0;
        const right = index + 1 < ticks.length ? (tick.position + ticks[index + 1].position) / 2 : plotWidth;
        const cellWidth = Math.max(0, 2 * Math.min(tick.position - left, right - tick.position));
        const available = cellWidth - Math.min(gap, cellWidth * 0.1);
        const width = measure(tick.label, fontSize);
        if (width > 0) scale = Math.min(scale, available / width);
    }
    const fittedSize = Math.floor(fontSize * scale * 100) / 100;
    return { ticks, fontSize: fittedSize };
}

/** Clamp label bounds to the plot and omit overlapping labels, keeping ends. */
export function layoutStatisticsTimeLabels(ticks: StatisticsTimeTick[], range: StatisticsTimeRange, plotWidth: number, measure: (label: string) => number, gap = 12) {
    const span = range.end.getTime() - range.start.getTime() || 1;
    const candidates = ticks.map((tick) => {
        const width = measure(tick.label);
        const position = (tick.time - range.start.getTime()) / span * plotWidth;
        const center = Math.max(width / 2, Math.min(plotWidth - width / 2, position));
        return { ...tick, position: center, left: center - width / 2, right: center + width / 2 };
    }).filter((tick) => tick.left >= 0 && tick.right <= plotWidth).sort((a, b) => a.time - b.time);
    if (candidates.length < 2) return candidates;
    const selected = [candidates[0]];
    const last = candidates[candidates.length - 1];
    const reserveLast = last.left >= selected[0].right + gap;
    for (const tick of candidates.slice(1, -1)) {
        if (tick.left >= selected[selected.length - 1].right + gap && (!reserveLast || tick.right + gap <= last.left)) selected.push(tick);
    }
    if (reserveLast) selected.push(last);
    return selected;
}
