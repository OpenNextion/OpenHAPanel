<script lang="ts">
    import type { DistributionArc } from '@/services/energyDistributionModel';
    let { arcs, color, size = 80 }: { arcs: DistributionArc[]; color: string; size?: number } = $props();
    const center = $derived(size / 2);
    const radius = $derived(center - 0.67);
</script>

<svg class="home-ring" viewBox={`0 0 ${size} ${size}`} aria-hidden="true">
    <circle class="ring-base" cx={center} cy={center} r={radius} style:stroke={color} />
    {#each arcs as arc (arc.type)}
        <circle cx={center} cy={center} r={radius} pathLength="1" stroke-dasharray={`${arc.fraction} ${1 - arc.fraction}`} stroke-dashoffset={-arc.offset} transform={`rotate(-90 ${center} ${center})`} style:stroke={arc.color} />
    {/each}
</svg>

<style>
    .home-ring { position:absolute; inset:0; width:100%; height:100%; pointer-events:none; }
    circle { fill:none; stroke-width:1.34; }
</style>
