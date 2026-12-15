<script lang="ts">
    import { onMount } from 'svelte';
    import { homeAssistantWebSocket } from '@/wsForHA';
    import { haHistoryStore } from '@/stores/haHistory';
    import { createTrendGraphPaths } from './trendGraphLayout';

    let { entityId, label, points = [], valueText, lineColor = 'var(--screen-tone-ha-sensor-color)' }: { entityId: string; label: string; points?: number[]; valueText?: string; lineColor?: string } = $props();

    $effect(() => {
        const currentEntityId = entityId;
        return homeAssistantWebSocket.subscribeEntityHistory(currentEntityId);
    });

    let graphElement: HTMLDivElement;
    let graphWidth = $state(0);
    let graphNow = $state(Date.now());
    onMount(() => {
        const observer = new ResizeObserver(([entry]) => { graphWidth = entry.contentRect.width; });
        const clockTimer = window.setInterval(() => { graphNow = Date.now(); }, 60_000);
        observer.observe(graphElement);
        return () => { observer.disconnect(); window.clearInterval(clockTimer); };
    });

    const historyEntry = $derived($haHistoryStore.entities[entityId]);

    const graphPaths = $derived(createTrendGraphPaths(historyEntry?.points ?? [], points, graphNow, graphWidth));
</script>

<div bind:this={graphElement} class="tile-trend-graph" role="img" aria-label={`${label}${valueText ? `: ${valueText}` : ''}`} style={`--trend-line-color: ${lineColor}`}>
    {#if graphPaths.line}
        <svg viewBox="0 0 100 36" preserveAspectRatio="none" aria-hidden="true">
            <path class="trend-area" d={graphPaths.area} />
            <path class="trend-line" d={graphPaths.line} />
        </svg>
    {:else}
        <span class="trend-baseline" aria-hidden="true"></span>
    {/if}
</div>

<style lang="scss">
    .tile-trend-graph { display: flex; box-sizing: border-box; width: 100%; min-width: 0; height: var(--feature-height, 3.5rem); min-height: 0; padding-inline: 0.5rem; align-items: center; pointer-events: none; }
    svg { width: 100%; height: 100%; }
    .trend-area { fill: var(--trend-line-color); opacity: 0.1; }
    :global([data-screen-theme='dark']) .trend-area { opacity: 0.25; }
    .trend-line { fill: none; stroke: var(--trend-line-color); stroke-width: 2; opacity: 0.8; vector-effect: non-scaling-stroke; }
    .trend-baseline { width: 100%; height: 1px; margin-top: auto; margin-bottom: 0.375rem; background: var(--trend-line-color); }
</style>
