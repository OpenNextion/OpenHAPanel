interface YAxisOptions {
    chartType: 'line' | 'bar';
    min?: number;
    max?: number;
    unit?: string;
}

const SPLIT_NUMBER = 5;

/** ECharts-style rounded intervals, used by HA's statistics value axis. */
function niceInterval(value: number) {
    const magnitude = 10 ** Math.floor(Math.log10(value));
    const fraction = value / magnitude;
    const factor = fraction < 1.5 ? 1 : fraction < 2.5 ? 2 : fraction < 4 ? 3 : fraction < 7 ? 5 : 10;
    return round(factor * magnitude);
}

function precision(value: number) {
    const [coefficient, exponent = '0'] = value.toString().toLowerCase().split('e');
    return Math.max(0, (coefficient.split('.')[1]?.length ?? 0) - Number(exponent));
}

function round(value: number) {
    const rounded = Number(value.toPrecision(14));
    return Object.is(rounded, -0) ? 0 : rounded;
}

export function computeStatisticsYAxis(values: number[], options: YAxisOptions) {
    const finite = values.filter(Number.isFinite);
    const dataMin = finite.reduce((min, value) => Math.min(min, value), finite[0] ?? 0);
    const dataMax = finite.reduce((max, value) => Math.max(max, value), finite[0] ?? 1);
    const fixedMin = typeof options.min === 'number' && Number.isFinite(options.min);
    const fixedMax = typeof options.max === 'number' && Number.isFinite(options.max);
    const includeZero = options.chartType === 'bar' && !fixedMin && !fixedMax;
    let min = fixedMin ? options.min! : includeZero ? Math.min(dataMin, 0) : dataMin;
    let max = fixedMax ? options.max! : includeZero ? Math.max(dataMax, 0) : dataMax;

    if (max - min <= Math.max(Math.abs(min), Math.abs(max)) * 1e-10) {
        // Constant series and floating-point noise need a visible, nonzero window.
        const padding = Math.abs(min || max) / 2 || 1;
        if (!fixedMin) min = includeZero && min === 0 ? 0 : Math.min(min, max) - padding;
        if (!fixedMax) max = Math.max(min, max) + padding;
    } else if (!includeZero) {
        const gap = (max - min) * 0.02;
        if (!fixedMin) min = dataMin >= 0 ? Math.max(0, min - gap) : min - gap;
        if (!fixedMax) max = dataMax <= 0 ? Math.min(0, max + gap) : max + gap;
    }

    // Keep an invalid transient editor range from generating an infinite tick loop.
    if (max <= min) max = min + (Math.abs(min) || 1);
    const interval = niceInterval((max - min) / SPLIT_NUMBER);
    min = fixedMin ? min : round(Math.floor(min / interval) * interval);
    max = fixedMax ? max : round(Math.ceil(max / interval) * interval);
    if (!fixedMax && !includeZero && options.unit === '%' && dataMax <= 100) max = Math.min(max, 100);

    const ticks = [min];
    const firstTick = Math.ceil(min / interval);
    for (let index = 0; index < 100; index += 1) {
        const tick = round((firstTick + index) * interval);
        if (tick >= max) break;
        if (tick > min) ticks.push(tick);
    }
    if (ticks[ticks.length - 1] !== max) ticks.push(max);
    const fractionDigits = Math.min(14, Math.max(precision(interval), fixedMin ? precision(min) : 0, fixedMax ? precision(max) : 0));
    return { min, max, interval, ticks, fractionDigits };
}

export function formatStatisticsYAxisLabel(value: number, fractionDigits: number) {
    return new Intl.NumberFormat(undefined, {
        minimumFractionDigits: value === 0 ? 0 : fractionDigits,
        maximumFractionDigits: fractionDigits,
    }).format(value);
}
