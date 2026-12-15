<script lang="ts">
    import { _, locale } from 'svelte-i18n';
    import ConfigurationErrorCard from '@/component/ConfigurationErrorCard.svelte';
    import { getStatisticsRangeBounds } from '@/services/hassStatistics';
    import { getStatisticsDaysToShow } from '@/utils/statisticsTimeRange';
    import { getHassEntityPresentation } from '@/hooks/useHassEntity';
    import { getHassEntityStateStore, haRegistryStore } from '@/stores/haRegistry';
    import { deviceStore } from '@/stores/device';
    import { getStatisticsQueryStore, type StatisticsQuery } from '@/stores/statisticsQuery';
    import type { IHassStateEntry } from '@/types/haRegistry';
    import type { IHassScreenConfigCard } from '@/types/screenConfig';
    import type { IHassStatisticMetadata, IHassStatisticPoint, THassStatisticsType } from '@/types/statistics';
    import { computeStatisticsYAxis, formatStatisticsYAxisLabel } from './statisticsYAxis';
    import { computeStatisticsBarLayout, resolveStatisticsBarWindow, limitStatisticsBarDatasets } from './statisticsBarLayout';
    import { getStatisticsBarAppearance, orderStatisticsTypes } from './statisticsBarAppearance';
    import { createStatisticsBarShape } from './statisticsBarShape';
    import { createStatisticsBandPath, createStatisticsLinePath, getStatisticsBandTypes, getStatisticsLineEnd, getStatisticsLineRange, getStatisticsLineSegments } from './statisticsLineLayout';
    import { appendCurrentStatisticsState, getStatisticsDatasets, prepareStatisticsSeries } from './statisticsSeries';
    import { computeStatisticsTimeTicks, formatStatisticsTimeTick, statisticsTimestamp } from './statisticsTimeAxis';
    import { fitStatisticsBarTimeLabels, getChartValueAxisInset, getStatisticsTimeTickBudget, hideOverlappingYAxisBounds, layoutStatisticsTimeLabels, measureStatisticsAxisLabel } from './statisticsAxisLabels';
    import StatisticsAxisLabels from './StatisticsAxisLabels.svelte';
    import ChartLegendMarker from '@/component/ChartLegend/ChartLegendMarker.svelte';
    import { getStatisticsSeriesColors } from './statisticsColors';

    let { card, compact = false }: { card: IHassScreenConfigCard; compact?: boolean } = $props();
    const componentId = $props.id();
    const plotClipId = `${componentId}-statistics-plot`;
    let chartWidth = $state(320);
    let chartHeight = $state(156.8);
    let axisFontFamily = $state('sans-serif');
    const axisFontSize = $derived(compact ? 9 : 12);
    let series = $state<Record<string, IHassStatisticPoint[]>>({});
    let loading = $state(false);
    let failed = $state(false);
    let errorMessage = $state('');
    let metadata = $state<ReadonlyMap<string, IHassStatisticMetadata>>(new Map());
    let currentStates = $state<ReadonlyMap<string, IHassStateEntry>>(new Map());
    let plotNow = $state(Date.now());
    let refreshStatistics = () => {};
    const entityConfigs = $derived(Array.isArray(card.data.entities) ? card.data.entities : []);
    const seriesColors = $derived(getStatisticsSeriesColors(entityConfigs));
    const entities = $derived(entityConfigs.map((entry) => typeof entry === 'string' ? entry : entry.entity));
    const types = $derived((Array.isArray(card.data.stat_types) ? card.data.stat_types : []) as THassStatisticsType[]);
    const daysToShow = $derived(getStatisticsDaysToShow(card.data));
    const period = $derived(String(card.data.period ?? 'hour') as '5minute' | 'hour' | 'day' | 'week' | 'month');
    const chartType = $derived(card.data.chart_type === 'bar' ? 'bar' : 'line');
    const displayTypes = $derived(chartType === 'bar' ? orderStatisticsTypes(types) : types);
    const unit = $derived(String(card.data.unit ?? ''));
    const title = $derived(String(card.data.title ?? ''));
    const entitySubscriptionKey = $derived(JSON.stringify(entities));
    const queryKey = $derived(entities.length && types.length ? JSON.stringify({ entities, types, period, daysToShow, unit } satisfies StatisticsQuery) : '');
    const preparedSeries = $derived(prepareStatisticsSeries(series, entities));
    const lineEnd = $derived(getStatisticsLineEnd(preparedSeries, plotNow));
    const historicalDatasets = $derived(getStatisticsDatasets(preparedSeries, entities, displayTypes));
    const plotDatasets = $derived(appendCurrentStatisticsState(historicalDatasets, preparedSeries, { states: currentStates, metadata, now: plotNow, unit, chartType }));
    const barView = $derived(resolveStatisticsBarWindow(plotDatasets, new Date(plotNow), period, $deviceStore.screenRotation.rotation === 90));
    const datasets = $derived(chartType === 'bar' ? limitStatisticsBarDatasets(plotDatasets, barView.window) : plotDatasets);
    const lineDatasets = $derived(chartType === 'line' ? datasets.map((dataset) => ({ ...dataset, segments: getStatisticsLineSegments(preparedSeries[dataset.entity] ?? [], dataset.points, period, [dataset.type], plotNow, lineEnd) })) : []);
    const dataPoints = $derived(datasets.flatMap((dataset) => dataset.points.map((point) => point[dataset.type] as number)));
    const belowYAxisMinimum = $derived.by(() => {
        const minimum = card.data.min_y_axis;
        return !loading && !failed && typeof minimum === 'number' && Number.isFinite(minimum)
            && dataPoints.length > 0 && dataPoints.every((value) => value < minimum);
    });
    const legendEntries = $derived(entities.map((entity, entityIndex) => ({
        entity, entityIndex, types: orderStatisticsTypes(datasets.filter((dataset) => dataset.entity === entity).map((dataset) => dataset.type)),
    })).filter((entry) => entry.types.length > 0));
    const yAxis = $derived(computeStatisticsYAxis(dataPoints, { chartType, min: card.data.min_y_axis, max: card.data.max_y_axis, unit }));
    const minValue = $derived(yAxis.min);
    const maxValue = $derived(yAxis.max);
    const yTicks = $derived([...yAxis.ticks].reverse());
    const plotLeft = $derived(getChartValueAxisInset(yTicks.map(formatValue), axisFontSize, axisFontFamily) / chartWidth * 100);
    const plotRight = 99;
    const plotWidth = $derived(plotRight - plotLeft);
    const plotPixelWidth = $derived(chartWidth * plotWidth / 100);
    const rangeBounds = $derived(getStatisticsRangeBounds(daysToShow, new Date(plotNow)));
    const barLayout = $derived(computeStatisticsBarLayout(barView.window, datasets.length, plotLeft, plotRight, barView.sparse));
    const lineRange = $derived(getStatisticsLineRange(lineDatasets.flatMap((dataset) => dataset.segments.flat()), rangeBounds, period, plotNow));
    const chartRange = $derived(chartType === 'bar' ? barLayout.range : lineRange);
    const xAxis = $derived(chartType === 'bar'
        ? fitStatisticsBarTimeLabels(
            barLayout.timeTicks.map((tick) => ({ ...formatStatisticsTimeTick(tick.time, chartRange, period), position: (tick.position - plotLeft) / plotWidth * plotPixelWidth })),
            plotPixelWidth, axisFontSize, (label, size) => measureStatisticsAxisLabel(label, size, axisFontFamily),
        )
        : { fontSize: axisFontSize, ticks: layoutStatisticsTimeLabels(
            computeStatisticsTimeTicks(chartRange, period, getStatisticsTimeTickBudget(plotPixelWidth, axisFontSize)),
            chartRange, plotPixelWidth, (label) => measureStatisticsAxisLabel(label, axisFontSize, axisFontFamily),
        ) });
    const xTicks = $derived(xAxis.ticks);

    const xLabels = $derived(xTicks.map((tick) => ({ key: tick.time, text: tick.label, x: plotLeft + tick.position / chartWidth * 100, y: 45 / 49 * 100 })));
    const yLabels = $derived(hideOverlappingYAxisBounds(
        yTicks.map((tick) => ({ key: tick, text: formatValue(tick), x: plotLeft - 4 / chartWidth * 100, y: yFor(tick) / 49 * 100 })),
        chartHeight, axisFontSize,
    ));

    function measureChart(node: HTMLDivElement) {
        const update = (width: number, height: number) => {
            if (width > 0) chartWidth = width;
            if (height > 0) chartHeight = height;
            axisFontFamily = getComputedStyle(node).fontFamily;
        };
        update(node.clientWidth, node.clientHeight);
        const observer = new ResizeObserver(([entry]) => update(entry.contentRect.width, entry.contentRect.height));
        observer.observe(node);
        return { destroy: () => observer.disconnect() };
    }

    $effect(() => {
        const ids: string[] = JSON.parse(entitySubscriptionKey);
        const states = new Map<string, IHassStateEntry>();
        currentStates = states;
        const unsubscribes = ids.map((id) => getHassEntityStateStore(id).subscribe((state) => {
            if (state) states.set(id, state);
            else states.delete(id);
            currentStates = new Map(states);
            plotNow = Date.now();
        }));
        return () => unsubscribes.forEach((unsubscribe) => unsubscribe());
    });

    $effect(() => {
        const key = queryKey;
        if (!key) {
            series = {};
            metadata = new Map();
            loading = false;
            failed = false;
            errorMessage = '';
            refreshStatistics = () => {};
            return;
        }
        const query = getStatisticsQueryStore(JSON.parse(key));
        refreshStatistics = () => { void query.refresh(); };
        const unsubscribe = query.subscribe((snapshot) => {
            series = snapshot.statistics;
            metadata = snapshot.metadata;
            loading = snapshot.loading;
            failed = Boolean(snapshot.error) && !snapshot.hasLoaded;
            errorMessage = snapshot.error;
            plotNow = Date.now();
        });
        return () => { unsubscribe(); refreshStatistics = () => {}; };
    });

    function pointTimestamp(point: IHassStatisticPoint) {
        return statisticsTimestamp(point.start);
    }

    function xFor(point: IHassStatisticPoint) {
        const span = chartRange.end.getTime() - chartRange.start.getTime() || 1;
        return plotLeft + ((pointTimestamp(point) - chartRange.start.getTime()) / span) * plotWidth;
    }

    function yFor(value: number) {
        const span = maxValue - minValue || 1;
        return 4 + (1 - (value - minValue) / span) * 32;
    }

    function lineSegments(entity: string, types: THassStatisticsType[]) {
        const plotted = datasets.filter((dataset) => dataset.entity === entity && types.includes(dataset.type)).flatMap((dataset) => dataset.points);
        return getStatisticsLineSegments(preparedSeries[entity] ?? [], plotted, period, types, plotNow, lineEnd);
    }

    function linePath(entity: string, type: THassStatisticsType) {
        const segments = lineDatasets.find((dataset) => dataset.entity === entity && dataset.type === type)?.segments ?? [];
        return segments.map((segment) => createStatisticsLinePath(segment.map((point) => ({ x: xFor(point), y: yFor(point[type] as number) })), { x: chartWidth / 100, y: chartHeight / 49 })).join(' ');
    }

    function bandPath(entity: string) {
        const band = getStatisticsBandTypes(legendEntries.find((entry) => entry.entity === entity)?.types ?? []);
        if (!band) return '';
        return lineSegments(entity, [band.lower, band.upper]).map((segment) => {
            const start = pointTimestamp(segment[0]), end = pointTimestamp(segment[segment.length - 1]);
            const boundary = (type: THassStatisticsType) => (lineDatasets.find((dataset) => dataset.entity === entity && dataset.type === type)?.segments.find((points) => pointTimestamp(points[0]) <= start && pointTimestamp(points[points.length - 1]) >= end) ?? segment)
                .map((point) => ({ x: xFor(point), y: yFor(point[type] as number) }));
            return createStatisticsBandPath(segment.map((point) => ({ x: xFor(point), min: yFor(point[band.lower] as number), max: yFor(point[band.upper] as number) })), { x: chartWidth / 100, y: chartHeight / 49 }, { lower: boundary(band.lower), upper: boundary(band.upper) });
        }).join(' ');
    }

    function formatValue(value: number) {
        return formatStatisticsYAxisLabel(value, yAxis.fractionDigits);
    }

    function seriesColor(entityIndex: number) {
        return seriesColors[entityIndex];
    }

    function seriesLabel(entity: string, type?: THassStatisticsType) {
        const entry = entityConfigs.find((entry) => typeof entry !== 'string' && entry.entity === entity);
        const name = typeof entry === 'object' ? entry.name : undefined;
        const displayName = name || getHassEntityPresentation(entity, $haRegistryStore).displayName;
        if (!type) return displayName;
        const label = $_(`page.screen.statType.${type}`);
        return `${displayName} (${($locale || 'en').startsWith('en') ? label.toLowerCase() : label})`;
    }

    function legendMarkerOpacity(type: THassStatisticsType | undefined, availableTypes: THassStatisticsType[]) {
        const representativeType = type ?? (availableTypes.includes('mean') ? 'mean' : availableTypes[0]);
        const { fillOpacity, strokeOpacity } = getStatisticsBarAppearance(representativeType, availableTypes, types);
        return chartType === 'bar' ? fillOpacity : strokeOpacity;
    }
</script>

{#snippet chartLegend()}
    <div class="statistics-legend">
        {#each legendEntries as { entity, entityIndex, types: availableTypes } (entity)}
            {#each (legendEntries.length > 1 ? [undefined] : availableTypes) as type (type ?? 'entity')}
                <span class="statistics-legend-item"><ChartLegendMarker color={seriesColor(entityIndex)} opacity={legendMarkerOpacity(type, availableTypes)} />{seriesLabel(entity, type)}</span>
            {/each}
        {/each}
    </div>
{/snippet}

<section class:compact class:configuration-error={!entities.length} class:loading-statistics={entities.length > 0 && types.length > 0 && loading} class:no-data={entities.length > 0 && types.length > 0 && !loading && !failed && !dataPoints.length} class="statistics-card" aria-label={title || $_('page.screen.statisticsGraph')}>
    {#if title && entities.length}<strong class="statistics-title">{title}</strong>{/if}
    {#if !entities.length}
        <ConfigurationErrorCard message={$_('page.screen.statisticEntityRequired')} />
    {:else if !types.length || belowYAxisMinimum}
        <div class="statistics-chart-wrap" use:measureChart>
            <svg class="statistics-chart" viewBox="0 0 100 49" preserveAspectRatio="none" role="img" aria-label={title || $_('page.screen.statisticsGraph')}>
                <path class="chart-axis" d="M2 4V46" />
            </svg>
            <StatisticsAxisLabels fontSize={axisFontSize} {unit} unitX={2} />
        </div>
        {#if belowYAxisMinimum}{@render chartLegend()}{/if}
    {:else if loading}
        <div class="statistics-empty statistics-loading">{$_('page.screen.loadingStatistics')}</div>
    {:else if failed}
        <div class="statistics-empty statistics-load-error" role="status">
            <span>{$_('page.screen.statisticsLoadFailed')}</span>
            <small>{errorMessage}</small>
            <button type="button" onclick={(event) => { event.stopPropagation(); refreshStatistics(); }}>{$_('page.screen.retryStatistics')}</button>
        </div>
    {:else if !dataPoints.length}
        <div class="statistics-empty statistics-no-data">{$_('page.screen.noStatistics')}</div>
    {:else}
        <div class="statistics-chart-wrap" use:measureChart>
            <svg class="statistics-chart" viewBox="0 0 100 49" preserveAspectRatio="none" role="img" aria-label={title || $_('page.screen.statisticsGraph')}>
                <defs>
                    <clipPath id={plotClipId} clipPathUnits="userSpaceOnUse"><rect x={plotLeft} y="4" width={plotWidth} height="32" /></clipPath>
                </defs>
                {#each yTicks as tick, index (`y-${index}`)}
                    {@const y = yFor(tick)}
                    <path class="chart-gridline" d={`M${plotLeft} ${y}H${plotRight}`} />
                {/each}
                <path class="chart-axis" d={`M${plotLeft} 4V36H${plotRight}`} />
                {#each xTicks as tick (tick.time)}
                    {@const x = plotLeft + (chartType === 'bar' ? tick.position / chartWidth * 100 : (tick.time - chartRange.start.getTime()) / (chartRange.end.getTime() - chartRange.start.getTime() || 1) * plotWidth)}
                    <path class="chart-gridline chart-gridline-vertical" d={`M${x} 4V36`} />
                    <path class="chart-tick" d={`M${x} 36v1.5`} />
                {/each}
                <g clip-path={`url(#${plotClipId})`}>
                    {#if chartType === 'line'}
                        {#each entities as entity, entityIndex (entity)}
                            <path class="chart-band" style={`--series-color:${seriesColor(entityIndex)}`} d={bandPath(entity)} />
                        {/each}
                    {/if}
                    {#each datasets as { entity, entityIndex, type, points }, seriesIndex (`${entity}-${type}`)}
                        {@const availableTypes = legendEntries.find((entry) => entry.entity === entity)?.types ?? []}
                        {@const appearance = getStatisticsBarAppearance(type, availableTypes, types)}
                        {#if chartType === 'line'}
                            <path class={`chart-line stat-${type}`} style={`--series-color:${seriesColor(entityIndex)}`} stroke-opacity={appearance.strokeOpacity} d={linePath(entity, type)} />
                        {:else}
                            {#each points as point, index (`${entity}-${type}-${index}`)}
                                {@const value = point[type] as number}
                                {@const bar = barLayout.barFor(point, seriesIndex)}
                                {#if bar}
                                    {@const shape = createStatisticsBarShape(bar, yFor(value), yFor(0), value < 0, chartWidth, chartHeight)}
                                    <path class={`chart-bar stat-${type}`} style={`--series-color:${seriesColor(entityIndex)}`} fill-opacity={appearance.fillOpacity} stroke-opacity={appearance.strokeOpacity} stroke-width={shape.strokeWidth} d={shape.path} />
                                {/if}
                            {/each}
                        {/if}
                    {/each}
                </g>
            </svg>
            <StatisticsAxisLabels fontSize={axisFontSize} xFontSize={xAxis.fontSize} {unit} unitX={plotLeft} {xLabels} {yLabels} />
        </div>
        {@render chartLegend()}
    {/if}
</section>

<style lang="scss">
    .statistics-card { display:flex; width:100%; min-width:0; min-height:16rem; padding:1rem 0.5rem; flex-direction:column; gap:0.5rem; border:1px solid var(--screen-tile-border); border-radius:var(--screen-card-border-radius); background:var(--screen-tile-background); color:var(--screen-text-primary); }
    .statistics-card.compact { min-height:10rem; padding:0.65rem 0.25rem; }
    .statistics-title { overflow:hidden; font-size:1.35rem; font-weight:400; text-overflow:ellipsis; white-space:nowrap; }
    .statistics-card.compact .statistics-title { font-size:0.95rem; }
    .statistics-chart-wrap { position:relative; min-height:11rem; aspect-ratio:100 / 49; margin-top:0.5rem; flex:1; }
    .statistics-card.compact .statistics-chart-wrap { min-height:6.25rem; }
    .statistics-chart { position:absolute; inset:0; display:block; width:100%; height:100%; overflow:visible; }
    .chart-gridline,.chart-axis,.chart-tick { fill:none; stroke:var(--screen-tile-border); stroke-width:0.35; vector-effect:non-scaling-stroke; }
    .chart-line { fill:none; stroke:var(--series-color, var(--primary-button-bg)); stroke-width:1.5; vector-effect:non-scaling-stroke; }
    .chart-band { fill:var(--series-color, var(--primary-button-bg)); fill-opacity:calc(63 / 255); }
    .chart-bar { fill:var(--series-color, var(--primary-button-bg)); stroke:var(--series-color, var(--primary-button-bg)); vector-effect:non-scaling-stroke; }
    .statistics-legend { display:flex; min-width:0; flex-wrap:wrap; justify-content:center; gap:0.45rem 0.9rem; color:var(--screen-text-secondary); font-size:var(--screen-chart-legend-font-size); }
    .statistics-legend span { max-width:100%; overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .statistics-legend-item { display:inline-flex; min-width:0; align-items:center; gap:0.35rem; }
    .statistics-card.compact .statistics-legend { padding-inline:0.2525rem; gap:0.08375rem 0.335rem; font-size:0.5025rem; }
    .statistics-card.compact .statistics-legend-item { gap:0.1675rem; }
    .statistics-empty { display:grid; min-height:4rem; flex:1; align-content:center; place-items:center; color:var(--screen-text-secondary); font-size:0.75rem; text-align:center; }
    .statistics-load-error { gap:0.5rem; }
    .statistics-load-error small { max-width:100%; overflow-wrap:anywhere; }
    .statistics-load-error button { padding:0.25rem 0.75rem; border:1px solid var(--screen-tile-border); border-radius:0.5rem; background:transparent; color:var(--screen-text-primary); font:inherit; }
</style>
