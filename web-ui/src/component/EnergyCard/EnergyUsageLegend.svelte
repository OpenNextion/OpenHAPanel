<script lang="ts">
    import { tick } from 'svelte';
    import { _ } from 'svelte-i18n';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import ChartLegendMarker from '@/component/ChartLegend/ChartLegendMarker.svelte';
    import { getVisibleLegendCount } from '@/utils/chartLegendLayout';

    interface LegendItem { id: string; name: string; color: string }
    let { items, compact = false }: { items: LegendItem[]; compact?: boolean } = $props();
    let probe = $state<HTMLDivElement>();
    let visibleCount = $state<number | null>(null);
    const measureKey = $derived(JSON.stringify([items.map(({ id, name }) => [id, name]), $_('common.more')]));
    const visibleItems = $derived(items.slice(0, visibleCount ?? items.length));
    const overflowing = $derived(visibleItems.length < items.length);

    $effect(() => {
        const contentKey = measureKey;
        const element = probe;
        if (!element) return;
        let disposed = false;
        const measure = () => {
            if (disposed || contentKey !== measureKey || element.clientWidth <= 0) return;
            const styles = getComputedStyle(element);
            const scale = element.getBoundingClientRect().width / element.offsetWidth;
            if (!Number.isFinite(scale) || scale <= 0) return;
            const padding = (parseFloat(styles.paddingLeft) || 0) + (parseFloat(styles.paddingRight) || 0);
            const availableWidth = (element.clientWidth - padding) / scale;
            const widths = Array.from(element.querySelectorAll<HTMLElement>('.energy-legend-item')).map((item) => item.getBoundingClientRect().width / scale);
            const indicator = element.querySelector<HTMLElement>('.legend-overflow');
            if (!indicator) return;
            visibleCount = getVisibleLegendCount(widths, availableWidth,
                parseFloat(styles.columnGap) || 0, indicator.getBoundingClientRect().width / scale);
        };
        const observer = new ResizeObserver(measure);
        void tick().then(() => {
            if (disposed) return;
            observer.observe(element);
            for (const child of element.children) observer.observe(child);
            measure();
        });
        return () => { disposed = true; observer.disconnect(); };
    });
</script>

{#snippet legendItem(item: LegendItem)}
    <span class="energy-legend-item" title={item.name}>
        <ChartLegendMarker color={item.color} opacity={127 / 255} /><span class="legend-label">{item.name}</span>
    </span>
{/snippet}

{#snippet overflowIndicator()}
    <span class="legend-overflow">{$_('common.more')}<span class="overflow-icon" aria-hidden="true"><SvgIcon name="mdi:chevron-down" /></span></span>
{/snippet}

<div class="legend-container">
    <div class="energy-legend" class:compact>
        {#each visibleItems as item (item.id)}{@render legendItem(item)}{/each}
        {#if overflowing}{@render overflowIndicator()}{/if}
    </div>
    <div class="energy-legend legend-probe" class:compact bind:this={probe} aria-hidden="true" inert>
        {#each items as item (item.id)}{@render legendItem(item)}{/each}
        {@render overflowIndicator()}
    </div>
</div>

<style>
    .legend-container { position:relative; min-width:0; width:100%; }
    .energy-legend { display:flex; min-width:0; justify-content:center; flex-wrap:wrap; gap:0.35rem 0.65rem; }
    .energy-legend-item { display:flex; min-width:0; max-width:100%; padding:0.25rem 0; align-items:center; gap:0.3rem; color:var(--screen-text-primary); font-size:var(--screen-chart-legend-font-size); cursor:default; }
    .legend-label { overflow:hidden; text-overflow:ellipsis; white-space:nowrap; }
    .legend-overflow { display:inline-flex; max-width:100%; min-width:0; padding:0.25rem 0.6rem; align-items:center; gap:0.3rem; border-radius:999px; background:var(--screen-icon-unavailable-background); color:var(--screen-text-primary); font-size:var(--screen-chart-legend-font-size); line-height:1.5; white-space:nowrap; cursor:default; }
    .overflow-icon { display:inline-flex; flex:0 0 auto; font-size:1rem; }
    .legend-probe { position:absolute; inset:0 0 auto; visibility:hidden; pointer-events:none; }
    .energy-legend.compact { box-sizing:border-box; padding-inline:0.5025rem; gap:0.08375rem 0.335rem; }
    .energy-legend.compact .energy-legend-item { padding-block:0.041875rem; align-items:center; gap:0.1675rem; font-size:0.5025rem; }
    .energy-legend.compact .legend-overflow { padding:0.041875rem 0.41875rem; gap:0.1675rem; font-size:0.5025rem; }
</style>
