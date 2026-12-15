import { createChartBarShape } from '@/utils/chartBarPath';

/** Convert HA's pixel-sized caps and inner borders to the stretched SVG viewBox. */
export function createStatisticsBarShape(
    bar: { x: number; width: number },
    valueY: number,
    zeroY: number,
    negative: boolean,
    chartWidth: number,
    chartHeight: number,
) {
    const scaleX = 100 / Math.max(1, chartWidth), scaleY = 49 / Math.max(1, chartHeight);
    const width = Math.min(bar.width, 50 * scaleX);
    const height = Math.max(0.5, Math.abs(valueY - zeroY));
    const x = bar.x + (bar.width - width) / 2, y = Math.min(valueY, zeroY);
    return createChartBarShape({ x, y, width, height }, !negative, negative, scaleX, scaleY);
}
