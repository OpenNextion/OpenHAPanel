<script lang="ts">
    import { onMount } from 'svelte';
    import { _, locale } from 'svelte-i18n';
    import { haRegistryStore } from '@/stores/haRegistry';
    import type { EnergyData, EnergyBucket } from '@/types/energy';
    import { buildEnergyUsageModel, stackEnergyUsage, energyUsageTimeTicks, type EnergyUsageSeries, type EnergyUsageSegment } from '@/services/energyUsageModel';
    import { energyUsagePalette, shadeEnergyUsageColor } from '@/services/energyUsageColor';
    import { computeStatisticsYAxis, formatStatisticsYAxisLabel } from '@/component/StatisticsGraph/statisticsYAxis';
    import { measureStatisticsAxisLabel } from '@/component/StatisticsGraph/statisticsAxisLabels';
    import { getEnergyUsageAxisLayout, getEnergyUsageTimeLabels } from './energyUsageAxisLayout';
    import { createChartBarShape } from '@/utils/chartBarPath';
    import EnergyUsageLegend from './EnergyUsageLegend.svelte';
    import { formatEnergyDateTime } from '@/utils/energyDate';

    let { data, compact = false }: { data: EnergyData; compact?: boolean } = $props();
    let container: HTMLDivElement;
    let width = $state(320);
    let height = $state(158);
    let previewLandscape = $state(false);
    let axisFontFamily = $state('sans-serif');
    let screenDark = $state(true);
    let palette = $state<Record<string, string>>({});
    const language = $derived($locale || 'en');
    const model = $derived(buildEnergyUsageModel(data));
    const empty = $derived(!model.buckets.length);
    const chartSeries = $derived(model.series.map((series) => ({
        ...series,
        name: seriesName(series),
        color: shadeEnergyUsageColor(palette[`${series.kind}:${series.colorIndex}`] || palette[series.kind] || energyUsagePalette[series.kind].fallback, palette[`${series.kind}:${series.colorIndex}`] ? 0 : series.colorIndex, screenDark),
    })));
    const stacks = $derived(model.buckets.map((bucket) => ({ bucket, segments: stackEnergyUsage(chartSeries, bucket.start) })));
    const axis = $derived(computeStatisticsYAxis(stacks.flatMap(({ segments }) => [0, ...segments.map((segment) => segment.to)]), { chartType: 'bar' }));
    const ticks = $derived([...axis.ticks].reverse());
    const chartViewWidth = $derived(compact ? (previewLandscape ? 440 : 280) : 320);
    const chartBaseHeight = $derived(compact ? (previewLandscape ? 164 : 202) : 158);
    const chartViewHeight = $derived(compact ? chartBaseHeight - 7 : 158);
    const labelFontSize = $derived(compact ? 9 : 12);
    const measureLabel = (label: string, size: number) => measureStatisticsAxisLabel(label, size, axisFontFamily);
    const layout = $derived(getEnergyUsageAxisLayout({
        width, height, viewWidth: chartViewWidth, viewHeight: chartViewHeight,
        top: compact ? 16 : 12, bottom: compact ? chartBaseHeight - (previewLandscape ? 33 : 32) : 128,
        right: compact ? 12 : 2, fontSize: labelFontSize,
        labels: empty ? [] : ticks.map((tick) => formatStatisticsYAxisLabel(tick, axis.fractionDigits)), measure: measureLabel,
    }));
    const plotTop = $derived(layout.top);
    const plotBottom = $derived(layout.bottom);
    const plotHeight = $derived(plotBottom - plotTop);
    const plotLeft = $derived(layout.left);
    const plotRight = $derived(layout.right);
    const plotWidth = $derived(plotRight - plotLeft);
    const visibleRange = $derived({ start: data.range.start.getTime(), end: data.range.end.getTime() });
    const timeTicks = $derived(energyUsageTimeTicks(visibleRange.start, visibleRange.end, data.timeZone));
    const timeLabels = $derived(getEnergyUsageTimeLabels(timeTicks, x, chartViewWidth, layout.pixelWidth, labelFontSize, measureLabel));

    function measurePlot(node: HTMLDivElement) {
        const update = (nextWidth: number, nextHeight: number) => {
            if (nextWidth > 0) width = nextWidth;
            if (nextHeight > 0) height = nextHeight;
        };
        update(node.clientWidth, node.clientHeight);
        const observer = new ResizeObserver(([entry]) => update(entry.contentRect.width, entry.contentRect.height));
        observer.observe(node);
        return { destroy: () => observer.disconnect() };
    }

    onMount(() => {
        const readPalette = () => {
            screenDark = document.documentElement.dataset.screenTheme !== 'light';
            const styles = getComputedStyle(container);
            axisFontFamily = styles.fontFamily;
            const next: Record<string, string> = {};
            for (const [kind, { variable, fallback }] of Object.entries(energyUsagePalette)) next[kind] = styles.getPropertyValue(variable).trim() || fallback;
            for (const series of model.series) {
                const color = styles.getPropertyValue(`${energyUsagePalette[series.kind].variable}-${series.colorIndex}`).trim();
                if (color) next[`${series.kind}:${series.colorIndex}`] = color;
            }
            palette = next;
        };
        readPalette();
        const themeObserver = new MutationObserver(readPalette);
        themeObserver.observe(document.documentElement, { attributes: true, attributeFilter: ['data-screen-theme'] });
        const screenPage = container.closest('.screen-config-page');
        const updatePreviewOrientation = () => { previewLandscape = Boolean(screenPage?.classList.contains('landscape')); };
        updatePreviewOrientation();
        const orientationObserver = screenPage ? new MutationObserver(updatePreviewOrientation) : null;
        orientationObserver?.observe(screenPage!, { attributes: true, attributeFilter: ['class'] });
        return () => { themeObserver.disconnect(); orientationObserver?.disconnect(); };
    });

    function seriesName(series: EnergyUsageSeries) {
        if (series.label === 'home') return data.homeName;
        if (series.label === 'solar') return $_('page.screen.energyType.solar');
        if (series.label === 'combinedGrid') return $_('page.screen.energyType.grid');
        if (series.label === 'combinedBattery') return $_('page.screen.energyType.battery');
        const nameId = series.nameStatisticId || series.statisticId;
        const entityName = nameId ? $haRegistryStore.statesById.get(nameId)?.attributes?.friendly_name : undefined;
        const name = series.sourceName || (entityName ? String(entityName) : undefined) || data.metadata[nameId!]?.name || nameId || '';
        return series.suffix ? $_(`page.screen.energyUsage.${series.suffix}`, { values: { name } }) : name;
    }
    function x(time: number) { return plotLeft + (time - visibleRange.start) / (visibleRange.end - visibleRange.start || 1) * plotWidth; }
    function y(value: number) { return plotTop + (axis.max - value) / (axis.max - axis.min || 1) * plotHeight; }
    // ECharts defaults to a 31% category gap for one positive/negative stack.
    function barWidth(bucket: EnergyBucket) { return Math.min(50 * chartViewWidth / Math.max(1, width), Math.max(0, x(bucket.end) - x(bucket.start)) * 0.69); }
    function segmentShape(bucket: EnergyBucket, segment: EnergyUsageSegment) {
        const bar = barWidth(bucket);
        const scale = chartViewWidth / Math.max(1, width);
        return createChartBarShape({
            x: x(bucket.start) + (x(bucket.end) - x(bucket.start) - bar) / 2,
            y: Math.min(y(segment.from), y(segment.to)), width: bar, height: Math.abs(y(segment.to) - y(segment.from)),
        }, false, false, scale, scale, { top: segment.joinTop, bottom: segment.joinBottom });
    }
    function colorFor(series: EnergyUsageSeries) { return chartSeries.find((item) => item.id === series.id)!.color; }
    function timeLabel(time: number) { return formatEnergyDateTime(time, data.timeZone); }
    function energyLabel(value: number) { return `${new Intl.NumberFormat(language, { maximumFractionDigits: 3 }).format(Math.abs(value) < 1e-9 ? 0 : value)} kWh`; }
    function tooltip(bucket: EnergyBucket) {
        const rows = chartSeries.map((series) => `${series.name}: ${energyLabel(series.values.get(bucket.start) ?? 0)}`);
        const total = chartSeries.reduce((sum, series) => sum + Math.max(0, series.values.get(bucket.start) ?? 0), 0);
        return `${timeLabel(bucket.start)} – ${timeLabel(bucket.end)}\n${rows.join('\n')}\n${$_('page.screen.energyTotal')}: ${energyLabel(total)}`;
    }
</script>

<div class="energy-usage-graph" class:compact bind:this={container}>
    <div class="usage-plot" use:measurePlot>
        <svg viewBox={`0 0 ${chartViewWidth} ${chartViewHeight}`} preserveAspectRatio="none" role="img" aria-label={$_('page.screen.energyUsageGraph')}>
            {#each empty ? [] : ticks as tick (tick)}
                <path class="grid-line" d={`M${plotLeft} ${y(tick)}H${plotRight}`} />
            {/each}
            {#each timeTicks as tick (tick.time)}<path class="grid-line" d={`M${x(tick.time)} ${plotTop}V${plotBottom}`} />{/each}
            <path class="grid-line" d={`M${plotLeft} ${plotTop}V${plotBottom}H${plotRight}`} />
            <svg x={plotLeft} y={plotTop} width={plotWidth} height={plotHeight} viewBox={`${plotLeft} ${plotTop} ${plotWidth} ${plotHeight}`} overflow="hidden" aria-hidden="true">
                {#each stacks as { bucket, segments } (bucket.start)}
                    {#each segments as segment (segment.series.id)}
                        {@const shape = segmentShape(bucket, segment)}
                        <path class="usage-bar" data-series={segment.series.id} d={shape.path} fill={colorFor(segment.series)} stroke={colorFor(segment.series)} stroke-width={shape.strokeWidth}><title>{tooltip(bucket)}</title></path>
                    {/each}
                {/each}
            </svg>
        </svg>
        <div class="usage-axis-labels" style:font-size={`${labelFontSize}px`} aria-hidden="true">
            <span class="axis-unit" style:left={`${plotLeft / chartViewWidth * 100}%`} style:top={`${layout.unitY / chartViewHeight * 100}%`}>kWh</span>
            {#each empty ? [] : ticks as tick (tick)}
                <span class="axis-label y-axis-label" style:left={`${(plotLeft - layout.labelGapX) / chartViewWidth * 100}%`} style:top={`${y(tick) / chartViewHeight * 100}%`}>{formatStatisticsYAxisLabel(tick, axis.fractionDigits)}</span>
            {/each}
            {#each timeLabels.labels as tick (tick.time)}
                <span class="axis-label x-axis-label" class:first={tick.first} class:major={tick.major} style:font-size={`${timeLabels.fontSize}px`} style:left={`${tick.position}%`} style:top={`${(plotBottom + layout.labelGapY) / chartViewHeight * 100}%`}>{tick.label}</span>
            {/each}
        </div>
        {#if empty}<div class="usage-empty" style:left={`${plotLeft / chartViewWidth * 100}%`} style:right={`${(chartViewWidth - plotRight) / chartViewWidth * 100}%`} style:top={`${plotTop / chartViewHeight * 100}%`} style:bottom={`${(chartViewHeight - plotBottom) / chartViewHeight * 100}%`} role="status"><span>{$_('page.screen.energyNoData')}</span></div>{/if}
    </div>
    {#if !empty}<EnergyUsageLegend items={chartSeries} {compact} />{/if}
</div>

<style>
    .energy-usage-graph { display:flex; min-width:0; width:100%; flex-direction:column; gap:0.5rem; }
    .energy-usage-graph.compact { gap:0; }
    .usage-plot { position:relative; min-width:0; width:100%; }
    .usage-plot > svg { display:block; width:100%; height:auto; }
    .usage-axis-labels { position:absolute; inset:0; pointer-events:none; color:var(--screen-text-secondary); }
    .usage-axis-labels span { position:absolute; line-height:1; white-space:nowrap; }
    .axis-unit { transform:translateY(-100%); }
    .y-axis-label { transform:translate(-100%,-50%); }
    .x-axis-label { transform:translateX(-50%); }
    .x-axis-label.first { transform:none; }
    .axis-label.major { font-weight:600; }
    .grid-line { fill:none; stroke:var(--screen-tile-border); stroke-width:0.5; }
    .usage-bar { fill-opacity:calc(127 / 255); vector-effect:non-scaling-stroke; }
    .usage-empty { position:absolute; display:flex; align-items:center; justify-content:center; color:var(--screen-text-secondary); font-size:0.75rem; line-height:1.4; pointer-events:none; }
    .usage-empty span { width:80%; max-width:20rem; }
    .compact .usage-empty { font-size:0.58rem; }
</style>
