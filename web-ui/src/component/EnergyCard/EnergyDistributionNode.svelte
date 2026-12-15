<script lang="ts">
    import { _, locale } from 'svelte-i18n';
    import SvgIcon from '@/component/Icon/SvgIcon.svelte';
    import EnergyHomeRing from './EnergyHomeRing.svelte';
    import { formatDistributionValue, type DistributionArc, type DistributionNode } from '@/services/energyDistributionModel';
    import type { DistributionNodeMetrics } from '@/services/energyDistributionLayout';

    let { node, metrics, arcs = [], homeName }: { node: DistributionNode; metrics: DistributionNodeMetrics; arcs?: DistributionArc[]; homeName: string } = $props();
    const label = $derived(node.type === 'home' ? homeName : $_(`page.screen.energyType.${node.type}`));
    const formattedValues = $derived(node.values.map((value) => formatDistributionValue(value.value, value.unit, $locale ?? undefined, value.targetUnit, value.displayPrecision)));
    const valueLabel = $derived(formattedValues.join(', '));
    const valueSize = $derived.by(() => {
        const longestLine = Math.max(1, ...node.values.map((value, index) => formattedValues[index].length * 0.56 + (value.arrow ? 1.2 : 0)));
        const availableWidth = metrics.diameter - metrics.radius * 0.4;
        return Math.min(metrics.valueFontSize, Math.max(5.5, availableWidth / longestLine));
    });
    const remSize = () => typeof document === 'undefined' ? 16 : Number.parseFloat(getComputedStyle(document.documentElement).fontSize) || 16;
</script>

<div class="distribution-node" class:home-node={node.type === 'home'} data-node={node.type} style:left={`${(node.x - metrics.radius) / remSize()}rem`} style:top={`${(node.y - metrics.radius) / remSize()}rem`} style:--node-color={node.color} style:--node-size={`${metrics.diameter / remSize()}rem`} style:--node-icon-size={`${metrics.iconSize / remSize()}rem`} style:--node-label-width={`${metrics.labelWidth / remSize()}rem`} style:--node-label-size={`${metrics.labelFontSize / remSize()}rem`} title={`${label}: ${valueLabel}`}>
    <div class="energy-circle" class:home-circle={node.type === 'home'}>
        {#if node.type === 'home'}<EnergyHomeRing {arcs} color={node.color} size={metrics.diameter} />{/if}
        <span class="node-icon" style:color={node.iconColor} style:font-size={`${metrics.valueFontSize / remSize()}rem`} aria-hidden="true"><SvgIcon name={node.icon} size={`${metrics.iconSize / remSize()}rem`} />{#if node.soc !== undefined}<span>{formatDistributionValue(node.soc, '%', $locale ?? undefined, undefined, 0)}</span>{/if}</span>
        <div class="node-values" style:font-size={`${valueSize / remSize()}rem`}>
            {#each node.values as value, index (index)}
                <span class="node-value" style:color={value.color}>
                    {#if value.arrow}<span class="value-arrow" aria-hidden="true"><SvgIcon name={`mdi:arrow-${value.arrow}`} size={`${valueSize / remSize()}rem`} /></span>{/if}
                    <span class="value-text">{formatDistributionValue(value.value, value.unit, $locale ?? undefined, value.targetUnit, value.displayPrecision)}</span>
                </span>
            {/each}
        </div>
    </div>
    {#if node.labelPosition !== 'hidden'}<span class="node-label" class:above={node.labelPosition === 'above'}>{label}</span>{/if}
</div>

<style>
    .distribution-node { position:absolute; width:var(--node-size); height:var(--node-size); color:var(--screen-text-primary); }
    .energy-circle { position:relative; display:flex; box-sizing:border-box; width:100%; height:100%; align-items:center; justify-content:center; flex-direction:column; gap:0.125625rem; overflow:hidden; border:0.08375rem solid var(--node-color); border-radius:50%; background:var(--screen-tile-background); }
    .home-circle { border:0; }
    .node-icon { display:flex; max-width:100%; height:var(--node-icon-size); align-items:center; justify-content:center; gap:0.125625rem; overflow:hidden; white-space:nowrap; }
    .node-values { display:flex; width:100%; max-width:100%; flex-direction:column; align-items:center; line-height:1.15; }
    .node-value { display:flex; min-width:0; max-width:100%; align-items:center; justify-content:center; white-space:nowrap; }
    .value-text { min-width:0; overflow:hidden; text-overflow:ellipsis; }
    .value-arrow { display:inline-flex; flex:0 0 auto; }
    .node-label { position:absolute; top:calc(var(--node-size) + 0.1675rem); left:50%; width:var(--node-label-width); transform:translateX(-50%); overflow:hidden; color:var(--screen-text-secondary); font-size:var(--node-label-size); line-height:calc(var(--node-label-size) + 0.1675rem); text-align:center; text-overflow:ellipsis; white-space:nowrap; }
    .node-label.above { top:auto; bottom:calc(var(--node-size) + 0.1675rem); }
</style>
