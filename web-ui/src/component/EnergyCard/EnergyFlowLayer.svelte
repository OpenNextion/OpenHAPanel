<script lang="ts">
    import type { DistributionFlow } from '@/services/energyDistributionModel';
    let { flows, width, height, animate = true }: { flows: DistributionFlow[]; width: number; height: number; animate?: boolean } = $props();
</script>

<div class="distribution-flow-layer" aria-hidden="true">
    <svg viewBox={`0 0 ${width} ${height}`}>
        {#each flows as flow (flow.id)}<path data-flow={flow.id} d={flow.path} style:stroke={flow.color} />{/each}
    </svg>
    {#each flows as flow (flow.id)}
        {#each flow.dots as dot, index (index)}
            <span class="flow-dot" class:paused={!animate} style:offset-path={`path('${flow.path}')`} style:background={dot.color} style:animation-duration={`${dot.duration}s`} style:animation-direction={dot.reverse ? 'reverse' : 'normal'}></span>
        {/each}
    {/each}
</div>

<style>
    .distribution-flow-layer { position:absolute; inset:0; pointer-events:none; }
    svg { display:block; width:100%; height:100%; overflow:visible; }
    path { fill:none; stroke-width:0.67; }
    .flow-dot { position:absolute; top:0; left:0; width:0.375rem; height:0.375rem; border-radius:50%; offset-anchor:center; animation:flow-travel 4s linear infinite; }
    .flow-dot.paused { animation-play-state:paused; }
    @keyframes flow-travel { from { offset-distance:0%; } to { offset-distance:100%; } }
    @media (prefers-reduced-motion:reduce) { .flow-dot { display:none; } }
</style>
