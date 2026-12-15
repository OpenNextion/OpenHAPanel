<script lang="ts">
    import { onMount } from 'svelte';
    import type { EnergyData } from '@/types/energy';
    import { createEnergyDistributionModel } from '@/services/energyDistributionModel';
    import { getEnergyBatteryStates } from '@/stores/energyCollection';
    import EnergyDistributionNode from './EnergyDistributionNode.svelte';
    import EnergyFlowLayer from './EnergyFlowLayer.svelte';

    let { data, hasTitle = false }: { data: EnergyData; hasTitle?: boolean } = $props();
    let container: HTMLDivElement;
    let containerWidth = $state(0);
    let visible = $state(true);
    const batteryStates = $derived(getEnergyBatteryStates(data.sources));
    const model = $derived(createEnergyDistributionModel(data, containerWidth, $batteryStates));
    const remSize = () => typeof document === 'undefined' ? 16 : Number.parseFloat(getComputedStyle(document.documentElement).fontSize) || 16;
    // Above-node labels include a gap and extra line height, each 0.1675rem.
    // Let the heading supply the full title-to-content gap instead of adding the canvas inset.
    const contentTop = $derived(Math.max(0, Math.min(...model.nodes.map((node) =>
        node.y - model.layout.node.radius - (node.labelPosition === 'above'
            ? model.layout.node.labelFontSize + 2 * 0.1675 * remSize() : 0)
    ))));

    onMount(() => {
        const resize = new ResizeObserver(([entry]) => { containerWidth = entry.contentRect.width; });
        resize.observe(container);
        const intersection = new IntersectionObserver(([entry]) => { visible = entry.isIntersecting; });
        intersection.observe(container);
        containerWidth = container.getBoundingClientRect().width;
        return () => { resize.disconnect(); intersection.disconnect(); };
    });
</script>

<div class="energy-distribution" class:single-column={model.singleColumn} class:home-only={model.homeOnly} class:unconfigured={!data.configured} style:margin-top={hasTitle ? `${-contentTop / remSize()}rem` : undefined} bind:this={container}>
    <div class="distribution-canvas" style:width={`${model.width / remSize()}rem`} style:height={`${model.height / remSize()}rem`}>
        {#if model.flows.length}<EnergyFlowLayer flows={model.flows} width={model.width} height={model.height} animate={visible} />{/if}
        {#each model.nodes as node (node.type)}<EnergyDistributionNode {node} metrics={model.layout.node} arcs={node.type === 'home' ? model.arcs : []} homeName={data.homeName} />{/each}
    </div>
</div>

<style>
    .energy-distribution { position:relative; width:100%; min-width:0; margin-inline:auto; overflow-x:auto; overflow-y:hidden; }
    .single-column { max-width:10rem; }
    .home-only { max-width:8rem; }
    .home-only.unconfigured { max-width:none; margin-inline:0; }
    .distribution-canvas { position:relative; margin-inline:auto; }
</style>
