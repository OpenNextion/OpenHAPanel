<script lang="ts">
    interface AxisLabel { key: string | number; text: string; x: number; y: number }
    let { fontSize, xFontSize = fontSize, unit, unitX, xLabels = [], yLabels = [] }: {
        fontSize: number;
        xFontSize?: number;
        unit: string;
        unitX: number;
        xLabels?: AxisLabel[];
        yLabels?: AxisLabel[];
    } = $props();
</script>

<div class="statistics-axis-labels" style:font-size={`${fontSize}px`} aria-hidden="true">
    {#if unit}<span class="axis-unit" style:left={`${unitX}%`} style:top={`${2 / 49 * 100}%`}>{unit}</span>{/if}
    {#each yLabels as label (label.key)}<span class="axis-label y-axis-label" style:left={`${label.x}%`} style:top={`${label.y}%`}>{label.text}</span>{/each}
    {#each xLabels as label (label.key)}<span class="axis-label x-axis-label" style:font-size={`${xFontSize}px`} style:left={`${label.x}%`} style:top={`${label.y}%`}>{label.text}</span>{/each}
</div>

<style>
    .statistics-axis-labels { position:absolute; inset:0; pointer-events:none; color:var(--screen-text-secondary); }
    span { position:absolute; line-height:1; white-space:nowrap; }
    .axis-unit { transform:translateY(-100%); }
    .y-axis-label { transform:translate(-100%,-50%); }
    .x-axis-label { transform:translate(-50%,-100%); }
</style>
